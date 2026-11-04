#!/usr/bin/env python3
"""Import a user's CUE/BIN or ISO without building or running the game."""
import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from launcher.backend import prepare


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--image', required=True, type=Path)
    parser.add_argument('--library', type=Path, default=ROOT / 'local')
    args = parser.parse_args()
    args.library.mkdir(parents=True, exist_ok=True)
    with (args.library / 'import.log').open('w') as log:
        directory = prepare(args.image.resolve(), ROOT / 'launcher', args.library.resolve(), log)
    print(directory / 'GameData')


if __name__ == '__main__':
    main()
