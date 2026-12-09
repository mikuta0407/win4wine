"""The permission prompt, apart from its window (greeter/xp-permission.py):
the request, the layout and the drawing, the faded screen, the keyboard and the
pointer, and polkit's helper. It needs no X connection.

The dialog is our own layout with the banner of XP's "Enter Network Password"
(credui.dll's bitmap 1101), XP's padlock (shell32.dll's icon at index 47),
Luna's frame, buttons and fields, and Tahoma. Its title is ours. The ReactOS
shell's is ClassicDialog, the Windows 7 shell's greeter/w7permission.py
(dialog() chooses by the shell's files).

Everything polkit passes on may come from any program: it is drawn as plain
text, without control and bidirectional characters, and cut to what fits.

The password goes into the helper's stdin and nowhere else: not onto a command
line, into the environment, a file or a message, and not into the text of an
error. Nothing here decides that anybody is an administrator:
polkit-agent-helper-1 asks PAM and tells polkit itself.
"""
import json
import math
import os
from pathlib import Path
import queue
import struct
import subprocess
import sys
import threading
import time
import unicodedata

import cairo
import gi
gi.require_version('Pango', '1.0')
gi.require_version('PangoCairo', '1.0')
from gi.repository import Pango, PangoCairo  # noqa: E402

import welcome  # noqa: E402
from luna import Luna, bitmap, stretch  # noqa: E402
CARET_BLINK = 530      # ms, Windows' default
LONGEST = 127          # characters of a password, as XP's box takes
from xpres import RT_BITMAP, RT_GROUP_ICON, Resources  # noqa: E402

HELPER = '/usr/lib/polkit-1/polkit-agent-helper-1'
THEME, CREDUI, SHELL32 = 'themes/Luna/luna.msstyles', 'credui/credui.dll', 'system32/shell32.dll'
PADLOCK = 47  # the index of XP's padlock among shell32.dll's icons
BANNER = 1101       # credui's bitmap of keys, 320x60
# ReactOS's: its credui.dll (Wine's) has the keys as bitmap 200, also 320x60.
ROS_CREDUI, ROS_SHELL32, ROS_BANNER = 'resources/credui.dll', 'system32/shell32.dll', 200
BLUE = (58, 110, 165)  # the screen behind a preview

TITLE = 'Administrator permission'
HEADING = 'Linux needs your permission to continue'
WRONG = 'The password is not correct. Try again.'
# The dialog's words are ours, which XP has not: in the session's language
# (Japanese XP's session is Japanese), else in English. "User Accounts" is
# the program that session/account.c names (Linux keeps a process name
# of 15 bytes: too short for the Japanese name).
WORDS = {
    'ja': {TITLE: '管理者の許可', HEADING: '続行するには Linux の管理者の許可が必要です',
           WRONG: 'パスワードが正しくありません。もう一度入力してください。', 'Program:': 'プログラム:',
           'Action:': '操作:', 'User name:': 'ユーザー名:', 'Password:': 'パスワード:', 'Cancel': 'キャンセル',
           'User Accounts': 'ユーザー アカウント'},
}
# Japanese XP's dialogs: MS UI Gothic, 9 points.
JAPANESE_FONT = ('MS UI Gothic', 9)


def session_language():
    locale = next((os.environ[n] for n in ('LC_ALL', 'LC_MESSAGES', 'LANG') if os.environ.get(n)), '')
    return locale.split('_')[0].split('.')[0]


def word(text):
    return WORDS.get(session_language(), {}).get(text, text)
ATTEMPTS = 3        # wrong passwords until the prompt gives up
IDLE = 120          # s without a key or a click until it ends
GRAB_LIMIT = 5      # s to get the keyboard and the pointer
# Characters of polkit's texts that are drawn at most; what does not fit its
# lines ends in an ellipsis.
MESSAGE, ACTION, PROGRAM, NAME, NOTE = 300, 150, 60, 60, 90


def log(message):
    print(f'xp-permission: {message}', file=sys.stderr, flush=True)


