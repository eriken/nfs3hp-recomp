import hashlib
import io
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from launcher import backend
from tools.check_source_only import violation
from tools.generate import generate, install_widescreen_hooks, install_night_lighting_hooks


def record(sector, size, name, directory=False):
    raw = name.encode('ascii') if isinstance(name, str) else name
    length = 33 + len(raw) + (1 if len(raw) % 2 == 0 else 0)
    data = bytearray(length)
    data[0] = length
    struct.pack_into('<I', data, 2, sector)
    struct.pack_into('>I', data, 6, sector)
    struct.pack_into('<I', data, 10, size)
    struct.pack_into('>I', data, 14, size)
    data[25] = 2 if directory else 0
    data[28:32] = b'\x01\0\0\x01'
    data[32] = len(raw)
    data[33:33+len(raw)] = raw
    return data


def synthetic_disc(path, raw=False):
    """Entirely synthetic ISO9660; no game material is used by these tests."""
    image = bytearray(32 * 2048)
    image[16*2048:16*2048+7] = b'\x01CD001\x01'
    image[17*2048:17*2048+7] = b'\xffCD001\x01'
    image[16*2048+156:16*2048+190] = record(20, 2048, b'\0', True)
    rows, hashes = bytearray(), {}
    for sector, name in enumerate(backend.EXPECTED, 21):
        content = ('Synthetic input: ' + name).encode()
        hashes[name] = hashlib.sha256(content).hexdigest()
        image[sector*2048:sector*2048+len(content)] = content
        rows.extend(record(sector, len(content), name.upper()+';1'))
    rows.extend(record(26, 2048, 'GAMEDATA', True))
    image[20*2048:20*2048+len(rows)] = rows
    rows = record(27, 2048, 'CARMODEL', True)
    image[26*2048:26*2048+len(rows)] = rows
    if raw:
        image = b''.join(b'\0'*16 + image[i:i+2048] + b'\0'*288 for i in range(0, len(image), 2048))
    path.write_bytes(image)
    return hashes


