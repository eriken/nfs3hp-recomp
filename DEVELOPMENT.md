# Developer guide

For downloads and player setup, see the [README](README.md).

## How it works

The game’s x86 code is statically translated to C++ and compiled for ARM64.
Its Voodoo2 renderer uses a Glide-to-OpenGL compatibility layer. The inherited
runtime uses double precision rather than exact x87 80-bit arithmetic, and not
every Glide effect is implemented.

`launcher/Launcher.swift` provides the Mac interface; `launcher/backend.py`
handles disc import, private compilation, launch settings, and build caching.
Game builds are versioned separately from saved data.

## Source and game files

The repository contains source and tooling only: no original executables, DLLs,
disc images, game assets, generated game C++, or compiled game applications.
Release packages contain the handwritten runtime and translator. Each user’s
game component is generated privately from their supported PC disc.
`tools/audit_release.py` checks this boundary.

## Build from your own disc

Requires an Apple Silicon Mac, macOS 15+, Apple's Command Line Tools, Python
3.9+, CMake, SDL3, and the supported PC disc revision.

```sh
brew install cmake sdl3
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
.venv/bin/python tools/prepare_game_data.py --image '/path/to/NFS3.CUE' --library local
```

The importer prints the prepared `GameData` directory. Keep the CUE beside its
referenced BIN. Single-track MODE1/2352 BINs and 2048-byte-sector ISOs are supported.
The importer verifies the four original binaries before copying data, unpacks
car archives, creates installation paths, and preserves an existing installation
and its saves on repeat preparation. Original images are read only.

The packaged macOS launcher keeps imported assets under `~/Games/NFS3HP`.
Its Application Support installation keeps the original game paths through
symbolic links for assets and retains the writable game data in place. The
standalone importer above keeps the entire development installation in `local`.

Use the printed directory in the next steps:

```sh
.venv/bin/python tools/generate.py --game-root '/path/printed/by/importer/GameData'
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build --parallel 6
./build/nfs3hp '/path/printed/by/importer/GameData'
```

The generator refuses unsupported binary revisions and existing generated-output
directories. Use `--output` with a new private directory when regenerating, then
point CMake's `NFS3HP_GENERATED_ROOT` at it. Generated output and imported data are
ignored by Git, including generated `.cpp` and `.h` files.

Supported SHA-256 hashes:

| File | SHA-256 |
|---|---|
| `NFS3.EXE` | `b390be67925b2ad0857fc67dd6431ce68be597253eaa47c30789dc885a19d51b` |
| `EACSND.DLL` | `30288653eb2e0b59a3173530433a4adb8ea0dc66cdbc46aadf742dc53ab62b46` |
| `SOFTTRIA.DLL` | `8ea15aac0a7095b7d750cd75bbc9095553b6f708d1b89ca807864294a1a12b02` |
| `VOODOO2A.DLL` | `f65f00e6fa6a5a67e11ff38d661b3d493474d0e075c9183a7b244b1143cea88e` |

## Package the launcher

To build an asset-free launcher package, first compile only the handwritten runtime:

```sh
cmake -S . -B build-runtime -DBUILD_GAME=OFF -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build-runtime --parallel 6
.venv/bin/python tools/package_macos.py --build build-runtime --sdl-prefix /path/to/SDL3-install --version 0.1.0-dev --build-id YOUR_SOURCE_BUILD_ID
.venv/bin/python tools/audit_release.py --directory dist/nfs3hp-launcher-0.1.0-dev-macos-arm64
```

The SDL install prefix must contain `lib/libSDL3.0.dylib`, `include/SDL3`, and
`share/licenses/SDL3/LICENSE.txt`. Use a distinct source build ID whenever the
translator, runtime, or entry point changes; the launcher uses it to invalidate
private compiled code without replacing saves. Packaging also bundles the pinned
Capstone dependency, its notices, SDL headers, and an independently drawn fallback
icon. Original disc artwork is extracted only into each user's private library.

## Source boundaries and checks

```sh
python3 -m unittest discover -s tests -p 'test_*.py'
python3 tools/check_source_only.py
```

The synthetic camera/HUD regression test uses blank guest memory and no game files:

```sh
cmake -S . -B build-runtime -DBUILD_GAME=OFF -DNFS3HP_BUILD_TESTS=ON
cmake --build build-runtime --target widescreen_test
ctest --test-dir build-runtime --output-on-failure
```

The source audit checks Git's actual staged bytes. It rejects local/generated
directories, binaries, media, and embedded executable segment arrays. The only
exception is README screenshots: PNG, JPEG, or WebP files directly in
`docs/images/`. The launcher workflow runs these checks before packaging. Keep `work/`, `outputs/`,
`local/`, `generated/`, build directories, and packaged apps out of commits.

## Automated launcher builds

Every push to `main` builds and checks the launcher and uploads the DMG as an
Actions artifact. To publish a new release, update the root `VERSION` file
(X.Y.Z) and push the change to `main`.
The workflow uses GitHub’s macOS 15 Apple Silicon runner and also explicitly
checks that the host is ARM64. SDL is built from the pinned source commit;
only the handwritten runtime is compiled in CI. No game disc is supplied.

Every successful version bump publishes an experimental `vX.Y.Z` GitHub release
containing the compressed DMG and its SHA-256 checksum. Release titles use
`NFS III Launcher YYYY-MM-DD` with the UTC publication date; the tag identifies
the version. Keep `releases/X.Y.Z.md` focused on a short, player-friendly
description of what changed. The DMG contains the app and an Applications
shortcut. The workflow audits its mounted contents against the build manifest
before upload. Duplicate version tags fail rather than replacing an existing
release. Use a new version for each release.

Actions → Apple Silicon launcher → Run workflow builds the current VERSION and
retains artifacts for 30 days. Select **publish** on `main` to explicitly publish
the current version. Build-only runs use ad-hoc signing.

For publication, the workflow signs the launcher and DMG with Developer ID,
submits the DMG to Apple for notarization, then staples and verifies Apple's
ticket. It publishes the DMG and its final SHA-256 checksum once those steps
succeed.

Set the following repository secrets under **Settings → Secrets and variables
→ Actions** before publishing a release.

| Secret | Value |
| --- | --- |
| `MACOS_CERTIFICATE_P12_BASE64` | Base64-encoded password-protected PKCS#12 export containing a Developer ID Application certificate and its private key |
| `MACOS_CERTIFICATE_PASSWORD` | Password used when exporting the PKCS#12 file |
| `MACOS_NOTARY_KEY_BASE64` | Base64-encoded App Store Connect team API private key (`.p8`) for the same Apple Developer team |
| `MACOS_NOTARY_KEY_ID` | App Store Connect API key ID |
| `MACOS_NOTARY_ISSUER_ID` | App Store Connect team API issuer ID |

On macOS, use `base64 -i PATH_TO_FILE` to encode each file before saving it as
a secret.

For a local DMG build, install requirements.txt in an ARM64 Python environment
and run `python tools/build_macos_release.py --version 0.1.0`. The script builds
SDL, the runtime, and launcher, audits the package, and verifies the DMG by
mounting it read-only. Outputs stay in the ignored dist/ directory.
