# Provenance and third-party notices

The translator and compatibility runtime originate in
[motor-dev/nfs-recompiled](https://github.com/motor-dev/nfs-recompiled), pinned
at commit `77ebdb3b6a21925ccfc4fc4c1d712abec3e1945a`. This repository carries
local macOS ARM64 and NFS III 3dfx adaptations, reusing our NFS II SE Mac runtime fixes. Its initial history is a clean
source-only import: upstream binary and game-derived files were excluded.
The upstream checkout did not provide a top-level LICENSE file. This import
preserves existing source notices and does not assign a new blanket license to
upstream code.

- `include/sse2neon.h`: SSE2NEON v1.8.0, MIT license and copyright notice in file.
  Source: https://github.com/DLTcollab/sse2neon/tree/v1.8.0
- `disasm/pefile.py` and ordinal lookup data: bundled upstream PE reader,
  version 2018.8.8, preserving Ero Carrera's original copyright notice.
  Project: https://github.com/erocarrera/pefile
- Capstone is installed separately, pinned in `requirements.txt`.
  Project: https://github.com/capstone-engine/capstone
- SDL3 and OpenGL are linked dependencies, not bundled binaries in this repository.
  SDL3 licensing: https://github.com/libsdl-org/SDL/blob/main/LICENSE.txt

This project is unofficial and is not affiliated with, endorsed by, or sponsored
by Electronic Arts Inc. Need for Speed, Hot Pursuit, and Electronic Arts are
trademarks of Electronic Arts Inc., used only to identify the compatible game.

Need for Speed III and its original executable, sound, graphics, disc data,
and other game material are not licensed by this repository. They are supplied
locally by the user and are excluded from this repository, along with the
machine-generated executable translation.

The original `NFS3.ICO` is extracted from the user’s disc into the private
installation cache for running-app icons. It is not included in source or release
packages. The packaged fallback icon is drawn by `launcher/MakeIcon.swift` and
contains no copied game artwork.
