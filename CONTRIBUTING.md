# Contributing

Thanks for helping improve NFS III: Hot Pursuit for Mac. This is a small,
unofficial fan project, so please read the points below before opening an
issue or pull request.

## This is a macOS port

The project targets **Apple Silicon Macs running macOS 15 or later**. The
launcher, packaging, signing, and release pipeline are all Mac-specific.

Pull requests that add Windows or Linux support won't be merged here. If you'd
like the game on another platform, you're welcome to fork the repository and
adapt it; the BSD 3-Clause license allows that. Keep the credits and license
notices in [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md), and don't
include game files in your fork either.

## Never share game files

Electronic Arts owns Need for Speed III. Do not add, attach, or link to:

- disc images (ISO, BIN/CUE) or files from the disc (EXE, DLL, VIV, FSH, QFS, BNK…)
- generated game C++ or anything the translator produces from the game
- compiled game builds or launcher binaries

This applies to commits, pull requests, issues, and comments. Contributions that
include game material will be removed. Screenshots, crash logs, and the launcher
log are welcome.

## Reporting bugs

Use the bug report form when opening an issue. Include the launcher version,
your Mac and macOS version, what happened, and the launcher log. After an
error, the launcher shows **Open Log**; the file is
`~/Library/Application Support/NFS3HP/launcher.log`.

## Pull requests

1. Build and test from source as described in [DEVELOPMENT.md](DEVELOPMENT.md).
2. Keep each pull request focused on one change.
3. Before opening it, run:
   ```sh
   python3 -m unittest discover -s tests -p 'test_*.py'
   python3 tools/check_source_only.py
   ```
4. Describe how you tested it on a Mac: which tracks, modes, or launcher
   flows you tried. Add screenshots for visual changes.
5. Don't change `VERSION` or add release notes under `releases/`; changing
   `VERSION` on `main` publishes a release, and the maintainer handles that.

Tests must not need game data. Use synthetic inputs, as the existing tests do.

## License

By contributing, you agree that your contribution is licensed under the
project's [BSD 3-Clause license](LICENSE).
