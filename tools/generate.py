#!/usr/bin/env python3
"""Translate the supported NFS III PC executable and DLLs on the user's Mac."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'disasm'))
from launcher.backend import EXPECTED, find


def install_widescreen_hooks(destination):
    hooks = {address: '\n    win32::RaceViewportHook viewport(app, cpu);'
             for address in ('4bed20', '4becd0', '4bed50')}
    hooks['4dbde0'] = '\n    struct FocalCorrection { WinApplication* app; ~FocalCorrection() { win32::correctRaceFocalScale(app); } } focal{app};'
    hooks['489240'] = '\n    win32::CockpitDrawHook cockpit;'
    hooks['482b00'] = '\n    win32::RaceHudDrawHook hud;'
    sources = {p: p.read_text() for p in destination.glob('*.cpp')}
    for address, insertion in hooks.items():
        signature = 'void Application::sub_'+address+'(WinApplication* app, x86::CPU& cpu)\n{'
        matches = [p for p,t in sources.items() if signature in t]
        if len(matches)!=1 or sources[matches[0]].count(signature)!=1:
            raise ValueError('Unsupported widescreen hook target: '+address)
        p=matches[0]
        sources[p]=sources[p].replace(signature,signature+insertion,1)
    # The preference remains in guest memory for the menus and save files.
    # Only the old letterbox layout, clearing and cockpit code should see Off.
    for address in ('0048928c', '004be604', '004be901', '004be9a3'):
        comparison = re.compile(
            rf'(    // {address} [^\n]*\n    \{{\n        x86::reg32 tmp1 = )'
            r'app->getMemory<x86::reg32>\(x86::reg32\(7322700\) /\* 0x6fbc4c \*/\);'
        )
        matches = [p for p, source in sources.items() for _ in comparison.finditer(source)]
        if len(matches) != 1:
            raise ValueError('Unsupported widescreen letterbox check: ' + address)
        p = matches[0]
        sources[p] = comparison.sub(r'\g<1>0;', sources[p], count=1)
    for p,t in sources.items():
        if t!=p.read_text():
            p.write_text('#include <lib/widescreen.h>\n'+t)


def install_night_lighting_hooks(destination):
    sources = {p: p.read_text() for p in destination.glob('nfs3hp.*.cpp')}
    # Last ambient value has been stored; no track colours have been baked yet.
    marker = '    // 0047899d  a1f0a18c00             -mov eax, dword ptr [0x8ca1f0]'
    for old, new in ((marker, '    win32::applyNightVisibility(app);\n' + marker),):
        matches = [p for p, source in sources.items() for _ in range(source.count(old))]
        if len(matches) != 1:
            raise ValueError('Unsupported night lighting hook: ' + old.strip())
        path = matches[0]
        sources[path] = sources[path].replace(old, new, 1)
    for path, source in sources.items():
        if source != path.read_text():
            path.write_text('#include <lib/nightlighting.h>\n' + source)


def install_render_quality_hooks(destination):
    sources = {p: p.read_text() for p in destination.glob('nfs3hp.*.cpp')}

    def replace_once(old, new):
        matches = [p for p, source in sources.items() for _ in range(source.count(old))]
        if len(matches) != 1:
            raise ValueError('Unsupported render quality hook: ' + old.splitlines()[0].strip())
        path = matches[0]
        sources[path] = sources[path].replace(old, new, 1)

    # Replace the generated list after the game queries its video driver.
    end_of_mode_list = '    // 004482e5  5d                     -pop ebp'
    replace_once(end_of_mode_list, '    win32::buildRenderQualityMenu(app);\n' + end_of_mode_list)

    # Restore the saved preset directly. The three menu entries now share
    # a driver mode ID, so the original lookup would always select the first.
    restore = (
        '    // 00473279  a118bc6f00             -mov eax, dword ptr [0x6fbc18]\n'
        '    cpu.eax = app->getMemory<x86::reg32>(x86::reg32(7322648) /* 0x6fbc18 */);\n'
        '    // 0047327e  e8fdbb0400             -call 0x4bee80\n'
        '    cpu.esp -= 4;\n'
        '    sub_4bee80(app, cpu);\n'
        '    if (cpu.terminate) return;\n'
        '    // 00473283  e81851fdff             -call 0x4483a0\n'
        '    cpu.esp -= 4;\n'
        '    sub_4483a0(app, cpu);\n'
        '    if (cpu.terminate) return;\n'
    )
    replace_once(restore, '    win32::loadRenderQuality(app);\n')

    lookup = 'void Application::sub_4d1850(WinApplication* app, x86::CPU& cpu)\n{'
    replace_once(lookup, lookup + '''
    if (const auto text = win32::renderQualityMenuText(app, cpu.eax)) {
        cpu.eax = text;
        cpu.esp += 4;
        return;
    }
'''.rstrip())

    for path, source in sources.items():
        if source != path.read_text():
            path.write_text('#include <lib/renderquality.h>\n' + source)


def install_gamepad_hooks(destination):
    markers = {
        '00472b76': (
            '    const bool addedOfflineGamepad = cpu.edx == 0 && cpu.eax == 1 && !SDL_HasJoystick();\n'
        ),
        '00472cc5': (
            '    if (cpu.ecx == 0)\n'
            '        win32::migratePrimaryGamepadLayout(app, cpu.ebx, cpu.edx);\n'
        ),
        '00472cea': (
            '    if (addedOfflineGamepad)\n'
            '        goto L_0x00472cff;\n'
        ),
        # Snapshot held buttons alongside the original axis baseline. Filter
        # both the capture poll and the poll that waits for a button release.
        '0043d920': '    win32::beginGamepadBinding();\n',
        '0043d959': '    win32::rememberHeldGamepadButtons(app, cpu.ebx, cpu.eax);\n',
        '0043be8b': '    win32::filterHeldGamepadButtons(app, cpu.ebx, cpu.eax);\n',
        '0043bed1': (
            '    if (cpu.eax)\n'
            '        win32::filterHeldGamepadButtons(app, cpu.ebx, cpu.eax);\n'
        ),
        # Build the active race controls from the saved profile and refresh
        # them before the next input poll when a controller connects or leaves.
        '0048f1f0': '    std::optional<win32::MemMap> keyboardFallback;\n',
        '0048f202': '    cpu.eax = win32::raceBindings(app, cpu.eax, keyboardFallback);\n',
        '0048f55b': (
            '    if (win32::raceBindingsNeedRefresh()) {\n'
            '        cpu.esp -= 4;\n'
            '        sub_48f1f0(app, cpu);\n'
            '        if (cpu.terminate) return;\n'
            '    }\n'
        ),
    }
    # The game compares saved and detected devices here. An offline slot
    # must not reset a keyboard-only profile when it is first created.
    sources = {path: path.read_text() for path in destination.glob('nfs3hp.*.cpp')}
    updated = set()
    for address, insertion in markers.items():
        anchor = '    // ' + address + ' '
        matches = [path for path, source in sources.items() for _ in range(source.count(anchor))]
        if len(matches) != 1:
            raise ValueError('Unsupported gamepad hook target: ' + address)
        path = matches[0]
        sources[path] = sources[path].replace(anchor, insertion + anchor, 1)
        updated.add(path)
    for path in updated:
        path.write_text('#include <lib/gamepad.h>\n' + sources[path])


def install_intro_hook(destination):
    # Extend the game's existing -nomovie branch at startup only.
    branch = ('    // 00473144  7523                   -jne 0x473169\n'
              '    if (!cpu.flags.zf)')
    matches = []
    for path in destination.glob('nfs3hp.*.cpp'):
        source = path.read_text()
        matches.extend((path, source) for _ in range(source.count(branch)))
    if len(matches) != 1:
        raise ValueError('Unsupported startup movie branch.')
    path, source = matches[0]
    condition = branch[:-1] + ' || SDL_getenv("NFS3HP_DISABLE_INTRO"))'
    path.write_text('#include <SDL3/SDL.h>\n' + source.replace(branch, condition, 1))


def install_idle_demo_hook(destination):
    # The menu idle check branches here when its timer expires, before
    # selecting an attract movie or restarting the menu sequence.
    branch = ('    // 00496283  7d08                   -jge 0x49628d\n'
              '    if (cpu.flags.sf == cpu.flags.of)')
    matches = []
    for path in destination.glob('nfs3hp.*.cpp'):
        source = path.read_text()
        matches.extend((path, source) for _ in range(source.count(branch)))
    if len(matches) != 1:
        raise ValueError('Unsupported menu idle demo branch.')
    path, source = matches[0]
    condition = branch[:-1] + ' && !SDL_getenv("NFS3HP_DISABLE_IDLE_DEMO"))'
    path.write_text('#include <SDL3/SDL.h>\n' + source.replace(branch, condition, 1))


def install_website_hook(destination):
    # Both menu entries use this callback for the NFS Web Site button.
    handler = re.compile(
        r'(void Application::sub_452e60\(WinApplication\* app, x86::CPU& cpu\)\n)\{\n.*?\n^\}',
        re.MULTILINE | re.DOTALL,
    )
    matches = []
    for path in destination.glob('nfs3hp.*.cpp'):
        source = path.read_text()
        for match in handler.finditer(source):
            matches.append((path, source, match))
    if len(matches) != 1:
        raise ValueError('Unsupported NFS Web Site menu callback.')
    path, source, match = matches[0]
    body = """{
    NFS2_USE(app);
    win32::onMainThread([] {
        if (!SDL_OpenURL("https://nfs.fandom.com/wiki/Need_for_Speed_Wiki")) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Could not open the NFS website: %s", SDL_GetError());
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "NFS Web Site",
                                     "Could not open the website in your default browser.", nullptr);
        }
    });
    cpu.eax = 0;
    cpu.esp += 4;
}"""
    path.write_text('#include <lib/mainthread.h>\n' + source[:match.end(1)] + body + source[match.end():])


def install_network_menu_hook(destination):
    sources = {path: path.read_text() for path in destination.glob('nfs3hp.*.cpp')}

    def replace_once(old, new, description, includes=''):
        matches = [path for path, source in sources.items() if old in source]
        if len(matches) != 1 or sources[matches[0]].count(old) != 1:
            raise ValueError('Unsupported ' + description + '.')
        path = matches[0]
        sources[path] = includes + sources[path].replace(old, new, 1)
        path.write_text(sources[path])

    # The original browser probe clears the protocol list on failure.
    call = ('    // 0049f12f  e85c060000             -call 0x49f790\n'
            '    cpu.esp -= 4;\n'
            '    sub_49f790(app, cpu);\n'
            '    if (cpu.terminate) return;')
    replace_once(call, '    cpu.eax = 1;', 'multiplayer menu browser probe')

    # The original lazy TCP initialization is skipped once IPX is registered.
    tcp_skip = ('    // 0049f171  753f                   -jne 0x49f1b2\n'
                '    if (!cpu.flags.zf)')
    replace_once(tcp_skip, tcp_skip.replace(
        'if (!cpu.flags.zf)',
        'if (!cpu.flags.zf && (!SDL_getenv("NFS3HP_TCP_LOOPBACK") || '
        'app->getMemory<x86::reg32>(0x55e720) != 0))'
    ), 'TCP protocol initialization')

    # The join setup also creates a listener. Use an ephemeral port so
    # it can initialize on the same machine as the host's port 1030.
    join_port = ('    // 0049ea09  6806040000             -push 0x406\n'
                 '    app->getMemory<x86::reg32>(cpu.esp-4) = 1030 /*0x406*/;')
    replace_once(join_port, join_port.replace('= 1030 /*0x406*/;',
        '= SDL_getenv("NFS3HP_TCP_LOOPBACK") ? 0 : 1030;'), 'TCP join listener port')

    # The TCP transport asks Windows RAS for the local address. For a
    # loopback session, fill its output buffer without loading rasapi32.dll.
    local_address = 'void Application::sub_5150f0(WinApplication* app, x86::CPU& cpu)\n{\n'
    local_lookup = '''    if (SDL_getenv("NFS3HP_TCP_LOOPBACK")) {
        const char* address = SDL_getenv("NFS3HP_TCP_ADDRESS");
        SDL_strlcpy(&app->getMemory<char>(cpu.eax), address ? address : "127.0.0.1", 16);
        cpu.esp += 4;
        return;
    }
'''
    replace_once(local_address, local_address + local_lookup, 'TCP local address lookup')

    # These call sites pass three ioctlsocket arguments to an inet_ntoa thunk.
    thunk = ('    // 00533e50  ff25cc465300           -jmp dword ptr [0x5346cc]\n'
             '    return app->dynamic_call(app->getMemory<x86::reg32>(5457612), cpu);')
    handler = ('    win32::Wrapper<decltype(&win32::wsock32::ioctlsocket), '
               '&win32::wsock32::ioctlsocket>::stdcall(app, cpu);')
    replace_once(thunk, handler, 'Winsock ioctlsocket thunk',
                 '#include <winapi/wrapper.h>\n#include <winapi/wsock32.h>\n')

    # The TCP callers pass an IPv4 value to one thunk and a string to the
    # other. Their import slots point at inet_addr and ioctlsocket instead.
    for address, opcode, old_slot, old_index, new_index in (
        ('00533df0', 'ff258c465300', '0x53468c', 5457548, 5457612),
        ('00533dfc', 'ff2594465300', '0x534694', 5457556, 5457548),
    ):
        comment = f'    // {address}  {opcode}           -jmp dword ptr [{old_slot}]'
        dispatch = '    return app->dynamic_call(app->getMemory<x86::reg32>({}), cpu);'
        replace_once(comment + '\n' + dispatch.format(old_index),
                     dispatch.format(new_index), 'TCP IPv4 thunk at ' + address)

    # The original IPX handshake waits for a nonempty executable version.
    # Supply the FileVersion string from the supported NFS3.EXE when the
    # compatibility layer has not populated it.
    version_load = '    // 004a6ced  be98e85500             -mov esi, 0x55e898'
    version_fallback = '''    if (SDL_getenv("NFS3HP_IPX_PLAYER") || SDL_getenv("NFS3HP_TCP_LOOPBACK")) {
        const x86::reg32 versionAddress = 0x55e898;
        if (app->getMemory<char>(versionAddress) == 0) {
            constexpr char fileVersion[] = "27, 2.0";
            for (unsigned i = 0; i < sizeof(fileVersion); ++i)
                app->getMemory<char>(versionAddress + i) = fileVersion[i];
        }
    }
'''
    replace_once(version_load, version_fallback + version_load, 'IPX version handshake')

    # Let network and timer workers run while the game polls their results.
    yield_to_worker = ('    app->unlockContext(cpu);\n'
                       '    SDL_Delay(1);\n'
                       '    app->lockContext(cpu);\n')
    worker_waits = (
        '004e773f', '0049e892', '0049e91f', '004a6d37',
        '004a6ab0', '004a6b87',  # Race-start acknowledgements.
        '004f6ee3',  # TCP connect completion.
    )
    for address in worker_waits:
        label = 'L_0x' + address + ':\n'
        marker = '    // ' + address
        replace_once(label + marker, label + yield_to_worker + marker,
                     'multiplayer worker wait at ' + address)


def install_menu_mouse_hooks(destination):
    # The front end and pause overlay can hide their pointer until the mouse
    # moves. Mark the menu independently from the cursor draw calls.
    hooks = {
        '    // 004dab90  53                     -push ebx': 'win32::Mouse::markMenuFrame();',
        '    // 004bc560  53                     -push ebx': 'win32::Mouse::markMenuFrame();',
        '    // 004daef6  e8e563feff             -call 0x4c12e0': 'win32::Mouse::markMenuFrame(true);',
        '    // 00434e84  e857c40800             -call 0x4c12e0': 'win32::Mouse::markMenuFrame(true);',
    }
    sources = {path: path.read_text() for path in destination.glob('nfs3hp.*.cpp')}
    changed = set()
    for marker, hook in hooks.items():
        matches = [path for path, source in sources.items() for _ in range(source.count(marker))]
        if len(matches) != 1:
            raise ValueError('Unsupported menu mouse hook: ' + marker.strip())
        path = matches[0]
        sources[path] = sources[path].replace(marker, f'    {hook}\n{marker}', 1)
        changed.add(path)
    for path in changed:
        path.write_text('#include <lib/gamepad.h>\n' + sources[path])


def generate(game_root, output):
    files = {}
    for name, expected in EXPECTED.items():
        path = find(game_root, name)
        if not path or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError('Missing or unsupported revision: ' + name)
        files[name] = path.resolve()
    output = output.resolve()
    if output == ROOT or ROOT.is_relative_to(output):
        raise ValueError('Choose a dedicated generated-output directory.')
    destination = output / 'src/nfs3hp/disassembly'
    if destination.exists():
        raise ValueError('Generated output already exists; choose a new output directory.')
    from tools import nfs3_config
    output.mkdir(parents=True, exist_ok=True)
    previous = Path.cwd()
    try:
        os.chdir(output)
        nfs3_config.generate(files)
    finally:
        os.chdir(previous)
    install_widescreen_hooks(destination)
    install_night_lighting_hooks(destination)
    install_render_quality_hooks(destination)
    install_gamepad_hooks(destination)
    install_menu_mouse_hooks(destination)
    install_intro_hook(destination)
    install_idle_demo_hook(destination)
    install_website_hook(destination)
    install_network_menu_hook(destination)
    names = sorted(str(p.relative_to(output)) for p in destination.iterdir() if p.suffix in ('.cpp', '.h'))
    (output / 'generation.json').write_text(json.dumps({'target': 'nfs3hp', 'inputs': EXPECTED, 'files': names}, indent=2) + '\n')
    print('Generated %d private source files.' % len(names))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-root', type=Path, required=True)
    parser.add_argument('--output', type=Path, default=ROOT / 'generated')
    args = parser.parse_args()
    generate(args.game_root.resolve(), args.output)


if __name__ == '__main__':
    main()
