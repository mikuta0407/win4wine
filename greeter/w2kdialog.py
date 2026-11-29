"""Draw Windows 2000's logon screen (msgina's dialogs) with cairo and Pango.

The dialogs come from Windows 2000's msgina.dll at run time: their templates
(the controls' text and places, in the chosen language), the banner bitmaps
msgina paints over them and the strings it sets at run time. They are drawn
as Windows 2000 draws them with its classic look (no visual style, the
"Windows Standard" colors, the template's own font), over the winlogon
desktop's colour.

The layout follows msgina's own runtime arrangement, measured on a genuine
Windows 2000 (1920x1080, 96 DPI; see login-ref/ in the working tree):

- The dialog base units of the templates' font are the ones this project
  measured for MS UI Gothic 9pt, (7, 12) (greeter/welcome.py's BASE_UNITS);
  English templates name MS Shell Dlg 8pt, (6, 13).
- Each dialog carries a banner band: the logon and welcome dialogs get
  bitmap 107 (413x88), a tagline and the 413x5 strip (bitmap 103) stretched
  across the client
  width, 93 px in all; the Shut Down dialog gets bitmap 101 (413x72) and
  the strip, 77 px in all. The band's background is white, as is the whole
  client of the welcome dialog.
- The welcome dialog's controls sit below its band at their template
  places, with the run-time adjustments msgina makes: the keyboard icon
  stands in the first icon static's place, the smart-card static beside
  it is not shown (it appears only with a reader present), and the
  "Press C-A-D Message" static is a placeholder msgina fills with
  string 1810 and places beside the icon. The tagline under the banner
  uses Tahoma with the formatting from the local string resource.
- The logon dialog starts folded: user name and password only, with the
  Cancel button disabled. "Options" grows it by the dial-up row (a
  stand-alone machine shows no domain row) and the Shut Down button.
  The fields start under the band; the button row is anchored to the
  dialog's right edge, the visible buttons taking the row's places.
- The Shut Down dialog's controls sit below its band at their template
  places, its Help button is not shown (it belongs to the in-session
  form of the dialog), its buttons keep the template row's right edge,
  and its caption carries the close button the genuine dialog has.

Two things of the genuine dialogs are not drawn, and are not hidden: the
Shut Down dialog's Help button is absent rather than inert (above), and
the logon dialog's legal-notice area stays empty: no legal notice is
configured for a Linux logon.
"""
import os
from pathlib import Path
import time

import cairo
import gi
gi.require_version('Pango', '1.0')
gi.require_version('PangoCairo', '1.0')
from gi.repository import Pango, PangoCairo

from xpres import Resources
from welcome import Bitmap, fontconfig
from w2kconfig import tagline_runs

CONFIG = Path('/etc/win4wine/win2k-greeter.json')
REQUIRED = ('system32/msgina.dll', 'fonts/tahoma.ttf', 'fonts/tahomabd.ttf')
LANGUAGES = {'en': 0x409, 'ja': 0x411}

# The classic colors of the "Windows Standard" scheme, which Windows 2000
# shares with ReactOS's defaults (win32ss/gdi/ntgdi/stockobj.c).
FACE, HIGHLIGHT, SHADOW, DARK = (212, 208, 200), (255, 255, 255), (128, 128, 128), (64, 64, 64)
WINDOW, TEXT, GRAY = (255, 255, 255), (0, 0, 0), (128, 128, 128)
CAPTION, CAPTION_END, CAPTION_TEXT = (10, 36, 106), (166, 202, 240), (255, 255, 255)
SELECTION = (10, 36, 106)
LINK = (0, 0, 255)
CAPTION_HEIGHT, FRAME = 18, 3   # SM_CYCAPTION, SM_CXDLGFRAME (classic)

# The dialog base units of the templates' fonts, measured (greeter/welcome.py).
BASE_UNITS = {('MS UI Gothic', 9): (7, 12), ('MS Shell Dlg', 8): (6, 13)}

# The genuine Windows 2000 msgina's own resource numbers, read from its
# file (extract/win2k.py): the welcome dialog 1400, the logon dialog 1500,
# the shut down dialog 2200, the status dialog 2450.
IDD_WELCOME, IDD_LOGON, IDD_SHUTDOWN, IDD_STATUS = 1400, 1500, 2200, 2450
IDC_USERNAME, IDC_PASSWORD, IDC_DOMAIN, IDC_SHUTDOWN = 1502, 1503, 1504, 1501
IDC_DIALUP = 1505
IDC_OPTIONS = 1514
IDC_SESSION = 9003
IDC_ACTION, IDC_DESCRIPTION = 2201, 2202
IDC_STATUS_TEXT = 2451
IDC_PROMPT = 9002          # the additional-authentication dialog's edit (H56; internal)
IDS_SHUTDOWN, IDS_RESTART, IDS_SLEEP, IDS_HIBERNATE = 8000, 8002, 8004, 8008
IDS_SHUTDOWN_DESC, IDS_RESTART_DESC, IDS_SLEEP_DESC, IDS_HIBERNATE_DESC = 8001, 8003, 8005, 8009
IDS_LOGONTITLE, IDS_WRONG = 1501, 1505
IDS_SHUTTING_DOWN = 1684
IDS_TAGLINE = 8100
IDS_CAD, IDS_OPTIONS_MORE, IDS_OPTIONS_LESS = 1810, 1800, 1801
IDI_KEYBOARD, IDI_SHUTDOWN = 109, 22
# The banners msgina paints itself, above the dialogs' fields; they are
# not controls of the templates. 107 (413x88) for the logon family, 101
# (413x72) for Shut Down, and the strip 103 (413x5) under both.
IDB_LOGON, IDB_SHUTDOWN, IDB_STRIP = 107, 101, 103
BAND_LOGON, BAND_SHUTDOWN = 93, 77    # banner + strip, at 96 DPI
# The winlogon desktop's colour: the logon screen's background on Windows
# 2000, the "Windows Standard" scheme's Background.
DESKTOP = (58, 110, 165)


def setup(cache, config_path=CONFIG):
    """The configuration and Assets, with fontconfig pointed at the shell's fonts."""
    import json
    config = json.loads(config_path.read_text())
    root = Path(config['assets'])
    lang = config.get('lang', 'en')
    required = REQUIRED + (('fonts/msgothic.ttc',) if lang == 'ja' else ())
    missing = [name for name in required if not (root / name).is_file()]
    if missing:
        raise FileNotFoundError('missing ' + ', '.join(missing))
    os.environ['FONTCONFIG_FILE'] = str(fontconfig(root / 'fonts', Path(cache), english=lang == 'en'))
    return config, Assets(root, lang, config.get('tagline'))


