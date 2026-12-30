#!/usr/bin/env python3
"""What the permission prompt draws (greeter/permission.c with its looks:
permission-xp.c, permission-classic.c, permission-w7.c, permission-w2k.c), through its previews:
polkit's texts stay in their places, every state shows, the sizes and the
places of the parts, the dimmed screen, and what happens without the shell's
files. No X. tests/permission_drive.py has the keyboard, the pointer and the
helper.

    tests/permission_prompt.py ASSETS...

Each ASSETS is the output of `w4w extract` (XP, with credui.dll and
luna.msstyles), `w4w extract-reactos`, `w4w extract-win7` or `w4w extract-win2k` (or of an
older Windows); the look is chosen by
the files, as the prompt chooses it. It runs .local/bridge/xp-permission
(bridge-wm/build.sh), or $WIN4WINE_XP_PERMISSION.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = os.environ.get('WIN4WINE_XP_PERMISSION', str(ROOT / '.local/bridge/xp-permission'))
COOKIE = '7-c00k1e'
WRONG = 'The password is not correct. Try again.'
SCREEN = (1024, 600)  # a preview's size
# A stand-in for polkit-agent-helper-1 to which every password is wrong.
HELPER = '''/bin/sh -c 'read cookie; echo "PAM_PROMPT_ECHO_OFF Password: "; read password; echo FAILURE' helper'''
# The log-off screen's dimming, which XP's and ReactOS's prompts share (greeter/welcome.c).
DIM = ((0.1435, 0.6198, 0.1571, -4.37), (0.0952, 0.6789, 0.1426, -3.11), (0.0722, 0.6450, 0.1985, -3.15))
MESSAGES = {'short': 'Authentication is required.',
            'long': 'Authentication is required to do a thing. ' * 12,
            'one word': 'W' * 500,
            'hostile': '<b>&</b> <span size="90000">big</span>\r\nline\n‮gnp.exe⁦\x07' + 'Äǵ́́́́ ' * 60}


def shell_of(assets):
    """Whose files ASSETS are, as the prompt tells."""
    try:
        if 'reactos' in json.loads((assets / 'manifest.json').read_text()):
            return 'reactos'
    except (OSError, ValueError):
        pass
    if (assets / 'themes/Aero/aero.msstyles').is_file():
        return 'win7'
    # Windows 2000's: its msgina.dll without XP's logonui.exe.
    if (assets / 'system32/msgina.dll').is_file() and not (assets / 'system32/logonui.exe').is_file():
        return 'win2k'
    # Those of Windows Me and before, which have neither (w4w extract-winme ... extract-win101).
    if (assets / 'drive_c/win2k/res/user32-win2k.dll').is_file() or (assets / 'resources/user32-win2k.dll').is_file():
        return 'win2k'
    return 'xp'


def request(users=('anna', 'ben'), **changes):
    return {'cookie': COOKIE, 'message': 'Authentication is required to start ‘bluetooth.service’.',
            'action': 'Manage system services or other units', 'program': 'systemctl',
            'users': [{'uid': 1000 + i, 'name': name, 'fullname': ''} for i, name in enumerate(users)], **changes}


def pixels(path):
    """(width, height, rows of RGB bytes) of a PNG file as cairo writes it."""
    data = Path(path).read_bytes()
    assert data[:8] == b'\x89PNG\r\n\x1a\n', path
    at, chunks, packed = 8, {}, b''
    while at < len(data):
        length, kind = int.from_bytes(data[at:at + 4], 'big'), data[at + 4:at + 8]
        if kind == b'IDAT':
            packed += data[at + 8:at + 8 + length]
        else:
            chunks[kind] = data[at + 8:at + 8 + length]
        at += 12 + length
    header = chunks[b'IHDR']
    width, height = int.from_bytes(header[:4], 'big'), int.from_bytes(header[4:8], 'big')
    assert header[8] == 8 and header[9] in (2, 6), 'eight bits of RGB or RGBA'
    size = 3 if header[9] == 2 else 4
    raw, stride = zlib.decompress(packed), width * size
    rows, before = [], bytes(stride)
    for y in range(height):
        kind, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            left = line[i - size] if i >= size else 0
            up, corner = before[i], before[i - size] if i >= size else 0
            if kind == 1:
                line[i] = (line[i] + left) & 255
            elif kind == 2:
                line[i] = (line[i] + up) & 255
            elif kind == 3:
                line[i] = (line[i] + (left + up) // 2) & 255
            elif kind == 4:
                p = left + up - corner
                a, b, c = abs(p - left), abs(p - up), abs(p - corner)
                line[i] = (line[i] + (left if a <= b and a <= c else up if b <= c else corner)) & 255
        before = bytes(line)
        rows.append(before if size == 3 else bytes(v for i, v in enumerate(before) if i % 4 != 3))
    return width, height, rows


class Driven:
    """A prompt driven by lines (--drive)."""

    def __init__(self, assets, request, dpi=96, language='en_US.UTF-8'):
        environment = {n: v for n, v in os.environ.items() if not n.startswith('LC_')}
        self.process = subprocess.Popen([PROGRAM, '--assets', str(assets), '--dpi', str(dpi), '--drive', '--helper',
                                         HELPER], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL, text=True, env=dict(environment, LANG=language))
        self.process.stdin.write(json.dumps(request) + '\n')
        self.process.stdin.flush()
        self.state = self.ask('state')

    def ask(self, line):
        self.process.stdin.write(line + '\n')
        self.process.stdin.flush()
        answer = self.process.stdout.readline()
        if not answer:
            raise AssertionError(f'the prompt ended at {line!r}')
        return json.loads(answer)

    def send(self, line):
        self.state = self.ask(line)
        return self.state

    def place(self, name):
        """The rectangle of a part from the dialog's corner, or None."""
        answer = self.ask(f'place {name}')
        return answer and tuple(answer['rect'])

    def origin(self):
        return tuple(self.ask('place ok')['origin'])

    def close(self):
        self.process.stdin.close()
        self.process.wait(timeout=10)
        self.process.stdout.close()


