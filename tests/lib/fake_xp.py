"""Stand-ins for the XP files that the boot screen reads.

No Microsoft file is in the repository, so these PE files hold only resources,
under XP's numbers, with made-up pictures. They test that the code
reads and draws what it is given; they say nothing about how XP's own files
look."""

from pathlib import Path
import struct

RT_BITMAP = 2


def pe(path, resources, language=0x409):
    """A PE32 file whose only section is .rsrc: {(type, number): data}."""
    base = 0x1000
    types = {}
    for (kind, number), data in resources.items():
        types.setdefault(kind, {})[number] = data

    def table(entries):
        return struct.pack('<IIHHHH', 0, 0, 0, 0, 0, len(entries)) + b''.join(
            struct.pack('<II', key, value) for key, value in entries)

    size = lambda n: 16 + 8 * n
    names_at = size(len(types))
    languages_at = names_at + sum(size(len(v)) for v in types.values())
    count = len(resources)
    entries_at = languages_at + count * size(1)
    data_at = entries_at + 16 * count

    roots, names, languages, entries, blobs = [], b'', b'', b'', b''
    index = 0
    for kind in sorted(types):
        roots.append((kind, 0x80000000 | names_at + len(names)))
        rows = []
        for number in sorted(types[kind]):
            data = types[kind][number]
            rows.append((number, 0x80000000 | languages_at + index * size(1)))
            languages += table([(language, entries_at + 16 * index)])
            entries += struct.pack('<IIII', base + data_at + len(blobs), len(data), 0, 0)
            blobs += data + b'\0' * (-len(data) % 4)
            index += 1
        names += table(rows)
    section = table(roots) + names + languages + entries + blobs

    header = bytearray(0x400)
    header[:2] = b'MZ'
    struct.pack_into('<I', header, 0x3c, 0x80)
    header[0x80:0x84] = b'PE\0\0'
    struct.pack_into('<HHIIIHH', header, 0x84, 0x14c, 1, 0, 0, 0, 224, 0x2102)
    optional = 0x98
    struct.pack_into('<H', header, optional, 0x10b)
    struct.pack_into('<II', header, optional + 96 + 2 * 8, base, len(section))
    struct.pack_into('<8sIIII', header, optional + 224, b'.rsrc', len(section), base, len(section), 0x400)
    Path(path).write_bytes(bytes(header) + section)


def ntoskrnl(path, black_logo_table=False, data_tables=0, screen_at=0):
    """A kernel with a boot screen: bitmap 1 (640x480: a word, a flag, and a
    red frame at the bar's place) and the blue progress block, bitmap 8 (22x9). With BLACK_LOGO_TABLE,
    bitmap 1's colors are all black and bitmap 5 holds the screen's. With
    DATA_TABLES, every bitmap's colors are black and that many tables stand in
    the file's data: the screen's is number SCREEN_AT (None: not there), and the
    next is like it, with another yellow."""
    colors = [(0, 0, 0), (0, 0, 200), (200, 0, 0), (255, 255, 255), (0, 200, 0), (200, 200, 0)] + [(0, 0, 0)] * 10
    # The word and the flag's panes, where XP's logo has them: x, y, right, bottom, color.
    shapes = [(210, 230, 414, 268, 3), (326, 128, 362, 162, 2), (374, 140, 414, 178, 4),
              (312, 174, 350, 210, 1), (360, 184, 402, 220, 5)]

    def dib(width, height, pixel, table):
        stride = (width * 4 + 31) // 32 * 4
        rows = bytearray()
        for y in reversed(range(height)):
            row = bytearray(stride)
            for x in range(width):
                row[x // 2] |= pixel(x, y) << (0 if x % 2 else 4)
            rows += row
        palette = b''.join(bytes((b, g, r, 0)) for r, g, b in table)
        return struct.pack('<IiiHHIIiiII', 40, width, height, 1, 4, 0, len(rows), 0, 0, 16, 0) + palette + bytes(rows)

    def logo(x, y):
        inside = 261 <= x < 379 and 354 <= y < 363
        border = 259 <= x < 380 and 352 <= y < 364
        if border and not inside:
            return 2
        return next((color for left, top, right, bottom, color in shapes if left <= x < right and top <= y < bottom), 0)

    black = [(0, 0, 0)] * 16
    # The screen's colors in full, as a kernel's table: the drawn ones first.
    screen = colors[:6] + [(16 * i, 16 * i, 128) for i in range(6, 16)]
    if data_tables:
        colors = screen
    resources = {(RT_BITMAP, 1): dib(640, 480, logo, black if black_logo_table or data_tables else colors),
                 (RT_BITMAP, 8): dib(22, 9, lambda x, y: 1 if x % 8 < 6 else 0, black if data_tables else colors)}
    if black_logo_table and not data_tables:
        resources[(RT_BITMAP, 5)] = dib(640, 480, lambda x, y: 0, colors)
    pe(path, resources, 0x409)
    if data_tables:
        with open(path, 'ab') as file:
            file.write(b'\0' * (-file.tell() % 4))
            for n in range(data_tables):
                if n == screen_at:
                    table = screen
                elif screen_at is not None and n == screen_at + 1:
                    table = screen[:5] + [(220, 180, 0)] + screen[6:]
                else:
                    table = [(0, 0, 0)] + [(200, n + 1, 10 * i) for i in range(1, 16)]
                file.write(b''.join(bytes((b, g, r, 0)) for r, g, b in table) + b'\xff' * 64)
