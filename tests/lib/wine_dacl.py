#!/usr/bin/env python3
"""Wine's stored access list: the extended attribute user.wine.dacl (patch server-external-stored-dacl).

Format (Wine patch server-external-stored-dacl): 4 bytes of control flags (little-endian), then the ACL
as Windows has it, for the tests of what reads it (session/smb-share.c, Wine's server). Nothing runs
from the command line; tests/wine_dacl.py checks it.

  parse(data)               (control, [(type, flags, mask, 'S-1-...')]); Malformed when a size or count
                            does not fit the data
  build(control, entries)   the bytes parse() reads
  read(path)                parse() of the attribute, or None when there is none
"""
import errno
import os
import struct

ATTRIBUTE = 'user.wine.dacl'
AUTO_INHERITED, PROTECTED, NEW_RULES = 0x0400, 0x1000, 0x80000000
ALLOW, DENY = 0, 1
OBJECT_INHERIT, CONTAINER_INHERIT, NO_PROPAGATE, INHERIT_ONLY, INHERITED = 0x01, 0x02, 0x04, 0x08, 0x10
ACL_REVISION = 2
HEADER = struct.Struct('<IBBHHH')  # control, AclRevision, Sbz1, AclSize, AceCount, Sbz2
ACE = struct.Struct('<BBHI')       # AceType, AceFlags, AceSize, Mask


class Malformed(ValueError):
    """The attribute is not a list that parse() can read."""


def _parse_sid(data):
    if len(data) < 8 or data[0] != 1:
        raise Malformed('a SID needs revision 1 and its header')
    count = data[1]
    if len(data) < 8 + 4 * count:
        raise Malformed('a SID is longer than its entry')
    authority = int.from_bytes(data[2:8], 'big')
    subs = struct.unpack_from('<%dI' % count, data, 8)
    return 'S-1-%d' % authority + ''.join('-%d' % sub for sub in subs)


def _encode_sid(text):
    parts = text.split('-')
    if len(parts) < 3 or parts[0] != 'S' or parts[1] != '1':
        raise ValueError('not a SID: %r' % text)
    authority, subs = int(parts[2]), [int(part) for part in parts[3:]]
    if len(subs) > 15 or not 0 <= authority < 1 << 48 or not all(0 <= sub < 1 << 32 for sub in subs):
        raise ValueError('SID out of range: %r' % text)
    return bytes([1, len(subs)]) + authority.to_bytes(6, 'big') + struct.pack('<%dI' % len(subs), *subs)


def parse(data):
    """(control, [(type, flags, mask, sid)]). The data must be the ACL exactly (4 + AclSize bytes); the
    entries must fit in AclSize, and unused space after them is allowed."""
    if len(data) < 4 + 8:
        raise Malformed('shorter than a header')
    control, _revision, _sbz1, size, count, _sbz2 = HEADER.unpack_from(data, 0)
    end = 4 + size
    if end != len(data):
        raise Malformed('AclSize %d does not fit %d bytes' % (size, len(data)))
    entries, pos = [], 12
    for _ in range(count):
        if pos + 8 > end:
            raise Malformed('AceCount is larger than the entries')
        ace_type, flags, ace_size, mask = ACE.unpack_from(data, pos)
        if ace_size < 8 + 8 or pos + ace_size > end:
            raise Malformed('AceSize %d does not fit' % ace_size)
        sid = _parse_sid(data[pos + 8:pos + ace_size])
        entries.append((ace_type, flags, mask, sid))
        pos += ace_size
    # Bytes after the last entry but inside AclSize are unused space, which Windows allows (Wine writes
    # some: 8 zero bytes after five entries, measured with task 3's probe).
    return control, entries


def build(control, entries):
    body = b''
    for ace_type, flags, mask, sid in entries:
        sid_bytes = _encode_sid(sid)
        body += ACE.pack(ace_type, flags, 8 + len(sid_bytes), mask) + sid_bytes
    size = 8 + len(body)
    if size > 0xFFFF:
        raise ValueError('an ACL is at most 65535 bytes')
    return HEADER.pack(control, ACL_REVISION, 0, size, len(entries), 0) + body


def read(path):
    try:
        data = os.getxattr(path, ATTRIBUTE)
    except OSError as e:
        if e.errno == errno.ENODATA:
            return None
        raise
    return parse(data)