def plain(text, length):
    """TEXT as one line of at most LENGTH characters: line breaks, controls and
    spaces become single spaces; format characters (which change the direction
    of what follows) and characters without a meaning are left out."""
    kept = []
    for character in str(text):
        category = unicodedata.category(character)
        if category in ('Cc', 'Zs', 'Zl', 'Zp'):
            kept.append(' ')
        elif category not in ('Cf', 'Cs', 'Co', 'Cn'):
            kept.append(character)
    line = ' '.join(''.join(kept).split())
    return line if len(line) <= length else line[:length - 1] + '…'


class Request:
    """What the agent says it wants (session/polkit-agent.c)."""

    def __init__(self, line):
        data = json.loads(line)
        self.cookie = data['cookie']
        self.message = plain(data['message'], MESSAGE)
        self.action = plain(data['action'], ACTION)
        self.program = plain(data['program'], PROGRAM)
        self.users = [user['name'] for user in data['users']]
        # Both go to the helper as they are: a cookie as a line, a name as an argument.
        if not isinstance(self.cookie, str) or not self.cookie or '\n' in self.cookie:
            raise ValueError('no usable cookie')
        if not self.users or any(not isinstance(n, str) or not n or n.startswith('-') or not n.isprintable()
                                 for n in self.users):
            raise ValueError('no usable user')


# Layout -------------------------------------------------------------

# Rectangles at 96 DPI, from the frame's top left corner.
RECTS = {
    'banner': (3, 30, 320, 60),
    'title': (8, 6, 310, 19),
    'icon': (14, 102, 32, 32),
    'heading': (58, 101, 254, 15),
    'message': (58, 118, 254, 45),      # a line of Tahoma takes 15
    'program_label': (14, 167, 86, 15),
    'program': (104, 167, 208, 15),
    'action_label': (14, 183, 86, 15),
    'action': (104, 183, 208, 30),
    'user_label': (14, 218, 86, 15),
    'user': (104, 214, 202, 21),
    'drop': (288, 215, 17, 19),
    'password_label': (14, 246, 86, 15),
    'password': (104, 242, 202, 21),
    'error': (14, 267, 298, 15),
    'ok': (154, 288, 75, 23),
    'cancel': (237, 288, 75, 23),
}
HEIGHT, CAPTION, SIDE = 325, 30, 3


