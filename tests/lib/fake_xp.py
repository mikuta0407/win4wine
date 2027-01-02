"""Stand-ins for the XP files that the classic logon and the boot screen read,
and for those of Windows 2000's and 7's boot screens.

No Microsoft file is in the repository, so these PE files hold only resources,
under XP's numbers, with made-up pictures and texts. They test that the code
reads and draws what it is given; they say nothing about how XP's own files
look."""

from pathlib import Path
import shutil
import struct

RT_BITMAP, RT_DIALOG, RT_STRING, RT_MESSAGETABLE = 2, 5, 6, 11
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'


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


def wide(text):
    return text.encode('utf-16-le') + b'\0\0'


def strings(table):
    """RT_STRING resources of {number: text}."""
    blocks = {}
    for number, text in table.items():
        blocks.setdefault(number // 16 + 1, [''] * 16)[number % 16] = text
    return {(RT_STRING, block): b''.join(struct.pack('<H', len(t)) + t.encode('utf-16-le') for t in texts)
            for block, texts in blocks.items()}


BUTTON, EDIT, STATIC, COMBO = 0x80, 0x81, 0x82, 0x85


def dialog(caption, width, height, controls):
    """A DLGTEMPLATEEX in MS Shell Dlg 8 pt: controls (class, id, text, x, y, w, h, style)."""
    out = struct.pack('<HHIIIHhhhhHH', 1, 0xffff, 0, 0, 0x90C800C8, len(controls), 0, 0, width, height, 0, 0)
    out += wide(caption) + struct.pack('<HHBB', 8, 400, 0, 1) + wide('MS Shell Dlg')
    for kind, number, text, x, y, w, h, style in controls:
        out += b'\0' * (-len(out) % 4)
        out += struct.pack('<IIIhhhhIHH', 0, 0, 0x50000000 | style, x, y, w, h, number & 0xffffffff, 0xffff, kind)
        out += wide(text) + struct.pack('<H', 0)
    return out


def bitmap(width, height, palette, pixel):
    """An uncompressed 4-bit DIB; pixel(x, y) is a palette index, y from the top."""
    stride = (width * 4 + 31) // 32 * 4
    rows = bytearray()
    for y in reversed(range(height)):
        row = bytearray(stride)
        for x in range(width):
            row[x // 2] |= (pixel(x, y) & 15) << (0 if x % 2 else 4)
        rows += row
    colors = list(palette) + [(0, 0, 0)] * (16 - len(palette))
    return (struct.pack('<IiiHHIIiiII', 40, width, height, 1, 4, 0, len(rows), 0, 0, 16, 16)
            + b''.join(bytes((b, g, r, 0)) for r, g, b in colors) + bytes(rows))


def msgina(path, width=275, background=(255, 255, 255)):
    """WIDTH: the logon dialog's, in units; BACKGROUND: the banners'."""
    banner = [background, (0, 51, 153), (255, 102, 0)]
    resources = {
        (RT_BITMAP, 101): bitmap(413, 72, banner, lambda x, y: 1 if 20 < y < 50 and 20 < x < 260 else 0),
        (RT_BITMAP, 103): bitmap(413, 5, banner, lambda x, y: 1 if x < 206 else 2),
        (RT_BITMAP, 107): bitmap(413, 88, banner, lambda x, y: 1 if 20 < y < 66 and 20 < x < 300 else 0),
        (RT_DIALOG, 1500): dialog('Test logon', width, 134, [
            (STATIC, 1506, '&Name:', 7, 68, 50, 8, 0),
            (EDIT, 1502, '', 72, 65, 160, 12, 0x10080),
            (STATIC, 1507, '&Secret:', 7, 85, 50, 8, 0),
            (EDIT, 1503, '', 72, 82, 160, 12, 0x100a0),
            (STATIC, 1508, '&Place:', 7, 102, 50, 8, 0),
            (COMBO, 1504, '', 72, 99, 160, 60, 0x10003),
            (BUTTON, 1505, 'Use a &modem', 72, 101, 160, 10, 0x10003),
            (BUTTON, 1, 'OK', 37, 115, 54, 14, 0x10001),
            (BUTTON, 2, 'Cancel', 95, 115, 56, 14, 0x10000),
            (BUTTON, 1501, 'T&urn off', 155, 115, 56, 14, 0x10000),
            (BUTTON, 1514, '&More', 215, 115, 56, 14, 0x10000)]),
        # Computer Locked's controls in a group above the welcome dialog's own, as XP's template has them.
        (RT_DIALOG, 1400): dialog('Test welcome', 274, 126, [
            (STATIC, 2420, 'A long test note about the keys, wide enough that it does not fit into one line of it',
             7, 98, 225, 16, 0),
            (STATIC, 2409, '', 63, 71, 204, 20, 0),
            (STATIC, 2408, '', 35, 71, 20, 20, 3),
            (STATIC, 2407, '', 7, 71, 20, 20, 3),
            (BUTTON, 2418, 'Test welcome group', 0, 64, 273, 62, 7),
            (BUTTON, 2419, 'Test locked group', 0, 0, 273, 68, 7),
            (STATIC, 1752, 'First line of the locked test dialog', 37, 7, 230, 8, 0),
            (STATIC, 1902, 'Test', 37, 21, 230, 26, 0),
            (STATIC, 1754, 'Second line of the locked test dialog', 37, 52, 230, 8, 0),
            (STATIC, 2403, '', 7, 5, 20, 20, 3)]),
        (RT_DIALOG, 1900): dialog('Test locked', 275, 80, [
            (STATIC, 1901, 'First line of the locked test dialog', 36, 8, 230, 10, 0),
            (STATIC, 1902, '', 36, 24, 230, 24, 0),
            (STATIC, 1903, 'Second line of the locked test dialog', 36, 58, 230, 10, 0)]),
        (RT_DIALOG, 1950): dialog('Test unlock', 275, 140, [
            (STATIC, 1952, '', 36, 8, 230, 18, 0),
            (STATIC, 1858, '&Name:', 7, 40, 50, 8, 0),
            (EDIT, 1953, '', 72, 37, 160, 12, 0x10080),
            (STATIC, 1931, '&Secret:', 7, 57, 50, 8, 0),
            (EDIT, 1954, '', 72, 54, 160, 12, 0x100a0),
            (STATIC, 1957, '&Place:', 7, 74, 50, 8, 0),
            (COMBO, 1956, '', 72, 71, 160, 60, 0x10003),
            (BUTTON, 1, 'OK', 109, 112, 50, 14, 0x10001),
            (BUTTON, 2, 'Cancel', 163, 112, 50, 14, 0x10000),
            (BUTTON, 2401, '&More', 217, 112, 50, 14, 0x10000)]),
        # With the Shutdown Event Tracker's group, as XP's dialog has it.
        (RT_DIALOG, 2200): dialog('Test turn off', 275, 190, [
            (STATIC, -1, 'Choose one of the test entries', 30, 8, 200, 10, 0),
            (COMBO, 2201, '', 30, 22, 220, 60, 0x10003),
            (STATIC, 2202, '', 30, 40, 220, 20, 0),
            (BUTTON, 2210, 'Test reasons', 7, 64, 261, 96, 7),
            (STATIC, 2211, 'A long test line above the list of reasons, wider than the group around it',
             14, 76, 300, 10, 0),
            (STATIC, 2212, 'Reason:', 14, 92, 40, 8, 0),
            (COMBO, 2213, '', 60, 90, 150, 60, 0x10003),
            (EDIT, 2214, '', 14, 120, 240, 30, 0x10080),
            (BUTTON, 1, 'OK', 109, 168, 50, 14, 0x10001),
            (BUTTON, 2, 'Cancel', 163, 168, 50, 14, 0x10000),
            (BUTTON, 9, '&Help', 217, 168, 50, 14, 0x10000)]),
        (RT_DIALOG, 1700): dialog('Test new secret', 275, 130, [
            (STATIC, 1, '&Name:', 7, 9, 70, 8, 0),
            (EDIT, 1701, '', 90, 7, 170, 12, 0x10080),
            (STATIC, 1, '&Place:', 7, 27, 70, 8, 0),
            (COMBO, 1702, '', 90, 25, 170, 60, 0x10003),
            (STATIC, 1, '&Old secret:', 7, 45, 70, 8, 0),
            (EDIT, 1703, '', 90, 43, 170, 12, 0x100a0),
            (STATIC, 1, '&New secret:', 7, 63, 70, 8, 0),
            (EDIT, 1704, '', 90, 61, 170, 12, 0x100a0),
            (STATIC, 1, '&Repeat secret:', 7, 81, 80, 8, 0),
            (EDIT, 1705, '', 90, 79, 170, 12, 0x100a0),
            (BUTTON, 1, 'OK', 163, 108, 50, 14, 0x10001),
            (BUTTON, 2, 'Cancel', 217, 108, 50, 14, 0x10000)]),
        (RT_DIALOG, 1800): dialog('Test security', 275, 140, [
            (BUTTON, -1, 'Test session', 7, 7, 261, 50, 7),
            (STATIC, 1501, '', 15, 20, 240, 10, 0),
            (STATIC, -1, 'Since:', 15, 38, 50, 8, 0),
            (STATIC, 1502, '', 75, 38, 180, 8, 0),
            (BUTTON, 1800, 'Loc&k', 7, 92, 82, 14, 0x10001),
            (BUTTON, 1801, '&Leave', 96, 92, 82, 14, 0x10000),
            (BUTTON, 1802, 'T&urn off', 185, 92, 82, 14, 0x10000),
            (BUTTON, 1803, '&Change secret', 7, 112, 82, 14, 0x10000),
            (BUTTON, 1804, '&Tasks', 96, 112, 82, 14, 0x10000),
            (BUTTON, 2, 'Cancel', 185, 112, 82, 14, 0x10000)]),
        (RT_DIALOG, 2250): dialog('Test leave', 200, 50, [
            (STATIC, -1, 'Question of the leave test dialog', 40, 10, 150, 10, 0),
            (BUTTON, 1, '&Leave', 45, 30, 50, 14, 0x10001),
            (BUTTON, 2, 'Cancel', 105, 30, 50, 14, 0x10000)]),
        (RT_DIALOG, 2450): dialog('Test status', 275, 30, [(STATIC, 2451, '', 8, 10, 259, 10, 1)]),
    }
    resources.update(strings({
        1505: 'Test text: wrong secret', 1501: 'Test message', 1518: 'Test locked',
        1810: 'Test text: press the keys', 1820: '9',
        1550: 'Test text: locked by %s\\%s',
        1553: 'Test text: wrong unlock secret', 8000: 'Test off', 8001: 'Test text about off',
        8002: 'Test again', 8003: 'Test text about again'}))
    pe(path, resources)


def winlogon(path):
    pe(path, strings({1679: 'Test status: starting', 1684: 'Test status: turning off',
                      1687: 'Test status: saving', 1691: 'Test status: leaving'}))


def classic_assets(root):
    """What `w4w extract` gives the classic logon, under ROOT."""
    root = Path(root)
    (root / 'system32').mkdir(parents=True, exist_ok=True)
    (root / 'fonts').mkdir(exist_ok=True)
    msgina(root / 'system32/msgina.dll')
    winlogon(root / 'system32/winlogon.exe')
    for name in ('tahoma.ttf', 'tahomabd.ttf'):
        shutil.copy(FONT, root / 'fonts' / name)


def ntoskrnl_win2k(path, width=640):
    """A kernel with bitmap 1 only, as boot-art --win2k reads it: 16 colors of its own,
    and across rows 416 to 425 a band, blue at its ends and lighter in the middle."""
    colors = [(255, 255, 255), (0, 0, 160), (80, 140, 230), (200, 0, 0)]

    def screen(x, y):
        if 416 <= y < 426:
            return 2 if width // 4 <= x < width // 2 else 1
        return 3 if 100 <= x < 200 and 100 <= y < 150 else 0

    pe(path, {(RT_BITMAP, 1): bitmap(width, 480, colors, screen)})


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


def messages(*blocks):
    """A message table of BLOCKS: (first number, [text, ...])."""
    head, entries = struct.pack('<I', len(blocks)), b''
    for first, texts in blocks:
        head += struct.pack('<III', first, first + len(texts) - 1, 4 + 12 * len(blocks) + len(entries))
        for text in texts:
            data = wide(text + '\r\n')
            data += b'\0' * (-len(data) % 4)
            entries += struct.pack('<HH', 4 + len(data), 1) + data
    return head + entries


def winload_mui(path, *blocks):
    pe(path, {(RT_MESSAGETABLE, 1): messages(*blocks)})


def activity(path, frames=105):
    """Windows 7's 200x200 pictures below each other, 24 bit: picture I is (2 * I, 255 - I, 7),
    its top 10 rows white and the left 10 pixels of the others blue."""
    rows = []
    for i in range(frames):
        line = bytes((255, 0, 0)) * 10 + bytes((7, 255 - i, 2 * i)) * 190   # blue, green, red
        rows += [b'\xff' * 600] * 10 + [line] * 190
    pixels_ = b''.join(reversed(rows))
    Path(path).write_bytes(struct.pack('<2sIHHI', b'BM', 54 + len(pixels_), 0, 0, 54)
                           + struct.pack('<IiiHHIIiiII', 40, 200, 200 * frames, 1, 24, 0, len(pixels_), 0, 0, 0, 0)
                           + pixels_)


def win7_boot(root, text='Test system starting'):
    """What `w4w extract-win7` gives boot-art --win7, under ROOT. Message 9016 is the third of its block,
    which is the second."""
    root = Path(root)
    (root / 'boot').mkdir(parents=True, exist_ok=True)
    (root / 'fonts').mkdir(exist_ok=True)
    activity(root / 'boot/activity.bmp')
    winload_mui(root / 'boot/winload.exe.mui', (1, ['Wrong one', 'Wrong two']),
                (9014, ['Wrong three', 'Wrong four', text, 'Wrong five']))
    shutil.copy(FONT, root / 'fonts/segoeui.ttf')