class Look:
    """One shell's look; ASSETS and SHELL are the subclass's."""
    ASSETS = SHELL = None
    TEXTS = ('message', 'program', 'action')
    REACH = 0  # how far beside a text's rectangle its pixels may be

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        cache = unittest.mock.patch.dict(os.environ, {'XDG_CACHE_HOME': str(self.directory / 'cache')})
        cache.start()
        self.addCleanup(cache.stop)

    def driven(self, request, dpi=96, **options):
        prompt = Driven(self.ASSETS, request, dpi, **options)
        self.addCleanup(prompt.close)
        return prompt

    def picture(self, prompt):
        path = self.directory / 'preview.png'
        self.assertIs(prompt.ask(f'preview {path}'), True)
        return pixels(path)

    def preview(self, state, request_=None, dpi=96, assets=None):
        """The picture of a state (--preview with --state), and what the program said."""
        path = self.directory / 'state.png'
        path.unlink(missing_ok=True)
        done = subprocess.run([PROGRAM, '--assets', str(assets or self.ASSETS), '--dpi', str(dpi), '--preview',
                               str(path), '--state', json.dumps(state)], input=json.dumps(request_ or request()) + '\n',
                              capture_output=True, text=True, timeout=60,
                              env=dict({n: v for n, v in os.environ.items() if not n.startswith('LC_')},
                                       LANG='en_US.UTF-8'))
        return (pixels(path) if path.exists() else None), done.stdout

    def test_texts_stay_in_their_places(self):
        """Whatever polkit's texts are, only their own rectangles differ."""
        for dpi in (96, 120):
            empty_prompt = self.driven(request(message='', action='', program=''), dpi)
            width, height, empty = self.picture(empty_prompt)
            self.assertEqual((width, height), SCREEN)
            left, top = empty_prompt.origin()
            allowed = [empty_prompt.place(name) for name in self.TEXTS]
            self.assertNotIn(None, allowed)
            for what, text in MESSAGES.items():
                _, _, drawn = self.picture(self.driven(request(message=text, action=text, program=text), dpi))
                outside = [(x, y) for y in range(height) if drawn[y] != empty[y] for x in range(width)
                           if drawn[y][3 * x:3 * x + 3] != empty[y][3 * x:3 * x + 3] and not any(
                               rx - self.REACH <= x - left <= rx + rw + self.REACH and ry - 1 <= y - top <= ry + rh + 1
                               for rx, ry, rw, rh in allowed)]
                self.assertEqual(outside[:5], [], f'{what} at {dpi} DPI')
                self.assertNotEqual(drawn, empty, f'{what} at {dpi} DPI')

    STATES = (('the caret', {'ready': True}), ('dots', {'password': 'abc'}), ('many dots', {'password': 'a' * 127}),
              ('the error', {'password': 'a' * 127, 'error': WRONG}))
    HOT = ('ok', 'cancel', 'user')

    def test_states(self):
        pictures = [self.preview({'ready': False})[0][2]]

        def new(what, state):
            picture, said = self.preview(state)
            self.assertEqual(said, '', what)
            self.assertNotIn(picture[2], pictures, what)
            pictures.append(picture[2])
        for what, state in self.STATES:
            new(what, state)
        for name in self.HOT:
            if self.SHELL not in ('reactos', 'win2k'):  # the classic looks have no hot parts
                new(f'{name} hot', {'error': WRONG, 'hover': name})
            new(f'{name} pressed', {'error': WRONG, 'hover': name, 'pressed': name})
        new('checking', {'error': WRONG, 'checking': True})

    def test_japanese(self):
        english = self.picture(self.driven(request()))
        japanese = self.picture(self.driven(request(), language='ja_JP.UTF-8'))
        self.assertNotEqual(english[2], japanese[2])

    def test_fits_the_screen(self):
        for dpi in (96, 120):
            prompt = self.driven(request(), dpi)
            width, height = prompt.state['size']
            self.assertLessEqual(width, SCREEN[0])
            self.assertLessEqual(height, SCREEN[1])
            for name in (*self.TEXTS, 'user', 'password', 'error', 'ok', 'cancel'):
                x, y, w, h = prompt.place(name)
                self.assertTrue(0 <= x and x + w <= width and 0 <= y and y + h <= height, f'{name} at {dpi}')

    def test_targets(self):
        prompt = self.driven(request(), 120)
        for name in self.HOT:
            x, y, w, h = prompt.place(name)
            self.assertEqual(prompt.ask(f'target {x + w // 2} {y + h // 2}'), name)
        self.assertIsNone(prompt.ask('target 1 1'))
        self.assertIsNone(prompt.place('no-such-part'))

    def test_dimmed(self):
        """The screen behind: the log-off screen's dimming."""
        prompt = self.driven(request())
        colors = [(0, 0, 0), (255, 255, 255), (255, 0, 0), (0, 255, 0), (0, 0, 255), (10, 200, 90), (128, 128, 128)]
        faded = bytes.fromhex(prompt.ask('fade ' + b''.join(bytes((b, g, r, 0)) for r, g, b in colors).hex()))
        self.assertEqual(len(faded), 4 * len(colors))
        for i, color in enumerate(colors):
            expected = [max(0, min(255, round(x * color[0] + y * color[1] + z * color[2] + k))) for x, y, z, k in DIM]
            got = [faded[4 * i + 2], faded[4 * i + 1], faded[4 * i]]
            self.assertLessEqual(max(abs(a - b) for a, b in zip(got, expected)), 1, color)

    def test_without_the_files(self):
        """Without the shell's files it fails, and says nothing else."""
        empty = self.directory / 'empty'
        empty.mkdir()
        picture, said = self.preview({}, assets=empty)
        self.assertEqual((picture, said), (None, 'failed\n'))

    def without(self, *missing):
        """A copy of the files (links) without some."""
        copy = self.directory / 'copy'
        for path in self.ASSETS.rglob('*'):
            relative = path.relative_to(self.ASSETS)
            if path.is_dir():
                (copy / relative).mkdir(parents=True, exist_ok=True)
            elif str(relative) not in missing:
                (copy / relative).parent.mkdir(parents=True, exist_ok=True)
                (copy / relative).symlink_to(path)
        return copy


