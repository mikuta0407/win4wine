#!/usr/bin/env python3
"""Lets visitors read what was shared before the folders above a share were opened to visitors: lists, and with --fix gives it the rights.

  tools/share-rights.py [--fix] [FOLDER...]

Before visitors acted as an account of their own, every visitor acted as the user, so a share could hold files that others could not read. Now visitors
act as win4wine-net and need r on files and r-x on folders. With no FOLDER, the shares are the paths in
/var/lib/samba/usershares. For each share this lists the files and folders below it that others cannot read, except
names that start with a dot, symbolic links, files of other file systems and of other users. With --fix it asks once per
share, "Let visitors read N files and folders in SHARE? [y/N]", and then gives group and others r on files and r-x on
folders, printing each change. Nothing is changed without --fix and an answer of y: a 0600 file may be meant to stay
closed.
"""
import argparse
import os
from pathlib import Path
import stat
import sys

USERSHARES = '/var/lib/samba/usershares'
FILE_BITS = stat.S_IRGRP | stat.S_IROTH
FOLDER_BITS = stat.S_IRGRP | stat.S_IXGRP | stat.S_IROTH | stat.S_IXOTH


def shares(directory=USERSHARES):
    """The paths of the shares in DIRECTORY (usershare files, as "net usershare" writes them)."""
    paths = []
    try:
        entries = sorted(os.scandir(directory), key=lambda entry: entry.name)
    except OSError:
        return paths
    for entry in entries:
        if entry.name[0] in ':.' or not entry.is_file():
            continue
        for line in Path(entry.path).read_text(errors='surrogateescape').split('\n'):
            if line.startswith('path='):
                paths.append(line[5:])
    return paths


def eligible(path, device, uid):
    """Whether PATH is one this tool looks at: not a dot name, not a link, on the share's file system, the user's own."""
    if os.path.basename(path).startswith('.'):
        return None
    info = os.lstat(path)
    if stat.S_ISLNK(info.st_mode) or info.st_dev != device or info.st_uid != uid:
        return None
    return info


def unreadable(share, uid=None):
    """(path, mode) of the files and folders below SHARE that others cannot read as they must."""
    uid = os.getuid() if uid is None else uid
    device = os.lstat(share).st_dev
    found = []
    for folder, dirnames, filenames in os.walk(share, followlinks=False):
        # Folders that are left out are not walked into either.
        dirnames[:] = [name for name in dirnames if eligible(os.path.join(folder, name), device, uid)]
        for name in dirnames:
            path = os.path.join(folder, name)
            mode = os.lstat(path).st_mode
            if (mode & FOLDER_BITS) != FOLDER_BITS:
                found.append((path, stat.S_IMODE(mode)))
        for name in filenames:
            path = os.path.join(folder, name)
            info = eligible(path, device, uid)
            if info and not info.st_mode & stat.S_IROTH:
                found.append((path, stat.S_IMODE(info.st_mode)))
    return found


def fix(found):
    """Gives the rights; prints each change."""
    for path, mode in found:
        new = mode | (FOLDER_BITS if stat.S_ISDIR(os.lstat(path).st_mode) else FILE_BITS)
        os.chmod(path, new)
        print(f'chmod {new:04o} {path}  (was {mode:04o})')


def ask(share, count):
    try:
        answer = input(f'Let visitors read {count} files and folders in {share}? [y/N] ')
    except EOFError:
        return False
    return answer.strip().lower() in ('y', 'yes')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--fix', action='store_true', help='give the rights, after asking for each share')
    parser.add_argument('folders', nargs='*', metavar='FOLDER', help='the shares (default: all usershares)')
    args = parser.parse_args(argv)
    status = 0
    for share in [os.path.realpath(folder) for folder in args.folders] or shares():
        if not os.path.isdir(share):
            print(f'{share}: not a folder', file=sys.stderr)
            status = 1
            continue
        found = unreadable(share)
        print(f'{share}: {len(found)} files and folders that visitors cannot read')
        for path, mode in found:
            print(f'  {mode:04o} {path}')
        if args.fix and found and ask(share, len(found)):
            fix(found)
    return status


if __name__ == '__main__':
    sys.exit(main())
