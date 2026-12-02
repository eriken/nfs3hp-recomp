# NFS III: Hot Pursuit for Mac

Static recompilation of the 1998 Windows PC edition of Need for Speed III to
native ARM64 macOS, shipped as a notarized launcher DMG. Players supply their own
disc; the launcher translates and compiles the game privately on their Mac.
See README.md (players) and DEVELOPMENT.md (build, packaging, release details).

## Layout

- `disasm/` – Python x86 disassembler and C++ code generator (the translator).
- `include/`, `src/lib/` – handwritten runtime: CPU/FPU emulation, Win32 API
  shims, Glide-to-OpenGL layer, SDL3 window/input. `src/nfs3hp/` – entry point.
- `launcher/` – Swift Mac UI (`Launcher.swift`) and `backend.py` (disc import,
  private compilation, settings, build caching).
- `tools/` – generation, data prep, packaging, DMG creation, release/source audits.
- `tests/` – Python unit tests and synthetic C++ regression tests (no game data).
- `releases/X.Y.Z.md` – short, player-friendly release notes.
- `VERSION` – bumping it on `main` publishes a release via `.github/workflows/launcher.yml`.

## Rules

- Source only: never commit game files, disc images, generated game C++,
  binaries, or anything under `work/`, `outputs/`, `local/`, `generated/`,
  `dist/`, or `build*/`.
- Before committing, run:
  ```sh
  python3 -m unittest discover -s tests -p 'test_*.py'
  python3 tools/check_source_only.py
  ```
- Use a distinct source build ID whenever the translator, runtime, or entry
  point changes, so the launcher invalidates users' private compiled code.

## Release completion

After releasing to GitHub:

- Wait for the GitHub build and release pipeline to succeed and verify that the expected download assets exist before reporting publication as complete.
- Prepare a local launcher for that exact released version, using its release package or a build from the released commit. Keep it in a version-specific directory under `outputs/` or `dist/` and verify its version and build ID.
- Automatically open that launcher (with `open` from the shell) after the pipeline succeeds. The user has authorized this as the default for every release; no additional confirmation is needed.
- Do not reveal the app in Finder or open Finder windows, and do not present local file links as a way to launch the app.
- Include the GitHub release link in the final reply and confirm that the matching launcher was opened.
