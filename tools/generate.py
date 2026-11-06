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
    for p,t in sources.items():
        if t!=p.read_text():
            p.write_text('#include <lib/widescreen.h>\n'+t)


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
    install_idle_demo_hook(destination)
    install_website_hook(destination)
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
