"""Luna's parts for cairo, from the user's luna.msstyles, for the permission
prompt (greeter/permission.py).

The bitmaps and their sizing margins come from the theme file at run time, as
its NORMALBLUE_INI names them; only Luna's blue. Nothing of them is written
anywhere. A part that is missing raises KeyError, which names it.
"""
import struct

import cairo

import welcome
from xpres import RT_BITMAP, Resources

INI = 'NORMALBLUE_INI'
MAGENTA = (255, 0, 255)  # what a bitmap without an alpha channel leaves out


def bitmap(data, key=None, alpha=False):
    """welcome.Bitmap of the DIB DATA, but an uncompressed one of 256 colors
    (credui's banner, most of Luna's parts) without a Python loop over its
    pixels, which takes 0.2 s for the banner on an Atom."""
    header, width, height, _, bits, compression, _, _, _, used = struct.unpack_from('<IiiHHIIiiI', data)
    if bits != 8 or compression:
        return welcome.Bitmap(data, key=key, alpha=alpha)
    colors = used or 256
    start = header + 4 * colors
    stride = (width + 3) // 4 * 4
    rows = [data[start + y * stride:start + y * stride + width] for y in range(abs(height))]
    if height > 0:
        rows.reverse()  # bottom up
    indices = b''.join(rows)
    # For each channel (blue, green, red, alpha) the value of every palette index.
    tables = [bytearray(256) for _ in range(4)]
    for i in range(colors):
        b, g, r = data[header + 4 * i:header + 4 * i + 3]
        if (r, g, b) != key:
            tables[0][i], tables[1][i], tables[2][i], tables[3][i] = b, g, r, 255
    pixels = bytearray(4 * len(indices))
    for channel, table in enumerate(tables):
        pixels[channel::4] = indices.translate(bytes(table))
    picture = welcome.Bitmap.__new__(welcome.Bitmap)
    picture.width, picture.height = width, abs(height)
    picture.surface = cairo.ImageSurface.create_for_data(pixels, cairo.FORMAT_ARGB32, width, abs(height), 4 * width)
    return picture


def sections(text):
    """{section: {key: value}} of a theme's INI, names in lower case."""
    found, current = {}, None
    for line in text.splitlines():
        line = line.split(';', 1)[0].strip()
        if line.startswith('[') and line.endswith(']'):
            current = found.setdefault(line[1:-1].lower(), {})
        elif current is not None and '=' in line:
            key, value = line.split('=', 1)
            current[key.strip().lower()] = value.strip()
    return found


class Luna:
    def __init__(self, path):
        self.path = path
        self.resources = Resources(path)
        data = self.resources.find('TEXTFILE', INI)
        if data is None:
            raise KeyError(f'{path}: no {INI}')
        self.sections = sections(data.decode('utf-16'))
        self.cache = {}

    def value(self, section, key):
        try:
            return self.sections[section.lower()][key.lower()]
        except KeyError:
            raise KeyError(f'{self.path}: no [{section}] {key} in {INI}') from None

    def numbers(self, section, key, count):
        value = self.value(section, key)
        try:
            found = tuple(int(n) for n in value.split(',' if ',' in value else None))
        except ValueError:
            found = ()
        if len(found) != count:
            raise KeyError(f'{self.path}: [{section}] {key} is not {count} numbers: {value!r}')
        return found

    def color(self, section, key):
        """A color, as cairo takes it."""
        return tuple(n / 255 for n in self.numbers(section, key, 3))

    def bitmap(self, section, key='ImageFile'):
        """The bitmap a section names: "Blue\\button.bmp" is BLUE_BUTTON_BMP."""
        name = self.value(section, key).replace('\\', '_').replace('.', '_').upper()
        if name not in self.cache:
            data = self.resources.find(RT_BITMAP, name)
            if data is None:
                raise KeyError(f'{self.path}: no bitmap {name} ([{section}] {key})')
            alpha = data[14:16] == b'\x20\x00'  # 32 bits per pixel
            self.cache[name] = bitmap(data, key=None if alpha else MAGENTA, alpha=alpha)
        return self.cache[name]

    def state(self, section, index, key):
        """(the bitmap, the top and the height of state INDEX); the states are
        one above the other."""
        image = self.bitmap(section, key)
        count = self.numbers(section, 'ImageCount', 1)[0]
        height = image.height // count
        return image, min(index, count - 1) * height, height

    def part(self, cr, section, index, rect, scale=lambda n: n):
        """State INDEX of SECTION over RECT (x, y, width, height), stretching all
        but the sizing margins. SCALE gives those their size at the screen's DPI."""
        image, top_of_state, sh = self.state(section, index, 'ImageFile')
        left, right, top, bottom = self.numbers(section, 'SizingMargins', 4)
        x, y, width, height = rect
        sw = image.width
        columns = ((0, left, x, scale(left)),
                   (left, sw - left - right, x + scale(left), width - scale(left) - scale(right)),
                   (sw - right, right, x + width - scale(right), scale(right)))
        rows = ((0, top, y, scale(top)),
                (top, sh - top - bottom, y + scale(top), height - scale(top) - scale(bottom)),
                (sh - bottom, bottom, y + height - scale(bottom), scale(bottom)))
        for sx, source_width, dx, dest_width in columns:
            for sy, source_height, dy, dest_height in rows:
                if min(source_width, source_height, dest_width, dest_height) <= 0:
                    continue
                stretch(cr, image.surface, (sx, top_of_state + sy, source_width, source_height),
                        (dx, dy, dest_width, dest_height))

    def glyph(self, cr, section, index, rect, scale=lambda n: n):
        """State INDEX of the section's glyph, in the middle of RECT."""
        image, top, height = self.state(section, index, 'GlyphImageFile')
        x, y, width, high = rect
        w, h = scale(image.width), scale(height)
        stretch(cr, image.surface, (0, top, image.width, height), (x + (width - w) // 2, y + (high - h) // 2, w, h))


def stretch(cr, surface, source, dest, smooth=False):
    """The rectangle SOURCE of SURFACE over the rectangle DEST."""
    sx, sy, sw, sh = source
    dx, dy, dw, dh = dest
    cr.save()
    cr.translate(dx, dy)
    cr.scale(dw / sw, dh / sh)
    cr.set_source_surface(surface.create_for_rectangle(sx, sy, sw, sh), 0, 0)
    pattern = cr.get_source()
    pattern.set_filter(cairo.FILTER_BILINEAR if smooth else cairo.FILTER_NEAREST)
    pattern.set_extend(cairo.EXTEND_PAD)
    cr.rectangle(0, 0, sw, sh)
    cr.fill()
    cr.restore()
