#!/usr/bin/env python3
"""Linux's POSIX access and default ACLs, for the access lists of folders.

The format of session/smb-share.c and of Wine's server (patch server-external-unix-rights), for the
tests of both. Nothing runs from the command line; tests/posix_acl.py checks it.

  read(path, name)            [(tag, id, perm)], sorted
  write(path, entries, name)  sets them, and works out the mask
  set_user(path, uid, perm)   adds, replaces or (perm 0) removes a named user
  can_pass(path, uid, gids)   whether the kernel lets uid (in gids) pass through a folder

Perms are 4 r, 2 w, 1 x. id is None for the base entries (USER_OBJ, GROUP_OBJ, MASK, OTHER).
"""
import errno
import os
import stat
import struct

ACCESS = 'system.posix_acl_access'
DEFAULT = 'system.posix_acl_default'
USER_OBJ, USER, GROUP_OBJ, GROUP, MASK, OTHER = 0x01, 0x02, 0x04, 0x08, 0x10, 0x20
NAMED = (USER, GROUP)
BASE = (USER_OBJ, GROUP_OBJ, OTHER)
TAGS = (USER_OBJ, USER, GROUP_OBJ, GROUP, MASK, OTHER)
VERSION = 2
NO_ID = 0xFFFFFFFF


def _mode_entries(path):
    mode = os.stat(path).st_mode
    return [(USER_OBJ, None, mode >> 6 & 7), (GROUP_OBJ, None, mode >> 3 & 7), (OTHER, None, mode & 7)]


def _sort_key(entry):
    tag, id_, _ = entry
    return tag, -1 if id_ is None else id_


def _parse(data):
    if len(data) < 4 or (len(data) - 4) % 8 or struct.unpack_from('<I', data)[0] != VERSION:
        raise ValueError('not a POSIX ACL')
    entries = []
    for pos in range(4, len(data), 8):
        tag, perm, id_ = struct.unpack_from('<HHI', data, pos)
        if tag not in TAGS or perm > 7:
            raise ValueError('bad POSIX ACL entry')
        entries.append((tag, id_ if tag in NAMED else None, perm))
    return sorted(entries, key=_sort_key)


def _pack(entries):
    return struct.pack('<I', VERSION) + b''.join(
        struct.pack('<HHI', tag, perm, NO_ID if id_ is None else id_) for tag, id_, perm in entries)


def _canonical(entries):
    """The entries as they are stored: no MASK given, one worked out when there are named entries."""
    kept, seen = [], set()
    for tag, id_, perm in entries:
        if tag == MASK:
            continue
        if tag not in TAGS or not 0 <= perm <= 7:
            raise ValueError('bad POSIX ACL entry')
        if (tag in NAMED) != (id_ is not None):
            raise ValueError('a named entry needs an id, and only a named entry has one')
        if (tag, id_) in seen:
            raise ValueError('a POSIX ACL entry is given twice')
        seen.add((tag, id_))
        kept.append((tag, id_, perm))
    if not kept:
        return []
    tags = {tag for tag, _ in seen}
    for tag in BASE:
        if tag not in tags:
            raise ValueError('a POSIX ACL needs the owner, the group and other')
    if any(tag in NAMED for tag, _, _ in kept):
        mask = 0
        for tag, _, perm in kept:
            if tag == GROUP_OBJ or tag in NAMED:
                mask |= perm
        kept.append((MASK, None, mask))
    return sorted(kept, key=_sort_key)


def _remove(path, name):
    try:
        os.removexattr(path, name)
    except OSError as e:
        if e.errno != errno.ENODATA:
            raise


def read(path, name=ACCESS):
    """The entries of the ACL NAME (ACCESS or DEFAULT). Without the attribute: for ACCESS the three
    entries the mode gives, for DEFAULT []."""
    try:
        data = os.getxattr(path, name)
    except OSError as e:
        if e.errno != errno.ENODATA:
            raise
        return _mode_entries(path) if name == ACCESS else []
    return _parse(data)


def write(path, entries, name=ACCESS):
    """Sets the ACL NAME to ENTRIES. Any MASK given is dropped and worked out again: the OR of GROUP_OBJ,
    USER and GROUP perms when there is a named entry. An ACCESS list of only the three base entries is
    the mode: it is set with chmod (keeping setuid, setgid and sticky) and the attribute is removed.
    DEFAULT with no entries removes the attribute."""
    canon = _canonical(entries)
    if not canon:
        if name == ACCESS:
            raise ValueError('an access ACL needs its entries')
        _remove(path, name)
        return
    if name == ACCESS and all(tag in BASE for tag, _, _ in canon):
        perms = {tag: perm for tag, _, perm in canon}
        mode = perms[USER_OBJ] << 6 | perms[GROUP_OBJ] << 3 | perms[OTHER]
        os.chmod(path, stat.S_IMODE(os.stat(path).st_mode) & 0o7000 | mode)
        _remove(path, ACCESS)
        return
    os.setxattr(path, name, _pack(canon))


def set_user(path, uid, perm):
    """Adds the named entry for UID with PERM, or replaces it; PERM 0 removes it."""
    entries = [e for e in read(path) if not (e[0] == USER and e[1] == uid)]
    if perm:
        entries.append((USER, uid, perm))
    write(path, entries)


def can_pass(path, uid, gids):
    """Whether UID, with the groups GIDS, may pass through the folder PATH (execute), as the kernel
    decides: the owner by USER_OBJ; a named user's entry (perm & mask) decides for itself; then the
    group class (GROUP_OBJ when the folder's group is in GIDS, and GROUP entries in GIDS), each & mask:
    allowed if one gives x, refused if one matched and none gives it; then OTHER."""
    st = os.stat(path)
    entries = read(path)
    if uid == st.st_uid:
        return bool(_perm(entries, USER_OBJ) & 1)
    mask = _perm(entries, MASK, default=7)
    for tag, id_, perm in entries:
        if tag == USER and id_ == uid:
            return bool(perm & mask & 1)
    matched = granted = False
    for tag, id_, perm in entries:
        if (tag == GROUP_OBJ and st.st_gid in gids) or (tag == GROUP and id_ in gids):
            matched = True
            granted = granted or bool(perm & mask & 1)
    if matched:
        return granted
    return bool(_perm(entries, OTHER) & 1)


def _perm(entries, tag, default=None):
    for t, _, perm in entries:
        if t == tag:
            return perm
    if default is None:
        raise ValueError('no entry for tag %#x' % tag)
    return default
