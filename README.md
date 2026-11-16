# NFS III: Hot Pursuit — native Mac recompilation

Experimental Apple Silicon port of the original **Windows PC edition of Need
for Speed III: Hot Pursuit (1998)**, with a native SwiftUI launcher. Based on
[motor-dev/nfs-recompiled](https://github.com/motor-dev/nfs-recompiled), with
macOS runtime improvements carried across from our NFS II SE project.

The game runs its statically translated x86 code natively on ARM64. Its original
Voodoo2 renderer calls a Glide-to-OpenGL compatibility layer. No Windows, Wine,
or Rosetta is needed.

## Bring your own disc

**This repository contains source and tooling only.** No game executables,
DLLs, disc images, textures, tracks, cars, audio, original icons, generated game
C++, or compiled game applications are included. The translator must generate
the game component privately from the user's own supported PC disc.

The launcher is an integral part of the project: it validates and imports a
CUE/BIN or ISO, prepares the installed data layout, generates and builds the
private game component, then starts the game with the selected options. Future
launcher packages contain the handwritten runtime and translator, never the
generated game component. `tools/audit_release.py` checks this boundary.

## Current status

Tested locally on Apple M3 Pro: menus, loading and playing a Hometown race,
3dfx rendering, Enhanced 2×, fullscreen switching, and launcher hide/return.
The launcher provides fullscreen, remembered preferences, and
disc import. In the game, enable **Wide Screen** under **Options → Graphics**
at any render quality. This expands the horizontal race view, fits the cockpit artwork,
keeps the mirror centered, and places the map and race list near the screen edges.
The top telemetry panels extend to the mirror's bottom edge with padded text.
Menus and the Escape overlay retain their original proportions. Widescreen has
been checked locally in Hometown; other aspect ratios and split-screen need playtesting.
The launcher’s **Night visibility** menu offers **Original** (0%, default), **Brighter**
(25%), and **Brighter 2x** (50%). These presets lift ambient lighting in
night races. Original preserves the original ambient percentages; day races keep
their original lighting. The renderer applies the original game’s gamma correction
to the completed frame and honors Glide fog colors, modes, and distance tables.
Fog uses the game’s settings; track and weather combinations need playtesting.
Mouse menu navigation, audio,
saves, other tracks/modes, controllers, and long sessions need further testing.

Download the Apple Silicon DMG from [GitHub Releases](https://github.com/eriken/nfs3hp-recomp/releases).
The earlier private test app bundled locally generated
game code and is deliberately excluded from this repository and release packages.

Floating point uses the inherited runtime's double-precision model, rather than
exact x87 80-bit arithmetic. The renderer does not implement every Glide effect.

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

## Launcher and packaging

`launcher/Launcher.swift` is the native interface. `launcher/backend.py` handles
disc validation/import, private compilation, launch settings, and build caching.
Game data and saves live in `~/Library/Application Support/NFS3HP`, separately
from NFS II SE. Game builds are versioned separately from saved data. The SwiftUI
launcher hides while the game runs and returns after it quits.

Choose fullscreen in the launcher, or press Option–Return to switch during play.
In **Options → Graphics → Render Quality**, choose Original, Enhanced 2×, or
Enhanced 3×. These presets render geometry at 1×, 2×, or 3× the game's 640×480
base. In windowed mode, they also set the window to 55%, 70%, or 85% of usable
display height. Wide Screen adds horizontal pixels. Original textures retain
their original detail.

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
directories, binaries, media, and embedded executable segment arrays. The launcher workflow runs these checks before packaging. Keep `work/`, `outputs/`,
`local/`, `generated/`, build directories, and packaged apps out of commits.

See [THIRD_PARTY.md](THIRD_PARTY.md) for provenance and retained source notices.
Upstream supplied no top-level license; this repository does not assign a new
blanket license to inherited code.


## Automated launcher builds

Every push to `main` builds and checks the launcher and uploads the DMG as an
Actions artifact. Change the root `VERSION` file (X.Y.Z) to publish a new release.
The workflow uses GitHub’s macOS 15 Apple Silicon runner and also explicitly
checks that the host is ARM64. SDL is built from the pinned source commit;
only the handwritten runtime is compiled in CI. No game disc is supplied.

Every successful version bump publishes an experimental `vX.Y.Z` GitHub release
containing the compressed DMG and its SHA-256 checksum. The DMG contains the app,
installation notes, a file manifest, and an Applications shortcut. Its mounted
contents are audited again before upload. Duplicate version tags fail rather
than replacing an existing release. Use a new version for each release.

Actions → Apple Silicon launcher → Run workflow builds the current VERSION
and retains artifacts for 30 days. Leave **publish** unchecked for a build only;
check it to explicitly publish the current version. Builds require no
Apple secrets: apps are ad-hoc signed and are not notarized. Developer ID signing
and notarization can be added when Apple credentials are available.

For a local DMG build, install requirements.txt in an ARM64 Python environment
and run `python tools/build_macos_release.py --version 0.1.0`. The script builds
SDL, the runtime, and launcher, audits the package, and verifies the DMG by
mounting it read-only. Outputs stay in the ignored dist/ directory.
