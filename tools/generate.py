#!/usr/bin/env python3
"""Translate the supported NFS III PC executable and DLLs on the user's Mac."""
import argparse
import hashlib
import json
import os
from pathlib import Path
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
