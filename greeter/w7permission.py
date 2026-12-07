"""The permission prompt in Windows 7's look (greeter/permission.py has the
rest: the request, the prompt's state and polkit's helper).

Windows 7 asks an administrator's password with User Account Control's
credential prompt, over its secure desktop: the screen dimmed, a dialog in
the Basic frame (no desktop composition there) with a band and a shield,
the program, a line of text, the user's tile with the password field, and
Yes and No. This is our own dialog in that layout, measured on Windows 7
SP1, with the parts of the user's files: aero.msstyles' frame, buttons and
the selected item's background (greeter/aero.py), imageres.dll's shield and
error icons, authui.dll's frame of a user's picture, and Segoe UI or
Meiryo. Its words are ours. The user's picture is the Linux account's
(AccountsService), else Windows 7's default.
"""
from pathlib import Path
import struct

import cairo
import gi
gi.require_version('Gdk', '3.0')
gi.require_version('GdkPixbuf', '2.0')
gi.require_version('Pango', '1.0')
gi.require_version('PangoCairo', '1.0')
from gi.repository import Gdk, GdkPixbuf, Pango, PangoCairo  # noqa: E402

from aero import Aero  # noqa: E402
from luna import bitmap, stretch  # noqa: E402
import permission  # noqa: E402
from permission import NAME, plain, session_language, word  # noqa: E402
import welcome  # noqa: E402
from xpres import RT_BITMAP, Resources  # noqa: E402

THEME, IMAGERES, AUTHUI = 'themes/Aero/aero.msstyles', 'system32/imageres.dll', 'system32/authui.dll'
PICTURE = 'pictures/user.bmp'    # Windows 7's default user picture
ACCOUNTS = Path('/var/lib/AccountsService/icons')
SHIELD, ERROR, PROGRAM = 78, 98, 15  # imageres.dll's icon groups (15: a program without an icon)
FRAME, FRAME_SIZE, FRAME_INSET, PICTURE_SIZE = 12222, 80, 16, 48  # authui: a selected user's picture
DIM = 80 / 255                   # the secure desktop: the screen at this brightness

# Measured on Windows 7 SP1 at 96 DPI. The Basic frame of a dialog:
FRAME_SIDE, FRAME_TOP, FRAME_BOTTOM = 7, 30, 7
CLOSE = (-40, 10, 31, 17)        # from the window's top right
CAPTION_ICON = (9, 10)           # from the window's top left, 16x16
CAPTION_TEXT = (29, 5)           # the title's rectangle's top left; centred from there
# The client area, from its top left:
CLIENT_WIDTH = 450
BAND_HEIGHT, BAND = 40, ((7, 63, 110), (19, 119, 152))  # its left and right
BAND_ICON = (12, 4)              # 32x32
HEADING_X = 50
PROGRAM_ICON = (51, 20)          # below the band, 32x32
ROW_TOP, ROW_HEIGHT = 21, 20     # below the band; the text 1 higher
LABEL_X, VALUE_X, VALUE_RIGHT = 102, 208, 438
LINE_GAP, LINE_X, LINE_WIDTH = 13, 16, 418   # below the rows
MESSAGE = (20, 12, 412, 40)      # x, below the line, width, height
TILE = (20, 59, 410, 68)         # x, below the line, width, height
TILE_PICTURE = (12, 9)            # the picture's frame from the tile's top left (its glow lies outside)
NAME_AT, PASSWORD_AT = (83, 4), (82, 37)     # from the tile's top left
PASSWORD_SIZE = (195, 23)
ERROR_ICON, ERROR_TEXT = (29, 8), (52, 7)   # from the tile's bottom left
ERROR_WIDTH, ERROR_HEIGHT = 340, 40          # an error makes the white area this much taller
WHITE_BELOW_TILE = 17
FOOTER, FOOTER_LINE, FOOTER_HEIGHT = (240, 240, 240), (223, 223, 223), 43
BUTTONS = {'ok': (272, 8, 75, 26), 'cancel': (353, 8, 87, 26)}  # from the footer's top left

