#!/usr/bin/env python3
"""The permission prompt apart from its window (greeter/permission.py): the
faded screen, the layout, what is drawn of polkit's texts, the keyboard and the
pointer, every way an attempt with the helper ends, and that the password goes
nowhere but into the helper's stdin, with a made-up helper. No X.

    tests/permission_prompt.py [ASSETS]     extract.py's output, .local/assets
                                            by default; without it the drawing
                                            is skipped

ROS_ASSETS and W7_ASSETS name extract/reactos.py's and extract/win7.py's
output for the ReactOS and Windows 7 dialogs (.local/assets-reactos and
.local/assets-win7 by default).
"""
from contextlib import redirect_stderr, redirect_stdout
import io
import json
import os
from pathlib import Path
import random
import select
import sys
import tempfile
import threading
import time
import unittest
import warnings

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'greeter'))

import cairo  # noqa: E402
import permission  # noqa: E402
import welcome  # noqa: E402

ASSETS = Path(sys.argv.pop(1) if len(sys.argv) > 1 and not sys.argv[1].startswith('-') else ROOT / '.local/assets')
PASSWORD, WRONG = 'Find-me-42', 'Find-me-wrong-43'
COOKIE = '7-c00k1e'

# A stand-in for polkit-agent-helper-1: MODE says what it does. It notes its
# arguments, its environment and its cookie, never what it reads after that.
HELPER = r'''
import json, os, sys, time
mode, record, user = sys.argv[1:4]
cookie = sys.stdin.readline().rstrip('\n')
with open(record, 'a') as f:
    f.write(json.dumps({'argv': sys.argv, 'env': dict(os.environ), 'pid': os.getpid(), 'cookie': cookie,
                        'user': user}) + '\n')
def say(line):
    print(line, flush=True)
def password():
    say('PAM_PROMPT_ECHO_OFF Password: ')
    return sys.stdin.readline().rstrip('\n')
if mode == 'noisy':
    sys.stderr.write('noise\n' * 300000)
    sys.stderr.flush()
    mode = 'pam'
if mode == 'pam':
    say('SUCCESS' if password() == 'Find-me-42' else 'FAILURE')
elif mode == 'locked':
    password()
    say('PAM_ERROR_MSG The account is\x1b[31m locked.')
    say('FAILURE')
elif mode == 'info':
    say('PAM_TEXT_INFO Touch the reader')
    time.sleep(60)
elif mode == 'visible':
    say('PAM_PROMPT_ECHO_ON Name: ')
    time.sleep(60)
elif mode == 'twice':
    password()
    say('PAM_PROMPT_ECHO_OFF New password: ')
    if sys.stdin.readline():
        open(record + '.twice', 'w').close()
elif mode == 'garbage':
    say('WELCOME')
    time.sleep(60)
elif mode == 'unfinished':
    password()
    sys.stdout.write('SUCCESS')
elif mode == 'hang':
    password()
    time.sleep(60)
elif mode == 'deaf':
    pass  # ends before anything
'''


def request(users=('anna', 'ben'), **changes):
    data = {'cookie': COOKIE, 'message': 'Authentication is required to start ‘bluetooth.service’.',
            'action': 'Manage system services or other units', 'program': 'systemctl',
            'users': [{'uid': 1000 + i, 'name': name, 'fullname': ''} for i, name in enumerate(users)]}
    data.update(changes)
    return permission.Request(json.dumps(data).encode() + b'\n')


class Clock:
    def __init__(self):
        self.now = 1000.0

    def __call__(self):
        return self.now


class Fade(unittest.TestCase):
    def test_close_to_the_welcome_screens(self):
        random.seed(17)
        height = 41
        for width in (1024, 1023, 1022, 1021):
            with self.subTest(width=width):
                data = bytearray(random.randbytes(4 * width * height))
                data[:4 * width] = bytes(4 * width)             # black
                data[4 * width:8 * width] = b'\xff' * (4 * width)  # white
                faded = permission.fade(bytes(data), width, height)
                self.assertEqual(len(faded), len(data))
                worst = 0
                for i in range(0, len(data), 4):
                    r, g, b = welcome.dim((data[i + 2], data[i + 1], data[i]))
                    worst = max(worst, abs(faded[i + 2] - r), abs(faded[i + 1] - g), abs(faded[i] - b))
                self.assertLessEqual(worst, 2)

    def test_size(self):
        with self.assertRaises(ValueError):
            permission.fade(bytes(40), 4, 4)


