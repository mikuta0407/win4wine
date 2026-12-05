#!/usr/bin/env python3
"""Saves and restores Wine's stored access lists (the extended attribute user.wine.dacl) under a folder.

  tools/dacl-backup.py save FILE [FOLDER]     every list under FOLDER (default: the home folder) into FILE
  tools/dacl-backup.py restore FILE           puts the lists of FILE back where their paths still exist

getfacl does not save these lists. FILE is one JSON line per path: {"path": ..., "value": hex}. Only the file
system of FOLDER is walked; symbolic links are not followed. Run it as the user whose files they are.
"""
import json
import os
from pathlib import Path
import sys

ATTRIBUTE = 'user.wine.dacl'


def save(target, folder):
    count = 0
    with open(target, 'w') as out:
        device = os.lstat(folder).st_dev
        for directory, dirnames, filenames in os.walk(folder, followlinks=False):
            dirnames[:] = [d for d in dirnames if os.lstat(os.path.join(directory, d)).st_dev == device]
            for name in dirnames + filenames:
                path = os.path.join(directory, name)
                try:
                    value = os.getxattr(path, ATTRIBUTE, follow_symlinks=False)
                except OSError:
                    continue
                out.write(json.dumps({'path': path, 'value': value.hex()}) + '\n')
                count += 1
    print(f'{count} lists saved in {target}')


def restore(source):
    count = missing = 0
    for line in Path(source).read_text().splitlines():
        entry = json.loads(line)
        try:
            os.setxattr(entry['path'], ATTRIBUTE, bytes.fromhex(entry['value']), follow_symlinks=False)
            count += 1
        except OSError as error:
            missing += 1
            print(f'{entry["path"]}: {error.strerror}', file=sys.stderr)
    print(f'{count} lists restored, {missing} not')
    return 1 if missing else 0


def main(argv):
    if len(argv) in (3, 4) and argv[1] == 'save':
        save(argv[2], argv[3] if len(argv) == 4 else os.path.expanduser('~'))
        return 0
    if len(argv) == 3 and argv[1] == 'restore':
        return restore(argv[2])
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
