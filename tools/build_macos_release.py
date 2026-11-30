#!/usr/bin/env python3
"""Build a game-free macOS ARM64 launcher distribution."""
import argparse
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SDL_COMMIT = '829a65d769d935c4852f8159e964312c0957260a'  # SDL release-3.4.18


def run(args):
    subprocess.run([str(arg) for arg in args], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--version', default='0.1.0-dev')
    parser.add_argument('--build-id', default=None)
    parser.add_argument('--sdl-source', type=Path)
    parser.add_argument('--signing-identity', help='Developer ID Application identity')
    args = parser.parse_args()
    build_id = args.build_id or subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()
    work = ROOT / 'build-release'
    work.mkdir(exist_ok=True)
    source = args.sdl_source.resolve() if args.sdl_source else work / 'SDL'
    if not source.exists():
        run(['git', 'clone', 'https://github.com/libsdl-org/SDL.git', source])
        run(['git', '-C', source, 'checkout', SDL_COMMIT])
    revision = subprocess.check_output(['git', '-C', source, 'rev-parse', 'HEAD'], text=True).strip()
    if revision != SDL_COMMIT:
        raise ValueError('SDL source does not match the pinned release commit.')
    sdl_prefix = work / 'sdl-install'
    run(['cmake', '-S', source, '-B', work / 'sdl-build', '-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_OSX_ARCHITECTURES=arm64', '-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0',
         '-DCMAKE_INSTALL_PREFIX=' + str(sdl_prefix), '-DSDL_SHARED=ON', '-DSDL_STATIC=OFF',
         '-DSDL_TESTS=OFF', '-DSDL_TEST_LIBRARY=OFF', '-DSDL_EXAMPLES=OFF'])
    run(['cmake', '--build', work / 'sdl-build', '--parallel', '4'])
    run(['cmake', '--install', work / 'sdl-build'])
    # Compile only handwritten runtime code. No game file is supplied to this build.
    runtime = work / 'runtime'
    run(['cmake', '-S', ROOT, '-B', runtime, '-DBUILD_GAME=OFF', '-DNFS3HP_BUILD_TESTS=ON', '-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_OSX_ARCHITECTURES=arm64', '-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0',
         '-DCMAKE_PREFIX_PATH=' + str(sdl_prefix)])
    run(['cmake', '--build', runtime, '--parallel', '4'])
    run(['ctest', '--test-dir', runtime, '--output-on-failure'])
    package_command = [sys.executable, ROOT / 'tools/package_macos.py', '--build', runtime,
                       '--sdl-prefix', sdl_prefix, '--version', args.version, '--build-id', build_id]
    if args.signing_identity:
        package_command.extend(['--signing-identity', args.signing_identity])
    run(package_command)
    folder = ROOT / 'dist' / ('nfs3hp-launcher-' + args.version + '-macos-arm64')
    run([sys.executable, ROOT / 'tools/audit_release.py', '--directory', folder])
    run([sys.executable, ROOT / 'tools/create_dmg.py', '--directory', folder])

if __name__ == '__main__':
    main()