class Padlock:
    """XP's and ReactOS's looks: the padlock of shell32.dll."""

    def test_without_shell32(self):
        """Without shell32.dll the dialog has no icon, and nothing fails."""
        with_icon, said = self.preview({})
        self.assertEqual(said, '')
        copy = self.without('system32/shell32.dll')
        without, said = self.preview({}, assets=copy)
        self.assertEqual(said, '')
        self.assertNotEqual(without[2], with_icon[2])
        (copy / 'system32/shell32.dll').write_bytes(b'MZ not a PE file')
        broken, said = self.preview({}, assets=copy)
        self.assertEqual((said, broken[2]), ('', without[2]))


class Windows7:
    """Windows 7's look: User Account Control's prompt."""
    REACH = 1  # ClearType's filter reaches a pixel beside a glyph
    STATES = (('the caret', {'ready': True}), ('dots', {'password': 'abc'}), ('the error', {'error': WRONG}))
    HOT = ('ok', 'cancel', 'close')

    def test_size_and_error(self):
        """Windows 7's measured frame and client area; an error makes it 40 higher."""
        prompt = self.driven(request())
        self.assertEqual(prompt.state['size'], [464, 339])
        plain = prompt.origin()
        ok = prompt.place('ok')
        grown = Driven(self.ASSETS, request(), 144)
        self.addCleanup(grown.close)
        self.assertLessEqual(abs(grown.state['size'][0] - 1.5 * 464), 2)
        self.assertLessEqual(abs(grown.state['size'][1] - 1.5 * 339), 2)
        # A wrong password.
        prompt.send('shown')
        prompt.send('grabbed')
        prompt.send('key a a')
        prompt.send('key Return \r')
        for _ in range(200):
            if not prompt.state['checking']:
                break
            prompt.send('wait 0.05')
        self.assertEqual(prompt.state['error'], WRONG)
        self.assertEqual(prompt.state['size'], [464, 379])
        self.assertEqual(plain[1] - prompt.origin()[1], 20, 'still in the middle of the screen')
        self.assertEqual(prompt.place('ok')[1] - ok[1], 40)

    def test_user_is_the_tile(self):
        prompt = self.driven(request())
        x, y, w, h = prompt.place('user')
        self.assertEqual(prompt.ask(f'target {x + w // 2} {y + 2}'), 'user')

    def test_close_cancels(self):
        prompt = self.driven(request())
        prompt.send('shown')
        prompt.send('grabbed')
        x, y, w, h = prompt.place('close')
        prompt.send(f'press {x + 3} {y + 3}')
        prompt.send(f'release {x + 3} {y + 3}')
        self.assertEqual(prompt.state['answer'], 'cancel')

    def test_dimmed(self):
        """The secure desktop: the screen at 80/255 of its brightness."""
        prompt = self.driven(request())
        self.assertEqual(prompt.ask('fade ' + (bytes((0, 127, 255, 0)) * 6).hex()), (bytes((0, 40, 80, 0)) * 6).hex())

    def test_parts(self):
        """Without the picture's frame or the theme it fails; without the default picture it draws."""
        for missing, fails in (('system32/authui.dll', True), ('themes/Aero/aero.msstyles', True),
                               ('system32/imageres.dll', True), ('pictures/user.bmp', False)):
            copy = self.without(missing)
            picture, said = self.preview({}, request(users=('nobody-with-this-name',)), assets=copy)
            self.assertEqual(said, 'failed\n' if fails else '', missing)
            for path in sorted(copy.rglob('*'), reverse=True):
                path.rmdir() if path.is_dir() and not path.is_symlink() else path.unlink()
            copy.rmdir()