class Layout:
    def __init__(self, dpi=96, caption=CAPTION):
        """CAPTION is the frame's top down to the banner: Luna's 30 pixels, or
        the classic frame's 3 and caption bar's 19 (ClassicDialog)."""
        self.dpi = dpi
        shift = caption - CAPTION
        self.rects = {name: tuple(self.px(n + (shift if i == 1 and name != 'title' else 0))
                                  for i, n in enumerate(rect)) for name, rect in RECTS.items()}
        self.side, self.caption = self.px(SIDE), self.px(caption)
        self.width = self.rects['banner'][2] + 2 * self.side
        self.height = self.px(HEIGHT + shift)

    def px(self, value):
        """VALUE pixels at 96 DPI at the screen's DPI, rounded as MulDiv does."""
        return (value * self.dpi + 48) // 96

    def origin(self, width, height):
        """Where the dialog is on a screen of WIDTH x HEIGHT: in the middle."""
        return max(0, (width - self.width) // 2), max(0, (height - self.height) // 2)

    def target(self, x, y):
        """What is at X, Y from the dialog's corner: 'ok', 'cancel', 'user' or None."""
        for name in ('ok', 'cancel', 'user'):
            left, top, width, height = self.rects[name]
            if left <= x < left + width and top <= y < top + height:
                return name
        return None


# The faded screen ---------------------------------------------------

def fade(data, width, height):
    """XP's fade behind "Turn off computer" (welcome.DIM) of a picture of 32 bits
    per pixel (blue, green, red, unused), without a Python loop over the pixels:
    cairo adds each channel up from the three with their weights, and a table
    does the offset and the limits. At most 2 of 255 from welcome.dim()."""
    if len(data) != 4 * width * height:
        raise ValueError('not a picture of this size')
    row = cairo.ImageSurface.format_stride_for_width(cairo.FORMAT_A8, width)

    def padded(plane):
        if row == width:
            return bytearray(plane)
        rows = bytearray(row * height)
        for y in range(height):
            rows[y * row:y * row + width] = plane[y * width:(y + 1) * width]
        return rows
    planes = [cairo.ImageSurface.create_for_data(padded(bytes(data[offset::4])), cairo.FORMAT_A8, width, height, row)
              for offset in (2, 1, 0)]  # red, green, blue
    out = bytearray(4 * width * height)
    for offset, (*weights, constant) in zip((2, 1, 0), welcome.DIM):
        total = cairo.ImageSurface(cairo.FORMAT_A8, width, height)
        cr = cairo.Context(total)
        cr.set_operator(cairo.OPERATOR_ADD)
        for plane, weight in zip(planes, weights):
            cr.set_source_surface(plane, 0, 0)
            cr.paint_with_alpha(weight)
        total.flush()
        values = bytes(total.get_data())
        if row != width:
            values = b''.join(values[y * row:y * row + width] for y in range(height))
        out[offset::4] = values.translate(bytes(max(0, min(255, round(v + constant))) for v in range(256)))
    return out


def surface_of(data, width, height):
    """A cairo surface over DATA, a bytearray of 32 bits per pixel."""
    return cairo.ImageSurface.create_for_data(data, cairo.FORMAT_RGB24, width, height, 4 * width)


# Drawing ------------------------------------------------------------

def icon(assets, size, shell32=None):
    """XP's padlock, the icon XP's shell32.dll has at index 47 (Windows counts "shell32.dll,47" so), in SIZE
    pixels, as a cairo surface; or None when the user's shell32.dll has none of that size. ReactOS's
    shell32.dll has its padlock at the same index."""
    try:
        resources = Resources(Path(assets) / (shell32 or SHELL32))
        names = resources.names(RT_GROUP_ICON)
        return resources.icon(names[PADLOCK], size) if len(names) > PADLOCK else None
    except (OSError, ValueError, struct.error):
        return None


class Dialog:
    """Draws the dialog. welcome.use_fonts() must have been called."""

    JAPANESE = JAPANESE_FONT

    def __init__(self, assets, dpi=96):
        assets = Path(assets)
        self.layout = Layout(dpi)
        self.luna = Luna(assets / THEME)
        data = Resources(assets / CREDUI).find(RT_BITMAP, BANNER)
        if data is None:
            raise KeyError(f'{assets / CREDUI}: no bitmap {BANNER}')
        self.banner = bitmap(data)
        # 32 pixels at 96 DPI; above that the 48 if XP has it, else the 32 enlarged.
        side = self.layout.rects['icon'][2]
        self.icon = (side >= 48 and icon(assets, 48)) or icon(assets, 32)
        if self.icon is None:
            log(f'{assets / SHELL32}: no 32-bit padlock; the dialog goes without it')

    def text(self, cr, string, rect, *, points=8, bold=False, lines=1, color=(0, 0, 0), family='Tahoma',
             shadow=None, center=False):
        """STRING as plain text in RECT, on at most LINES lines. Returns the
        Pango layout."""
        x, y, width, height = rect
        if session_language() == 'ja':
            family, points = self.JAPANESE
        layout = PangoCairo.create_layout(cr)
        description = Pango.FontDescription(family)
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
            y += (height - layout.get_pixel_size()[1]) // 2
        cr.save()
        cr.rectangle(x, rect[1] - 1, width + 1, height + 3)  # whatever a font does, it stays here
        cr.clip()
        if shadow:
            cr.set_source_rgb(*shadow)
            cr.move_to(x + 1, y + 1)
            PangoCairo.show_layout(cr, layout)
        cr.set_source_rgb(*color)
        cr.move_to(x, y)
        PangoCairo.show_layout(cr, layout)
        cr.restore()
        return layout

    def field(self, cr, rect, section, fill):
        x, y, width, height = rect
        cr.set_source_rgb(*fill)
        cr.rectangle(x, y, width, height)
        cr.fill()
        cr.set_source_rgb(*self.luna.color(section, 'BorderColor'))
        cr.set_line_width(1)
        cr.rectangle(x + .5, y + .5, width - 1, height - 1)
        cr.stroke()

    def draw(self, cr, prompt):
        """The dialog at 0, 0 as PROMPT has it."""
        layout, luna, px = self.layout, self.luna, self.layout.px
        r, width, height, side, caption = layout.rects, layout.width, layout.height, layout.side, layout.caption
        cr.set_source_rgb(*luna.color('globals', 'EdgeFillColor'))
        cr.rectangle(side, caption, width - 2 * side, height - caption - side)
        cr.fill()
        luna.part(cr, 'Window.Caption', 0, (0, 0, width, caption), px)
        luna.part(cr, 'Window.FrameLeft', 0, (0, caption, side, height - caption - side), px)
        luna.part(cr, 'Window.FrameRight', 0, (width - side, caption, side, height - caption - side), px)
        luna.part(cr, 'Window.FrameBottom', 0, (0, height - side, width, side), px)
        self.text(cr, word(TITLE), r['title'], points=10, bold=True, color=(1, 1, 1), family='Trebuchet MS',
                  shadow=luna.color('Window', 'TextShadowColor'))
        banner = self.banner
        stretch(cr, banner.surface, (0, 0, banner.width, banner.height), r['banner'], smooth=layout.dpi != 96)

        request = prompt.request
        if self.icon is not None:
            size = self.icon.get_width()
            stretch(cr, self.icon, (0, 0, size, size), r['icon'], smooth=size != r['icon'][2])
        self.text(cr, word(HEADING), r['heading'], bold=True)
        self.text(cr, request.message, r['message'], lines=3)
        self.text(cr, word('Program:'), r['program_label'])
        self.text(cr, word(request.program), r['program'])
        self.text(cr, word('Action:'), r['action_label'])
        self.text(cr, request.action, r['action'], lines=2)

        busy = prompt.checking
        self.text(cr, word('User name:'), r['user_label'])
        self.field(cr, r['user'], 'Combobox', luna.color('Combobox', 'FillColor'))
        x, y, w, h = r['user']
        self.text(cr, plain(prompt.name, NAME), (x + px(5), y + px(3), w - px(26), px(15)))
        state = 3 if busy else 2 if prompt.pressed == prompt.hover == 'user' else 1 if prompt.hover == 'user' else 0
        luna.part(cr, 'Combobox.DropDownButton', state, r['drop'], px)
        luna.glyph(cr, 'Combobox.DropDownButton', state, r['drop'], px)

        self.text(cr, word('Password:'), r['password_label'])
        self.field(cr, r['password'], 'edit',
                   luna.color('edit.edittext(Disabled)' if busy else 'edit', 'FillColor'))
        self.dots(cr, prompt, r['password'])
        if prompt.error:
            self.text(cr, prompt.error, r['error'], color=(.65, 0, 0))

        for name, label in (('ok', 'OK'), ('cancel', word('Cancel'))):
            # button.bmp: normal, hot, pressed, disabled, the default button.
            if name == 'ok' and busy:
                state = 3
            elif prompt.hover == name:
                state = 2 if prompt.pressed == name else 1
            else:
                state = 4 if name == 'ok' else 0
            luna.part(cr, 'button.pushbutton', state, r[name], px)
            color = luna.color('button.pushbutton(disabled)', 'TextColor') if state == 3 else (0, 0, 0)
            self.text(cr, label, r[name], color=color, center=True)

    def dots(self, cr, prompt, rect):
        """A dot for each character of the password, and the caret behind them."""
        px = self.layout.px
        x, y, width, height = rect
        step, radius = px(8), 2.6 * self.layout.dpi / 96
        # A long one scrolls: its end stays in sight.
        shown = min(len(prompt.password), (width - px(10)) // step)
        cr.save()
        cr.set_source_rgb(*((.6, .6, .57) if prompt.checking else (0, 0, 0)))
        for i in range(shown):
            cr.new_sub_path()
            cr.arc(x + px(8) + step * i, y + height / 2, radius, 0, 2 * math.pi)
        cr.fill()
        if prompt.ready and not prompt.checking and prompt.caret:
            cr.rectangle(x + px(4) + step * shown, y + px(4), 1, height - px(8))
            cr.fill()
        cr.restore()

    def current(self, prompt):
        """The layout for what PROMPT shows (one for XP's and ReactOS's)."""
        return self.layout

    def fade(self, data, width, height):
        """The screen behind the dialog: XP's fade (fade())."""
        return fade(data, width, height)

    def render(self, prompt, background, x, y):
        """The dialog over the part of BACKGROUND at X, Y: a surface of its size."""
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, self.layout.width, self.layout.height)
        cr = cairo.Context(surface)
        cr.set_source_surface(background, -x, -y)  # for the frame's round corners
        cr.paint()
        self.draw(cr, prompt)
        surface.flush()
        return surface

    def preview(self, prompt, path, width=1024, height=600):
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, width, height)
        cr = cairo.Context(surface)
        cr.set_source_rgb(*(n / 255 for n in BLUE))
        cr.paint()
        x, y = self.layout.origin(width, height)
        cr.translate(x, y)
        self.draw(cr, prompt)
        surface.write_to_png(str(path))


