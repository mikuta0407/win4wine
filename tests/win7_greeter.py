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
import struct
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
import screens  # noqa: E402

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

    def test_rows(self):
        """Measured on Windows 7 SP1 with 15 and 27 users at 1280x800, 1024x768 and 800x600."""
        with tempfile.TemporaryDirectory() as directory:
            def tiles(count, size, **state):
                users = [[f'user{i}', None] for i in range(count)]
                names = [f'tile:{i}' for i in range(count)]
                rects = render(Path(directory) / 'a.png', size, users=users, focus='tiles', rects=names,
                               **state)['rects']
                return [rects.get(name) for name in names]

            # Three rows of five: 133 apart, the last where a single one is.
            rows = tiles(12, (1280, 800))
            self.assertEqual([rows[i][1] for i in (0, 5, 10)], [165, 298, 431])
            self.assertEqual([r[0] for r in rows[:5]], [190, 370, 550, 730, 910])
            self.assertEqual(rows[10][0], 190)
            # More scroll in 445 pixels, 9 to the left of the middle for the bar.
            for size, columns, left, top in (((1280, 800), 5, 181, 109), ((1024, 768), 5, 53, 93), ((800, 600), 4, 31, 9)):
                rows = tiles(27, size)
                self.assertEqual(rows[0][:2], [left, top])
                self.assertEqual(rows[columns][:2], [left, top + 133])
                self.assertIsNone(rows[-1])
                rows = tiles(27, size, selected=26, show=True)
                self.assertIsNone(rows[0])
                self.assertEqual(rows[-1][1] + 123, size[1] // 2 + 154)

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

    def test_ring_for_the_boot_theme(self):
        """boot/install.sh's pictures of the ring: a round of 18, and their place."""
        with tempfile.TemporaryDirectory() as directory:
            moving = Path(directory) / 'ring'
            done = subprocess.run([SPLASH, 'logoff', '--assets', str(ASSETS), '--render', f'{directory}/a.png',
                                   '--size', '1280x800', '--word', 'shutdown', '--render-moving', str(moving)],
                                  env=dict(os.environ, XDG_CACHE_HOME=directory), capture_output=True, text=True,
                                  check=True, timeout=60)
            pictures = sorted(Path(directory).glob('ring-*.png'))
            self.assertEqual([p.name for p in pictures], [f'ring-{i:02d}.png' for i in range(18)])
            self.assertEqual(len({p.read_bytes() for p in pictures}), 18)
            x, y = map(int, done.stdout.split())
            self.assertTrue(0 <= x < 1280 and 0 <= y < 800, done.stdout)

    def test_starting_up(self):
        """"Please wait..." and its ring, which greeter/last-picture.c shows between the boot and logon screens."""
        if not next(ASSETS.rglob('winlogon.exe.mui'), None):
            self.skipTest('no winlogon.exe.mui in ASSETS')
        with tempfile.TemporaryDirectory() as directory:
            file = Path(directory) / 'starting-up'
            env = dict(os.environ, XDG_CACHE_HOME=directory)
            subprocess.run([SPLASH, 'starting-up', str(ASSETS), '1280x800', str(file)], env=env, check=True,
                           timeout=60)
            data = file.read_bytes()
            magic, _, w, h, x, y, strip_w, strip_h, frames = struct.unpack_from('=9I', data)
            self.assertEqual(magic.to_bytes(4, 'little'), b'WSU1')
            self.assertEqual((w, h, frames), (1280, 800, 45))
            size = 4 * strip_w * strip_h
            self.assertEqual(len(data), 36 + 4 * w * h + size * frames)
            self.assertTrue(x + strip_w <= w and y + strip_h <= h)
            ring = [data[36 + 4 * w * h + size * i:][:size] for i in range(frames)]
            # 50 ms a picture of the ring, 20 ms a frame of the file.
            self.assertEqual(ring[0], ring[1])
            self.assertEqual(ring[0], ring[2])
            self.assertGreater(len(set(ring)), 1)
            wrong = subprocess.run([SPLASH, 'starting-up', str(ASSETS), 'large', str(file)], env=env,
                                   capture_output=True, timeout=60)
            self.assertNotEqual(wrong.returncode, 0)

    @unittest.skipIf(Path('/etc/win4wine/win7-greeter.json').is_file(), 'the greeter is set up on this computer')
    def test_without_the_files(self):
        with tempfile.TemporaryDirectory() as directory:
            done = subprocess.run([SPLASH, 'logon', '--assets', directory], capture_output=True, text=True,
                                  env=dict(os.environ, XDG_CACHE_HOME=directory))
            self.assertEqual(done.returncode, 2)
            self.assertIn('w7-splash: missing', done.stderr)


@unittest.skipIf(Path('/etc/win4wine/win7-greeter.json').is_file(), 'the greeter is set up on this computer')
@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Greeter(screens.Greeter):
    NAME = 'win7-greeter'
    render = staticmethod(render)

    def setUp(self):
        super().setUp()
        # Not in name order: the greeter sorts them.
        self.fake = {'users': [{'name': 'ben', 'password': 'b pw', 'session': 'xp-shell'},
                               {'name': 'Anna', 'display': 'Anna Lee', 'password': 'apw',
                                'session': 'windows7-shell-wayland'}],
                     'sessions': ['windows7-shell', 'windows7-shell-wayland', 'xp-shell'], 'default': 'windows7-shell',
                     'can_suspend': True}
        self.users = [['Anna', None], ['ben', None]]

    def start(self, **changes):
        self.launch(GREETER, '--assets', str(ASSETS), **changes)

    def state(self, **state):
        return dict({'users': self.users}, **state)

    def rect(self, name, **state):
        return render(self.dir / 'r.png', **self.state(rects=[name], **state))['rects'][name]

    def check(self, name, **state):
        """The screen is the library's picture of STATE."""
        state = self.state(**state)
        # The caret blinks while the password field has the focus: either picture.
        blinking = state.get('focus', 'password') == 'password' and not state.get('listing') and \
            'message' not in state and 'menu' not in state
        self.compare(name, state, blinking)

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

    def test_many_users(self):
        names = [f'user{i:02}' for i in range(26)] + ['w' * 60]
        self.users = [[name, None] for name in names]
        self.start(users=[{'name': name, 'password': 'z'} for name in names])
        self.check('top', focus='tiles', selected=0)
        self.xdo('mousemove', 5, 5)
        self.xdo('click', 5)
        self.check('wheel', focus='tiles', selected=0, scroll=30)
        # Up and Down go to the next row, and the selected user is shown.
        self.xdo('key', 'Down', 'Down', 'Down')
        self.check('fourth', focus='tiles', selected=15, scroll=77)
        self.xdo('key', 'End')
        self.check('end', focus='tiles', selected=26, scroll=343)
        self.xdo('key', 'Up')
        self.check('up', focus='tiles', selected=21, scroll=343)
        self.xdo('key', 'Home')
        self.check('home', focus='tiles', selected=0)
        # The scroll bar: the lower arrow, and the thumb to the end.
        x, bottom = (self.SIZE[0] - 917) // 2 + 912 + 8, self.SIZE[1] // 2 + 154
        self.xdo('mousemove', x, bottom - 5, 'click', 1, 'mousemove', 5, 5)
        self.check('arrow', focus='tiles', selected=0, scroll=10)
        self.xdo('mousemove', x, bottom - 345, 'mousedown', 1, 'mousemove', x, bottom + 50, 'mouseup', 1,
                 'mousemove', 5, 5)
        self.check('thumb', focus='tiles', selected=0, scroll=343)
        self.xdo('key', 'End', 'Left', 'Return')
        self.xdo('type', 'z')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session user25 windows7-shell'])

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
        self.assertIn('win7-greeter: the logon screen is not available (missing',
                      self.usual_greeter(GREETER, '--assets', str(self.dir / 'none')))
        self.assertIn('cannot start (no display)',
                      self.usual_greeter(GREETER, '--assets', str(ASSETS), DISPLAY=None))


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
