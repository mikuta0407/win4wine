#!/usr/bin/env python3
"""Windows 7's logon screen: its layout (greeter/w7logon.c, through
tests/w7-render.c), the greeter (greeter/win7-greeter.c) on an X server of its
own (Xvfb) with a stand-in for LightDM (WIN4WINE_GREETER_FAKE, greeter/ldm.c),
and the Welcome and log-off screens (greeter/w7-splash.c): the list of users,
the keyboard and the mouse, a wrong and a right password, Switch User, the
shutdown button and its menu, the session it starts, and the usual greeter
where it cannot run. What the greeter shows is compared with the library's
picture of that state.

    tests/win7_greeter.py ASSETS [OUTDIR]   (`w4w extract-win7`'s output)

With OUTDIR the pictures of some states are also written as PNG files.

It runs .local/bridge/win7-greeter, w7-render and w7-splash
(bridge-wm/build.sh), or $WIN4WINE_WIN7_GREETER, and needs Xvfb, xdotool and
ImageMagick's import for the greeter's part, which is skipped where the
greeter is set up (/etc/win4wine/win7-greeter.json): its files would be the
ones drawn.
"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
GREETER = os.environ.get('WIN4WINE_WIN7_GREETER', str(ROOT / '.local/bridge/win7-greeter'))
RENDER = str(ROOT / '.local/bridge/w7-render')
SPLASH = str(ROOT / '.local/bridge/w7-splash')
ASSETS = OUT = None
SIZE = (1024, 768)
IDS_WRONG, IDS_RESTART, IDS_SLEEP, IDS_HIBERNATE, IDS_POWER_OFF = 11601, 3012, 3016, 3022, 3008
TARGETS = ['tile', 'password', 'submit', 'switch', 'accessibility', 'shutdown', 'more', 'ok']


def render(path, size=SIZE, **state):
    done = subprocess.run([RENDER, str(ASSETS), str(path), '%dx%d' % size, json.dumps(state)],
                          capture_output=True, text=True, check=True)
    return json.loads(done.stdout)


def menu(sleep=True, hibernate=False):
    return ([['restart', IDS_RESTART], [None, '']] + ([['suspend', IDS_SLEEP]] if sleep else []) +
            ([['hibernate', IDS_HIBERNATE]] if hibernate else []) + [['shutdown', IDS_POWER_OFF]])


def centre(rect):
    x, y, w, h = rect
    return x + w // 2, y + h // 2


class Layout(unittest.TestCase):
    def test_places(self):
        """Measured on Windows 7 SP1 at 1024x768 and 1280x800."""
        with tempfile.TemporaryDirectory() as directory:
            for size in ((1024, 768), (1280, 800)):
                rects = render(Path(directory) / 'a.png', size, user='tester', rects=TARGETS)['rects']
                cx, cy = size[0] // 2, size[1] // 2
                self.assertEqual(rects['tile'], [cx - 96, cy - 124, 190, 190])
                self.assertEqual(rects['password'], [cx - 113, cy + 110, 225, 25])
                self.assertEqual(rects['submit'], [cx + 116, cy + 107, 30, 30])
                self.assertEqual(rects['accessibility'], [34, size[1] - 62, 38, 28])
                self.assertEqual(rects['more'], [size[0] - 54, size[1] - 62, 20, 28])
                self.assertEqual(rects['shutdown'], [size[0] - 92, size[1] - 62, 38, 28])
                self.assertNotIn('switch', rects)
                # With several users: the chosen one's tile 15 higher, and Switch User.
                rects = render(Path(directory) / 'a.png', size, users=[['a', None], ['b', None]], user='b',
                               rects=TARGETS)['rects']
                self.assertEqual(rects['tile'][1], cy - 139)
                self.assertEqual(rects['switch'][1], cy + 179)
                # Locked: no shutdown buttons.
                rects = render(Path(directory) / 'a.png', size, user='tester', locked=True, rects=TARGETS)['rects']
                self.assertNotIn('shutdown', rects)
                self.assertIn('switch', rects)
                if OUT:
                    OUT.mkdir(parents=True, exist_ok=True)
                    render(OUT / f'user-{size[0]}.png', size, user='tester')
                    render(OUT / f'list-{size[0]}.png', size, users=[['anna', None], ['ben', None]], focus='tiles')
                    render(OUT / f'wrong-{size[0]}.png', size, user='tester', message=IDS_WRONG, focus='ok')
                    render(OUT / f'menu-{size[0]}.png', size, user='tester', menu=menu(), menu_hover=0)

    def test_list(self):
        with tempfile.TemporaryDirectory() as directory:
            users = [[f'user{i}', None] for i in range(4)]
            info = render(Path(directory) / 'a.png', users=users, focus='tiles',
                          rects=[f'tile:{i}' for i in range(4)])
            tiles = [info['rects'][f'tile:{i}'] for i in range(4)]
            # One row, the frames 180 apart, centred.
            self.assertEqual({t[1] for t in tiles}, {SIZE[1] // 2 + 31})
            self.assertEqual([b[0] - a[0] for a, b in zip(tiles, tiles[1:])], [180] * 3)
            self.assertEqual(tiles[0][0] + tiles[-1][0] + tiles[-1][2], SIZE[0])
            points = [centre(t) for t in tiles] + [[5, 5]]
            hits = render(Path(directory) / 'a.png', users=users, points=points)['hits']
            self.assertEqual(hits, [[f'tile:{i}', -1] for i in range(4)] + [['', -1]])

    def test_menu(self):
        with tempfile.TemporaryDirectory() as directory:
            info = render(Path(directory) / 'a.png', user='tester', menu=menu(), rects=['more'])
            x, y, w, h = info['rects']['more']
            # The menu above the button, its right edge on the button's: three items and a separator.
            column = x + w - 20
            points = [[column, y - 14], [column, y - 36], [column, y - 51], [column, y - 67], [x + w + 1, y - 14]]
            hits = render(Path(directory) / 'a.png', user='tester', menu=menu(), points=points)['hits']
            self.assertEqual([h[1] for h in hits], [3, 2, -1, 0, -1])

    def test_without_the_files(self):
        with tempfile.TemporaryDirectory() as directory:
            done = subprocess.run([RENDER, directory, f'{directory}/a.png', '640x480', '{}'],
                                  capture_output=True, text=True)
            self.assertEqual(done.returncode, 1)
            self.assertIn('missing authui.dll, imageres.dll, basebrd.dll, user.bmp', done.stderr)


class Splash(unittest.TestCase):
    def test_lines(self):
        with tempfile.TemporaryDirectory() as directory:
            env = dict(os.environ, XDG_CACHE_HOME=directory)
            pictures = {}
            for word in ('logon', 'logoff', 'saving', 'shutdown'):
                path = Path(directory) / f'{word}.png'
                subprocess.run([SPLASH, 'logoff', '--assets', str(ASSETS), '--render', str(path), '--size', '1280x800',
                                '--word', word], env=env, check=True, timeout=60)
                pictures[word] = path.read_bytes()
                if OUT:
                    OUT.mkdir(parents=True, exist_ok=True)
                    shutil.copy(path, OUT / f'splash-{word}.png')
            self.assertEqual(pictures['logoff'], pictures['saving'])
            self.assertEqual(len(set(pictures.values())), 3)

    @unittest.skipIf(Path('/etc/win4wine/win7-greeter.json').is_file(), 'the greeter is set up on this computer')
    def test_without_the_files(self):
        with tempfile.TemporaryDirectory() as directory:
            done = subprocess.run([SPLASH, 'logon', '--assets', directory], capture_output=True, text=True,
                                  env=dict(os.environ, XDG_CACHE_HOME=directory))
            self.assertEqual(done.returncode, 2)
            self.assertIn('w7-splash: missing', done.stderr)


def pixels(path):
    """The rows of a PNG file as ImageMagick tells them (RGB)."""
    done = subprocess.run(['convert', str(path), '-depth', '8', 'rgb:-'], capture_output=True, check=True)
    stride = len(done.stdout) // SIZE[1]
    return [done.stdout[y * stride:(y + 1) * stride] for y in range(SIZE[1])]


TOOLS = all(shutil.which(tool) for tool in ('Xvfb', 'xdotool', 'import', 'convert', 'xprop', 'xwininfo'))


@unittest.skipIf(Path('/etc/win4wine/win7-greeter.json').is_file(), 'the greeter is set up on this computer')
@unittest.skipUnless(TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Greeter(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        read, write = os.pipe()
        self.server = subprocess.Popen(['Xvfb', '-displayfd', str(write), '-screen', '0', '%dx%dx24' % SIZE,
                                        '-nolisten', 'tcp', '-noreset'], pass_fds=[write],
                                       stderr=subprocess.DEVNULL)
        os.close(write)
        self.addCleanup(self.stop, self.server)
        self.display = ':' + os.read(read, 16).decode().strip()
        os.close(read)
        self.env = dict(os.environ, DISPLAY=self.display, HOME=str(self.dir / 'home'))
        self.env.pop('XAUTHORITY', None)
        # Not in name order: the greeter sorts them.
        self.fake = {'users': [{'name': 'ben', 'password': 'b pw', 'session': 'xp-shell'},
                               {'name': 'Anna', 'display': 'Anna Lee', 'password': 'apw',
                                'session': 'windows7-shell-wayland'}],
                     'sessions': ['windows7-shell', 'windows7-shell-wayland', 'xp-shell'], 'default': 'windows7-shell',
                     'can_suspend': True, 'log': str(self.dir / 'log')}
        self.users = [['Anna', None], ['ben', None]]
        self.greeter = None

    @staticmethod
    def stop(process):
        if process and process.poll() is None:
            process.terminate()
            process.wait(timeout=10)

    def start(self, **changes):
        self.fake.update(changes)
        (self.dir / 'fake.json').write_text(json.dumps(self.fake))
        self.greeter = subprocess.Popen([GREETER, '--assets', str(ASSETS)],
                                        env=dict(self.env, WIN4WINE_GREETER_FAKE=str(self.dir / 'fake.json')),
                                        stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop, self.greeter)
        self.wait_for(lambda: 'win7-greeter' in self.tool('xwininfo', '-root', '-children'), 'the window')
        time.sleep(0.5)

    def tool(self, *command):
        return subprocess.run(command, env=self.env, capture_output=True, text=True, timeout=30).stdout

    def xdo(self, *words):
        subprocess.run(['xdotool', *map(str, words)], env=self.env, check=True, timeout=30)
        time.sleep(0.4)

    def wait_for(self, condition, what):
        end = time.monotonic() + 20
        while not condition():
            self.assertLess(time.monotonic(), end, what)
            time.sleep(0.05)

    def state(self, **state):
        return dict({'users': self.users}, **state)

    def rect(self, name, **state):
        return render(self.dir / 'r.png', **self.state(rects=[name], **state))['rects'][name]

    def check(self, name, **state):
        """The screen is the library's picture of STATE."""
        state = self.state(**state)
        shown = self.dir / f'{name}.png'
        # The caret blinks while the password field has the focus: either picture.
        blinking = state.get('focus', 'password') == 'password' and not state.get('listing') and \
            'message' not in state and 'menu' not in state
        wanted = []
        for caret in (True, False) if blinking else (True,):
            expected = self.dir / f'{name}-expected-{caret}.png'
            render(expected, **dict(state, caret=caret))
            wanted.append(pixels(expected))
        # The greeter draws after it has read what waits: until it has.
        end = time.monotonic() + 5
        while True:
            subprocess.run(['import', '-window', 'root', str(shown)], env=self.env, check=True, timeout=30)
            got = pixels(shown)
            if got in wanted:
                return
            if time.monotonic() > end:
                break
            time.sleep(0.2)
        want = wanted[-1]
        kept = ROOT / '.local/win7-greeter'
        kept.mkdir(exist_ok=True)
        shutil.copy(shown, kept / f'{name}-shown.png')
        shutil.copy(expected, kept / f'{name}-expected.png')
        rows = [y for y in range(len(got)) if got[y] != want[y]]
        self.fail(f'{name}: the screen is not the picture of {state}: rows {rows[0]}-{rows[-1]} differ '
                  '(.local/win7-greeter)')

    def logged(self, lines):
        """What the stand-in for LightDM was asked to do, once the greeter got to it."""
        end = time.monotonic() + 5
        while self.log() != lines and time.monotonic() < end:
            time.sleep(0.1)
        self.assertEqual(self.log(), lines)

    def log(self):
        path = self.dir / 'log'
        return path.read_text().splitlines() if path.exists() else []

    def test_passwords(self):
        self.start()
        # The users in name order, the first selected.
        self.check('list', focus='tiles', selected=0)
        self.xdo('key', 'Right')
        self.check('second', focus='tiles', selected=1)
        self.xdo('key', 'Left')
        self.xdo('key', 'Return')
        self.check('anna', user='Anna')
        self.xdo('type', 'wrong')
        self.xdo('key', 'BackSpace')
        self.check('typed', user='Anna', password='wron')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        # LogonUI's message and OK; the password is cleared.
        self.check('message', user='Anna', message=IDS_WRONG, focus='ok')
        self.xdo('type', 'x')  # nothing under the message
        self.check('message-still', user='Anna', message=IDS_WRONG, focus='ok')
        self.xdo('key', 'Return')
        self.check('again', user='Anna')
        self.xdo('type', 'apw')
        # The arrow, with the mouse.
        x, y = centre(self.rect('submit', user='Anna'))
        self.xdo('mousemove', x, y)
        self.xdo('mousedown', 1)
        self.check('pressed', user='Anna', password='apw', focus='submit', hover='submit', pressed='submit')
        self.xdo('mouseup', 1)
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        # The saved session of the same shell is kept (X11 or Wayland).
        self.logged(['session Anna windows7-shell-wayland'])
        # The background stays on the root window while the session starts.
        self.assertIn('ESETROOT_PMAP_ID(PIXMAP)', self.tool('xprop', '-root'))

    def test_switch_user_and_the_mouse(self):
        self.start(select='ben')
        # LightDM's hint: that user's tile directly.
        self.check('ben', user='ben')
        self.xdo('type', 'abc')
        self.xdo('key', 'Escape')
        # Back to the list, the user just shown selected and the password dropped.
        self.check('list', focus='tiles', selected=1)
        x, y = centre(self.rect('tile:0', focus='tiles'))
        self.xdo('mousemove', x, y)
        self.check('hover', focus='tiles', selected=1, hover='tile:0')
        self.xdo('click', 1)
        self.check('anna', user='Anna', hover='tile:0')
        x, y = centre(self.rect('switch', user='Anna'))
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        self.check('list-again', focus='tiles', selected=0, hover='switch')
        self.xdo('key', 'End')
        self.xdo('key', 'Tab')
        self.check('accessibility', focus='accessibility', selected=1, hover='switch')
        self.xdo('key', 'shift+Tab')
        self.xdo('key', 'space')
        self.xdo('mousemove', 1, 1)
        self.xdo('type', 'b pw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        # The saved session of another shell is not kept: the greeter's own.
        self.logged(['session ben windows7-shell'])

    def test_shut_down(self):
        self.start(users=[self.fake['users'][1]], can_hibernate=True)
        self.users = [['Anna', None]]
        # One user: the tile directly, no Switch User.
        self.check('anna', user='Anna')
        for _ in range(4):
            self.xdo('key', 'Tab')
        self.xdo('key', 'space')
        self.check('menu', user='Anna', focus='more', menu=menu(hibernate=True))
        self.xdo('key', 'Up')
        self.check('last', user='Anna', focus='more', menu=menu(hibernate=True), menu_hover=4)
        self.xdo('key', 'Up')
        self.xdo('key', 'Up')
        self.xdo('key', 'Return')
        self.logged(['suspend'])
        self.check('closed', user='Anna', focus='more')
        x, y = centre(self.rect('more', user='Anna'))
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        self.xdo('key', 'Escape')
        self.check('cancelled', user='Anna', focus='more', hover='more')
        x, y = centre(self.rect('shutdown', user='Anna'))
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        self.logged(['suspend', 'shutdown'])

    def test_the_usual_greeter_where_it_cannot_run(self):
        usual = self.dir / 'bin/lightdm-gtk-greeter'
        usual.parent.mkdir()
        usual.write_text('#!/bin/sh\necho "the usual greeter $*"\n')
        usual.chmod(0o755)
        env = dict(self.env, PATH=f'{usual.parent}:{os.environ["PATH"]}')
        # Without Windows 7's files.
        done = subprocess.run([GREETER, '--assets', str(self.dir / 'none')], env=env, capture_output=True, text=True)
        self.assertEqual((done.returncode, done.stdout), (0, 'the usual greeter \n'))
        self.assertIn('win7-greeter: the logon screen is not available (missing', done.stderr)
        # Without a display.
        env.pop('DISPLAY')
        done = subprocess.run([GREETER, '--assets', str(ASSETS)], env=env, capture_output=True, text=True)
        self.assertEqual(done.stdout, 'the usual greeter \n')
        self.assertIn('cannot start (no display)', done.stderr)


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    ASSETS = Path(sys.argv.pop(1)).resolve(strict=True)
    # OUTDIR, not a test's name (Layout.test_places, Greeter...)
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-') and \
            sys.argv[1].split('.')[0] not in ('Layout', 'Splash', 'Greeter'):
        OUT = Path(sys.argv.pop(1))
    for program in (GREETER, RENDER, SPLASH):
        if not os.access(program, os.X_OK):
            sys.exit(f'{program} is not built (bridge-wm/build.sh)')
    unittest.main()
