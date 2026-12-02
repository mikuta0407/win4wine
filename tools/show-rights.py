#!/usr/bin/env python3
"""Shows what Linux and XP's access list say about paths, and changes nothing (plans/acl-overhaul.md, task 10).

  tools/show-rights.py PATH...

For each path: a line with the mode (four octal digits), owner:group and the path. Then, each only where the path
has that attribute: access: and default: (POSIX ACLs, as u::rwx u:NAME:--x g::--- m::--x o::---), and list: (Wine's
stored access list, user.wine.dacl: its control flags in hex, then each entry's type, flags, mask and SID). A stored
list that does not parse is shown as "list: broken:" with the reason. Reads only.
"""
import grp
import os
from pathlib import Path
import pwd
import stat
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'session'))
import posix_acl  # noqa: E402
import wine_dacl  # noqa: E402

TAG_NAMES = {posix_acl.USER_OBJ: 'u', posix_acl.USER: 'u', posix_acl.GROUP_OBJ: 'g',
             posix_acl.GROUP: 'g', posix_acl.MASK: 'm', posix_acl.OTHER: 'o'}


def perm_text(perm):
    return ''.join(c if perm & bit else '-' for c, bit in (('r', 4), ('w', 2), ('x', 1)))


def entry_text(tag, ident, perm):
    if tag == posix_acl.USER:
        name = pwd.getpwuid(ident).pw_name if ident is not None else ''
        return f'u:{name}:{perm_text(perm)}'
    if tag == posix_acl.GROUP:
        name = grp.getgrgid(ident).gr_name if ident is not None else ''
        return f'g:{name}:{perm_text(perm)}'
    return f'{TAG_NAMES[tag]}::{perm_text(perm)}'


def has_attribute(path, name):
    return name in os.listxattr(path, follow_symlinks=False)


def show(path):
    st = os.lstat(path)
    owner = pwd.getpwuid(st.st_uid).pw_name
    group = grp.getgrgid(st.st_gid).gr_name
    print(f'{stat.S_IMODE(st.st_mode):04o} {owner}:{group} {path}')
    for label, name in (('access:', posix_acl.ACCESS), ('default:', posix_acl.DEFAULT)):
        if has_attribute(path, name):
            entries = posix_acl.read(path, name)
            print(f'  {label} ' + ' '.join(entry_text(*entry) for entry in entries))
    if has_attribute(path, wine_dacl.ATTRIBUTE):
        try:
            control, entries = wine_dacl.read(path)
        except wine_dacl.Malformed as e:
            print(f'  list: broken: {e}')
            return
        print(f'  list: control 0x{control:08x}')
        for ace_type, flags, mask, sid in entries:
            kind = 'allow' if ace_type == wine_dacl.ALLOW else 'deny'
            print(f'    {kind} flags 0x{flags:02x} mask 0x{mask:08x} {sid}')


def main(paths):
    if not paths:
        print('usage: tools/show-rights.py PATH...', file=sys.stderr)
        return 2
    status = 0
    for path in paths:
        try:
            show(path)
        except OSError as e:
            print(f'{path}: {e}', file=sys.stderr)
            status = 1
    return status


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
