#!/usr/bin/env python3
"""Reject game inputs, generated translations, binaries, and media in Git's index."""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TEXT_SUFFIXES = {'.cpp', '.mm', '.h', '.py', '.md', '.txt', '.cmake', '.yml', '.yaml', '.toml', '.swift', '.win'}
SPECIAL_NAMES = {'.gitignore', '.gitattributes', 'CMakeLists.txt', 'LICENSE', 'NOTICE', 'VERSION'}
BINARY_MAGIC = (b'MZ', b'\xcf\xfa\xed\xfe', b'\xce\xfa\xed\xfe', b'\x7fELF')
# README screenshots are the only binary files allowed, and only directly in docs/images.
DOC_IMAGE_DIR = ('docs', 'images')
DOC_IMAGE_SUFFIXES = {'.png', '.jpg', '.jpeg', '.webp'}


def is_image(data):
    return (data.startswith(b'\x89PNG\r\n\x1a\n') or data.startswith(b'\xff\xd8\xff')
            or (data[:4] == b'RIFF' and data[8:12] == b'WEBP'))


def violation(name, data):
    path = Path(name)
    if path.parts[0] in {'local', 'generated', 'dist', 'work', 'outputs', '.venv'} or 'disassembly' in path.parts or path.parts[0].startswith('build'):
        return 'local or generated content'
    if path.parts[:-1] == DOC_IMAGE_DIR and path.suffix.lower() in DOC_IMAGE_SUFFIXES:
        return None if is_image(data) else 'not a PNG, JPEG, or WebP image'
    if path.suffix not in TEXT_SUFFIXES and path.name not in SPECIAL_NAMES:
        return 'not an allowed source/document file'
    if data.startswith(BINARY_MAGIC) or b'\x00' in data:
        return 'binary content'
    if path.suffix in {'.cpp', '.mm', '.h'} and re.search(rb'Application::s_[A-Za-z_]+Segment\s*\[', data):
        return 'embedded executable segment'
    if path.suffix in {'.cpp', '.mm', '.h'} and re.search(rb'void Application::sub_[0-9a-fA-F]{6,}\s*\(', data):
        return 'generated game routine'
    return None


def main():
    result = subprocess.run(['git', 'ls-files', '--cached', '-z'], cwd=ROOT, capture_output=True, check=True)
    names = [n.decode() for n in result.stdout.split(b'\0') if n]
    if not names:
        print('No indexed files to audit.', file=sys.stderr)
        return 1
    failed = []
    for name in names:
        # Audit the staged bytes that would actually enter the commit.
        blob = subprocess.check_output(['git', 'show', ':' + name], cwd=ROOT)
        reason = violation(name, blob)
        if reason:
            failed.append(f'{name}: {reason}')
    if failed:
        print('Source-only audit failed:\n' + '\n'.join(failed), file=sys.stderr)
        return 1
    print(f'Source-only audit passed: {len(names)} indexed source/document files.')
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