class ClassicDialog(Dialog):
    """The dialog in ReactOS's classic look (greeter/rosdialog.py: no visual
    style, the "Windows Standard" colors, Tahoma), with the banner of keys of
    ReactOS's credui.dll and the padlock of its shell32.dll. ASSETS is
    extract/reactos.py's output."""

    CAPTION = 3 + 19
    JAPANESE = ('Tahoma, Droid Sans Fallback', 8)

    def __init__(self, assets, dpi=96):
        assets = Path(assets)
        self.layout = Layout(dpi, self.CAPTION)
        data = Resources(assets / ROS_CREDUI).find(RT_BITMAP, ROS_BANNER)
        if data is None:
            raise KeyError(f'{assets / ROS_CREDUI}: no bitmap {ROS_BANNER}')
        self.banner = bitmap(data)
        side = self.layout.rects['icon'][2]
        self.icon = (side >= 48 and icon(assets, 48, ROS_SHELL32)) or icon(assets, 32, ROS_SHELL32)
        if self.icon is None:
            log(f'{assets / ROS_SHELL32}: no 32-bit padlock; the dialog goes without it')

    def text(self, cr, string, rect, **options):
        # ReactOS draws Tahoma without smoothing (its default); Japanese with
        # the LiveCD's CJK fallback.
        options.pop('family', None)
        cr.save()
        font = cairo.FontOptions()
        font.set_antialias(cairo.ANTIALIAS_NONE)
        font.set_hint_style(cairo.HINT_STYLE_FULL)
        cr.set_font_options(font)  # Pango takes them from the context
        layout = super().text(cr, string, rect, family='Tahoma', **options)
        cr.restore()
        return layout

    def edge(self, cr, rect, edges):
        import rosdialog
        rosdialog.edge(cr, *rect, *edges)

    def draw(self, cr, prompt):
        import rosdialog
        layout, px = self.layout, self.layout.px
        r, width, height = layout.rects, layout.width, layout.height
        frame = px(3)
        rosdialog.fill(cr, rosdialog.FACE, 0, 0, width, height)
        self.edge(cr, (0, 0, width, height), rosdialog.FRAMED)
        # The caption bar: the active title's gradient, its text bold and white.
        bar = (frame, frame, width - 2 * frame, px(18))
        gradient = cairo.LinearGradient(bar[0], 0, bar[0] + bar[2], 0)
        gradient.add_color_stop_rgb(0, *(c / 255 for c in rosdialog.CAPTION))
        gradient.add_color_stop_rgb(1, *(c / 255 for c in rosdialog.CAPTION_END))
        cr.set_source(gradient)
        cr.rectangle(*bar)
        cr.fill()
        self.text(cr, word(TITLE), (bar[0] + px(4), bar[1] + px(2), bar[2] - px(8), px(15)), bold=True,
                  color=(1, 1, 1))
        banner = self.banner
        stretch(cr, banner.surface, (0, 0, banner.width, banner.height), r['banner'], smooth=layout.dpi != 96)

        request = prompt.request
        if self.icon is not None:
            size = self.icon.get_width()
            stretch(cr, self.icon, (0, 0, size, size), r['icon'], smooth=size != r['icon'][2])
        self.text(cr, word(HEADING), r['heading'], bold=True)
        self.text(cr, request.message, r['message'], lines=3)
        self.text(cr, word('Program:'), r['program_label'])
        self.text(cr, word(request.program), r['program'])
        self.text(cr, word('Action:'), r['action_label'])
        self.text(cr, request.action, r['action'], lines=2)

        busy = prompt.checking
        gray = tuple(c / 255 for c in rosdialog.GRAY)
        self.text(cr, word('User name:'), r['user_label'])
        x, y, w, h = r['user']
        rosdialog.fill(cr, rosdialog.WINDOW, x, y, w, h)
        self.edge(cr, r['user'], rosdialog.SUNKEN)
        self.text(cr, plain(prompt.name, NAME), (x + px(4), y + px(3), w - px(26), px(15)))
        dx, dy, dw, dh = r['drop']
        pushed = prompt.pressed == prompt.hover == 'user' and not busy
        rosdialog.fill(cr, rosdialog.FACE, dx, dy, dw, dh)
        self.edge(cr, r['drop'], rosdialog.PUSHED if pushed else rosdialog.RAISED)
        # The arrow: a triangle of 7, 5, 3 and 1 pixels.
        cx, cy = dx + dw // 2 + pushed, dy + dh // 2 - 1 + pushed
        rosdialog.rgb(cr, rosdialog.GRAY if busy else rosdialog.TEXT)
        for i in range(4):
            cr.rectangle(cx - 3 + i, cy - 1 + i, 7 - 2 * i, 1)
        cr.fill()

        self.text(cr, word('Password:'), r['password_label'])
        x, y, w, h = r['password']
        rosdialog.fill(cr, rosdialog.FACE if busy else rosdialog.WINDOW, x, y, w, h)
        self.edge(cr, r['password'], rosdialog.SUNKEN)
        self.dots(cr, prompt, r['password'])
        if prompt.error:
            self.text(cr, prompt.error, r['error'], color=(.65, 0, 0))

        for name, label in (('ok', 'OK'), ('cancel', word('Cancel'))):
            x, y, w, h = r[name]
            pushed = prompt.hover == name and prompt.pressed == name and not (name == 'ok' and busy)
            rosdialog.fill(cr, rosdialog.FACE, x, y, w, h)
            if name == 'ok':
                # The default button's black line around its edges.
                rosdialog.rgb(cr, rosdialog.TEXT)
                cr.rectangle(x + .5, y + .5, w - 1, h - 1)
                cr.set_line_width(1)
                cr.stroke()
                inner = (x + 1, y + 1, w - 2, h - 2)
            else:
                inner = r[name]
            self.edge(cr, inner, rosdialog.PUSHED if pushed else rosdialog.RAISED)
            color = gray if name == 'ok' and busy else (0, 0, 0)
            self.text(cr, label, (x + pushed, y + pushed, w, h), color=color, center=True)


