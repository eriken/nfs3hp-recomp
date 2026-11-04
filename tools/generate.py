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