YES, NO, PASSWORD = 'Yes', 'No', 'Password'
WORDS = {'ja': {YES: 'はい', NO: 'いいえ', PASSWORD: 'パスワード'}}
FONTS = {'ja': 'Meiryo', 'en': 'Segoe UI'}


def w7word(text):
    return WORDS.get(session_language(), {}).get(text) or word(text)


def pixbuf_surface(pixbuf):
    surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, pixbuf.get_width(), pixbuf.get_height())
    cr = cairo.Context(surface)
    Gdk.cairo_set_source_pixbuf(cr, pixbuf, 0, 0)
    cr.paint()
    return surface


def icon_group(resources, number, size):
    """Icon group NUMBER of RESOURCES at SIZE pixels (the deepest image of that
    size, else the nearest one scaled), as a cairo surface; None without it."""
    group = resources.find(14, number)
    if group is None:
        return None
    _, _, count = struct.unpack_from('<HHH', group)
    entries = [struct.unpack_from('<BBBBHHIH', group, 6 + 14 * i) for i in range(count)]
    entry = min(entries, key=lambda e: (abs((e[0] or 256) - size), -e[5]))
    data = resources.find(3, entry[7])
    if data[:4] != b'\x89PNG':  # an image of 256 is a PNG of its own
        data = struct.pack('<HHH', 0, 1, 1) + struct.pack('<BBBBHHII', *entry[:6], len(data), 22) + data
    loader = GdkPixbuf.PixbufLoader()
    loader.write(data)
    loader.close()
    pixbuf = loader.get_pixbuf()
    if pixbuf.get_width() != size:
        pixbuf = pixbuf.scale_simple(size, size, GdkPixbuf.InterpType.HYPER)
    return pixbuf_surface(pixbuf)