def shell_of(assets):
    """Whose files ASSETS are: 'reactos' (extract/reactos.py's manifest names
    it), 'win7' (extract/win7.py's, with aero.msstyles) or 'xp'."""
    assets = Path(assets)
    try:
        if 'reactos' in json.loads((assets / 'manifest.json').read_text()):
            return 'reactos'
    except (OSError, ValueError):
        pass
    return 'win7' if (assets / 'themes/Aero/aero.msstyles').is_file() else 'xp'


def dialog(assets, dpi=96):
    """The dialog for the shell whose files ASSETS are."""
    shell = shell_of(assets)
    if shell == 'win7':
        import w7permission  # Windows 7's look (greeter/w7permission.py)
        return w7permission.Dialog(assets, dpi)
    return (ClassicDialog if shell == 'reactos' else Dialog)(assets, dpi)


# polkit's helper ----------------------------------------------------

class Helper:
    """One attempt with polkit's helper, which is setuid root, asks PAM and
    tells polkitd itself.

    Its lines: it is given the cookie; PAM_PROMPT_ECHO_OFF asks for the
    password; SUCCESS or FAILURE ends it. PAM_ERROR_MSG and PAM_TEXT_INFO say
    something. A question whose answer would be shown (PAM_PROMPT_ECHO_ON), a
    second one for a password and anything else end the attempt as failed.
    What it writes to stderr is discarded."""

    def __init__(self, command, user):
        self.command = [*command, user]
        self.process = None
        self.stopped = False
        self.lock = threading.Lock()

    def check(self, cookie, password, say):
        """'success', 'failure' or 'error'. SAY gets what PAM says."""
        with self.lock:
            if self.stopped:
                return 'error'
            self.process = subprocess.Popen(self.command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                            stderr=subprocess.DEVNULL, bufsize=0)
        process = self.process
        try:
            process.stdin.write(cookie.encode() + b'\n')
            asked = False
            with open(process.stdout.fileno(), 'rb', closefd=False) as lines:
                while True:
                    line = lines.readline(4096)
                    word, _, rest = line.rstrip(b'\n').partition(b' ')
                    if word == b'PAM_PROMPT_ECHO_OFF' and not asked:
                        asked = True
                        process.stdin.write(password.encode() + b'\n')
                    elif word in (b'PAM_ERROR_MSG', b'PAM_TEXT_INFO'):
                        say(rest.decode(errors='replace'))
                    elif line == b'SUCCESS\n':
                        return 'success'
                    elif line == b'FAILURE\n':
                        return 'failure'
                    else:
                        log('the helper ended without an answer' if not line else
                            'the helper said something unexpected')
                        return 'error'
        finally:
            self.end()

    def end(self):
        process = self.process
        try:
            process.stdin.close()
        except OSError:
            pass
        try:
            process.wait(timeout=2)
        except subprocess.TimeoutExpired:
            self.kill()
            try:
                process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                log('the helper does not end')
        process.stdout.close()

    def kill(self):
        try:
            self.process.kill()
        except OSError:
            pass  # It runs as root; its closed stdin ends it.

    def stop(self):
        """From another thread: end the attempt."""
        with self.lock:
            self.stopped = True
            if self.process and self.process.poll() is None:
                self.kill()


