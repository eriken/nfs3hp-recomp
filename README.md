# Need for Speed III: Hot Pursuit for Mac

Play the original **Windows PC edition of Need for Speed III: Hot Pursuit
(1998)** on an Apple Silicon Mac, with a native Mac launcher. No Windows, Wine,
or Rosetta is needed.

This is an **experimental, unofficial fan project**, with some rough edges still
to work out. It is not affiliated with or endorsed by Electronic Arts.

<p align="center">
  <img src="docs/images/launcher.webp" alt="The NFS III launcher, with disc, display, and night visibility settings beside a Launch button" width="49%">
  <img src="docs/images/gameplay.webp" alt="Need for Speed III: Hot Pursuit running in a Mac window: a yellow sports car racing on a snowy mountain road" width="49%">
</p>

## Get started

You’ll need an **Apple Silicon Mac running macOS 15 or later** and a disc image
from your own copy of the PC game. Only one disc revision is currently supported;
the launcher checks compatibility before importing it.

1. Download the Apple Silicon **DMG** from [GitHub Releases](https://github.com/eriken/nfs3hp-recomp/releases).
2. Open the DMG and drag **NFS III Launcher** into Applications, then open it.
3. Click **Choose Disc…** and select your CUE/BIN or ISO image. Keep a CUE file
   beside its matching BIN file.
4. Click **Build**. If prompted, use **Install Build Tools…** to install Apple’s
   Command Line Tools, then try Build again. Homebrew is not needed.
5. When the build is done, the button changes to **Launch**. Click it to play.

Building imports your disc and compiles the game locally, which can take a few
minutes. Later launches use the imported files, and your original disc image is
only read during import. After a launcher update you may be asked to build again.

**The download does not include the game.** It creates a playable version locally
from your supported disc. Imported game assets live in `~/Games/NFS3HP`.
Saves, in-game settings, and local builds stay in
`~/Library/Application Support/NFS3HP`. The launcher moves assets from an
existing installation the next time you launch.

To free up space, choose **Uninstall Game Files…** in the launcher. It deletes
only `~/Games/NFS3HP`; your saves and settings stay. To play again, click
**Build**; if your disc image has moved, choose it again first.

New GitHub releases are signed and notarized. macOS may block older
non-notarized releases from opening.

## Make it comfortable

- **Launcher controls:** use a mouse, the arrow keys and Return, or a controller.
  The D-pad or left stick moves and adjusts options. Press A or Cross to select.
- **In-game menus:** point and click with the mouse, including in the pause menu.
- **Fullscreen:** choose it in the launcher, or press **Option–Return** during play.
- **Widescreen:** turn on **Wide Screen** in the game’s **Options → Graphics** menu
  for a wider race view. Menus keep their original proportions.
- **Sharper rendering:** under **Options → Graphics → Render Quality**, choose
  **Original**, **Enhanced 2×**, or **Enhanced 3×**. These increase rendering
  resolution; the original textures stay the same.
- **Brighter nights:** the launcher’s **Night visibility** setting offers
  **Original**, **Brighter**, and **Brighter 2x**. Day races are unchanged.

The launcher remembers your preferences, hides while you play, and returns when
you quit the game.

## What to expect

Testing is ongoing, and not every track, mode, or feature has been fully tested.
You may run into issues here and there, and some original visual effects are
still incomplete.

## For developers

See [DEVELOPMENT.md](DEVELOPMENT.md) for source builds, supported disc hashes,
packaging, and checks.
Before opening an issue or pull request, read [CONTRIBUTING.md](CONTRIBUTING.md).
This project supports macOS only; for Windows or Linux, fork it and adapt it.

Based on [motor-dev/nfs-recompiled](https://github.com/motor-dev/nfs-recompiled),
with macOS improvements carried over from our NFS II SE project. See
[THIRD_PARTY.md](THIRD_PARTY.md) for source credits and notices. The source is
available under the BSD 3-Clause license in [LICENSE](LICENSE); bundled
third-party files keep their own licenses.

## Legal

This is an unofficial, non-commercial fan project. It is not affiliated with,
endorsed by, or sponsored by Electronic Arts Inc. Need for Speed, Hot Pursuit,
and Electronic Arts are trademarks of Electronic Arts Inc. and are used here
only to describe which game this launcher works with.

This repository and its downloads contain no game code, graphics, sound, or
other game data. You need your own legally obtained copy of the PC game. Please
do not share game files, disc images, or compiled game builds in issues, pull
requests, or discussions.
