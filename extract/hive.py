"""A reader of Windows registry hive files (regf), enough to export keys of the
offline SYSTEM hive of the user's Windows 7 media as .reg text."""

import struct

PAGE = 4096
BIG_DATA = 16344  # the most a cell of a big value's segments holds


class Hive:
    def __init__(self, path):
        self.data = open(path, 'rb').read()
        if self.data[:4] != b'regf':
            raise ValueError(f'{path}: not a registry hive')
        self.root = struct.unpack_from('<I', self.data, 36)[0]

    def cell(self, offset):
        pos = PAGE + offset
        size = struct.unpack_from('<i', self.data, pos)[0]
        return self.data[pos + 4:pos + abs(size)]

    def key(self, offset):
        c = self.cell(offset)
        if c[:2] != b'nk':
            raise ValueError('not a key cell')
        flags, = struct.unpack_from('<H', c, 2)
        subkeys, = struct.unpack_from('<I', c, 20)
        sublist, = struct.unpack_from('<I', c, 28)
        values, = struct.unpack_from('<I', c, 36)
        valuelist, = struct.unpack_from('<I', c, 40)
        length, = struct.unpack_from('<H', c, 72)
        raw = c[76:76 + length]
        name = raw.decode('latin-1') if flags & 0x20 else raw.decode('utf-16-le')
        return {'name': name, 'subkeys': subkeys, 'sublist': sublist, 'values': values, 'valuelist': valuelist}

    def subkeys(self, key):
        """[(name, key)] of KEY's subkeys."""
        offsets = []

        def walk(offset):
            c = self.cell(offset)
            count, = struct.unpack_from('<H', c, 2)
            if c[:2] in (b'lf', b'lh'):
                offsets.extend(struct.unpack_from('<I', c, 4 + i * 8)[0] for i in range(count))
            elif c[:2] == b'li':
                offsets.extend(struct.unpack_from('<I', c, 4 + i * 4)[0] for i in range(count))
            elif c[:2] == b'ri':
                for i in range(count):
                    walk(struct.unpack_from('<I', c, 4 + i * 4)[0])

        if key['subkeys']:
            walk(key['sublist'])
        keys = [self.key(offset) for offset in offsets]
        return [(k['name'], k) for k in keys]

    def values(self, key):
        """[(name, type, data)] of KEY's values."""
        out = []
        if not key['values']:
            return out
        table = self.cell(key['valuelist'])
        for i in range(key['values']):
            c = self.cell(struct.unpack_from('<I', table, i * 4)[0])
            if c[:2] != b'vk':
                continue
            length, size, offset, kind, flags = struct.unpack_from('<HIIIH', c, 2)
            raw = c[20:20 + length]
            name = raw.decode('latin-1') if flags & 1 else raw.decode('utf-16-le')
            if size & 0x80000000:
                data = struct.pack('<I', offset)[:size & 0x7fffffff]
            else:
                d = self.cell(offset)
                if d[:2] == b'db' and size > BIG_DATA:
                    count, segments = struct.unpack_from('<HI', d, 2)
                    table2 = self.cell(segments)
                    data = b''.join(self.cell(struct.unpack_from('<I', table2, j * 4)[0])[:BIG_DATA]
                                    for j in range(count))[:size]
                else:
                    data = d[:size]
            out.append((name, kind, data))
        return out

    def open(self, path):
        """The key at PATH (backslashes, case ignored), or None."""
        key = self.key(self.root)
        for part in (p for p in path.split('\\') if p):
            key = next((k for name, k in self.subkeys(key) if name.lower() == part.lower()), None)
            if key is None:
                return None
        return key


def _escape(text):
    return text.replace('\\', '\\\\').replace('"', '\\"')


def value_line(name, kind, data):
    """A .reg line of a value."""
    left = '@' if name == '' else f'"{_escape(name)}"'
    if kind == 1:
        return f'{left}="{_escape(data.decode("utf-16-le", "replace").split(chr(0))[0])}"'
    if kind == 4 and len(data) >= 4:
        return f'{left}=dword:{struct.unpack("<I", data[:4])[0]:08x}'
    hexdata = ','.join(f'{b:02x}' for b in data)
    return f'{left}=hex:{hexdata}' if kind == 3 else f'{left}=hex({kind:x}):{hexdata}'


def export(hive, source, target, lines, skip_keys=(), skip_values=(), recurse=True, value=None):
    """Append the .reg lines of SOURCE (and its subkeys unless RECURSE is
    false, those named in SKIP_KEYS left out) as TARGET to LINES; VALUE, if
    given, maps (key, name, kind, data) to the (kind, data) to write."""
    key = hive.open(source)
    if key is None:
        return
    lines.append(f'[{target}]')
    for name, kind, data in hive.values(key):
        if name.lower() in skip_values:
            continue
        if value:
            kind, data = value(target, name, kind, data)
        lines.append(value_line(name, kind, data))
    lines.append('')
    if recurse:
        for name, _ in hive.subkeys(key):
            if name.lower() not in skip_keys:
                export(hive, f'{source}\\{name}', f'{target}\\{name}', lines, value=value)