# The keyboard, the pointer and the end ------------------------------

class Prompt:
    """The prompt's state. The window passes on what happens, redraws when
    `version` or `caret` changed, and ends once `answer` is set."""

    def __init__(self, request, layout=None, helper=(HELPER,), clock=time.monotonic):
        self.request, self.layout = request, layout or Layout()
        self.helper_command, self.clock = list(helper), clock
        self.user = 0
        self.password = ''
        self.error = ''
        self.said = ''              # what PAM says during an attempt
        self.attempts = 0
        self.checking = None        # the Helper of the attempt that runs
        self.ready = False          # it holds the keyboard and the pointer
        self.hover = self.pressed = None
        self.caret = True
        self.version = 0
        self.answer = None          # 'ok', 'cancel' or 'failed'
        self.idle_at = clock() + IDLE
        self.grab_by = None
        self.blink_at = None
        self.results = queue.SimpleQueue()
        self.fd, self.wake = os.pipe()  # readable when an attempt has news

    @property
    def name(self):
        return self.request.users[self.user]

    def changed(self):
        self.version += 1

    def end(self, answer):
        if self.answer is None:
            self.answer = answer
        if self.checking:
            self.checking.stop()
        self.password = ''

    # The window -----------------------------------------------------

    def shown(self):
        """The window is there; from now on it has GRAB_LIMIT s to grab."""
        self.grab_by = self.clock() + GRAB_LIMIT

    def grabbed(self):
        self.ready, self.grab_by, self.caret = True, None, True
        self.changed()

    def stop(self):
        """SIGTERM, the end of stdin, another size of the screen or a lock screen."""
        self.end('cancel')

    def timeout(self):
        """The seconds until tick() has something to do."""
        times = [t for t in (self.idle_at, self.grab_by, self.blink_at) if t is not None]
        return max(0, min(times) - self.clock())

    def tick(self):
        now = self.clock()
        if now >= self.idle_at:
            self.end('cancel')
        elif self.grab_by is not None and now >= self.grab_by:
            log(f'no keyboard and pointer after {GRAB_LIMIT} s')
            self.end('failed')
        if not (self.ready and not self.checking):
            self.blink_at = None
        elif self.blink_at is None:
            self.blink_at = now + CARET_BLINK / 1000
        elif now >= self.blink_at:
            self.blink_at = now + CARET_BLINK / 1000
            self.caret = not self.caret

    # Input ----------------------------------------------------------

    def select(self, index):
        index %= len(self.request.users)
        if index != self.user:
            self.user, self.password, self.error = index, '', ''
            self.changed()

    def key(self, name, character):
        """A key by its X keysym name, with the character it types ('' for none)."""
        self.idle_at = self.clock() + IDLE
        if name == 'Escape':
            self.end('cancel')
        if self.answer or self.checking or not self.ready:
            return
        if name in ('Return', 'KP_Enter', 'ISO_Enter'):
            self.submit()
        elif name in ('Up', 'Down'):
            self.select(min(max(self.user + (1 if name == 'Down' else -1), 0), len(self.request.users) - 1))
        elif name == 'BackSpace':
            self.password = self.password[:-1]
            self.changed()
        elif character and character.isprintable() and len(self.password) < LONGEST:
            self.password += character
            self.error = ''
            self.changed()
        self.caret, self.blink_at = True, None

    def motion(self, x, y):
        """The pointer is at X, Y from the dialog's corner."""
        target = self.layout.target(x, y)
        if target != self.hover:
            self.hover = target
            self.changed()

    def press(self, x, y):
        self.idle_at = self.clock() + IDLE
        self.motion(x, y)
        self.pressed = self.hover
        self.changed()

    def release(self, x, y):
        """A click where the button also went down."""
        self.motion(x, y)
        pressed, self.pressed = self.pressed, None
        self.changed()
        if self.answer or pressed is None or pressed != self.hover:
            return
        if pressed in ('cancel', 'close'):
            self.end('cancel')
        elif self.ready and not self.checking:
            if pressed == 'ok':
                self.submit()
            else:
                self.select(self.user + 1)

    # Checking -------------------------------------------------------

    def submit(self):
        if not self.password or self.checking:
            return
        self.error = self.said = ''
        helper = self.checking = Helper(self.helper_command, self.name)
        threading.Thread(target=self.attempt, args=(helper, self.request.cookie, self.password), daemon=True).start()
        self.changed()

    def attempt(self, helper, cookie, password):
        """In its own thread."""
        def news(kind, text=''):
            self.results.put((helper, kind, text))
            os.write(self.wake, b'.')
        try:
            result = helper.check(cookie, password, lambda text: news('said', text))
        except BaseException as e:  # Only its kind: its text might quote the password.
            log(f'cannot ask the helper ({type(e).__name__})')
            result = 'error'
        news(result)

    def read(self):
        """Take what the attempts have to say; call when `fd` is readable."""
        os.read(self.fd, 256)
        while not self.results.empty():
            helper, kind, text = self.results.get()
            if helper is not self.checking or self.answer:
                continue
            if kind == 'said':
                self.said = self.error = plain(text, NOTE)
            elif kind == 'success':
                self.checking = None
                self.end('ok')
            elif kind == 'failure':
                self.checking = None
                self.attempts += 1
                if self.attempts >= ATTEMPTS:
                    self.end('failed')
                self.password, self.error, self.caret, self.blink_at = '', self.said or word(WRONG), True, None
            else:
                self.checking = None
                self.end('failed')
            self.changed()