class NightHookTests(unittest.TestCase):
    def test_hook_targets_loaded_ambient_and_preserves_horizon_picture(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / 'nfs3hp.0.cpp'
            marker = '    // 0047899d  a1f0a18c00             -mov eax, dword ptr [0x8ca1f0]'
            source.write_text(marker + '\nvoid Application::sub_479b90(WinApplication* app, x86::CPU& cpu)\n{\n}\n')
            install_night_lighting_hooks(root)
            result = source.read_text()
            self.assertIn('win32::applyNightVisibility(app);\n' + marker, result)
            self.assertIn('void Application::sub_479b90(WinApplication* app, x86::CPU& cpu)\n{\n}', result)

    def test_unsupported_translation_is_rejected_without_partial_writes(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / 'nfs3hp.0.cpp'
            original = 'void Application::sub_479b90(WinApplication* app, x86::CPU& cpu)\n{\n}\n'
            source.write_text(original)
            with self.assertRaisesRegex(ValueError, 'Unsupported night lighting hook'):
                install_night_lighting_hooks(root)
            self.assertEqual(source.read_text(), original)


class DiscTests(unittest.TestCase):
    def test_import_iso_and_cue_and_preserve_saves(self):
        for raw in (False, True):
            with self.subTest(raw=raw), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                image = root / ('test.bin' if raw else 'test.iso')
                expected = synthetic_disc(image, raw)
                selected = image
                if raw:
                    selected = root / 'test.cue'
                    selected.write_text('FILE "test.bin" BINARY\n TRACK 01 MODE1/2352\n INDEX 01 00:00:00\n')
                resources = root / 'resources'
                resources.mkdir()
                (resources / 'install.win').write_text('synthetic paths\n')
                library = root / 'library'
                assets_root = root / 'Games' / 'NFS3HP'
                with patch.dict(backend.EXPECTED, expected, clear=True):
                    prepared = backend.prepare(selected, resources, library, io.StringIO(), assets_root=assets_root)
                    assets = assets_root / backend.digest(image) / 'GameData'
                    self.assertTrue((assets / 'GAMEDATA/CARMODEL').is_dir())
                    self.assertEqual((prepared / 'GameData/GAMEDATA').readlink(), assets / 'GAMEDATA')
                    self.assertEqual((prepared/'GameData/install.win').read_text(), 'synthetic paths\n')
                    self.assertFalse((assets / 'install.win').exists())
                    save = prepared / 'GameData/player.save'
                    save.write_bytes(b'Keep my progress')
                    mtime = save.stat().st_mtime_ns
                    again = backend.prepare(selected, resources, library, io.StringIO(), assets_root=assets_root)
                    self.assertEqual(again, prepared)
                    self.assertEqual(save.read_bytes(), b'Keep my progress')
                    self.assertEqual(save.stat().st_mtime_ns, mtime)

    def test_migrate_existing_installation_and_resume_interrupted_migration(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            image = root / 'test.iso'
            expected = synthetic_disc(image)
            (root / 'install.win').write_text('synthetic paths\n')
            library = root / 'library'
            assets_root = root / 'Games' / 'NFS3HP'
            with patch.dict(backend.EXPECTED, expected, clear=True):
                prepared = backend.prepare(image, root, library, io.StringIO())
                data = prepared / 'GameData'
                state = ('FeData/Save/player.sav', 'FeData/Config/config.dat',
                         'FeData/Stats/records.dat', 'FeData/Speeds/speedsR.bin',
                         'ghost.gst', 'replay.rp3')
                for name in (*state, 'FeData/Movies/intro.mve'):
                    path = data / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_text(name)
                originals = {name: (data / name).stat().st_ino for name in state}

                with patch.object(Path, 'symlink_to', side_effect=KeyboardInterrupt):
                    with self.assertRaises(KeyboardInterrupt):
                        backend.prepare(image, root, library, io.StringIO(), assets_root=assets_root)
                self.assertEqual(backend.prepare(image, root, library, io.StringIO(), assets_root=assets_root),
                                 prepared)

                assets = assets_root / backend.digest(image) / 'GameData'
                self.assertEqual((data / 'FeData/Movies').readlink(), assets / 'FeData/Movies')
                self.assertEqual((assets / 'FeData/Movies/intro.mve').read_text(), 'FeData/Movies/intro.mve')
                self.assertFalse((prepared / '.asset-migration').exists())
                for name in state:
                    self.assertEqual((data / name).read_text(), name)
                    self.assertEqual((data / name).stat().st_ino, originals[name])
                    self.assertFalse((assets / name).exists())

    def test_uninstall_removes_assets_keeps_saves_and_reimport_restores(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            image = root / 'test.iso'
            expected = synthetic_disc(image)
            (root / 'install.win').write_text('synthetic paths\n')
            library = root / 'library'
            assets_root = root / 'Games' / 'NFS3HP'
            with patch.dict(backend.EXPECTED, expected, clear=True):
                prepared = backend.prepare(image, root, library, io.StringIO(), assets_root=assets_root)
                assets = assets_root / prepared.name / 'GameData'
                save = prepared / 'GameData/player.save'
                save.write_bytes(b'Keep my progress')
                build = prepared / 'bin/nfs3hp'
                build.parent.mkdir()
                build.write_bytes(b'private build')
                (assets_root / '.DS_Store').write_bytes(b'finder')

                removed, kept = backend.uninstall(assets_root)
                self.assertEqual((removed, kept), ([assets_root / prepared.name], []))
                self.assertFalse(assets_root.exists())
                self.assertTrue((root / 'Games').is_dir())
                self.assertEqual(save.read_bytes(), b'Keep my progress')
                self.assertEqual(build.read_bytes(), b'private build')
                self.assertEqual((prepared / 'GameData/install.win').read_text(), 'synthetic paths\n')
                self.assertIsNone(backend.prepared_installation(library, prepared.name, assets_root))
                self.assertEqual(backend.uninstall(assets_root), ([], []))

                again = backend.prepare(image, root, library, io.StringIO(), assets_root=assets_root)
                self.assertEqual(again, prepared)
                self.assertTrue(backend.disc_inputs_valid(assets))
                self.assertEqual((prepared / 'GameData/GAMEDATA').readlink(), assets / 'GAMEDATA')
                self.assertFalse((assets / 'install.win').exists())
                self.assertEqual([path.name for path in assets.parent.iterdir()], ['GameData'])
                self.assertEqual(save.read_bytes(), b'Keep my progress')
                self.assertEqual(build.read_bytes(), b'private build')

    def test_uninstall_leaves_unrecognized_items_and_refuses_symlinked_folder(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            assets_root = root / 'Games' / 'NFS3HP'
            ours = assets_root / ('a' * 64) / 'GameData'
            ours.mkdir(parents=True)
            (ours / 'nfs3.exe').write_bytes(b'synthetic')
            notes = assets_root / 'notes.txt'
            notes.write_text('mine')
            elsewhere = root / 'elsewhere'
            elsewhere.mkdir()
            (elsewhere / 'keep').write_text('keep')
            linked = assets_root / ('b' * 64)
            linked.symlink_to(elsewhere, target_is_directory=True)

            removed, kept = backend.uninstall(assets_root)
            self.assertEqual(removed, [assets_root / ('a' * 64)])
            self.assertEqual(sorted(kept), sorted([notes, linked]))
            self.assertEqual(notes.read_text(), 'mine')
            self.assertEqual((elsewhere / 'keep').read_text(), 'keep')

            redirected = root / 'Redirected' / 'NFS3HP'
            redirected.parent.mkdir()
            redirected.symlink_to(elsewhere, target_is_directory=True)
            with self.assertRaisesRegex(RuntimeError, 'nothing was removed'):
                backend.uninstall(redirected)
            self.assertEqual((elsewhere / 'keep').read_text(), 'keep')

    def test_uninstall_command_uses_games_folder(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            assets = root / 'Games/NFS3HP' / ('c' * 64) / 'GameData'
            assets.mkdir(parents=True)
            state = root / 'Library/Application Support/NFS3HP'
            (state / 'Installations').mkdir(parents=True)
            args = ['backend.py', '--uninstall', '--resources', str(root), '--cache-root', str(state)]
            output = io.StringIO()
            with (patch('sys.argv', args), patch.object(Path, 'home', return_value=root),
                  patch('sys.stdout', output)):
                self.assertEqual(backend.main(), 0)
            self.assertFalse((root / 'Games/NFS3HP').exists())
            self.assertTrue((state / 'Installations').is_dir())
            self.assertIn('STATUS: Game files removed. Your saves and settings were kept.', output.getvalue())

    def test_unsupported_revision_creates_no_installation(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            image = root/'wrong.iso'
            synthetic_disc(image)
            with self.assertRaisesRegex(ValueError, 'not the supported'):
                backend.prepare(image, root, root/'library', io.StringIO())
            self.assertFalse((root/'library').exists())

    def test_launch_rebuild_uses_import_even_when_disc_is_gone(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            image = root / 'test.iso'
            expected = synthetic_disc(image)
            (root / 'install.win').write_text('synthetic paths\n')
            library = root / 'library'
            with patch.dict(backend.EXPECTED, expected, clear=True):
                prepared = backend.prepare(image, root, library, io.StringIO())
                image.unlink()
                args = ['backend.py', '--installation', prepared.name,
                        '--resources', str(root), '--cache-root', str(library)]
                with (patch('sys.argv', args),
                      patch.object(Path, 'home', return_value=root),
                      patch.object(backend, 'disc_source', side_effect=AssertionError('Disc was reopened')),
                      patch.object(backend, 'build_game') as build,
                      patch.object(backend, 'game_bundle', return_value=root / 'game'),
                      patch.object(backend.subprocess, 'run') as launch):
                    launch.return_value.returncode = 0
                    self.assertEqual(backend.main(), 0)
                self.assertEqual(build.call_args.args[:2], (prepared, root.resolve()))
                self.assertEqual(launch.call_args.args[0], [str(root / 'game'), str(prepared / 'GameData')])

    def test_build_only_imports_and_builds_without_running_game(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            image = root / 'test.iso'
            expected = synthetic_disc(image)
            (root / 'install.win').write_text('synthetic paths\n')
            library = root / 'library'
            args = ['backend.py', '--iso', str(image), '--build-only',
                    '--resources', str(root), '--cache-root', str(library)]
            output = io.StringIO()
            with (patch.dict(backend.EXPECTED, expected, clear=True),
                  patch('sys.argv', args), patch('sys.stdout', output),
                  patch.object(Path, 'home', return_value=root),
                  patch.object(backend, 'build_game') as build,
                  patch.object(backend, 'game_bundle', return_value=root / 'game') as bundle,
                  patch.object(backend.subprocess, 'run', side_effect=AssertionError('Game was started'))):
                self.assertEqual(backend.main(), 0)
            prepared = library / 'Installations' / backend.digest(image)
            self.assertEqual(build.call_args.args[0], prepared)
            self.assertEqual(bundle.call_args.args[0], prepared)
            self.assertTrue((root / 'Games/NFS3HP' / prepared.name / 'GameData').is_dir())
            self.assertIn('STATUS: Your game is built. Press Launch to play.', output.getvalue())

    def test_current_build_prunes_other_builds_and_keeps_saves(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            directory = root / 'installation'
            resources = root / 'resources'
            resources.mkdir()
            (resources / 'release.json').write_text(json.dumps({'build_id': 'current'}))
            for name in ('current', 'old-release', 'preview'):
                (directory / 'Builds' / name / 'objects').mkdir(parents=True)
                (directory / 'Builds' / name / 'objects/000.o').write_bytes(b'synthetic')
            elsewhere = root / 'elsewhere'
            elsewhere.mkdir()
            (directory / 'Builds/linked').symlink_to(elsewhere, target_is_directory=True)
            (directory / 'Builds/notes.txt').write_text('mine')
            save = directory / 'GameData/FeData/Save/player.sav'
            save.parent.mkdir(parents=True)
            save.write_bytes(b'Keep my progress')
            binary, sdl = directory / 'bin/nfs3hp', directory / 'Frameworks/libSDL3.0.dylib'
            for path in (binary, sdl):
                path.parent.mkdir()
                path.write_bytes(b'synthetic ' + path.name.encode())
            (directory / 'native-build.json').write_text(json.dumps({
                'build_id': 'current', 'binary_sha256': backend.digest(binary),
                'sdl_sha256': backend.digest(sdl)}))

            with patch.object(backend, 'run', side_effect=AssertionError('Game was rebuilt')):
                backend.build_game(directory, resources, io.StringIO())
            self.assertEqual(sorted(path.name for path in (directory / 'Builds').iterdir()),
                             ['current', 'linked', 'notes.txt'])
            self.assertTrue((directory / 'Builds/current/objects/000.o').is_file())
            self.assertTrue(elsewhere.is_dir())
            self.assertEqual(save.read_bytes(), b'Keep my progress')
            self.assertTrue(binary.is_file())

    def test_truncated_image_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            image = Path(temporary)/'bad.iso'
            image.write_bytes(b'incomplete')
            with self.assertRaisesRegex(ValueError, 'not a supported'):
                backend.disc_source(image)

    def test_archive_path_traversal_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary)/'car.viv'
            name = b'../escaped.txt\0'
            header = 24+len(name)
            archive.write_bytes(b'BIGF'+struct.pack('>III', header+1, 1, header)
                                +struct.pack('>II', header, 1)+name+b'x')
            with self.assertRaisesRegex(ValueError, 'Invalid car archive'):
                backend.unpack_car(archive)

    def test_generator_rejects_wrong_inputs_before_creating_output(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            with self.assertRaisesRegex(ValueError, 'Missing or unsupported'):
                generate(root, root/'output')
            self.assertFalse((root/'output').exists())


class HookTests(unittest.TestCase):
    addresses = ('4bed20', '4becd0', '4bed50', '4dbde0', '489240', '482b00')
    letterbox_checks = ('0048928c', '004be604', '004be901', '004be9a3')

    def source(self, addresses, letterbox_checks=letterbox_checks):
        hooks = '\n'.join('void Application::' + 'sub_' + address +
                          '(WinApplication* app, x86::CPU& cpu)\n{\n}\n' for address in addresses)
        checks = ''.join(f'    // {address} cmp widescreen option\n    {{\n'
                         '        x86::reg32 tmp1 = app->getMemory<x86::reg32>'
                         '(x86::reg32(7322700) /* 0x6fbc4c */);\n    }\n'
                         for address in letterbox_checks)
        return hooks + checks

    def test_hooks_cover_each_supported_camera_and_draw_layer(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root/'synthetic.cpp'
            source.write_text(self.source(self.addresses))
            install_widescreen_hooks(root)
            text = source.read_text()
            self.assertEqual(text.count('RaceViewportHook viewport'), 3)
            self.assertEqual(text.count('CockpitDrawHook cockpit'), 1)
            self.assertEqual(text.count('RaceHudDrawHook hud'), 1)
            self.assertEqual(text.count('correctRaceFocalScale(app)'), 1)
            self.assertEqual(text.count('#include <lib/widescreen.h>'), 1)
            self.assertEqual(text.count('x86::reg32 tmp1 = 0;'), 4)

    def test_missing_or_duplicate_target_leaves_all_sources_untouched(self):
        for addresses in (self.addresses[:-1], self.addresses + self.addresses[:1]):
            with self.subTest(addresses=addresses), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                source = root/'synthetic.cpp'
                original = self.source(addresses)
                source.write_text(original)
                with self.assertRaisesRegex(ValueError, 'Unsupported widescreen hook target'):
                    install_widescreen_hooks(root)
                self.assertEqual(source.read_text(), original)

    def test_missing_letterbox_check_leaves_hooks_unwritten(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root/'synthetic.cpp'
            original = self.source(self.addresses, self.letterbox_checks[:-1])
            source.write_text(original)
            with self.assertRaisesRegex(ValueError, 'Unsupported widescreen letterbox check'):
                install_widescreen_hooks(root)
            self.assertEqual(source.read_text(), original)


class BoundaryTests(unittest.TestCase):
    def test_generated_code_and_discs_rejected(self):
        for path, data in [('generated/src/game.cpp', b'code'), ('outputs/Game.app/file', b'data'),
                           ('src/nfs3hp/disassembly/game.cpp', b'code'), ('disc.iso', b'CD001'),
                           ('src/code.cpp', b'const x86::reg8 Application::s_textSegment[] = {1};'),
                           ('src/code.cpp', b'MZfake executable')]:
            with self.subTest(path=path):
                self.assertIsNotNone(violation(path, data))

    def test_launcher_and_import_configuration_allowed(self):
        self.assertIsNone(violation('launcher/Launcher.swift', b'import SwiftUI'))
        self.assertIsNone(violation('launcher/install.win', b'english\nlocal\n'))

    def test_readme_screenshots_allowed_only_in_docs_images(self):
        webp = b'RIFF\x10\x00\x00\x00WEBPVP8 '
        self.assertIsNone(violation('docs/images/gameplay.webp', webp))
        self.assertIsNone(violation('docs/images/launcher.png', b'\x89PNG\r\n\x1a\n\x00'))
        for path, data in [('docs/images/game.webp', b'MZfake executable'),
                           ('docs/images/nested/shot.webp', webp),
                           ('docs/images/track.fsh', webp),
                           ('launcher/shot.webp', webp)]:
            with self.subTest(path=path):
                self.assertIsNotNone(violation(path, data))


if __name__ == '__main__':
    unittest.main()
