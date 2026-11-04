#!/usr/bin/env python3
"""Audit, package, and read-back verify a launcher DMG."""
import argparse
import hashlib
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def create(directory):
    directory = directory.resolve()
    subprocess.run([sys.executable, ROOT/'tools/audit_release.py', '--directory', directory], check=True)
    dmg = directory.parent/(directory.name+'.dmg')
    if dmg.exists():
        raise ValueError('DMG already exists: '+str(dmg))
    # The symlink is for Finder's drag-to-Applications installation flow.
    with tempfile.TemporaryDirectory() as temp:
        stage = Path(temp)/'image'
        subprocess.run(['/usr/bin/ditto', directory, stage], check=True)
        (stage/'Applications').symlink_to('/Applications', target_is_directory=True)
        subprocess.run(['/usr/bin/hdiutil', 'create', '-volname', 'NFS III Launcher',
                        '-srcfolder', stage, '-format', 'UDZO', dmg], check=True)
    subprocess.run(['/usr/bin/hdiutil', 'verify', dmg], check=True)
    mounted = plistlib.loads(subprocess.check_output(['/usr/bin/hdiutil','attach','-readonly','-nobrowse','-plist',dmg]))
    entities = mounted['system-entities']
    mount = next(Path(e['mount-point']) for e in entities if e.get('mount-point'))
    try:
        subprocess.run([sys.executable, ROOT/'tools/audit_release.py', '--directory', mount], check=True)
        if not (mount/'Applications').is_symlink():
            raise ValueError('Applications shortcut missing')
    finally:
        subprocess.run(['/usr/bin/hdiutil','detach',mount], check=True)
    checksum = dmg.with_suffix('.dmg.sha256')
    checksum.write_text(hashlib.sha256(dmg.read_bytes()).hexdigest()+'  '+dmg.name+'\n')
    print('Verified DMG:', dmg)
    return dmg


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--directory', required=True, type=Path)
    create(parser.parse_args().directory)