class Windows2000:
    """Windows 2000's look: msgina's band over a classic dialog, the screen behind as it is."""

    def test_dimmed(self):
        prompt = self.driven(request())
        colors = bytes((0, 127, 255, 0, 10, 200, 90, 0))
        self.assertEqual(prompt.ask('fade ' + colors.hex()), colors.hex())


def load_tests(loader, tests, pattern):
    suite = unittest.TestSuite()
    for assets in ASSETS:
        shell = shell_of(assets)
        # NT 4.0's and 3.51's icon is in their msgina.dll; the older ones' prompt has none.
        padlock = () if shell == 'win2k' and not (assets / 'resources/mshtml.dll').is_file() else (Padlock,)
        bases = (Windows7, Look) if shell == 'win7' else (Windows2000, *padlock, Look) if shell == 'win2k' \
            else (Padlock, Look)
        case = type(f'{shell.capitalize()}Look', (*bases, unittest.TestCase), {'ASSETS': assets, 'SHELL': shell})
        suite.addTests(loader.loadTestsFromTestCase(case))
    return suite


if __name__ == '__main__':
    import unittest.mock
    ASSETS = []
    while len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        ASSETS.append(Path(sys.argv.pop(1)).resolve())
    if not ASSETS:
        sys.exit(__doc__)
    if not os.access(PROGRAM, os.X_OK):
        sys.exit(f'{PROGRAM} is not built (bridge-wm/build.sh)')
    unittest.main()