class Layout:
    """Where everything is, in pixels at the screen's DPI from the window's top
    left, for ROWS lines about the program; an error makes the dialog taller
    (Windows 7 grows it too)."""

    def __init__(self, dpi=96, error=False, rows=2):
        self.dpi, self.error, self.rows = dpi, error, rows
        px = self.px
        self.side, self.caption, self.bottom = px(FRAME_SIDE), px(FRAME_TOP), px(FRAME_BOTTOM)
        left, top = self.side, self.caption
        r = self.rects = {}

        def at(x, y, w, h):
            return (left + px(x), top + px(y), px(w), px(h))
        r['band'] = at(0, 0, CLIENT_WIDTH, BAND_HEIGHT)
        r['band_icon'] = at(*BAND_ICON, 32, 32)
        r['heading'] = at(HEADING_X, 0, CLIENT_WIDTH - HEADING_X - 10, BAND_HEIGHT)
        r['program_icon'] = at(PROGRAM_ICON[0], BAND_HEIGHT + PROGRAM_ICON[1], 32, 32)
        y = BAND_HEIGHT + ROW_TOP
        for i in range(rows):
            r[f'label{i}'] = at(LABEL_X, y - 1, VALUE_X - LABEL_X - 3, ROW_HEIGHT)
            r[f'value{i}'] = at(VALUE_X, y - 1, VALUE_RIGHT - VALUE_X, ROW_HEIGHT)
            y += ROW_HEIGHT
        line = y + LINE_GAP
        r['line'] = at(LINE_X, line, LINE_WIDTH, 1)
        x, dy, w, h = MESSAGE
        r['message'] = at(x, line + dy, w, h)
        x, dy, w, h = TILE
        tile = (x, line + dy)
        r['tile'] = at(x, line + dy, w, h)
        r['picture'] = at(x + TILE_PICTURE[0], line + dy + TILE_PICTURE[1], PICTURE_SIZE, PICTURE_SIZE)
        r['user'] = at(tile[0] + NAME_AT[0], tile[1] + NAME_AT[1], w - NAME_AT[0] - 10, 24)
        r['password'] = at(tile[0] + PASSWORD_AT[0], tile[1] + PASSWORD_AT[1], *PASSWORD_SIZE)
        below = tile[1] + h
        r['error_icon'] = at(tile[0] + ERROR_ICON[0], below + ERROR_ICON[1], 16, 16)
        r['error'] = at(tile[0] + ERROR_TEXT[0], below + ERROR_TEXT[1], ERROR_WIDTH, 36)
        white = below + WHITE_BELOW_TILE + (ERROR_HEIGHT if error else 0)
        r['footer'] = at(0, white + 1, CLIENT_WIDTH, FOOTER_HEIGHT)
        for name, (x, y, w, h) in BUTTONS.items():
            r[name] = at(x, white + 1 + y, w, h)
        self.client = (left, top, px(CLIENT_WIDTH), px(white + 1 + FOOTER_HEIGHT))
        self.width = self.client[2] + 2 * self.side
        self.height = self.client[3] + self.caption + self.bottom
        x, y, w, h = CLOSE
        r['close'] = (self.width + px(x), px(y), px(w), px(h))
        r['caption_icon'] = (px(CAPTION_ICON[0]), px(CAPTION_ICON[1]), px(16), px(16))
        x, y = CAPTION_TEXT
        r['title'] = (px(x), px(y), r['close'][0] - px(x), self.caption)

    def px(self, value):
        """VALUE pixels at 96 DPI at the screen's DPI, rounded as MulDiv does."""
        return (value * self.dpi + 48) // 96

    def origin(self, width, height):
        """Where the dialog is on a screen of WIDTH x HEIGHT: in the middle."""
        return max(0, (width - self.width) // 2), max(0, (height - self.height) // 2)

    def target(self, x, y):
        """What is at X, Y: 'ok', 'cancel' (No), 'close', 'user' (the tile) or None."""
        for name in ('ok', 'cancel', 'close', 'tile'):
            left, top, width, height = self.rects[name]
            if left <= x < left + width and top <= y < top + height:
                return 'user' if name == 'tile' else name
        return None


class Dialog(permission.Dialog):
    """Draws the dialog. ASSETS is extract/win7.py's output; fontconfig must
    know its fonts before the first text is drawn."""

    ROWS = 2

    def __init__(self, assets, dpi=96):
        self.assets = Path(assets)
        self.layouts = {error: Layout(dpi, error, self.ROWS) for error in (False, True)}
        self.layout = self.layouts[False]
        self.aero = Aero(self.assets / THEME)
        imageres = Resources(self.assets / IMAGERES)
        px = self.layout.px
        self.shield_small = icon_group(imageres, SHIELD, px(16))
        self.shield = icon_group(imageres, SHIELD, px(32))
        self.error_icon = icon_group(imageres, ERROR, px(16))
        self.program_icon = icon_group(imageres, PROGRAM, px(32))
        data = Resources(self.assets / AUTHUI).find(RT_BITMAP, FRAME)
        if data is None:
            raise KeyError(f'{self.assets / AUTHUI}: no bitmap {FRAME}')
        self.frame = bitmap(data, alpha=True)
        self.pictures = {}

    def current(self, prompt):
        """The layout for what PROMPT shows; the prompt takes it for the pointer."""
        prompt.layout = self.layouts[bool(prompt.error)]
        return prompt.layout

    def fade(self, data, width, height):
        """The secure desktop's dimmed screen."""
        if len(data) != 4 * width * height:
            raise ValueError('not a picture of this size')
        return bytearray(bytes(data).translate(bytes(round(v * DIM) for v in range(256))))

    def rows(self, request):
        return ((word('Program:'), word(request.program), False), (word('Action:'), request.action, True))

    def picture(self, name):
        if name not in self.pictures:
            self.pictures[name] = None
            size = self.layout.px(PICTURE_SIZE)
            for path in (ACCOUNTS / name, self.assets / PICTURE):
                try:
                    pixbuf = GdkPixbuf.Pixbuf.new_from_file(str(path))
                except Exception:
                    continue
                self.pictures[name] = pixbuf_surface(pixbuf.scale_simple(size, size, GdkPixbuf.InterpType.HYPER))
                break
        return self.pictures[name]

    def text(self, cr, string, rect, *, points=9, bold=False, lines=1, color=(0, 0, 0), center=False,
             middle=False):
        """STRING as plain text in RECT, on at most LINES lines; CENTER also
        centres it across, MIDDLE only from top to bottom."""
        x, y, width, height = rect
        layout = PangoCairo.create_layout(cr)
        options = cairo.FontOptions()
        # ClearType, as Windows 7 draws it (greeter/w7logon.py)
        options.set_antialias(cairo.ANTIALIAS_SUBPIXEL)
        options.set_subpixel_order(cairo.SUBPIXEL_ORDER_RGB)
        options.set_hint_style(cairo.HINT_STYLE_SLIGHT)
        PangoCairo.context_set_font_options(layout.get_context(), options)
        description = Pango.FontDescription(FONTS.get(session_language(), FONTS['en']))
        description.set_weight(Pango.Weight.BOLD if bold else Pango.Weight.NORMAL)
        description.set_absolute_size(welcome.points(points, self.layout.dpi) * Pango.SCALE)
        layout.set_font_description(description)
        layout.set_auto_dir(False)
        layout.set_text(string, -1)  # never markup
        layout.set_width(width * Pango.SCALE)
        layout.set_wrap(Pango.WrapMode.WORD_CHAR)
        layout.set_ellipsize(Pango.EllipsizeMode.END)
        layout.set_height(-lines)
        if center:
            layout.set_alignment(Pango.Alignment.CENTER)
        if center or middle:
            y += (height - layout.get_pixel_size()[1]) // 2
        cr.save()
        cr.rectangle(x, rect[1], width + 1, height)
        cr.clip()
        cr.set_source_rgb(*color)
        cr.move_to(x, y)
        PangoCairo.show_layout(cr, layout)
        cr.restore()
        return layout

    def paint(self, cr, surface, rect):
        if surface is not None:
            cr.set_source_surface(surface, rect[0], rect[1])
            cr.paint()

    def fill(self, cr, color, rect):
        cr.set_source_rgb(*(c / 255 for c in color))
        cr.rectangle(*rect)
        cr.fill()

    def draw(self, cr, prompt):
        """The dialog at 0, 0 as PROMPT has it."""
        layout = self.current(prompt)
        aero, px, r = self.aero, layout.px, layout.rects
        width, height, side, caption, bottom = layout.width, layout.height, layout.side, layout.caption, layout.bottom
        # The Basic frame of an active window (Window's caption, frame and close button).
        aero.part(cr, 'Window', 1, 1, (0, 0, width, caption), px)
        aero.part(cr, 'Window', 7, 1, (0, caption, side, height - caption - bottom), px)
        aero.part(cr, 'Window', 8, 1, (width - side, caption, side, height - caption - bottom), px)
        aero.part(cr, 'Window', 9, 1, (0, height - bottom, width, bottom), px)
        # CloseButton: normal, hot, pressed, disabled
        close = (3 if prompt.pressed == 'close' else 2) if prompt.hover == 'close' else 1
        aero.part(cr, 'Window', 18, close, r['close'], px)
        aero.glyph(cr, 'Window', 18, close, r['close'], layout.dpi)
        self.paint(cr, self.shield_small, r['caption_icon'])
        self.text(cr, word(permission.TITLE), r['title'], middle=True)

        self.fill(cr, (255, 255, 255), layout.client)
        bx, by, bw, bh = r['band']
        band = cairo.LinearGradient(bx, 0, bx + bw, 0)
        for stop, color in zip((0, 1), BAND):
            band.add_color_stop_rgb(stop, *(c / 255 for c in color))
        cr.set_source(band)
        cr.rectangle(*r['band'])
        cr.fill()
        self.paint(cr, self.shield, r['band_icon'])
        self.text(cr, word(permission.HEADING), r['heading'], color=(1, 1, 1), middle=True)

        request = prompt.request
        self.paint(cr, self.program_icon, r['program_icon'])
        for i, (label, value, bold) in enumerate(self.rows(request)[:layout.rows]):
            self.text(cr, label, r[f'label{i}'])
            self.text(cr, value, r[f'value{i}'], bold=bold)
        self.fill(cr, FOOTER_LINE, r['line'])
        self.text(cr, request.message, r['message'], lines=2)

        # The user's tile, selected: the picture in its frame, the name, the password field.
        aero.part(cr, 'Explorer::ListView', 1, 3, r['tile'], px)
        self.paint(cr, self.picture(prompt.name), r['picture'])
        x, y = r['picture'][:2]
        frame = self.frame
        stretch(cr, frame.surface, (0, 0, frame.width, frame.height),
                (x - px(FRAME_INSET), y - px(FRAME_INSET), px(FRAME_SIZE), px(FRAME_SIZE)), smooth=layout.dpi != 96)
        self.text(cr, plain(prompt.name, NAME), r['user'], points=12)
        self.field(cr, prompt, r['password'])
        if prompt.error:
            self.paint(cr, self.error_icon, r['error_icon'])
            self.text(cr, prompt.error, r['error'], lines=2)

        fx, fy, fw, fh = r['footer']
        self.fill(cr, FOOTER_LINE, (fx, fy - 1, fw, 1))
        self.fill(cr, FOOTER, r['footer'])
        busy = prompt.checking
        for name, label in (('ok', w7word(YES)), ('cancel', w7word(NO))):
            # PushButton: normal, hot, pressed, disabled, defaulted
            if name == 'ok' and busy:
                state = 4
            elif prompt.hover == name:
                state = 3 if prompt.pressed == name else 2
            else:
                state = 5 if name == 'ok' else 1
            aero.part(cr, 'Button', 1, state, r[name], px)
            self.text(cr, label, r[name], color=(0.43, 0.43, 0.43) if state == 4 else (0, 0, 0), center=True)

    def field(self, cr, prompt, rect):
        """The password field: a grey line with a light one around it, its cue
        while empty (also with the caret, as Windows 7's), and the dots."""
        x, y, w, h = rect
        cr.set_source_rgba(1, 1, 1, 0.5)
        cr.rectangle(x - 1, y - 1, w + 2, h + 2)
        cr.fill()
        self.fill(cr, (240, 240, 240) if prompt.checking else (255, 255, 255), rect)
        cr.set_source_rgb(0.4, 0.4, 0.4)
        cr.set_line_width(1)
        cr.rectangle(x + .5, y + .5, w - 1, h - 1)
        cr.stroke()
        if not prompt.password:
            px = self.layout.px
            self.text(cr, w7word(PASSWORD), (x + px(4), y, w - px(8), h), color=(0.43, 0.43, 0.43), middle=True)
        self.dots(cr, prompt, rect)

    def render(self, prompt, background, x, y):
        """The dialog over the part of BACKGROUND at X, Y: a surface of its size."""
        layout = self.current(prompt)
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, layout.width, layout.height)
        cr = cairo.Context(surface)
        cr.set_source_surface(background, -x, -y)
        cr.paint()
        self.draw(cr, prompt)
        surface.flush()
        return surface

    def preview(self, prompt, path, width=1024, height=600):
        layout = self.current(prompt)
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, width, height)
        cr = cairo.Context(surface)
        cr.paint()
        x, y = layout.origin(width, height)
        cr.translate(x, y)
        self.draw(cr, prompt)
        surface.write_to_png(str(path))