class Texts(unittest.TestCase):
    def test_plain(self):
        self.assertEqual(permission.plain('<b>&amp;</b>', 99), '<b>&amp;</b>')
        self.assertEqual(permission.plain('one\r\ntwo\tthree four\x00\x1b five', 99), 'one two three four five')
        for character in '‪‫‬‭‮⁦⁧⁨⁩‎‏؜​\ud800':
            self.assertEqual(permission.plain(f'a{character}b', 99), 'ab', hex(ord(character)))
        self.assertEqual(permission.plain('Grüße, 日本', 99), 'Grüße, 日本')
        self.assertEqual(permission.plain('x' * 500, 10), 'x' * 9 + '…')
        self.assertEqual(permission.plain('x' * 10, 10), 'x' * 10)

    def test_request(self):
        r = request(message='a\n' * 5000, program='', action='b' * 900)
        self.assertLessEqual(len(r.message), permission.MESSAGE)
        self.assertEqual(len(r.action), permission.ACTION)
        self.assertEqual((r.cookie, r.users, r.program), (COOKIE, ['anna', 'ben'], ''))
        for changes in ({'cookie': ''}, {'cookie': 'a\nb'}, {'cookie': 5}, {'users': []},
                        {'users': [{'name': '-x'}]}, {'users': [{'name': 'a\nb'}]}, {'users': [{'name': ''}]}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                request(**changes)


class Layout(unittest.TestCase):
    def test_fits_the_screen(self):
        for dpi in (96, 120):
            layout = permission.Layout(dpi)
            x, y = layout.origin(1024, 600)
            self.assertGreaterEqual(min(x, y), 0)
            self.assertLessEqual(x + layout.width, 1024)
            self.assertLessEqual(y + layout.height, 600)
            for name, (left, top, width, height) in layout.rects.items():
                self.assertTrue(0 <= left and left + width <= layout.width and
                                0 <= top and top + height <= layout.height, name)
            names = ('icon', 'heading', 'message', 'program', 'action', 'user', 'password', 'error', 'ok')
            for above, below in zip(names[1:], names[2:]):
                self.assertLessEqual(layout.rects[above][1] + layout.rects[above][3], layout.rects[below][1] + 1,
                                     f'{above} over {below} at {dpi}')

    def test_targets(self):
        layout = permission.Layout(120)
        for name in ('ok', 'cancel', 'user'):
            x, y, w, h = layout.rects[name]
            self.assertEqual((layout.target(x, y), layout.target(x + w - 1, y + h - 1)), (name, name))
            self.assertIsNone(layout.target(x, y - 1))
        self.assertIsNone(layout.target(0, 0))


MESSAGES = {'short': 'Authentication is required.',
            'long': 'Authentication is required to do a thing. ' * 12,
            'one word': 'W' * 500,
            'hostile': '<b>&</b> <span size="90000">big</span>\r\nline\n‮gnp.exe⁦\x07' + 'Äǵ́́́́ ' * 60}


@unittest.skipUnless((ASSETS / permission.CREDUI).is_file() and (ASSETS / permission.THEME).is_file(),
                     f'no XP files in {ASSETS}')
class Drawing(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        warnings.simplefilter('ignore', ResourceWarning)  # xpres.py reads files in one line
        cls.cache = tempfile.TemporaryDirectory()
        welcome.use_fonts(ASSETS, cls.cache.name)

    @classmethod
    def tearDownClass(cls):
        cls.cache.cleanup()

    def draw(self, dialog, prompt):
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, dialog.layout.width, dialog.layout.height)
        dialog.draw(cairo.Context(surface), prompt)
        surface.flush()
        return bytes(surface.get_data())

    def test_texts_stay_in_their_places(self):
        """Whatever polkit's texts are, only their own rectangles differ."""
        for dpi in (96, 120):
            dialog = permission.Dialog(ASSETS, dpi)
            width = dialog.layout.width
            empty = self.draw(dialog, permission.Prompt(request(message='', action='', program=''), dialog.layout))
            for what, text in MESSAGES.items():
                prompt = permission.Prompt(request(message=text, action=text, program=text), dialog.layout)
                drawn = self.draw(dialog, prompt)
                allowed = [dialog.layout.rects[n] for n in ('message', 'action', 'program')]
                outside = [(i % width, i // width) for i in range(len(drawn) // 4)
                           if drawn[4 * i:4 * i + 3] != empty[4 * i:4 * i + 3] and not any(
                               x <= i % width <= x + w and y - 1 <= i // width <= y + h + 1 for x, y, w, h in allowed)]
                self.assertEqual(outside[:5], [], f'{what} at {dpi} DPI')
                self.assertNotEqual(drawn, empty)

    def test_lines_and_markup(self):
        for dpi in (96, 120):
            dialog = permission.Dialog(ASSETS, dpi)
            cr = cairo.Context(cairo.ImageSurface(cairo.FORMAT_RGB24, 600, 600))
            for what, text in MESSAGES.items():
                text = permission.plain(text, permission.MESSAGE)
                layout = dialog.text(cr, text, dialog.layout.rects['message'], lines=3)
                self.assertEqual(layout.get_text(), text, 'as plain text')
                self.assertLessEqual(layout.get_line_count(), 3, what)
                width, height = layout.get_pixel_size()
                self.assertLessEqual(width, dialog.layout.rects['message'][2], what)
                if what != 'hostile':  # stacked accents make taller lines, which are clipped
                    self.assertLessEqual(height, dialog.layout.rects['message'][3], f'{what} at {dpi}')
                self.assertEqual(layout.is_ellipsized(), what != 'short', what)

    def test_states(self):
        dialog = permission.Dialog(ASSETS)
        prompt = permission.Prompt(request(), dialog.layout)
        pictures = {self.draw(dialog, prompt)}

        def new(what):
            picture = self.draw(dialog, prompt)
            self.assertNotIn(picture, pictures, what)
            pictures.add(picture)
        prompt.ready = True
        new('the caret')
        prompt.password = 'abc'
        new('dots')
        prompt.password = 'a' * 127
        new('many dots')
        prompt.error = permission.WRONG
        new('the error')
        for name in ('ok', 'cancel', 'user'):
            prompt.hover, prompt.pressed = name, None
            new(f'{name} hot')
            prompt.pressed = name
            new(f'{name} pressed')
        prompt.hover = prompt.pressed = None
        prompt.checking = object()
        new('checking')

    def test_pictures_as_welcome_reads_them(self):
        """luna.bitmap's quick way gives the same pixels as welcome.Bitmap."""
        import struct
        from luna import MAGENTA, Luna, bitmap
        from xpres import RT_BITMAP, Resources
        theme = Luna(ASSETS / permission.THEME)
        pictures = {'banner': (Resources(ASSETS / permission.CREDUI).find(RT_BITMAP, permission.BANNER), None)}
        for name in ('FRAMECAPTION', 'FRAMELEFT', 'FRAMERIGHT', 'FRAMEBOTTOM', 'BUTTON', 'COMBOBUTTON',
                     'COMBOBUTTONGLYPH'):
            data = theme.resources.find(RT_BITMAP, f'BLUE_{name}_BMP')
            pictures[name] = data, MAGENTA
        # Made up: every width's padding, top down, fewer colors, and the key color.
        random.seed(5)
        for width, height, colors in ((1, 3, 2), (2, 2, 256), (3, -4, 17), (5, 5, 0), (6, -1, 4), (7, 2, 3)):
            count = colors or 256
            palette = bytearray(random.randbytes(4 * count))
            palette[4:7] = bytes((255, 0, 255))
            pixels = b''.join(bytes(random.randrange(count) for _ in range(width)) + bytes(-width % 4)
                              for _ in range(abs(height)))
            header = struct.pack('<IiiHHIIiiII', 40, width, height, 1, 8, 0, len(pixels), 0, 0, colors, 0)
            pictures[f'{width}x{height}'] = header + bytes(palette) + pixels, MAGENTA
        for name, (data, key) in pictures.items():
            with self.subTest(name=name):
                alpha = data[14:16] == b' \x00'
                key = None if alpha else key
                quick, slow = bitmap(data, key=key, alpha=alpha), welcome.Bitmap(data, key=key, alpha=alpha)
                self.assertEqual((quick.width, quick.height), (slow.width, slow.height))
                self.assertEqual(bytes(quick.surface.get_data()), bytes(slow.surface.get_data()))

    def test_padlock(self):
        """XP's padlock, from shell32.dll, as a picture with see-through corners."""
        padlock = permission.icon(ASSETS, 32)
        self.assertIsNotNone(padlock)
        self.assertEqual((padlock.get_width(), padlock.get_height()), (32, 32))
        data = bytes(padlock.get_data())
        self.assertEqual(data[3], 0, 'the top left corner is see-through')
        self.assertTrue(any(data[i] == 255 for i in range(3, len(data), 4)), 'some pixels are solid')
        for dpi in (96, 144):
            self.assertIsNotNone(permission.Dialog(ASSETS, dpi).icon, f'{dpi} DPI')

    def test_missing_part(self):
        from luna import Luna
        theme = Luna(ASSETS / permission.THEME)
        for call in (lambda: theme.value('Window.Caption', 'NoSuchKey'),
                     lambda: theme.bitmap('NoSuchPart')):
            with self.assertRaisesRegex(KeyError, 'NoSuch'):
                call()
        theme.sections['window.caption']['imagefile'] = 'Blue\\nothing.bmp'
        with self.assertRaisesRegex(KeyError, 'BLUE_NOTHING_BMP'):
            theme.bitmap('Window.Caption')


ROS_ASSETS = Path(os.environ.get('ROS_ASSETS', ROOT / '.local/assets-reactos'))


@unittest.skipUnless((ROS_ASSETS / permission.ROS_CREDUI).is_file(), f'no ReactOS files in {ROS_ASSETS}')
class ClassicDrawing(unittest.TestCase):
    """The ReactOS shell's dialog (ClassicDialog), with extract/reactos.py's
    output in ROS_ASSETS (.local/assets-reactos by default)."""

    def draw(self, dialog, prompt):
        return Drawing.draw(self, dialog, prompt)

    def test_chosen_by_the_manifest(self):
        self.assertIsInstance(permission.dialog(ROS_ASSETS), permission.ClassicDialog)
        with tempfile.TemporaryDirectory() as other:
            (Path(other) / 'manifest.json').write_text('{"files": []}')
            with self.assertRaises(Exception):  # XP's dialog wants XP's files
                permission.dialog(other)

    def test_padlock_and_banner(self):
        for dpi in (96, 144):
            dialog = permission.ClassicDialog(ROS_ASSETS, dpi)
            self.assertIsNotNone(dialog.icon, f'{dpi} DPI')
            self.assertGreater(dialog.banner.width, 0)

    def test_texts_stay_in_their_places(self):
        for dpi in (96, 120):
            dialog = permission.ClassicDialog(ROS_ASSETS, dpi)
            width = dialog.layout.width
            empty = self.draw(dialog, permission.Prompt(request(message='', action='', program=''), dialog.layout))
            for what, text in MESSAGES.items():
                prompt = permission.Prompt(request(message=text, action=text, program=text), dialog.layout)
                drawn = self.draw(dialog, prompt)
                allowed = [dialog.layout.rects[n] for n in ('message', 'action', 'program')]
                outside = [(i % width, i // width) for i in range(len(drawn) // 4)
                           if drawn[4 * i:4 * i + 3] != empty[4 * i:4 * i + 3] and not any(
                               x <= i % width <= x + w and y - 1 <= i // width <= y + h + 1 for x, y, w, h in allowed)]
                self.assertEqual(outside[:5], [], f'{what} at {dpi} DPI')
                self.assertNotEqual(drawn, empty)

    def test_states(self):
        dialog = permission.ClassicDialog(ROS_ASSETS)
        prompt = permission.Prompt(request(), dialog.layout)
        pictures = {self.draw(dialog, prompt)}

        def new(what):
            picture = self.draw(dialog, prompt)
            self.assertNotIn(picture, pictures, what)
            pictures.add(picture)
        prompt.ready = True
        new('the caret')
        prompt.password = 'abc'
        new('dots')
        prompt.error = permission.WRONG
        new('the error')
        for name in ('ok', 'cancel', 'user'):
            prompt.hover, prompt.pressed = name, None
            prompt.pressed = name
            new(f'{name} pressed')
        prompt.hover = prompt.pressed = None
        prompt.checking = object()
        new('checking')


W7_ASSETS = Path(os.environ.get('W7_ASSETS', ROOT / '.local/assets-win7'))


@unittest.skipUnless((W7_ASSETS / 'themes/Aero/aero.msstyles').is_file(), f'no Windows 7 files in {W7_ASSETS}')
class W7Drawing(unittest.TestCase):
    """The Windows 7 shell's dialog (greeter/w7permission.py), with
    extract/win7.py's output in W7_ASSETS (.local/assets-win7 by default)."""

    @classmethod
    def setUpClass(cls):
        warnings.simplefilter('ignore', ResourceWarning)
        cls.cache = tempfile.TemporaryDirectory()
        os.environ['FONTCONFIG_FILE'] = str(welcome.fontconfig(W7_ASSETS / 'fonts', cls.cache.name))
        import w7permission
        cls.w7 = w7permission

    @classmethod
    def tearDownClass(cls):
        cls.cache.cleanup()

    def draw(self, dialog, prompt):
        layout = dialog.current(prompt)
        surface = cairo.ImageSurface(cairo.FORMAT_RGB24, layout.width, layout.height)
        dialog.draw(cairo.Context(surface), prompt)
        surface.flush()
        return bytes(surface.get_data())

    def test_chosen_by_aero(self):
        self.assertIsInstance(permission.dialog(W7_ASSETS), self.w7.Dialog)
        self.assertEqual(permission.shell_of(W7_ASSETS), 'win7')

    def test_size_and_error(self):
        """Windows 7's measured frame and client area; an error makes it 40
        higher, still in the middle of the screen."""
        dialog = self.w7.Dialog(W7_ASSETS)
        prompt = permission.Prompt(request(), dialog.layout)
        plain = dialog.current(prompt)
        self.assertEqual((plain.width, plain.height), (464, 339))
        self.assertEqual(plain.client[:3], (7, 30, 450))
        prompt.error = permission.WRONG
        grown = dialog.current(prompt)
        self.assertIs(prompt.layout, grown)
        self.assertEqual((grown.width, grown.height), (464, 379))
        self.assertEqual(plain.origin(1280, 800)[1] - grown.origin(1280, 800)[1], 20)
        bigger = self.w7.Dialog(W7_ASSETS, 144).current(prompt)
        self.assertLessEqual(abs(bigger.width - 1.5 * grown.width), 2)
        self.assertLessEqual(abs(bigger.height - 1.5 * grown.height), 2)

    def test_targets(self):
        layout = self.w7.Dialog(W7_ASSETS).layout
        for name, target in (('ok', 'ok'), ('cancel', 'cancel'), ('close', 'close'), ('tile', 'user')):
            x, y, w, h = layout.rects[name]
            self.assertEqual(layout.target(x + w // 2, y + h // 2), target, name)
        self.assertIsNone(layout.target(1, 1))

    def test_close_cancels(self):
        dialog = self.w7.Dialog(W7_ASSETS)
        prompt = permission.Prompt(request(), dialog.layout)
        x, y, w, h = dialog.layout.rects['close']
        prompt.press(x + 3, y + 3)
        prompt.release(x + 3, y + 3)
        self.assertEqual(prompt.answer, 'cancel')

    def test_dimmed(self):
        dialog = self.w7.Dialog(W7_ASSETS)
        data = bytes((0, 127, 255, 0)) * 6
        self.assertEqual(bytes(dialog.fade(data, 3, 2)), bytes((0, 40, 80, 0)) * 6)

    def test_texts_stay_in_their_places(self):
        """Whatever polkit's texts are, only their own rectangles differ."""
        for dpi in (96, 120):
            dialog = self.w7.Dialog(W7_ASSETS, dpi)
            width = dialog.layout.width
            empty = self.draw(dialog, permission.Prompt(request(message='', action='', program=''), dialog.layout))
            for what, text in MESSAGES.items():
                prompt = permission.Prompt(request(message=text, action=text, program=text), dialog.layout)
                drawn = self.draw(dialog, prompt)
                allowed = [dialog.layout.rects[n] for n in ('message', 'value0', 'value1')]
                # ClearType's filter reaches a pixel beside a glyph.
                outside = [(i % width, i // width) for i in range(len(drawn) // 4)
                           if drawn[4 * i:4 * i + 3] != empty[4 * i:4 * i + 3] and not any(
                               x - 1 <= i % width <= x + w + 1 and y - 1 <= i // width <= y + h + 1
                               for x, y, w, h in allowed)]
                self.assertEqual(outside[:5], [], f'{what} at {dpi} DPI')
                self.assertNotEqual(drawn, empty)

    def test_states(self):
        dialog = self.w7.Dialog(W7_ASSETS)
        prompt = permission.Prompt(request(), dialog.layout)
        pictures = {self.draw(dialog, prompt)}

        def new(what):
            picture = self.draw(dialog, prompt)
            self.assertNotIn(picture, pictures, what)
            pictures.add(picture)
        prompt.ready = True
        new('the caret')
        prompt.password = 'abc'
        new('dots')
        prompt.password = ''
        prompt.error = permission.WRONG
        new('the error')
        for name in ('ok', 'cancel', 'close'):
            prompt.hover, prompt.pressed = name, None
            new(f'{name} hot')
            prompt.pressed = name
            new(f'{name} pressed')
        prompt.hover = prompt.pressed = None
        prompt.checking = object()
        new('checking')

    def test_parts(self):
        """The shield, the error icon, the program's icon and the picture's frame."""
        dialog = self.w7.Dialog(W7_ASSETS)
        for name in ('shield_small', 'shield', 'error_icon', 'program_icon'):
            self.assertIsNotNone(getattr(dialog, name), name)
        self.assertEqual(dialog.shield.get_width(), 32)
        self.assertEqual((dialog.frame.width, dialog.frame.height), (80, 80))
        self.assertIsNotNone(dialog.picture('nobody-with-this-name'), "Windows 7's user.bmp")

    def test_theme(self):
        from aero import Aero
        theme = Aero(W7_ASSETS / 'themes/Aero/aero.msstyles')
        self.assertEqual(theme.value('Window', 18, 1, 2401), (8,))            # the close button's states
        self.assertEqual(theme.value('Explorer::ListView', 1, 3, 3601), (3, 3, 3, 3))
        self.assertEqual(theme.value('Explorer::ListView', 1, 3, 2401, (1,)), (1,))
        with self.assertRaises(KeyError):
            theme.value('Window', 18, 1, 9999)
        image = theme.image(theme.value('Window', 18, 1, 3001))
        self.assertEqual((image.get_width(), image.get_height()), (28, 136))

class Padlock(unittest.TestCase):
    def test_without_shell32(self):
        """Without the user's shell32.dll the dialog has no icon, and nothing fails."""
        with tempfile.TemporaryDirectory() as empty:
            self.assertIsNone(permission.icon(empty, 32))
            (Path(empty) / 'system32').mkdir()
            (Path(empty) / permission.SHELL32).write_bytes(b'MZ not a PE file')
            self.assertIsNone(permission.icon(empty, 32))


class Prompted(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        (self.root / 'helper.py').write_text(HELPER)
        self.record = self.root / 'record'
        self.out, self.errors = io.StringIO(), io.StringIO()
        for redirect in (redirect_stdout(self.out), redirect_stderr(self.errors)):
            redirect.__enter__()
            self.addCleanup(redirect.__exit__, None, None, None)
        self.clock = Clock()
        self.prompts = []

    def tearDown(self):
        for prompt in self.prompts:
            prompt.end('cancel')
        for thread in threading.enumerate():
            if thread is not threading.current_thread():
                thread.join(10)
        for text in (self.out.getvalue(), self.errors.getvalue(), json.dumps(self.records())):
            self.assertNotIn(PASSWORD, text)
            self.assertNotIn(WRONG, text)
        self.assertNotIn(COOKIE, self.errors.getvalue())

    def prompt(self, mode='pam', ready=True, command=None, **changes):
        command = command or [sys.executable, str(self.root / 'helper.py'), mode, str(self.record)]
        prompt = permission.Prompt(request(**changes), helper=command, clock=self.clock)
        self.addCleanup(lambda: (os.close(prompt.fd), os.close(prompt.wake)))
        self.prompts.append(prompt)
        prompt.shown()
        if ready:
            prompt.grabbed()
        return prompt

    def records(self):
        try:
            return [json.loads(line) for line in self.record.read_text().splitlines()]
        except FileNotFoundError:
            return []

    def type(self, prompt, text):
        for character in text:
            prompt.key(character, character)

    def enter(self, prompt, text):
        self.type(prompt, text)
        prompt.key('Return', '\r')

    def until(self, prompt, condition, timeout=20):
        end = time.monotonic() + timeout
        while not condition():
            self.assertLess(time.monotonic(), end, self.errors.getvalue())
            if select.select([prompt.fd], [], [], 0.05)[0]:
                prompt.read()

    def finished(self, prompt):
        self.until(prompt, lambda: not prompt.checking or prompt.answer)
        return prompt.answer

    @staticmethod
    def click(prompt, name, release=None):
        for target, act in ((name, prompt.press), (release or name, prompt.release)):
            x, y, w, h = prompt.layout.rects[target]
            act(x + w // 2, y + h // 2)

    @staticmethod
    def gone(pid, timeout=5):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            try:
                if Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()[0] == 'Z':
                    return True
            except OSError:
                return True
            time.sleep(0.01)
        return False

    # Input ----------------------------------------------------------

    def test_typing(self):
        p = self.prompt()
        self.type(p, 'abc')
        p.key('BackSpace', '\b')
        p.key('Left', '')
        p.key('a', '')          # with Ctrl or Alt: no character
        p.key('Tab', '\t')
        self.assertEqual(p.password, 'ab')
        self.type(p, 'ü€ ^' * 60)
        self.assertEqual(len(p.password), 127)
        self.assertIsNone(p.answer)

    def test_nothing_before_the_grabs(self):
        p = self.prompt(ready=False)
        self.enter(p, 'abc')
        self.click(p, 'ok')
        self.click(p, 'user')
        self.assertEqual((p.password, p.user, p.checking, p.answer), ('', 0, None, None))
        self.click(p, 'cancel')
        self.assertEqual(p.answer, 'cancel')
        q = self.prompt(ready=False)
        q.key('Escape', '\x1b')
        self.assertEqual(q.answer, 'cancel')

    def test_empty_password(self):
        p = self.prompt()
        p.key('Return', '\r')
        self.click(p, 'ok')
        self.assertEqual((p.checking, p.answer, self.records()), (None, None, []))

    def test_users(self):
        p = self.prompt(users=('anna', 'ben', 'cleo'))
        self.type(p, 'x')
        p.key('Up', '')
        self.assertEqual((p.name, p.password), ('anna', 'x'), 'the first stays')
        p.key('Down', '')
        self.assertEqual((p.name, p.password), ('ben', ''))
        p.key('Down', '')
        p.key('Down', '')
        self.assertEqual(p.name, 'cleo')
        self.type(p, 'x')
        self.click(p, 'user')
        self.assertEqual((p.name, p.password), ('anna', ''))
        self.click(p, 'user')
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'ok')
        self.assertEqual(self.records()[0]['user'], 'ben')
        one = self.prompt(users=('anna',))
        self.type(one, 'x')
        self.click(one, 'user')
        one.key('Down', '')
        self.assertEqual((one.name, one.password), ('anna', 'x'))

    def test_pointer(self):
        p = self.prompt()
        x, y, w, h = p.layout.rects['ok']
        p.motion(x + 1, y + 1)
        self.assertEqual((p.hover, p.pressed), ('ok', None))
        p.press(x + 1, y + 1)
        self.assertEqual(p.pressed, 'ok')
        p.motion(0, 0)
        self.assertEqual((p.hover, p.pressed), (None, 'ok'))
        p.release(0, 0)
        self.assertIsNone(p.pressed)
        self.type(p, PASSWORD)
        self.click(p, 'cancel', release='ok')   # not where it went down
        self.assertEqual((p.checking, p.answer), (None, None))
        self.click(p, 'ok')
        self.assertEqual(self.finished(p), 'ok')

    # The helper -----------------------------------------------------

    def test_right_password(self):
        p = self.prompt()
        self.enter(p, PASSWORD)
        self.assertIsNotNone(p.checking)
        self.assertEqual(self.finished(p), 'ok')
        self.assertEqual([r['cookie'] for r in self.records()], [COOKIE])
        self.assertEqual(self.records()[0]['argv'][-1], 'anna')
        self.assertEqual(p.password, '')

    def test_no_input_while_checking(self):
        p = self.prompt('hang')
        self.enter(p, WRONG)
        self.type(p, 'abc')
        p.key('Return', '\r')
        p.key('Down', '')
        self.click(p, 'ok')
        self.click(p, 'user')
        self.assertEqual((p.password, p.user, p.answer), (WRONG, 0, None))
        self.until(p, self.records)
        self.assertEqual(len(self.records()), 1)

    def test_wrong_then_right(self):
        p = self.prompt()
        self.enter(p, WRONG)
        self.assertIsNone(self.finished(p))
        self.assertEqual((p.password, p.error), ('', permission.WRONG))
        self.type(p, 'F')
        self.assertEqual(p.error, '')
        p.key('BackSpace', '')
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'ok')

    def test_three_wrong(self):
        p = self.prompt()
        for attempt in (1, 2, 3):
            self.assertIsNone(p.answer)
            self.enter(p, WRONG)
            self.finished(p)
        self.assertEqual((p.answer, len(self.records())), ('failed', 3))

    def test_what_pam_says(self):
        p = self.prompt('locked')
        self.enter(p, WRONG)
        self.assertIsNone(self.finished(p))
        self.assertEqual(p.error, 'The account is [31m locked.')
        q = self.prompt('info')
        self.enter(q, WRONG)
        self.until(q, lambda: q.error)
        self.assertEqual((q.error, q.answer), ('Touch the reader', None))

    def ends_as_failed(self, mode, **options):
        p = self.prompt(mode, **options)
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'failed', mode)
        for record in self.records():
            self.assertTrue(self.gone(record['pid']), mode)

    def test_a_question_whose_answer_shows(self):
        self.ends_as_failed('visible')

    def test_a_second_question(self):
        self.ends_as_failed('twice')
        self.assertFalse(Path(f'{self.record}.twice').exists(), 'no second answer')

    def test_something_else(self):
        self.ends_as_failed('garbage')

    def test_nothing_at_all(self):
        self.ends_as_failed('deaf')

    def test_an_unfinished_line(self):
        self.ends_as_failed('unfinished')

    def test_a_helper_that_cannot_start(self):
        self.ends_as_failed('pam', command=['/no/such/helper'])

    def test_much_on_stderr(self):
        p = self.prompt('noisy')
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'ok')

    def test_cancel_while_checking(self):
        for way in ('key', 'click', 'stop', 'idle'):
            with self.subTest(way=way):
                self.record.unlink(missing_ok=True)
                p = self.prompt('hang')
                self.enter(p, WRONG)
                self.until(p, self.records)
                if way == 'key':
                    p.key('Escape', '\x1b')
                elif way == 'click':
                    self.click(p, 'cancel')
                elif way == 'stop':
                    p.stop()
                else:
                    self.clock.now += permission.IDLE
                    p.tick()
                self.assertEqual(p.answer, 'cancel')
                self.assertTrue(self.gone(self.records()[0]['pid']), 'the helper ends')
                time.sleep(0.1)
                if select.select([p.fd], [], [], 1)[0]:
                    p.read()
                self.assertEqual(p.answer, 'cancel', 'the first answer stays')

    def test_exception_in_the_thread(self):
        check = permission.Helper.check

        def broken(helper, cookie, password, say):
            raise RuntimeError(f'{password} {cookie}')
        permission.Helper.check = broken
        self.addCleanup(setattr, permission.Helper, 'check', check)
        p = self.prompt()
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'failed')
        self.assertIn('RuntimeError', self.errors.getvalue())

    # The end --------------------------------------------------------

    def test_idle(self):
        p = self.prompt()
        self.clock.now += permission.IDLE - 1
        p.tick()
        p.key('a', 'a')
        self.clock.now += permission.IDLE - 1
        p.tick()
        p.press(0, 0)
        self.clock.now += permission.IDLE - 1
        p.motion(5, 5)                      # moving the pointer is no input
        p.tick()
        self.assertIsNone(p.answer)
        self.clock.now += 1
        p.tick()
        self.assertEqual(p.answer, 'cancel')

    def test_no_grab(self):
        p = self.prompt(ready=False)
        self.clock.now += permission.GRAB_LIMIT - 0.1
        p.tick()
        self.assertIsNone(p.answer)
        self.assertAlmostEqual(p.timeout(), 0.1)
        self.clock.now += 0.2
        p.tick()
        self.assertEqual(p.answer, 'failed')
        q = self.prompt()
        self.clock.now += permission.GRAB_LIMIT + 1
        q.tick()
        self.assertIsNone(q.answer)

    def test_stop(self):
        p = self.prompt()
        self.type(p, 'abc')
        p.stop()
        self.assertEqual((p.answer, p.password), ('cancel', ''))
        self.enter(p, PASSWORD)
        self.assertIsNone(p.checking)

    def test_caret(self):
        p = self.prompt()
        p.tick()
        states = []
        for _ in range(4):
            self.clock.now += 0.54
            p.tick()
            states.append(p.caret)
        self.assertEqual(states, [False, True, False, True])


class Program(unittest.TestCase):
    """greeter/xp-permission.py itself, before it has a window; the rest of it
    is tried in a session."""

    def run_it(self, stdin, *options):
        import subprocess
        environment = {n: v for n, v in os.environ.items() if n not in ('DISPLAY', 'WAYLAND_DISPLAY')}
        return subprocess.run([sys.executable, str(ROOT / 'greeter/xp-permission.py'), '--assets', str(ASSETS),
                               *options], input=stdin, capture_output=True, text=True, timeout=30, env=environment)

    def test_no_request(self):
        for stdin in ('', 'half a line'):
            self.assertEqual(self.run_it(stdin).stdout, 'cancel\n')

    def test_failures(self):
        line = json.dumps({'cookie': COOKIE, 'message': 'm', 'action': 'a', 'program': 'p',
                           'users': [{'uid': 1000, 'name': 'anna', 'fullname': ''}]}) + '\n'
        for stdin in ('nonsense\n', '{}\n', line):  # the last: no display
            result = self.run_it(stdin)
            self.assertEqual((result.stdout, result.returncode), ('failed\n', 0), result.stderr)
            self.assertNotIn(COOKIE, result.stderr)


if __name__ == '__main__':
    unittest.main()
