#!/usr/bin/env python3
"""Import the user's NFS III disc and run the local native prototype."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import fcntl
import filecmp
import hashlib
import json
import os
import plistlib
from pathlib import Path, PurePosixPath
import re
import shutil
import struct
import subprocess
import sys
import tempfile

EXPECTED = {
    'nfs3.exe': 'b390be67925b2ad0857fc67dd6431ce68be597253eaa47c30789dc885a19d51b',
    'eacsnd.dll': '30288653eb2e0b59a3173530433a4adb8ea0dc66cdbc46aadf742dc53ab62b46',
    'softtria.dll': '8ea15aac0a7095b7d750cd75bbc9095553b6f708d1b89ca807864294a1a12b02',
    'voodoo2a.dll': 'f65f00e6fa6a5a67e11ff38d661b3d493474d0e075c9183a7b244b1143cea88e',
}

# Keep writable paths such as fedata/config, fedata/save, fedata/speeds,
# fedata/stats/records.dat, and root-level ghosts and replays in GameData.
DISC_ASSETS = {
    '.': set(EXPECTED) | {
        'ad', 'automenu.apm', 'automenu.exe', 'autorun', 'autorun.inf', 'autorun.tre',
        'd3da.dll', 'ecat', 'edocs', 'eahelp.gid', 'eahelp.hlp', 'eauninst.dat',
        'eauninst.dll', 'ereg', 'fileback.ser', 'gamedata', 'ip.exe', 'nfs3.ico',
        'patch', 'readme.txt', 'redist', 'setup', 'utility', 'voodooa.dll',
    },
    'fedata': {'art', 'audio', 'menus', 'movies', 'plac', 'text'},
    'fedata/stats': {'carspecs', 'prh'},
}

def status(value):
    print('STATUS: ' + value, flush=True)

def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()

def disc_source(path):
    if path.suffix.lower() == '.cue':
        cue = path.read_text(encoding='utf-8-sig')
        files = re.findall(r'^\s*FILE\s+"([^"]+)"\s+BINARY\s*$', cue, re.I | re.M)
        tracks = re.findall(r'^\s*TRACK\s+\d+\s+(\S+)', cue, re.I | re.M)
        if len(files) != 1 or [track.upper() for track in tracks] != ['MODE1/2352']:
            raise ValueError('Use a single-track MODE1/2352 NFS III CUE/BIN image, or an ISO.')
        path = path.parent / files[0]
    if not path.is_file():
        raise ValueError('The disc image is missing. Keep the CUE and its BIN file together.')
    with path.open('rb') as f:
        for stride, header in ((2048, 0), (2352, 16)):
            f.seek(16 * stride + header)
            if f.read(7) == b'\x01CD001\x01':
                return path, stride, header
    raise ValueError('This file is not a supported ISO or MODE1 BIN disc image.')

class Disc:
    def __init__(self, path, stride, header):
        self.stream = path.open('rb')
        self.stride, self.header = stride, header
        self.sectors = path.stat().st_size // stride
        self.encoding = 'ascii'
        self.root = self.read(16 * 2048, 2048)[156:190]
        for sector in range(17, min(48, self.sectors)):
            desc = self.read(sector * 2048, 2048)
            if desc[0] == 255:
                break
            if desc[:7] == b'\x02CD001\x01' and desc[88:91] in (b'%/@', b'%/C', b'%/E'):
                self.root, self.encoding = desc[156:190], 'utf-16-be'
                break

    def read(self, offset, count):
        if offset < 0 or count < 0 or offset + count > self.sectors * 2048:
            raise ValueError('The disc image is truncated or contains an invalid file extent.')
        result = bytearray()
        while count:
            sector, pos = divmod(offset, 2048)
            n = min(count, 2048 - pos)
            self.stream.seek(sector * self.stride + self.header + pos)
            block = self.stream.read(n)
            if len(block) != n:
                raise ValueError('The disc image ended unexpectedly.')
            result.extend(block)
            offset, count = offset + n, count - n
        return bytes(result)

    def entries(self, record):
        extent, size = struct.unpack_from('<I', record, 2)[0], struct.unpack_from('<I', record, 10)[0]
        data, pos = self.read(extent * 2048, size), 0
        while pos < len(data):
            length = data[pos]
            if not length:
                pos = (pos // 2048 + 1) * 2048
                continue
            item = data[pos:pos+length]
            if length < 34 or len(item) != length:
                raise ValueError('Invalid directory record in disc image.')
            pos += length
            raw = item[33:33+item[32]]
            if raw in (b'\0', b'\1'):
                continue
            name = raw.decode(self.encoding).split(';')[0]
            if not name or name in ('.', '..') or '/' in name or '\\' in name:
                raise ValueError('Invalid filename in disc image.')
            yield name, item

    def file(self, record):
        return self.read(struct.unpack_from('<I', record, 2)[0] * 2048,
                         struct.unpack_from('<I', record, 10)[0])

    def extract(self, record, target, depth=0):
        if depth > 32:
            raise ValueError('Invalid directory nesting in disc image.')
        target.mkdir(parents=True, exist_ok=True)
        for name, item in self.entries(record):
            if item[25] & 2:
                self.extract(item, target / name, depth + 1)
            else:
                (target / name).write_bytes(self.file(item))

def find(root, name):
    return next((p for p in root.iterdir() if p.name.casefold() == name.casefold()), None)

def unpack_car(archive):
    b = archive.read_bytes()
    if b[:4] != b'BIGF':
        raise ValueError('Invalid NFS III car archive: ' + archive.name)
    count, offset = struct.unpack_from('>I', b, 8)[0], 16
    if count > 10000:
        raise ValueError('Invalid car archive entry count.')
    for _ in range(count):
        start, size = struct.unpack_from('>II', b, offset)
        end = b.index(0, offset + 8)
        name = b[offset+8:end].decode('ascii')
        offset = end + 1
        parts = PurePosixPath(name.replace('\\', '/'))
        if parts.is_absolute() or '..' in parts.parts or not parts.parts or start + size > len(b):
            raise ValueError('Invalid car archive entry.')
        target = archive.parent.joinpath(*parts.parts)
        target.parent.mkdir(exist_ok=True, parents=True)
        target.write_bytes(b[start:start+size])
    for source, target in [('IPSPCHE.VIV', 'IPSPCH.VIV'), ('CARDESE.BNK', 'CARDES.BNK'), ('MANDESE.BNK', 'MANDES.BNK')]:
        original = find(archive.parent, source)
        if original:
            shutil.copy2(original, archive.parent / target)

def disc_asset_paths(root):
    for parent, names in DISC_ASSETS.items():
        directory = root
        for component in Path(parent).parts:
            directory = find(directory, component)
            if directory is None or not directory.is_dir():
                break
        else:
            for path in directory.iterdir():
                if path.name.casefold() in names:
                    yield path.relative_to(root)


def same_asset(original, target):
    if original.is_symlink() or target.is_symlink():
        return original.is_symlink() and target.is_symlink() and original.readlink() == target.readlink()
    if original.is_dir() and target.is_dir():
        names = {path.name for path in original.iterdir()}
        return (names == {path.name for path in target.iterdir()}
                and all(same_asset(original / name, target / name) for name in names))
    return original.is_file() and target.is_file() and filecmp.cmp(original, target, shallow=False)


def disc_inputs_valid(data):
    return all((path := find(data, name)) and path.is_file() and digest(path) == expected
               for name, expected in EXPECTED.items())


def relocate_assets(directory, assets):
    data = directory / 'GameData'
    backups = directory / '.asset-migration'
    with (directory / 'installation.json').open() as manifest:
        fcntl.flock(manifest, fcntl.LOCK_EX)
        copied = not assets.exists()
        if copied:
            status('Moving your imported game assets to Games…')
            assets.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(prefix='.import-', dir=assets.parent) as temporary:
                staged = Path(temporary) / 'GameData'
                staged.mkdir()
                for relative in disc_asset_paths(data):
                    source, target = data / relative, staged / relative
                    target.parent.mkdir(parents=True, exist_ok=True)
                    if source.is_dir():
                        shutil.copytree(source, target, symlinks=True)
                    else:
                        shutil.copy2(source, target)
                staged.rename(assets)
        if not assets.is_dir() or not disc_inputs_valid(assets):
            raise RuntimeError(f'The imported game assets are incomplete: {assets}')
        for relative in disc_asset_paths(assets):
            link, target, backup = data / relative, assets / relative, backups / relative
            if link.is_symlink():
                if link.readlink() != target:
                    raise RuntimeError(f'Unexpected game asset link: {link}')
            else:
                if link.exists():
                    if backup.exists() or (not copied and not same_asset(link, target)):
                        raise RuntimeError(f'Conflicting game asset copies were preserved: {link} and {target}')
                    backup.parent.mkdir(parents=True, exist_ok=True)
                    link.rename(backup)
                link.parent.mkdir(parents=True, exist_ok=True)
                try:
                    link.symlink_to(target, target_is_directory=target.is_dir())
                except OSError:
                    if backup.exists():
                        backup.rename(link)
                    raise
            if backup.is_dir():
                shutil.rmtree(backup)
            elif backup.exists():
                backup.unlink()
        if backups.exists():
            for parent, _, _ in os.walk(backups, topdown=False):
                path = Path(parent)
                if not any(path.iterdir()):
                    path.rmdir()


def installation_state_valid(directory, image_hash):
    """Whether saves, settings, and installer paths for this disc are intact."""
    try:
        manifest = json.loads((directory / 'installation.json').read_text())
        return (manifest['disc_sha256'] == image_hash and manifest['format'] == 1
                and (directory / 'GameData' / 'install.win').is_file())
    except (OSError, ValueError, KeyError):
        return False


def cache_valid(directory, image_hash, assets=None):
    return (installation_state_valid(directory, image_hash)
            and ((assets is not None and assets.is_dir()) or disc_inputs_valid(directory / 'GameData')))


def prepared_installation(library, image_hash, assets_root):
    if not re.fullmatch(r'[0-9a-f]{64}', image_hash):
        raise ValueError('Invalid installation ID. Choose your original game disc again.')
    directory = library / 'Installations' / image_hash
    assets = assets_root / image_hash / 'GameData' if assets_root is not None else None
    if cache_valid(directory, image_hash, assets):
        if assets is not None:
            relocate_assets(directory, assets)
        status('Using your prepared game.')
        return directory
    return None


def extract_disc(disc, data):
    disc.extract(disc.root, data)
    status('Preparing cars and installation paths…')
    cars = find(find(data, 'gamedata'), 'carmodel')
    for car in cars.iterdir():
        if car.is_dir() and (archive := find(car, 'car.viv')):
            unpack_car(archive)


def restore_assets(disc, assets):
    """Re-extract removed game assets without touching saves or settings."""
    status('Restoring your game files from the disc…')
    assets.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.import-', dir=assets.parent) as temporary:
        extracted, staged = Path(temporary) / 'Extracted', Path(temporary) / 'GameData'
        extract_disc(disc, extracted)
        staged.mkdir()
        for relative in disc_asset_paths(extracted):
            target = staged / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            (extracted / relative).rename(target)
        staged.rename(assets)


def prepare(image, resources, library, log, *, assets_root=None):
    path, stride, header = disc_source(image)
    status('Checking your NFS III disc…')
    image_hash = digest(path)
    prepared = prepared_installation(library, image_hash, assets_root)
    if prepared is not None:
        return prepared
    directory = library / 'Installations' / image_hash
    assets = assets_root / image_hash / 'GameData' if assets_root is not None else None
    # After an uninstall only the game assets are gone; saves and settings remain.
    restoring = (directory.exists() and assets is not None and not assets.exists()
                 and not assets.is_symlink() and installation_state_valid(directory, image_hash))
    if directory.exists() and not restoring:
        raise ValueError('This prepared installation is incomplete. Its files were preserved; see the log before repairing it.')
    disc = Disc(path, stride, header)
    try:
        entries = {name.lower(): item for name, item in disc.entries(disc.root)}
        for name, expected in EXPECTED.items():
            if name not in entries or hashlib.sha256(disc.file(entries[name])).hexdigest() != expected:
                raise ValueError('This is not the supported NFS III PC disc revision. Choose your original NFS3.CUE or matching ISO.')
        if restoring:
            restore_assets(disc, assets)
        else:
            directory.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(prefix='import-', dir=directory.parent) as temporary:
                staging = Path(temporary)
                data = staging / 'GameData'
                status('Importing your disc into the private game library…')
                extract_disc(disc, data)
                # Preserve the installer's line order; the engine addresses these by index.
                shutil.copy2(resources / 'install.win', data / 'install.win')
                icon = find(data, 'nfs3.ico')
                if icon:
                    try:
                        subprocess.run([sys.executable, str(resources / 'convert_disc_icon.py'), '--ico', str(icon), '--output', str(staging)], stdout=log, stderr=subprocess.STDOUT, check=True)
                    except (OSError, subprocess.CalledProcessError) as error:
                        print('Optional icon conversion: ' + str(error), file=log)
                (staging / 'installation.json').write_text(json.dumps({'format': 1, 'disc_sha256': image_hash}, indent=2))
                staging.rename(directory)
    finally:
        disc.stream.close()
    if assets is not None:
        relocate_assets(directory, assets)
    return directory


def uninstall(assets_root):
    """Delete the imported game assets under ~/Games/NFS3HP.

    Saves, settings, and private builds in Application Support are kept, so
    choosing the disc again restores the assets and resumes where the player
    left off. Anything in the folder the launcher did not create is left alone.
    """
    if not assets_root.exists() and not assets_root.is_symlink():
        return [], []
    if assets_root.is_symlink() or not assets_root.is_dir():
        raise RuntimeError(f'Unexpected game folder; nothing was removed: {assets_root}')
    removed, kept = [], []
    for path in sorted(assets_root.iterdir()):
        ours = re.fullmatch(r'[0-9a-f]{64}', path.name) or path.name.startswith('.import-')
        if path.name == '.DS_Store' and path.is_file() and not path.is_symlink():
            path.unlink()
        elif ours and path.is_dir() and not path.is_symlink():
            shutil.rmtree(path)
            removed.append(path)
        else:
            kept.append(path)
    if not kept:
        assets_root.rmdir()
    return removed, kept


def run(command, log, env=None):
    subprocess.run([str(item) for item in command], stdout=log, stderr=subprocess.STDOUT, env=env, check=True)


def prune_builds(directory, keep, log):
    """Delete translations and objects left by other launcher versions.

    Only folders directly inside Builds are removed; saves and settings live
    in GameData and are never touched.
    """
    builds = directory / "Builds"
    if not builds.is_dir() or builds.is_symlink():
        return []
    removed = []
    for path in sorted(builds.iterdir()):
        if path.name == keep or path.is_symlink() or not path.is_dir():
            continue
        try:
            shutil.rmtree(path)
            removed.append(path)
            print("Removed old build " + path.name, file=log)
        except OSError as error:
            print("Could not remove old build " + path.name + ": " + str(error), file=log)
    return removed


def build_game(directory, resources, log):
    config = json.loads((resources / "release.json").read_text())
    stamp = directory / "native-build.json"
    binary = directory / "bin/nfs3hp"
    sdl = directory / "Frameworks/libSDL3.0.dylib"
    try:
        cached = json.loads(stamp.read_text())
        if (cached["build_id"] == config["build_id"] and binary.is_file()
                and digest(binary) == cached["binary_sha256"] and sdl.is_file()
                and digest(sdl) == cached["sdl_sha256"]):
            prune_builds(directory, config["build_id"], log)
            return
    except (OSError, ValueError, KeyError):
        pass
    source = resources / "Source"
    env = dict(os.environ, PYTHONPATH=str(resources / "Python"), PYTHONDONTWRITEBYTECODE="1")
    # Build directories are versioned independently from the saved game data.
    generated = directory / "Builds" / config["build_id"] / "generated"
    if not (generated / "generation.json").is_file():
        if (generated / "src").exists():
            raise RuntimeError("An earlier game translation was interrupted. Preserve your saves and remove only the incomplete Builds folder before retrying.")
        status("Translating your game locally. This can take a few minutes…")
        run([sys.executable, source / "tools/generate.py", "--game-root", directory / "GameData", "--output", generated], log, env)
    status("Building your private game. This can take a few minutes…")
    compiler = subprocess.check_output(["/usr/bin/xcrun", "--find", "clang++"], stderr=log).decode().strip()
    disassembly = generated / "src/nfs3hp/disassembly"
    objects = generated.parent / "objects"
    objects.mkdir(exist_ok=True)
    sources = sorted(disassembly.glob("*.cpp")) + [source / "src/nfs3hp/nfs3hp_main.cpp"]
    flags = ["-std=c++17", "-O2", "-arch", "arm64", "-mmacosx-version-min=15.0", "-DWITH_MMX",
             "-DGL_SILENCE_DEPRECATION", "-I" + str(source / "include"), "-I" + str(disassembly),
             "-I" + str(resources / "SDLHeaders")]
    def compile_source(item):
        index, cpp = item
        obj = objects / ("%03d.o" % index)
        run([compiler] + flags + ["-c", cpp, "-o", obj], log, env)
        return obj
    with ThreadPoolExecutor(max_workers=min(4, max(1, (os.cpu_count() or 2) // 2))) as pool:
        compiled = list(pool.map(compile_source, enumerate(sources)))
    binary.parent.mkdir(exist_ok=True)
    sdl.parent.mkdir(exist_ok=True)
    if sdl.exists():
        sdl.chmod(0o755)
    shutil.copy2(resources.parent / "Frameworks/libSDL3.0.dylib", sdl)
    run([compiler, "-arch", "arm64", "-mmacosx-version-min=15.0", *compiled,
         resources / "Runtime/libnfs_core.a", sdl, "-framework", "OpenGL", "-framework", "AppKit",
         "-Wl,-rpath,@executable_path/../Frameworks", "-o", binary], log, env)
    run(["/usr/bin/codesign", "--force", "--sign", "-", binary], log)
    stamp.write_text(json.dumps({"build_id": config["build_id"], "binary_sha256": digest(binary),
                                 "sdl_sha256": digest(sdl)}, indent=2) + "\n")
    prune_builds(directory, config["build_id"], log)


def game_bundle(directory, resources, log):
    """Give the privately built game a macOS identity for Dock/app switching."""
    app = directory / 'Need for Speed III.app'
    contents = app / 'Contents'
    info = {'CFBundleName': 'Need for Speed III', 'CFBundleDisplayName': 'Need for Speed III',
            'CFBundleIdentifier': 'local.nfs3hp.game', 'CFBundleExecutable': 'nfs3hp',
            'CFBundlePackageType': 'APPL', 'CFBundleVersion': '1', 'LSMinimumSystemVersion': '15.0',
            'NSHighResolutionCapable': True, 'CFBundleIconFile': 'Game.icns'}
    files = [(directory / 'bin/nfs3hp', contents / 'MacOS/nfs3hp'),
             (directory / 'Frameworks/libSDL3.0.dylib', contents / 'Frameworks/libSDL3.0.dylib'),
             (resources / 'Launcher.icns', contents / 'Resources/Game.icns')]
    plist = contents / 'Info.plist'
    data = plistlib.dumps(info)
    inputs = {str(destination.relative_to(app)): digest(source) for source, destination in files}
    inputs['Contents/Info.plist'] = hashlib.sha256(data).hexdigest()
    stamp = directory / 'game-bundle.json'
    try:
        cached = json.loads(stamp.read_text())
        actual = {str(path.relative_to(app)): digest(path) for path in app.rglob('*') if path.is_file()}
        if cached['inputs'] == inputs and cached['outputs'] == actual and actual:
            return contents / 'MacOS/nfs3hp'
    except (OSError, ValueError, KeyError):
        pass
    for source, destination in files:
        destination.parent.mkdir(parents=True, exist_ok=True)
        if destination.exists():
            destination.chmod(0o755)
        shutil.copy2(source, destination)
    plist.write_bytes(data)
    run(['/usr/bin/codesign', '--force', '--sign', '-', app], log)
    # Signing can change the copied executable's bytes. Record signed outputs
    # separately from their source hashes so later launches reuse a valid bundle.
    outputs = {str(path.relative_to(app)): digest(path) for path in app.rglob('*') if path.is_file()}
    stamp.write_text(json.dumps({'inputs': inputs, 'outputs': outputs}, indent=2) + '\n')
    return contents / 'MacOS/nfs3hp'


def main():
    parser = argparse.ArgumentParser()
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--iso', type=Path)
    source.add_argument('--installation')
    source.add_argument('--uninstall', action='store_true',
                        help='Delete imported game files in ~/Games/NFS3HP; keep saves and settings.')
    parser.add_argument('--resources', required=True, type=Path)
    parser.add_argument('--cache-root', required=True, type=Path)
    parser.add_argument('--fullscreen', action='store_true')
    parser.add_argument('--disable-intro', action='store_true')
    parser.add_argument('--disable-idle-demo', action='store_true')
    parser.add_argument('--night-visibility', type=int, choices=range(101), default=0, metavar='0..100')
    stage = parser.add_mutually_exclusive_group()
    stage.add_argument('--prepare-only', action='store_true', help='Import the disc, then stop.')
    stage.add_argument('--build-only', action='store_true', help='Import and build the game, then stop.')
    args = parser.parse_args()
    args.cache_root.mkdir(exist_ok=True, parents=True)
    with (args.cache_root / 'launcher.log').open('w') as log:
        try:
            library = args.cache_root.resolve()
            resources = args.resources.resolve()
            assets_root = Path.home() / 'Games' / 'NFS3HP'
            if args.uninstall:
                status('Removing the imported game files…')
                removed, kept = uninstall(assets_root)
                for path in removed:
                    print('Removed ' + str(path), file=log)
                for path in kept:
                    print('Kept ' + str(path), file=log)
                if not removed:
                    status('No imported game files to remove.')
                elif kept:
                    status(f'Game files removed. Other items in {assets_root} were left in place.')
                else:
                    status('Game files removed. Your saves and settings were kept.')
                return 0
            if args.installation is not None:
                directory = prepared_installation(library, args.installation, assets_root)
                if directory is None:
                    raise ValueError('Your prepared game is missing or incomplete. Choose your original game disc again.')
            else:
                directory = prepare(args.iso.resolve(), resources, library, log, assets_root=assets_root)
            print('PREPARED: ' + directory.name, flush=True)
            icon = directory / 'Game.png'
            if icon.is_file():
                print('ICON: ' + str(icon), flush=True)
            if args.prepare_only:
                status('Your disc is imported.')
                return 0
            env = dict(os.environ, NFS2SEA_FULLSCREEN='1' if args.fullscreen else '0')
            env['NFS3HP_NIGHT_VISIBILITY'] = str(args.night_visibility)
            # Enable both multiplayer protocols on loopback by default.
            env.setdefault('NFS3HP_TCP_LOOPBACK', '1')
            env.setdefault('NFS3HP_IPX_PLAYER', '1')
            env.pop('NFS3HP_DISABLE_INTRO', None)
            if args.disable_intro:
                env['NFS3HP_DISABLE_INTRO'] = '1'
            env.pop('NFS3HP_DISABLE_IDLE_DEMO', None)
            if args.disable_idle_demo:
                env['NFS3HP_DISABLE_IDLE_DEMO'] = '1'
            env['NFS2SEA_ICON'] = str(directory / 'Game.bmp')
            dock_icon = directory / 'Game.png'
            env['NFS2SEA_DOCK_ICON'] = str(dock_icon if dock_icon.is_file() else resources / 'Launcher.png')
            build_game(directory, resources, log)
            game = game_bundle(directory, resources, log)
            if args.build_only:
                status('Your game is built. Press Launch to play.')
                return 0
            status('Running Need for Speed III…')
            result = subprocess.run([str(game), str(directory / 'GameData')], stdout=log, stderr=subprocess.STDOUT, env=env)
            if result.returncode:
                raise RuntimeError('The game quit unexpectedly. Open the log for details.')
            status('Ready to launch again.')
            return 0
        except Exception as error:
            print('ERROR: ' + str(error), flush=True)
            print(repr(error), file=log)
            return 1

if __name__ == '__main__':
    raise SystemExit(main())