def muldiv(a, b, c):
    """MulDiv: a * b / c rounded half away from zero (dialog units to pixels)."""
    return (a * b + c // 2) // c


def dialog_origin(width, height, dialog_width, dialog_height):
    """Place a winlogon dialog one third down the available vertical space."""
    return (width - dialog_width) // 2, max(0, (height - dialog_height) // 3)


def rgb(cr, color):
    cr.set_source_rgb(*(c / 255 for c in color))


def fill(cr, color, x, y, w, h):
    rgb(cr, color)
    cr.rectangle(x, y, w, h)
    cr.fill()


def edge(cr, x, y, w, h, outer, inner):
    """A classic two-line 3D border; OUTER and INNER are (top-left, bottom-right) colors."""
    for (light, dark), inset in ((outer, 0), (inner, 1)):
        fill(cr, light, x + inset, y + inset, w - 2 * inset - 1, 1)
        fill(cr, light, x + inset, y + inset, 1, h - 2 * inset - 1)
        fill(cr, dark, x + inset, y + h - inset - 1, w - 2 * inset, 1)
        fill(cr, dark, x + w - inset - 1, y + inset, 1, h - 2 * inset)


RAISED = ((HIGHLIGHT, DARK), (FACE, SHADOW))        # buttons
FRAMED = ((FACE, DARK), (HIGHLIGHT, SHADOW))        # window frames
SUNKEN = ((SHADOW, HIGHLIGHT), (DARK, FACE))        # edits, combo boxes
PUSHED = ((DARK, HIGHLIGHT), (SHADOW, FACE))


def focus_rect(cr, x, y, w, h):
    """DrawFocusRect: a dotted rectangle, every other pixel."""
    rgb(cr, TEXT)
    for i in range(w):
        if i % 2 == 0:
            cr.rectangle(x + i, y, 1, 1)
            cr.rectangle(x + i, y + h - 1, 1, 1)
    for j in range(h):
        if j % 2 == 0:
            cr.rectangle(x, y + j, 1, 1)
            cr.rectangle(x + w - 1, y + j, 1, 1)
    cr.fill()


def icon_image(resources, number, size=32):
    """The largest-colour image of ICON group NUMBER at SIZE, as a Bitmap, or None.

    msgina's icons are 8-bit at best, so the XOR mask's palette image and
    the AND mask are combined into a 32-bit DIB (the old code accepted only
    ready-made 32-bit images and drew no icon at all)."""
    import struct
    group = resources.find(14, number)
    if group is None:
        return None
    count = struct.unpack_from('<H', group, 4)[0]
    entries = []
    for i in range(count):
        width, height, _, _, _, bits, _, ident = struct.unpack_from('<BBBBHHIH', group, 6 + 14 * i)
        entries.append((width or 256, bits, ident))
    # The requested size if the group has it, else the closest size (an
    # icon static's rectangle is not the icon's size; asking for the
    # rectangle's width found no image and drew nothing).
    width = min((w for w, _, _ in entries), key=lambda w: (abs(w - size), w < size))
    best = None
    for w, bits, ident in entries:
        if w == width and (best is None or bits > best[0]):
            best = (bits, ident)
    if best is None:
        return None
    data = resources.find(3, best[1])
    if data is None or data[:4] == b'\x89PNG':
        return None
    header, width, height, _, bits = struct.unpack_from('<IiiHH', data)
    height //= 2
    colors = struct.unpack_from('<I', data, 32)[0] or (1 << bits if bits <= 8 else 0)
    palette = [struct.unpack_from('<BBBB', data, header + 4 * i) for i in range(colors)]
    stride = (width * bits + 31) // 32 * 4
    xor = header + 4 * colors
    mask = xor + stride * height
    mask_stride = (width + 31) // 32 * 4
    dib = bytearray(struct.pack('<IiiHHIIiiII', 40, width, height, 1, 32, 0, 4 * width * height, 0, 0, 0, 0))
    for y in range(height):            # the DIB's rows are bottom-up, as stored
        line = data[xor + y * stride:xor + (y + 1) * stride]
        for x in range(width):
            if bits == 32:
                b, g, r, a = line[4 * x:4 * x + 4]
            else:
                index = line[x] if bits == 8 else (line[x // 2] >> (4 if x % 2 == 0 else 0)) & 0xf
                b, g, r, _ = palette[index]
                a = 0 if data[mask + y * mask_stride + x // 8] & (0x80 >> (x % 8)) else 255
            dib += bytes((b, g, r, a))
    return Bitmap(bytes(dib), alpha=True)


def resource_string(resources, number, language):
    import struct
    block = resources.find(6, number // 16 + 1, language)
    if block is None:
        return ''
    position = 0
    for _ in range(number % 16):
        position += 2 + 2 * struct.unpack_from('<H', block, position)[0]
    length = struct.unpack_from('<H', block, position)[0]
    return block[position + 2:position + 2 + 2 * length].decode('utf-16-le')


class Assets:
    """Windows 2000's files that the logon screen reads (greeter/install.sh copies them)."""

    def __init__(self, root, lang, tagline=None):
        self.root = Path(root)
        self.language = LANGUAGES.get(lang, 0x409)
        self.msgina = Resources(self.root / 'system32/msgina.dll')
        self.tagline = tagline_runs(tagline, self.string(IDS_TAGLINE))
        self.banners = {n: Bitmap(self.msgina.bitmap(n)) for n in (IDB_LOGON, IDB_SHUTDOWN, IDB_STRIP)}
        self._icons = {}
        # winlogon.exe's strings are the status dialog's lines; the session's
        # splash reads them. The greeter itself does not need the file.
        winlogon = self.root / 'system32/winlogon.exe'
        self.winlogon = Resources(winlogon) if winlogon.is_file() else None

    def icon(self, number, size=32):
        if (number, size) not in self._icons:
            self._icons[(number, size)] = icon_image(self.msgina, number, size)
        return self._icons[(number, size)]

    def dialog(self, number):
        return self.msgina.dialog(number, self.language)

    def string(self, number):
        return resource_string(self.msgina, number, self.language)

    def winlogon_string(self, number):
        return resource_string(self.winlogon, number, self.language)


class Control:
    def __init__(self, kind, text, ident, rect, style):
        self.kind, self.text, self.ident, self.rect, self.style = kind, text, ident, rect, style
        self.disabled = False
        self.wrap = False


class PromptFlow:
    """The state of one authentication conversation (H56).

    PAM may ask more than the first password: a visible question, a
    second secret (a new password and its confirmation when the old
    one has expired), an OTP. The old greeter answered the first
    SECRET with the logon password and cancelled the whole
    authentication on any other prompt. This flow keeps the prompts
    in arrival order and presents them one at a time: the FIRST
    secret of the conversation is the logon password itself and is
    answered from the logon dialog; every later prompt is shown to
    the user and answered exactly once, by them. Nothing here decides
    from a prompt's wording what the prompt "must be"."""

    def __init__(self):
        self.pending = []
        self.current = None          # (text, secret) being presented
        self.password_used = False

    def reset(self):
        self.__init__()

    def offer(self, text, secret):
        """Take a prompt into the conversation, in arrival order:
        'present' when it becomes the current one, 'queued' when it
        waits behind it. Identical texts are separate prompts -- a
        confirmation repeats the new-password prompt's wording, and
        each one is answered once, in turn. Nothing is deduplicated
        and nothing is answered out of order."""
        if self.current is None:
            self.current = (text, secret)
            return 'present'
        self.pending.append((text, secret))
        return 'queued'

    def advance(self):
        """What happens with the current prompt: ('password',) when it
        is the conversation's first secret -- it is answered with the
        logon password and consumed; ('present', current) when the
        user must answer it; (None,) when nothing is pending. The
        first secret is answered only when it reaches the head of
        the conversation, never ahead of a question still waiting."""
        if self.current is None:
            return (None,)
        text, secret = self.current
        if secret and not self.password_used:
            self.password_used = True
            self.current = self.pending.pop(0) if self.pending else None
            return ('password',)
        return ('present', self.current)

    def answered(self):
        """The current prompt was answered; the next becomes current."""
        self.current = self.pending.pop(0) if self.pending else None
        return self.current


class Screen:
    """The logon screen's state; render() draws it."""

    def __init__(self, assets, user='', domain=''):
        self.assets = assets
        self.page = 'welcome'          # welcome, logon, shutdown
        self.user, self.password, self.domain = user, '', domain
        self.focus = IDC_PASSWORD if user else IDC_USERNAME
        self.caret_visible = True      # the blink state; the caret's place is edit_pos
        # H54: per-field caret position and selection anchor, as character
        # indexes into the field's real text (the password field's mask is
        # one '*' per character, so the same indexes address the mask).
        self.edit_pos = {IDC_USERNAME: len(user), IDC_PASSWORD: 0}
        self.edit_anchor = dict(self.edit_pos)
        self.edit_scroll = {IDC_USERNAME: 0, IDC_PASSWORD: 0}   # horizontal scroll, px
        self.pressed = None
        self.session_choice = None
        self.message = None            # (title, text) of a message box over the logon dialog
        self.message_pressed = False   # a press began on its OK button (H53)
        self.message_hover = False     # the pointer is currently over that button
        self.actions = [(IDS_SHUTDOWN, IDS_SHUTDOWN_DESC), (IDS_RESTART, IDS_RESTART_DESC)]
        self.action = 0
        # H55: the Shut Down combo's drop-down state. `action` stays the
        # committed value while the list is open; the highlight is the
        # candidate, committed only by a click on an item or Enter.
        self.combo_open = False
        self.combo_highlight = 0
        self.combo_press = None        # what a press in the open list began on
        # H56: an additional authentication prompt being presented over
        # the logon dialog: {'text': str, 'secret': bool} or None. Its
        # answer is edited through the H54 machinery under IDC_PROMPT.
        self.prompt = None
        self.prompt_value = ''
        self.prompt_pressed = None     # 'ok' / 'cancel' a press began on
        self.notices = []              # INFO/ERROR texts of the conversation (H56)
        self.expanded = False          # the logon dialog's Options state
        self.dialup = False            # the dial-up check box of the expanded logon dialog
        self.authenticating = False
        face = assets.dialog(IDD_LOGON)['font']
        ja = face and face[0] == 'MS UI Gothic' and self.assets.language == LANGUAGES['ja']
        self.family = 'MS UI Gothic' if ja else 'Tahoma'
        self.px = round((face[1] if face else 8) * 96 / 72)
        self.base = self.base_units(face)

    # Text -----------------------------------------------------------

    def layout(self, cr, text, bold=False, family=None, px=None):
        layout = PangoCairo.create_layout(cr)
        options = cairo.FontOptions()
        options.set_antialias(cairo.ANTIALIAS_NONE)
        options.set_hint_style(cairo.HINT_STYLE_FULL)
        PangoCairo.context_set_font_options(layout.get_context(), options)
        font = Pango.FontDescription(family or self.family)
        font.set_absolute_size((px or self.px) * Pango.SCALE)
        if bold:
            font.set_weight(Pango.Weight.BOLD)
        layout.set_font_description(font)
        mnemonic = None
        if '&' in text:
            plain, i = '', 0
            while i < len(text):
                if text[i] == '&' and i + 1 < len(text):
                    if text[i + 1] != '&' and mnemonic is None:
                        mnemonic = len(plain.encode())
                    i += 1
                plain += text[i]
                i += 1
            text = plain
        layout.set_text(text, -1)
        if mnemonic is not None:
            attributes = Pango.AttrList()
            underline = Pango.attr_underline_new(Pango.Underline.SINGLE)
            raw = text.encode()
            end = mnemonic + 1
            while end < len(raw) and (raw[end] & 0xc0) == 0x80:
                end += 1
            underline.start_index, underline.end_index = mnemonic, end
            attributes.insert(underline)
            layout.set_attributes(attributes)
        return layout

    def base_units(self, face=None):
        """The dialog base units of the templates' font, in pixels.

        The known fonts take their measured units (greeter/welcome.py);
        anything else falls back to the font's own metrics, as before."""
        if face and (face[0], face[1]) in BASE_UNITS:
            bx, by = BASE_UNITS[(face[0], face[1])]
            scale = self.px / (face[1] * 96 / 72)
            return round(bx * scale), round(by * scale)
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, 8, 8)
        layout = self.layout(cairo.Context(surface), 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz')
        width = layout.get_pixel_extents()[1].width
        return (width // 26 + 1) // 2, self.text_height()

    def text_height(self):
        """tmHeight of the dialog font: its usWinAscent + usWinDescent at its pixel size."""
        import struct
        path = self.assets.root / 'fonts' / ('msgothic.ttc' if self.family == 'MS UI Gothic' else 'tahoma.ttf')
        data = path.read_bytes()
        base = struct.unpack_from('>I', data, 12)[0] if data[:4] == b'ttcf' else 0
        tables = {data[base + 12 + 16 * i:base + 16 + 16 * i]:
                  struct.unpack_from('>I', data, base + 20 + 16 * i)[0]
                  for i in range(struct.unpack_from('>H', data, base + 4)[0])}
        units = struct.unpack_from('>H', data, tables[b'head'] + 18)[0]
        ascent, descent = struct.unpack_from('>HH', data, tables[b'OS/2'] + 74)
        return round(ascent * self.px / units) + round(descent * self.px / units)

    def text(self, cr, text, x, y, color=TEXT, bold=False, width=None, height=None, align='left', wrap=False,
             family=None, px=None):
        layout = self.layout(cr, text, bold, family, px)
        if wrap and width:
            layout.set_width(width * Pango.SCALE)
            layout.set_wrap(Pango.WrapMode.WORD_CHAR)
        extent = layout.get_pixel_extents()[1]
        if align == 'center' and width is not None:
            x += (width - extent.width) // 2
        if height is not None and not wrap:
            y += (height - extent.height) // 2
        rgb(cr, color)
        cr.move_to(x, y)
        PangoCairo.show_layout(cr, layout)
        return extent.width

    # Layout ---------------------------------------------------------

    def du(self, x, y, w, h, dy=0):
        """A template rectangle in client pixels, shifted down by DY."""
        bx, by = self.base
        return (muldiv(x, bx, 4), dy + muldiv(y, by, 8), muldiv(w, bx, 4), muldiv(h, by, 8))

    def band(self, page=None):
        """The height of the page's banner band, in client pixels."""
        s = self.base[1] / 12
        if (page or self.page) in ('welcome', 'logon'):
            return round(BAND_LOGON * s)
        if (page or self.page) in ('shutdown', 'security'):
            return round(BAND_SHUTDOWN * s)
        return 0

    def page_layout(self):
        """(client width, client height, band, [Control]) of the current page,
        the controls' rectangles in client pixels at their runtime places."""
        if self.page == 'welcome':
            return self.welcome_layout()
        if self.page == 'logon':
            return self.logon_layout()
        return self.shutdown_layout()

    def welcome_layout(self):
        """The measured runtime layout (module note): the keyboard icon
        where the template's first icon static sits, the smart-card
        static not shown (msgina shows it only with a reader present),
        and the "Press C-A-D" line set by msgina beside the icon."""
        template = self.assets.dialog(IDD_WELCOME)
        band = self.band()
        bx, by = self.base
        s = by / 12
        client_w = muldiv(template['size'][0], bx, 4)
        controls = []
        for kind, text, ident, x, y, w, h, style in template['controls']:
            ident &= 0xffff
            if ident == 2407:
                continue          # the smart-card reader graphic
            c = Control(kind.lower(), text, ident, self.du(x, y, w, h, band), style)
            if ident == 2408:
                # The keyboard icon, at its 32-pixel size in the first
                # static's place (the smart-card static's place is empty).
                c.text = IDI_KEYBOARD
                c.rect = (round(12 * s), band + muldiv(7, by, 8), round(32 * s), round(32 * s))
            elif ident == 2409:   # a placeholder; msgina sets string 1810 at run time
                c.text = self.assets.string(IDS_CAD)
                # Placed beside the icon, centred on it (its ink sits 20
                # below the band, not at the template static's top).
                c.rect = (round(59 * s), band + round(20 * s),
                          client_w - round(71 * s), round(30 * s))
            elif y == 34:         # the note under the text
                c.wrap = True
            controls.append(c)
        return (client_w, band + muldiv(template['size'][1], by, 8), band, controls)

    def logon_layout(self):
        """The measured runtime layout (module note): the fields under the
        band, the dial-up row only when expanded, the button row anchored
        to the right edge, Cancel disabled."""
        template = self.assets.dialog(IDD_LOGON)
        raw = {c[2] & 0xffff: c for c in template['controls']}
        bx, by = self.base
        s = by / 12
        band = self.band()
        client_w = muldiv(template['size'][0], bx, 4)
        session_choice = self.session_choice if self.expanded else None
        client_h = round((219 if self.expanded else 196) * s) + (round(27 * s) if session_choice else 0)

        def rect(x, y, w, h):
            return (round(x * s), round(y * s), round(w * s), round(h * s))

        def add(ident, kind, where):
            entry = raw.get(ident)
            c = Control(kind, entry[1] if entry else '', ident, where, entry[7] if entry else 0)
            controls.append(c)
            return c

        controls = []
        # The labels' ink centres on the field row beside them (their
        # measured ink is 109..119 against the field's 106..124); their
        # rectangles sit two pixels below the fields' tops, four pixels
        # below their previous placement.
        add(1506, 'static', rect(12, 108, 105, 16))          # ユーザー名 label
        add(IDC_USERNAME, 'edit', rect(123, 106, 284, 18))
        add(1507, 'static', rect(12, 133, 105, 16))          # パスワード label
        add(IDC_PASSWORD, 'edit', rect(123, 131, 284, 18))
        if self.expanded:
            add(IDC_DIALUP, 'checkbox', rect(98, 156, 340, 18))
        if session_choice:
            label = 'セッション' if self.assets.language == LANGUAGES['ja'] else 'Session'
            control = add(IDC_SESSION, 'button', (round(12 * s), round(181 * s),
                                                  client_w - round(24 * s), round(20 * s)))
            control.text = f'{label}  {session_choice}  ▾'
        # The button row: the visible buttons take the template row's
        # rightmost slots (their right edges at the slots' right edges),
        # each at its own template width, at the measured depth.
        slots = [(37, 54), (95, 56), (155, 56), (215, 56)]   # OK, Cancel, Shut Down, Options (DU)
        wanted = [1, 2] + ([IDC_SHUTDOWN] if self.expanded else []) + [IDC_OPTIONS]
        height = muldiv(14, by, 8)
        y = client_h - round(32 * s)
        for ident, (sx, sw) in zip(wanted, slots[-len(wanted):]):
            entry = raw.get(ident)
            w = muldiv(entry[5] if entry else sw, bx, 4)
            c = add(ident, 'button', (muldiv(sx + sw, bx, 4) - w, y, w, height))
            if ident == IDC_OPTIONS:
                c.text = self.assets.string(IDS_OPTIONS_LESS if self.expanded else IDS_OPTIONS_MORE)
            if ident == 2:
                c.disabled = True
        if self.authenticating:
            for control in controls:
                control.disabled = True
        return client_w, client_h, band, controls

    def shutdown_layout(self):
        template = self.assets.dialog(IDD_SHUTDOWN)
        band = self.band()
        bx, by = self.base
        controls, buttons = [], []
        for kind, text, ident, x, y, w, h, style in template['controls']:
            ident &= 0xffff
            if ident == 9:
                continue          # Help: not in the logon form of the dialog
            c = Control(kind.lower(), text, ident, self.du(x, y, w, h, band), style)
            if ident == IDC_DESCRIPTION:
                c.wrap = True
            (buttons if c.kind == 'button' else controls).append(c)
        # The visible buttons take the template row's rightmost slots, as
        # in the logon dialog (their measured places are one pixel right
        # of the plain template mapping).
        slots = [(109, 50), (163, 50), (217, 50)]            # OK, Cancel, Help (DU)
        for c, (sx, sw) in zip(buttons, slots[-len(buttons):]):
            right = muldiv(sx + sw, bx, 4) + 1
            c.rect = (right - c.rect[2], c.rect[1], c.rect[2], c.rect[3])
        controls += buttons
        return (muldiv(template['size'][0], bx, 4),
                band + muldiv(template['size'][1], by, 8), band, controls)

    def geometry(self, width, height):
        """The dialog's outer rectangle and client origin on the winlogon desktop."""
        client_w, client_h, _, _ = self.page_layout()
        outer_w, outer_h = client_w + 2 * FRAME, client_h + 2 * FRAME + CAPTION_HEIGHT + 1
        x, y = dialog_origin(width, height, outer_w, outer_h)
        caption = self.assets.dialog(self.dialog_number())['caption']
        return (x, y, outer_w, outer_h), (x + FRAME, y + FRAME + CAPTION_HEIGHT + 1), caption

    def dialog_number(self):
        return {'welcome': IDD_WELCOME, 'logon': IDD_LOGON, 'shutdown': IDD_SHUTDOWN}[self.page]

    def hit(self, width, height, px, py):
        """The id of the enabled control at the point, or None."""
        _, (cx, cy), _ = self.geometry(width, height)
        _, _, _, controls = self.page_layout()
        for c in controls:
            if c.disabled:
                continue
            x, y, w, h = c.rect
            if c.kind == 'combobox':
                h = self.base[1] + 8   # the selection field, not the list's height in the template
            if c.kind in ('edit', 'button', 'combobox', 'checkbox') and \
                    cx + x <= px < cx + x + w and cy + y <= py < cy + y + h:
                return c.ident
        return None

    def tab_order(self):
        _, _, _, controls = self.page_layout()
        return [c.ident for c in controls
                if c.kind in ('edit', 'combobox', 'button', 'checkbox') and not c.disabled]

    # Editing (H54) --------------------------------------------------
    # The genuine edit control keeps a caret position and a selection
    # anchor per field; the old greeter kept neither and could only
    # append at the end and delete the last character. All operations
    # are character indexes into the real text; the password mask is
    # '*' * len(text), so widths are always measured on the displayed
    # string, never on the real password (Astra's instruction, verified
    # against the drawing code: the mask is what is laid out).

    def edit_value(self, ident):
        if ident == IDC_USERNAME:
            return self.user
        if ident == IDC_PROMPT:
            return self.prompt_value
        return self.password

    def set_edit_value(self, ident, value):
        if ident == IDC_USERNAME:
            self.user = value
        elif ident == IDC_PROMPT:
            self.prompt_value = value
        else:
            self.password = value
        self.clamp_edit(ident)

    def clamp_edit(self, ident):
        n = len(self.edit_value(ident))
        self.edit_pos[ident] = max(0, min(n, self.edit_pos.get(ident, n)))
        self.edit_anchor[ident] = max(0, min(n, self.edit_anchor.get(ident, self.edit_pos[ident])))

    def selection(self, ident):
        self.clamp_edit(ident)
        a, b = self.edit_anchor[ident], self.edit_pos[ident]
        return (a, b) if a <= b else (b, a)

    def move_caret(self, ident, pos, extend=False):
        self.clamp_edit(ident)
        n = len(self.edit_value(ident))
        pos = max(0, min(n, pos))
        if not extend:
            self.edit_anchor[ident] = pos
        self.edit_pos[ident] = pos
        self.caret_visible = True

    def delete_selection(self, ident):
        lo, hi = self.selection(ident)
        if lo == hi:
            return False
        value = self.edit_value(ident)
        self.set_edit_value(ident, value[:lo] + value[hi:])
        self.edit_pos[ident] = self.edit_anchor[ident] = lo
        return True

    def insert_edit(self, ident, character):
        self.delete_selection(ident)
        value = self.edit_value(ident)
        if len(value) >= 127:
            return
        pos = self.edit_pos[ident]
        self.set_edit_value(ident, value[:pos] + character + value[pos:])
        self.edit_pos[ident] = self.edit_anchor[ident] = pos + 1
        self.caret_visible = True

    def edit_key(self, ident, key, shift=False, ctrl=False):
        """One key in an edit field. Returns True when the key was an
        editing key (so the caller does not also treat it as text)."""
        value = self.edit_value(ident)
        pos = self.edit_pos[ident]
        lo, hi = self.selection(ident)
        if ctrl and key.lower() == 'a':
            self.edit_anchor[ident] = 0
            self.edit_pos[ident] = len(value)
            self.caret_visible = True
        elif key in ('Left', 'KP_Left'):
            if shift:
                self.move_caret(ident, pos - 1, extend=True)
            elif lo != hi:
                self.move_caret(ident, lo)
            else:
                self.move_caret(ident, pos - 1)
        elif key in ('Right', 'KP_Right'):
            if shift:
                self.move_caret(ident, pos + 1, extend=True)
            elif lo != hi:
                self.move_caret(ident, hi)
            else:
                self.move_caret(ident, pos + 1)
        elif key in ('Home', 'KP_Home'):
            self.move_caret(ident, 0, extend=shift)
        elif key in ('End', 'KP_End'):
            self.move_caret(ident, len(value), extend=shift)
        elif key == 'BackSpace':
            if not self.delete_selection(ident) and pos > 0:
                self.set_edit_value(ident, value[:pos - 1] + value[pos:])
                self.edit_pos[ident] = self.edit_anchor[ident] = pos - 1
            self.caret_visible = True
        elif key in ('Delete', 'KP_Delete'):
            if not self.delete_selection(ident) and pos < len(value):
                self.set_edit_value(ident, value[:pos] + value[pos + 1:])
                self.edit_pos[ident] = self.edit_anchor[ident] = pos
            self.caret_visible = True
        else:
            return False
        return True

    def displayed(self, ident):
        """The string the field shows: the user name, the prompt's own
        text or its mask, or the password mask."""
        if ident == IDC_USERNAME:
            return self.user
        if ident == IDC_PROMPT:
            return '*' * len(self.prompt_value) if self.prompt and self.prompt['secret'] \
                else self.prompt_value
        return '*' * len(self.password)

    def caret_index_at(self, cr, ident, rel_x):
        """The caret index nearest REL_X (px from the field's text origin,
        scroll included), measured on the displayed string's prefixes."""
        disp = self.displayed(ident)
        rel_x += self.edit_scroll.get(ident, 0)
        best, best_d = 0, None
        for i in range(len(disp) + 1):
            w = self.layout(cr, disp[:i]).get_pixel_extents()[1].width if i else 0
            d = abs(rel_x - w)
            if best_d is None or d < best_d:
                best, best_d = i, d
        return best

    def place_caret(self, width, height, ident, px, py, extend=False):
        """Move IDENT's caret to the click at (PX, PY); False if the point
        is not in that field. Uses the same layout as hit() and drawing."""
        _, (cx, cy), _ = self.geometry(width, height)
        _, _, _, controls = self.page_layout()
        for c in controls:
            if c.ident != ident or c.kind != 'edit':
                continue
            x, y, w, h = c.rect
            if not (cx + x <= px < cx + x + w and cy + y <= py < cy + y + h):
                return False
            probe = cairo.ImageSurface(cairo.FORMAT_RGB24, 1, 1)
            index = self.caret_index_at(cairo.Context(probe), ident, px - (cx + x + 4))
            self.move_caret(ident, index, extend=extend)
            return True
        return False

    # The Shut Down combo's drop-down (H55) ---------------------------
    # The list's geometry comes from one place, shared by the drawing
    # and the hit-test, as with the message box (H53). The item height
    # is the field's height (the font's logical height plus the same
    # padding); the genuine list's geometry has not been measured on
    # the reference guest yet, so no pixel match is claimed for it.

    def combo_field(self):
        """The combo's field rectangle and item height, in client pixels."""
        _, _, _, controls = self.page_layout()
        for c in controls:
            if c.kind == 'combobox':
                return c.rect, self.base[1] + 8
        return None, self.base[1] + 8

    def combo_list_rect(self):
        """The open list's rectangle in client pixels, or None."""
        (x, y, w, _), item_h = self.combo_field()
        if x is None:
            return None
        return (x, y + item_h, w, item_h * len(self.actions)), item_h

    def combo_target(self, width, height, px, py):
        """What a point hits on the shutdown page, drop-down first:
        ('item', i), ('field',), ('list',) inside the list's frame but
        not on an item, or None. Client geometry via geometry()."""
        _, (cx, cy), _ = self.geometry(width, height)
        (fx, fy, fw, _), item_h = self.combo_field()
        if fx is None:
            return None
        if self.combo_open:
            (lx, ly, lw, lh), _ = self.combo_list_rect()
            if cx + lx <= px < cx + lx + lw and cy + ly <= py < cy + ly + lh:
                i = (py - cy - ly) // item_h
                return ('item', i) if 0 <= i < len(self.actions) else ('list',)
        if cx + fx <= px < cx + fx + fw and cy + fy <= py < cy + fy + item_h:
            return ('field',)
        return None

    def open_combo(self):
        self.combo_open = True
        self.combo_highlight = self.action
        self.combo_press = None

    def close_combo(self, commit=None):
        if commit is not None:
            self.action = commit
        self.combo_open = False
        self.combo_press = None

    # Drawing --------------------------------------------------------

    def render(self, width, height):
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, width, height)
        cr = cairo.Context(surface)
        fill(cr, DESKTOP, 0, 0, width, height)
        if self.page:
            self.draw_dialog(cr, width, height)
        if self.notices:
            # The conversation's INFO/ERROR messages stay readable at
            # the screen's foot; they never answer a prompt and are
            # not overwritten by later ones (the latest is shown, the
            # rest are counted). Under the modal boxes, above the page.
            label = self.notices[-1]
            if len(self.notices) > 1:
                label = f'{label}  （ほか {len(self.notices) - 1} 件の通知）'
            strip_h = self.base[1] + 14
            fill(cr, FACE, 0, height - strip_h, width, strip_h)
            edge(cr, 0, height - strip_h, width, 1, *RAISED)
            self.text(cr, label, 8, height - strip_h + 2, width=width - 16)
        if self.message:
            self.draw_message(cr, width, height)
        if self.prompt:
            self.draw_prompt(cr, width, height)
        surface.flush()
        return surface

    def wallpaper(self, cr, width, height):
        """The winlogon desktop: a solid colour, Windows 2000's Background."""
        fill(cr, DESKTOP, 0, 0, width, height)

    def window(self, cr, x, y, w, h, caption, close=False):
        """A classic dialog window with a raised frame and active caption."""
        fill(cr, FACE, x, y, w, h)
        edge(cr, x, y, w, h, *FRAMED)
        width = w - 2 * FRAME
        # The reference caption increments each channel in truncated 16.16
        # steps. Cairo's linear gradient rounds the resulting channels.
        step = tuple(((end - start) << 16) // width for start, end in zip(CAPTION, CAPTION_END))
        for i in range(width):
            color = tuple(start + ((increment * i) >> 16) for start, increment in zip(CAPTION, step))
            fill(cr, color, x + FRAME + i, y + FRAME, 1, CAPTION_HEIGHT)
        self.text(cr, caption, x + FRAME + 2, y + FRAME, CAPTION_TEXT,
                  bold=self.family != 'MS UI Gothic', height=CAPTION_HEIGHT)
        if close:
            bx, by, bw, bh = x + w - FRAME - 18, y + FRAME + 2, 16, 14
            fill(cr, FACE, bx, by, bw, bh)
            edge(cr, bx, by, bw, bh, *RAISED)
            rgb(cr, TEXT)
            for i in range(7):
                for dx, dy in ((i, i), (i, 6 - i)):
                    cr.rectangle(bx + 4 + dx, by + 3 + dy, 1, 1)
            cr.fill()

    def draw_band(self, cr, cx, cy, client_w, page=None):
        """The banner msgina paints over the dialog: white band, banner
        bitmap at its left, the tagline on the logon family, the strip
        stretched across the bottom of the band."""
        page = page or self.page
        band = self.band(page)
        if not band:
            return
        s = self.base[1] / 12
        fill(cr, WINDOW, cx, cy, client_w, band)
        logon = page in ('welcome', 'logon')
        banner = self.assets.banners[IDB_LOGON if logon else IDB_SHUTDOWN]
        cr.set_source_surface(banner.surface, cx, cy)
        cr.paint()
        if logon:
            self.draw_tagline(cr, cx, cy, client_w, s)
        strip = self.assets.banners[IDB_STRIP]
        cr.save()
        cr.translate(cx, cy + band - round(5 * s))
        cr.scale(client_w / strip.width, round(5 * s) / strip.height)
        cr.set_source_surface(strip.surface, 0, 0)
        cr.get_source().set_filter(cairo.FILTER_NEAREST)
        cr.paint()
        cr.restore()

    def draw_tagline(self, cr, cx, cy, width, scale):
        left = round(187 * scale)
        if width <= left or not self.assets.tagline:
            return
        layout = self.layout(cr, '', family='Tahoma', px=round(12 * scale))
        layout.set_text(''.join(text for text, _, _ in self.assets.tagline), -1)
        layout.set_width((width - left) * Pango.SCALE)
        layout.set_ellipsize(Pango.EllipsizeMode.END)
        attributes = Pango.AttrList()
        start = 0
        for text, bold, italic in self.assets.tagline:
            end = start + len(text.encode('utf-8'))
            if bold:
                weight = Pango.attr_weight_new(Pango.Weight.BOLD)
                weight.start_index, weight.end_index = start, end
                attributes.insert(weight)
            if italic:
                style = Pango.attr_style_new(Pango.Style.ITALIC)
                style.start_index, style.end_index = start, end
                attributes.insert(style)
            start = end
        layout.set_attributes(attributes)
        rgb(cr, TEXT)
        cr.move_to(cx + left, cy + round(67 * scale))
        PangoCairo.show_layout(cr, layout)

    def draw_dialog(self, cr, width, height):
        (x, y, w, h), (cx, cy), caption = self.geometry(width, height)
        client_w, _, _, controls = self.page_layout()
        self.window(cr, x, y, w, h, caption, close=self.page == 'shutdown')
        if self.page == 'welcome':
            client_h = self.page_layout()[1]
            fill(cr, WINDOW, cx, cy, client_w, client_h)
        self.draw_band(cr, cx, cy, client_w)
        for c in controls:
            px, py, pw, ph = c.rect
            px += cx
            py += cy
            if c.ident == 2400:
                continue  # The legal-notice area: none is configured (see the module note).
            if c.kind == 'link window':
                label = c.text.replace('<A>', '').replace('</A>', '') if isinstance(c.text, str) else ''
                s = self.base[1] / 12
                tw = self.layout(cr, label.strip()).get_pixel_extents()[1].width
                self.text(cr, label, px + round(2 * s), py, LINK, width=pw)
                # The welcome dialog's only focusable control: it holds the
                # focus, and the dotted rectangle hugs the link's text.
                focus_rect(cr, px, py, tw, round(12 * s))
            elif c.kind == 'static' and isinstance(c.text, int):
                icon = self.assets.icon(c.text, 32)
                if icon:
                    cr.set_source_surface(icon.surface, px, py)
                    cr.paint()
            elif c.kind == 'static':
                text = c.text
                if c.ident == IDC_DESCRIPTION:
                    # While the drop-down is open the description
                    # follows the highlight, so the user judges the
                    # item being chosen; the committed value (and its
                    # description) returns when the list closes. The
                    # genuine list's behaviour here is unmeasured.
                    shown = self.combo_highlight if self.combo_open else self.action
                    text = self.assets.string(self.actions[shown][1])
                if c.wrap:
                    # A wrapped static's ink starts at its rectangle's top;
                    # Pango's layout would put it two pixels lower.
                    py -= round(2 * self.base[1] / 12)
                else:
                    # A single-line static's ink sits one pixel lower in
                    # Pango than in GDI at the same origin (measured on the
                    # Shut Down label and the welcome dialog's line).
                    py -= round(self.base[1] / 12)
                if c.disabled:
                    self.text(cr, text, px + 1, py + 1, HIGHLIGHT, width=pw, wrap=c.wrap)
                self.text(cr, text, px, py, SHADOW if c.disabled else TEXT, width=pw, wrap=c.wrap)
            elif c.kind == 'checkbox':
                box = round(13 * self.base[1] / 12)
                byy = py + (ph - box) // 2
                fill(cr, WINDOW, px, byy, box, box)
                edge(cr, px, byy, box, box, *SUNKEN)
                if self.dialup:
                    rgb(cr, TEXT)
                    for i in range(7):
                        cr.rectangle(px + 3 + i, byy + 5 + (i if i < 4 else 6 - i), 1, 1)
                        cr.rectangle(px + 3 + i, byy + 4 + (i if i < 4 else 6 - i), 1, 1)
                    cr.fill()
                tx = px + box + round(2 * self.base[1] / 12)
                self.text(cr, c.text, tx, py - round(self.base[1] / 12),
                          SHADOW if c.disabled else TEXT, width=px + pw - tx, height=ph)
                if not c.disabled and self.focus == c.ident and not self.message and not self.prompt:
                    layout = self.layout(cr, c.text)
                    tw = layout.get_pixel_extents()[1].width
                    focus_rect(cr, tx - 2, py + 1, tw + 4, ph - 2)
            elif c.kind == 'edit':
                fill(cr, WINDOW, px, py, pw, ph)
                edge(cr, px, py, pw, ph, *SUNKEN)
                value = self.displayed(c.ident)
                # A single-line edit's text starts below its 2-pixel border;
                # its measured ink top is the border's inner edge (the
                # field's "Administrator" against the genuine dialog).
                # H54: the caret sits at edit_pos (not always the end), a
                # selection is painted in the selection colours, and the
                # text scrolls horizontally so the caret stays visible.
                # Widths are measured on the displayed string (the mask
                # for the password field).
                focused = not c.disabled and self.focus == c.ident and not self.message and not self.prompt
                lo, hi = self.selection(c.ident) if focused else (0, 0)
                pos = self.edit_pos[c.ident]

                def width_of(text):
                    return self.layout(cr, text).get_pixel_extents()[1].width if text else 0

                inner = pw - 8
                caret_x = width_of(value[:pos])
                scroll = self.edit_scroll.get(c.ident, 0)
                if caret_x - scroll > inner:
                    scroll = caret_x - inner
                if caret_x - scroll < 0:
                    scroll = caret_x
                if width_of(value) <= inner:
                    scroll = 0
                self.edit_scroll[c.ident] = scroll
                cr.save()
                cr.rectangle(px + 2, py + 2, pw - 4, ph - 4)
                cr.clip()
                tx = px + 4 - scroll
                if focused and lo < hi:
                    sx = tx + width_of(value[:lo])
                    fill(cr, SELECTION, sx, py + 2, width_of(value[lo:hi]), self.base[1])
                    x1 = tx + self.text(cr, value[:lo], tx, py + 2) if lo else tx
                    x2 = x1 + self.text(cr, value[lo:hi], x1, py + 2, HIGHLIGHT)
                    if hi < len(value):
                        self.text(cr, value[hi:], x2, py + 2)
                elif value:
                    self.text(cr, value, tx, py + 2)
                if focused and self.caret_visible:
                    fill(cr, TEXT, tx + caret_x, py + 2, 1, self.base[1])
                cr.restore()
            elif c.kind == 'combobox':
                ph = self.base[1] + 8   # the selection field's height
                fill(cr, WINDOW, px, py, pw, ph)
                edge(cr, px, py, pw, ph, *SUNKEN)
                arrow = ph - 4
                bx = px + pw - 2 - arrow
                fill(cr, FACE, bx, py + 2, arrow, arrow)
                edge(cr, bx, py + 2, arrow, arrow, *RAISED)
                rgb(cr, TEXT)
                ax, ay = bx + arrow // 2, py + 2 + arrow // 2 + 2
                for i in range(4):
                    cr.rectangle(ax - 3 + i, ay - 2 + i, 7 - 2 * i, 1)
                cr.fill()
                value = self.domain if c.ident == IDC_DOMAIN else self.assets.string(self.actions[self.action][0])
                field_w = pw - arrow - 6
                if self.focus == c.ident and not self.message and not self.prompt:
                    fill(cr, SELECTION, px + 3, py + 3, field_w, ph - 6)
                    self.text(cr, value, px + 4, py, HIGHLIGHT, height=ph)
                    focus_rect(cr, px + 3, py + 3, field_w, ph - 6)
                else:
                    self.text(cr, value, px + 4, py, height=ph)
            elif c.kind == 'groupbox':
                edge(cr, px, py + 5, pw, ph - 5, (SHADOW, HIGHLIGHT), (HIGHLIGHT, SHADOW))
                label_width = self.layout(cr, c.text).get_pixel_extents()[1].width
                fill(cr, FACE, px + 6, py, label_width + 5, 12)
                self.text(cr, c.text, px + 9, py - 2, width=pw - 10)
            elif c.kind == 'button':
                default = c.style & 1   # BS_DEFPUSHBUTTON
                pressed = self.pressed == c.ident
                fill(cr, FACE, px, py, pw, ph)
                if default or self.focus == c.ident:
                    rgb(cr, TEXT)
                    cr.rectangle(px + 0.5, py + 0.5, pw - 1, ph - 1)
                    cr.set_line_width(1)
                    cr.stroke()
                    edge(cr, px + 1, py + 1, pw - 2, ph - 2, *(PUSHED if pressed else RAISED))
                else:
                    edge(cr, px, py, pw, ph, *(PUSHED if pressed else RAISED))
                shift = 1 if pressed else 0
                # Button captions' ink sits one pixel lower in Pango than
                # in GDI when centred the same way (the OK button, measured).
                up = round(self.base[1] / 12)
                if c.disabled:
                    self.text(cr, c.text, px + shift + 1, py + shift + 1 - up, HIGHLIGHT, width=pw, height=ph, align='center')
                    self.text(cr, c.text, px + shift, py + shift - up, GRAY, width=pw, height=ph, align='center')
                else:
                    self.text(cr, c.text, px + shift, py + shift - up, width=pw, height=ph, align='center')
                if self.focus == c.ident and not self.message and not self.prompt:
                    focus_rect(cr, px + 4, py + 4, pw - 8, ph - 8)
        if self.page == 'shutdown' and self.combo_open:
            # The drop-down list, drawn after (above) every other
            # control of the page (H55).
            (lx, ly, lw, lh), item_h = self.combo_list_rect()
            lx, ly = lx + cx, ly + cy
            fill(cr, WINDOW, lx, ly, lw, lh)
            edge(cr, lx, ly, lw, lh, *SUNKEN)
            for i, (name, _) in enumerate(self.actions):
                ry = ly + i * item_h
                label = self.assets.string(name)
                if i == self.combo_highlight:
                    fill(cr, SELECTION, lx + 2, ry + 2, lw - 4, item_h - 4)
                    self.text(cr, label, lx + 4, ry, HIGHLIGHT, height=item_h)
                else:
                    self.text(cr, label, lx + 4, ry, height=item_h)

    def message_box(self, cr, width, height):
        """The message box's geometry: (x, y, w, h) of the frame and
        (ox, oy) of its 75x23 OK button. draw_message paints it and
        the greeter hit-tests the button against it (H53)."""
        title, text = self.message
        bx, by = self.base
        w = 70 * bx
        probe = self.layout(cr, text)
        probe.set_width((w - 24) * Pango.SCALE)
        probe.set_wrap(Pango.WrapMode.WORD_CHAR)
        text_h = probe.get_pixel_extents()[1].height
        h = 2 * FRAME + CAPTION_HEIGHT + 1 + 12 + text_h + 14 + 23 + 12
        x, y = (width - w) // 2, (height - h) // 2
        top = y + FRAME + CAPTION_HEIGHT + 1 + 12
        return x, y, w, h, x + (w - 75) // 2, top + text_h + 14

    def message_ok_hit(self, width, height, px, py):
        """Whether the point is on the message box's OK button."""
        probe = cairo.ImageSurface(cairo.FORMAT_RGB24, 1, 1)
        x, y, w, h, ox, oy = self.message_box(cairo.Context(probe),
                                              width, height)
        return ox <= px < ox + 75 and oy <= py < oy + 23

    def draw_message(self, cr, width, height):
        """A message box (MB_ICONERROR style without the icon) over the logon dialog."""
        title, text = self.message
        x, y, w, h, ox, oy = self.message_box(cr, width, height)
        self.window(cr, x, y, w, h, title)
        top = y + FRAME + CAPTION_HEIGHT + 1 + 12
        self.text(cr, text, x + 12, top, width=w - 24, wrap=True)
        button_w, button_h = 75, 23
        fill(cr, FACE, ox, oy, button_w, button_h)
        rgb(cr, TEXT)
        cr.rectangle(ox + 0.5, oy + 0.5, button_w - 1, button_h - 1)
        cr.set_line_width(1)
        cr.stroke()
        if self.message_pressed and self.message_hover:
            edge(cr, ox + 1, oy + 1, button_w - 2, button_h - 2, *SUNKEN)
            self.text(cr, 'OK', ox + 1, oy + 1, width=button_w, height=button_h, align='center')
        else:
            edge(cr, ox + 1, oy + 1, button_w - 2, button_h - 2, *RAISED)
            self.text(cr, 'OK', ox, oy, width=button_w, height=button_h, align='center')
        focus_rect(cr, ox + 4, oy + 4, button_w - 8, button_h - 8)

    # The additional-prompt dialog (H56) ------------------------------
    # A functional dialog in the same visual language (the message
    # box's frame and buttons, an edit field built like the logon
    # page's); it is not a copy of a genuine msgina dialog and no
    # pixel match is claimed for it. Its geometry comes from one
    # place, shared by the drawing and the hit-test (H53's rule).

    def prompt_box(self, cr, width, height):
        """(x, y, w, h, edit rect, OK rect, Cancel rect), all absolute."""
        bx, _ = self.base
        w = 70 * bx
        probe = self.layout(cr, self.prompt['text'])
        probe.set_width((w - 24) * Pango.SCALE)
        probe.set_wrap(Pango.WrapMode.WORD_CHAR)
        text_h = probe.get_pixel_extents()[1].height
        edit_h = self.base[1] + 8
        h = 2 * FRAME + CAPTION_HEIGHT + 1 + 12 + text_h + 10 + edit_h + 12 + 23 + 12
        x, y = (width - w) // 2, (height - h) // 2
        top = y + FRAME + CAPTION_HEIGHT + 1 + 12
        edit = (x + 12, top + text_h + 10, w - 24, edit_h)
        by = edit[1] + edit_h + 12
        ok = (x + (w - 158) // 2, by, 75, 23)
        cancel = (ok[0] + 83, by, 75, 23)
        return x, y, w, h, edit, ok, cancel

    def prompt_target(self, width, height, px, py):
        """'ok', 'cancel', 'edit' or None for a point, while a prompt
        is presented."""
        if not self.prompt:
            return None
        probe = cairo.ImageSurface(cairo.FORMAT_RGB24, 1, 1)
        _, _, _, _, edit, ok, cancel = self.prompt_box(cairo.Context(probe),
                                                       width, height)
        for name, (rx, ry, rw, rh) in (('ok', ok), ('cancel', cancel), ('edit', edit)):
            if rx <= px < rx + rw and ry <= py < ry + rh:
                return name
        return None

    def prompt_caret_at(self, width, height, px):
        """The caret index for a click in the prompt's edit field,
        measured on the displayed (possibly masked) string."""
        probe = cairo.ImageSurface(cairo.FORMAT_RGB24, 1, 1)
        cr = cairo.Context(probe)
        _, _, _, _, (ex, _, _, _), _, _ = self.prompt_box(cr, width, height)
        value = self.displayed(IDC_PROMPT)
        scroll = self.edit_scroll.get(IDC_PROMPT, 0)
        rel = px - (ex + 4) + scroll
        best, best_d = 0, None
        for i in range(len(value) + 1):
            d = abs(self.layout(cr, value[:i]).get_pixel_extents()[1].width - rel)
            if best_d is None or d < best_d:
                best, best_d = i, d
        return best

    def draw_prompt(self, cr, width, height):
        x, y, w, h, edit, ok, cancel = self.prompt_box(cr, width, height)
        self.window(cr, x, y, w, h, self.assets.string(IDS_LOGONTITLE))
        top = y + FRAME + CAPTION_HEIGHT + 1 + 12
        self.text(cr, self.prompt['text'], x + 12, top, width=w - 24, wrap=True)
        ex, ey, ew, eh = edit
        fill(cr, WINDOW, ex, ey, ew, eh)
        edge(cr, ex, ey, ew, eh, *SUNKEN)
        value = self.displayed(IDC_PROMPT)
        self.clamp_edit(IDC_PROMPT)
        pos = self.edit_pos[IDC_PROMPT]

        def width_of(t):
            return self.layout(cr, t).get_pixel_extents()[1].width
        caret_x = width_of(value[:pos])
        inner = ew - 8
        scroll = self.edit_scroll.get(IDC_PROMPT, 0)
        scroll = max(0, min(scroll, max(0, width_of(value) - inner)))
        if caret_x - scroll > inner:
            scroll = caret_x - inner
        if caret_x - scroll < 0:
            scroll = caret_x
        if width_of(value) <= inner:
            scroll = 0
        self.edit_scroll[IDC_PROMPT] = scroll
        lo, hi = self.selection(IDC_PROMPT)
        cr.save()
        cr.rectangle(ex + 2, ey + 2, ew - 4, eh - 4)
        cr.clip()
        tx = ex + 4 - scroll
        if lo < hi:
            sx = tx + width_of(value[:lo])
            fill(cr, SELECTION, sx, ey + 2, width_of(value[lo:hi]), self.base[1])
            x1 = tx + self.text(cr, value[:lo], tx, ey + 2) if lo else tx
            x2 = x1 + self.text(cr, value[lo:hi], x1, ey + 2, HIGHLIGHT)
            if hi < len(value):
                self.text(cr, value[hi:], x2, ey + 2)
        elif value:
            self.text(cr, value, tx, ey + 2)
        if self.caret_visible:
            fill(cr, TEXT, tx + caret_x, ey + 2, 1, self.base[1])
        cr.restore()
        for (bx, by, bw, bh), label, name in ((ok, 'OK', 'ok'), (cancel, 'キャンセル', 'cancel')):
            pressed = self.prompt_pressed == name
            fill(cr, FACE, bx, by, bw, bh)
            if name == 'ok':
                rgb(cr, TEXT)
                cr.rectangle(bx + 0.5, by + 0.5, bw - 1, bh - 1)
                cr.set_line_width(1)
                cr.stroke()
                edge(cr, bx + 1, by + 1, bw - 2, bh - 2, *(PUSHED if pressed else RAISED))
            else:
                edge(cr, bx, by, bw, bh, *(PUSHED if pressed else RAISED))
            shift = 1 if pressed else 0
            self.text(cr, label, bx + shift, by + shift, width=bw, height=bh, align='center')
            if name == 'ok':
                focus_rect(cr, bx + 4, by + 4, bw - 8, bh - 8)

    def background(self, width, height):
        """The winlogon desktop's colour, left on the root window while the session starts."""
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, width, height)
        self.wallpaper(cairo.Context(surface), width, height)
        surface.flush()
        return surface


STATUS_FRAME_MS = 30
STATUS_STEP = 5


def shutdown_text(assets):
    return assets.winlogon_string(IDS_SHUTTING_DOWN) or 'Shutting down…'


def status_surface(screen, text):
    """Render the msgina status dialog with its banner and status line."""
    assets = screen.assets
    template = assets.dialog(IDD_STATUS)
    bx, by = screen.base
    client_w = muldiv(template['size'][0], bx, 4)
    client_h = muldiv(template['size'][1], by, 8)
    band = screen.band('shutdown')
    outer_w = client_w + 2 * FRAME
    outer_h = client_h + band + 2 * FRAME + CAPTION_HEIGHT + 1
    surface = cairo.ImageSurface(cairo.FORMAT_RGB24, outer_w, outer_h)
    cr = cairo.Context(surface)
    screen.window(cr, 0, 0, outer_w, outer_h, template['caption'])
    client_y = FRAME + CAPTION_HEIGHT + 1
    # Status and shutdown use the same short banner without the tagline.
    screen.draw_band(cr, FRAME, client_y, client_w, 'shutdown')
    for _, _, ident, x, y, *_ in template['controls']:
        if (ident & 0xffff) == IDC_STATUS_TEXT:
            screen.text(cr, text, FRAME + muldiv(x, bx, 4),
                        client_y + band + muldiv(y, by, 8))
    surface.flush()
    return surface


def status_strip(screen, dialog):
    """Extract the moving strip and its vertical offset inside the status dialog."""
    height = round(5 * screen.base[1] / 12)
    top = FRAME + CAPTION_HEIGHT + 1 + screen.band('shutdown') - height
    strip = cairo.ImageSurface(cairo.FORMAT_RGB24, dialog.get_width() - 2 * FRAME, height)
    cr = cairo.Context(strip)
    cr.set_source_surface(dialog, -FRAME, -top)
    cr.paint()
    return strip, top


class StatusScreen:
    def __init__(self, screen, text, width, height, rectangles=None):
        self.base = screen.background(width, height)
        dialog = status_surface(screen, text)
        cr = cairo.Context(self.base)
        origins = []
        for left, top, w, h in rectangles or [(0, 0, width, height)]:
            x, y = dialog_origin(w, h, dialog.get_width(), dialog.get_height())
            origins.append((left + x, top + y))
        for x, y in reversed(origins):
            cr.set_source_surface(dialog, x, y)
            cr.paint()
        self.base.flush()
        self.strip, strip_top = status_strip(screen, dialog)
        self.rects = [(x + FRAME, y + strip_top, self.strip.get_width(), self.strip.get_height())
                      for x, y in origins]
        self.rect = self.rects[0]
        self.started = time.monotonic_ns()

    def phase(self, *, handoff=False):
        clock = time.clock_gettime_ns(time.CLOCK_BOOTTIME) if handoff else time.monotonic_ns() - self.started
        return (clock // (STATUS_FRAME_MS * 1_000_000)) * STATUS_STEP % self.rect[2]

    def draw_wave(self, cr, x, y, phase):
        _, _, width, height = self.rect
        cr.set_source_surface(self.strip, x + phase, y)
        cr.get_source().set_extend(cairo.EXTEND_REPEAT)
        cr.rectangle(x, y, width, height)
        cr.fill()
