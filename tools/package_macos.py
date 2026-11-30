#!/usr/bin/env python3
"""Package an asset-free ARM64 launcher and handwritten runtime."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import plistlib
import re
import runpy
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def run(args):
    subprocess.run([str(arg) for arg in args], check=True)


def package(build, sdl, version, build_id, destination, signing_identity=None):
    if not re.fullmatch(r'v?\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?', version):
        raise ValueError('Use a semantic release version.')
    folder = destination / ('nfs3hp-launcher-' + version + '-macos-arm64')
    if folder.exists():
        raise ValueError('Package output already exists: ' + str(folder))
    app = folder / 'NFS III Launcher.app'
    contents = app / 'Contents'
    resources = contents / 'Resources'
    for child in ('MacOS', 'Frameworks', 'Resources/Runtime', 'Resources/Python', 'Resources/SDLHeaders', 'Resources/Source', 'Resources/Licenses'):
        (contents / child).mkdir(parents=True, exist_ok=True)
    source = resources / 'Source'
    for name in ('include', 'disasm', 'tools'):
        if name == 'tools':
            (source / name).mkdir()
            for file in ('generate.py', 'nfs3_config.py'):
                shutil.copy2(ROOT / name / file, source / name / file)
        else:
            shutil.copytree(ROOT / name, source / name, ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
    (source / 'launcher').mkdir()
    shutil.copy2(ROOT / 'launcher/backend.py', source / 'launcher/backend.py')
    (source / 'src/nfs3hp').mkdir(parents=True)
    shutil.copy2(ROOT / 'src/nfs3hp/nfs3hp_main.cpp', source / 'src/nfs3hp/nfs3hp_main.cpp')
    shutil.copy2(build / 'libnfs_core.a', resources / 'Runtime/libnfs_core.a')
    shutil.copy2(sdl / 'lib/libSDL3.0.dylib', contents / 'Frameworks/libSDL3.0.dylib')
    shutil.copytree(sdl / 'include/SDL3', resources / 'SDLHeaders/SDL3')
    import capstone
    shutil.copytree(Path(capstone.__file__).parent, resources / 'Python/capstone',
                    ignore=shutil.ignore_patterns('__pycache__', '*.pyc', 'include'))
    distribution = importlib.metadata.distribution('capstone')
    for file in distribution.files or []:
        if file.name == 'LICENSE.TXT':
            shutil.copy2(distribution.locate_file(file), resources / 'Licenses/Capstone.txt')
            break
    sdl_license = sdl / 'share/licenses/SDL3/LICENSE.txt'
    if not sdl_license.exists():
        raise ValueError('SDL license missing from install prefix.')
    shutil.copy2(sdl_license, resources / 'Licenses/SDL3.txt')
    shutil.copy2(ROOT / 'THIRD_PARTY.md', resources / 'Licenses/THIRD_PARTY.md')
    for name in ('backend.py',):
        shutil.copy2(ROOT / 'launcher' / name, resources / name)
    generator = runpy.run_path(str(ROOT / 'tools/generate.py'))
    for name in ('install.win', 'convert_disc_icon.py'):
        shutil.copy2(ROOT / 'launcher' / name, resources / name)
    (resources / 'release.json').write_text(json.dumps({'version': version, 'build_id': build_id,
        'target': 'nfs3hp', 'inputs': generator['EXPECTED']}, indent=2) + '\n')
    icon_work = folder / 'icon-build'
    run(['/usr/bin/xcrun', 'swift', ROOT / 'launcher/MakeIcon.swift', icon_work])
    iconset = icon_work / 'Launcher.iconset'
    iconset.mkdir()
    for size in (16,32,128,256,512):
        shutil.copy2(icon_work / (str(size)+'.png'), iconset / ('icon_%dx%d.png' % (size,size)))
        shutil.copy2(icon_work / (str(size*2)+'.png'), iconset / ('icon_%dx%d@2x.png' % (size,size)))
    run(['/usr/bin/iconutil', '-c', 'icns', iconset, '-o', resources / 'Launcher.icns'])
    shutil.copy2(icon_work / '512.png', resources / 'Launcher.png')
    run(['/usr/bin/sips', '-s', 'format', 'bmp', icon_work / '256.png', '--out', resources / 'Launcher.bmp'])
    shutil.rmtree(icon_work)
    executable = contents / 'MacOS/NFS3HPLauncher'
    run(['/usr/bin/xcrun', 'swiftc', '-swift-version', '5', '-parse-as-library', '-O',
         '-target', 'arm64-apple-macos15.0', '-framework', 'SwiftUI', '-framework', 'AppKit',
         '-Xcc', '-I' + str(sdl / 'include'), '-import-objc-header', sdl / 'include/SDL3/SDL.h',
         '-Xlinker', '-rpath', '-Xlinker', '@executable_path/../Frameworks',
         sdl / 'lib/libSDL3.0.dylib', ROOT / 'launcher/Launcher.swift',
         ROOT / 'launcher/LauncherGamepad.swift', ROOT / 'launcher/NightRoad.swift', '-o', executable])
    info = {'CFBundleName': 'NFS III Launcher', 'CFBundleDisplayName': 'NFS III Launcher',
            'CFBundleIdentifier': 'local.nfs3hp.launcher', 'CFBundleExecutable': 'NFS3HPLauncher',
            'CFBundlePackageType': 'APPL', 'CFBundleIconFile': 'Launcher.icns', 'CFBundleVersion': '1',
            'CFBundleShortVersionString': version.removeprefix('v').split('-')[0],
            'LSMinimumSystemVersion': '15.0', 'NSHighResolutionCapable': True}
    (contents / 'Info.plist').write_bytes(plistlib.dumps(info))
    run(['/usr/bin/install_name_tool', '-id', '@rpath/libSDL3.0.dylib', contents / 'Frameworks/libSDL3.0.dylib'])
    sign = ['/usr/bin/codesign', '--force', '--sign', signing_identity or '-']
    if signing_identity:
        sign.append('--timestamp')
    for library in app.rglob('*.dylib'):
        run([*sign, library])
    if signing_identity:
        sign.extend(['--options', 'runtime'])
    run([*sign, app])
    signing_notice = ('The launcher is signed with Developer ID.' if signing_identity
                      else 'The launcher is ad-hoc signed.')
    (folder / 'README.txt').write_text(f'''NFS III Launcher — experimental Apple Silicon release

Requires macOS 15 or later and Apple's Command Line Tools.
Open NFS III Launcher.app, choose your Need for Speed III disc image or CUE file, and press Launch.
The first launch builds the private game component locally and may take a few minutes.
The app offers Apple's build-tool installer if those tools are missing. Homebrew is not needed.

No game assets, original executables, or generated game code are in this download.
Imported game assets live in ~/Games/NFS3HP.
Saves, in-game settings, and local builds stay in ~/Library/Application Support/NFS3HP.
Later launches and rebuilds use the cached installation.
Only the documented NFS III PC revision is currently supported.

{signing_notice}
Rendering limitations and source notices are documented at
https://github.com/eriken/nfs3hp-recomp
''')
    manifest = {str(p.relative_to(folder)): hashlib.sha256(p.read_bytes()).hexdigest()
                for p in sorted(folder.rglob('*')) if p.is_file()}
    (folder / 'release-manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return folder


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', required=True, type=Path)
    parser.add_argument('--sdl-prefix', required=True, type=Path)
    parser.add_argument('--version', required=True)
    parser.add_argument('--build-id', required=True)
    parser.add_argument('--destination', type=Path, default=ROOT / 'dist')
    parser.add_argument('--signing-identity', help='Developer ID Application identity')
    args = parser.parse_args()
    print(package(args.build.resolve(), args.sdl_prefix.resolve(), args.version, args.build_id,
                  args.destination.resolve(), signing_identity=args.signing_identity))

if __name__ == '__main__':
    main()
