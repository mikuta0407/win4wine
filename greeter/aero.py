"""Windows 7's aero.msstyles (a visual style of format 4), read for the parts
that the session's own dialogs draw (greeter/w7permission.py): images with
their state counts and sizing margins.

A format 4 theme has no ini text (Wine patch 0113 reads the same): VMAP names
the variants, CMAP the classes, and a VARIANT resource holds the properties
as records of property id, type, class (an index into CMAP), part, state, a
resource id and the size of the data that follows, padded to eight bytes.
With a resource id nothing follows; for an image file it names an IMAGE
resource, a PNG whose colors already have the alpha multiplied in.
"""
import struct

import cairo
import gi
gi.require_version('GdkPixbuf', '2.0')
from gi.repository import GdkPixbuf  # noqa: E402

from luna import stretch  # noqa: E402
from xpres import Resources  # noqa: E402

# Property ids and types (vssym32.h)
IMAGECOUNT, IMAGEFILE, SIZINGMARGINS = 2401, 3001, 3601
TMT_FILENAME = 206
RECORD = struct.Struct('<8i')


class Aero:
    def __init__(self, path):
        self.path = path
        self.resources = Resources(path)
        variants = self.variants()
        if not variants:
            raise KeyError(f'{path}: no VMAP')
        cmap = self.resources.find('CMAP', 'CMAP')
        data = self.resources.find('VARIANT', variants[0].upper())
        if cmap is None or data is None:
            raise KeyError(f'{path}: no CMAP or VARIANT {variants[0]}')
        classes = [name.lower() for name in cmap.decode('utf-16-le').split('\0') if name]
        self.properties = {}
        offset = 0
        while offset + RECORD.size <= len(data):
            pid, kind, index, part, state, resource, _, size = RECORD.unpack_from(data, offset)
            value = data[offset + RECORD.size:offset + RECORD.size + size]
            offset += RECORD.size + (0 if resource else (size + 7) & ~7)
            if not 0 <= index < len(classes):
                continue
            if resource:
                value = resource if kind == TMT_FILENAME else None
            elif size % 4 == 0:
                value = struct.unpack_from(f'<{size // 4}i', value)
            self.properties[(classes[index], part, state, pid)] = value
        self.images = {}

    def variants(self):
        """The VARIANT resources' names, as VMAP lists them."""
        vmap = self.resources.find('VMAP', 'VMAP') or b''
        names, offset = [], 0
        while offset + 4 <= len(vmap):
            row = []
            for _ in range(3):
                if offset + 4 > len(vmap):
                    return names
                count, = struct.unpack_from('<I', vmap, offset)
                row.append(vmap[offset + 4:offset + 4 + 2 * count].decode('utf-16-le').rstrip('\0'))
                offset += (4 + 2 * count + 3) & ~3
            names.append(row[0])
        return names

    def value(self, cls, part, state, pid, default=None):
        """A property of the state, else of the part, else of the class; an
        application's class ("Explorer::ListView") takes what it lacks from the
        class of the same name, and every class from globals. DEFAULT when none
        has it, if given."""
        names = [cls.lower()]
        if '::' in names[0]:
            names.append(names[0].split('::', 1)[1])
        for name in names + ['globals']:
            for key in ((name, part, state, pid), (name, part, 0, pid), (name, 0, 0, pid)):
                if key in self.properties:
                    return self.properties[key]
        if default is not None:
            return default
        raise KeyError(f'{self.path}: no property {pid} of {cls} {part} {state}')

    def image(self, number):
        """IMAGE NUMBER as a cairo surface, its colors as they are (premultiplied)."""
        if number not in self.images:
            data = self.resources.find('IMAGE', number)
            if data is None:
                raise KeyError(f'{self.path}: no IMAGE {number}')
            loader = GdkPixbuf.PixbufLoader()
            loader.write(data)
            loader.close()
            pixbuf = loader.get_pixbuf()
            width, height, stride = pixbuf.get_width(), pixbuf.get_height(), pixbuf.get_rowstride()
            pixels, channels = pixbuf.get_pixels(), pixbuf.get_n_channels()
            row = cairo.ImageSurface.format_stride_for_width(cairo.FORMAT_ARGB32, width)
            out = bytearray(row * height)
            for y in range(height):
                line = pixels[y * stride:y * stride + width * channels]
                target = memoryview(out)[y * row:y * row + 4 * width]
                target[0::4], target[1::4], target[2::4] = line[2::channels], line[1::channels], line[0::channels]
                target[3::4] = line[3::channels] if channels == 4 else b'\xff' * width
            self.images[number] = cairo.ImageSurface.create_for_data(out, cairo.FORMAT_ARGB32, width, height, row)
        return self.images[number]

    def glyph(self, cr, cls, part, state, rect, dpi=96):
        """STATE of a caption button's glyph in the middle of RECT. Windows 7's
        CloseButton keeps its glyphs in ImageFile1 to 3 (the image file's
        properties after the first), for 96, 120 and 144 DPI and more."""
        files = [self.value(cls, part, state, IMAGEFILE + n, 0) for n in (1, 2, 3)]
        files = [n for n in files if n]
        if not files:
            return
        image = self.image(files[min(len(files) - 1, 0 if dpi < 120 else 1 if dpi < 144 else 2)])
        count = self.value(cls, part, state, IMAGECOUNT, (1,))[0]
        width, height = image.get_width(), image.get_height() // count
        x, y, w, h = rect
        stretch(cr, image, (0, (min(max(state, 1), count) - 1) * height, width, height),
                (x + (w - width) // 2, y + (h - height) // 2, width, height))

    def part(self, cr, cls, part, state, rect, scale=lambda n: n):
        """STATE (counted from 1) of the part over RECT (x, y, width, height),
        stretching all but the sizing margins. The states of an image are one
        above the other. SCALE gives the margins their size at the screen's DPI."""
        image = self.image(self.value(cls, part, state, IMAGEFILE))
        count = self.value(cls, part, state, IMAGECOUNT, (1,))[0]
        left, right, top, bottom = self.value(cls, part, state, SIZINGMARGINS, (0, 0, 0, 0))
        sw, sh = image.get_width(), image.get_height() // count
        top_of_state = (min(max(state, 1), count) - 1) * sh
        x, y, width, height = rect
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
                stretch(cr, image, (sx, top_of_state + sy, source_width, source_height),
                        (dx, dy, dest_width, dest_height))
