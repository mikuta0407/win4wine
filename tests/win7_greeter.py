#!/usr/bin/env python3
"""Windows 7's logon screen: its layout (greeter/w7logon.c, through
tests/w7-render.c), the greeter (greeter/win7-greeter.c) on an X server of its
own (Xvfb) with a stand-in for LightDM (WIN4WINE_GREETER_FAKE, greeter/ldm.c),
and the Welcome and log-off screens (greeter/w7-splash.c): the list of users,
the keyboard and the mouse, a wrong and a right password, Switch User, users
without a password and logged on ones, the shutdown button and its menu,
tooltips, Caps Lock, Ctrl+Alt+Delete first, the Ease of Access window
(greeter/w7ease.c), the session it starts, and the usual greeter where it
cannot run. What the greeter shows is compared with the library's
picture of that state.

    tests/win7_greeter.py ASSETS [OUTDIR]   (`w4w extract-win7`'s output)

With OUTDIR the pictures of some states are also written as PNG files.

It runs .local/bridge/win7-greeter, w7-render and w7-splash
(bridge-wm/build.sh), or $WIN4WINE_WIN7_GREETER, and needs Xvfb, xdotool and
ImageMagick's import for the greeter's part, which is skipped where the
greeter is set up (/etc/win4wine/win7-greeter.json): its files would be the
ones drawn. The Ease of Access tests need Utilman.exe and its MUI file in
ASSETS and are skipped without them. The Ctrl+Alt+Delete tests write that
configuration for their time, so they run only where /etc/win4wine is writable
and has none (an empty one in a mount namespace of its own).
"""
import ctypes
import ctypes.util
import json
import os
from pathlib import Path
import shutil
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
TARGETS = ['tile', 'password', 'submit', 'switch', 'cancel', 'accessibility', 'shutdown', 'more', 'ok']
CONFIG = Path('/etc/win4wine/win7-greeter.json')
# winlogon.exe.mui's "Welcome" in the two languages of the extraction
WELCOME = ('Welcome', 'ようこそ')
# What w7-render's "ease" answers, and its "on" bits
EASE_NOTHING, EASE_APPLY, EASE_OK, EASE_CANCEL = range(4)
STICKY, FILTER = 1, 2


def metrics():
    """What follows from the font of authui's strings (Metrics MEIRYO and SEGOE, greeter/w7logon.c)."""
    mui = sorted((ASSETS / 'system32').glob('*/authui.dll.mui'))
    file = mui[0] if mui else ASSETS / 'system32/authui.dll'
    if 'Meiryo'.encode('utf-16le') in file.read_bytes():
        return {'tile_y': -124, 'submit_y': 0, 'ok_y': 179, 'ok_height': 31, 'locked_shift': -18}
    return {'tile_y': -119, 'submit_y': 1, 'ok_y': 180, 'ok_height': 28, 'locked_shift': -15}


def ease_ok(rects):
    """The window's OK, 81 left of its Cancel (w7-render's "ok" is the one of the failed logon)."""
    x, y, w, h = rects['cancel']
    return [x - 81, y, w, h]


def has_ease():
    return (ASSETS / 'system32/Utilman.exe').is_file() and any((ASSETS / 'system32').glob('*/Utilman.exe.mui'))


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
        """Measured on Windows 7 SP1 at 1024x768 and 1280x800 (Japanese) and 1152x864 (English)."""
        m = metrics()
        with tempfile.TemporaryDirectory() as directory:
            for size in ((1024, 768), (1152, 864), (1280, 800)):
                rects = render(Path(directory) / 'a.png', size, user='tester', rects=TARGETS)['rects']
                cx, cy = size[0] // 2, size[1] // 2
                self.assertEqual(rects['tile'], [cx - 96, cy + m['tile_y'], 190, 190])
                self.assertEqual(rects['password'], [cx - 113, cy + 110, 225, 25])
                self.assertEqual(rects['submit'], [cx + 116, cy + 107 + m['submit_y'], 30, 30])
                self.assertEqual(rects['accessibility'], [34, size[1] - 62, 38, 28])
                self.assertEqual(rects['more'], [size[0] - 54, size[1] - 62, 20, 28])
                self.assertEqual(rects['shutdown'], [size[0] - 92, size[1] - 62, 38, 28])
                self.assertNotIn('switch', rects)
                # With several users: the chosen one's tile 15 higher, and Switch User.
                rects = render(Path(directory) / 'a.png', size, users=[['a', None], ['b', None]], user='b',
                               rects=TARGETS)['rects']
                self.assertEqual(rects['tile'][1], cy + m['tile_y'] - 15)
                self.assertEqual(rects['switch'][1], cy + m['ok_y'])
                self.assertEqual(rects['switch'][3], m['ok_height'])
                # Locked: no shutdown buttons.
                rects = render(Path(directory) / 'a.png', size, user='tester', locked=True, rects=TARGETS)['rects']
                self.assertNotIn('shutdown', rects)
                self.assertIn('switch', rects)
                self.assertEqual(rects['tile'][1], cy + m['tile_y'] - 15 + m['locked_shift'])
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
            # Where it fits below the buttons' top, it is there, over them: two items and a separator.
            points = [[column, y + 14], [column, y + 29], [column, y + 45], [column, y - 5]]
            hits = render(Path(directory) / 'a.png', user='tester', menu=menu(sleep=False), points=points)['hits']
            self.assertEqual([h[1] for h in hits], [0, -1, 2, -1])

    def test_ctrl_alt_delete(self):
        two = [['a', None], ['b', None]]
        with tempfile.TemporaryDirectory() as directory:
            def rects(**state):
                return set(render(Path(directory) / 'a.png', rects=TARGETS, secure=True, **state)['rects']) - {'ok'}

            options = {'accessibility', 'shutdown', 'more'}
            chosen = {'tile', 'password', 'submit'}
            # "Press CTRL + ALT + DELETE...": only the buttons; locked also Switch User.
            self.assertEqual(rects(users=two, attention=True), options)
            self.assertEqual(rects(user='a', locked=True, attention=True), {'switch', 'accessibility'})
            # After it, Cancel goes back: over the list, one user and the locked computer.
            self.assertEqual(rects(users=two), options | {'cancel'})
            self.assertEqual(rects(user='a'), options | chosen | {'cancel'})
            self.assertEqual(rects(user='a', locked=True), chosen | {'cancel', 'accessibility'})
            # A user chosen from the list keeps Switch User.
            self.assertEqual(rects(users=two, user='b'), options | chosen | {'switch'})
            pictures = [self.picture(directory, secure=True, **state) for state in
                        ({'user': 'a'}, {'user': 'a', 'attention': True},
                         {'user': 'a', 'locked': True, 'attention': True},
                         {'user': 'b', 'locked': True, 'attention': True})]
            self.assertEqual(len(set(pictures)), 4)

    @staticmethod
    def picture(directory, size=SIZE, **state):
        path = Path(directory) / 'p.png'
        render(path, size, **state)
        return path.read_bytes()

    def changed(self, directory, state, **changes):
        """The rows and columns, (top, bottom, left, right), where CHANGES to STATE change the picture."""
        before, after = Path(directory) / 'before.png', Path(directory) / 'after.png'
        render(before, **state)
        render(after, **dict(state, **changes))
        a, b = screens.pixels(before), screens.pixels(after)
        rows = [y for y, (one, other) in enumerate(zip(a, b)) if one != other]
        if not rows:
            return None
        columns = [x for y in rows for x in range(len(a[y]) // 3) if a[y][3 * x:3 * x + 3] != b[y][3 * x:3 * x + 3]]
        return rows[0], rows[-1], min(columns), max(columns)

    @unittest.skipUnless(shutil.which('convert'), 'no ImageMagick')
    def test_caps_lock_and_tooltips(self):
        with tempfile.TemporaryDirectory() as directory:
            state = {'user': 'tester'}
            field = render(Path(directory) / 'a.png', rects=['password'], **state)['rects']['password']
            top, bottom, left, right = self.changed(directory, state, caps_lock=True)
            # The warning below the password field, centred.
            self.assertGreaterEqual(top, field[1] + field[3])
            self.assertLess(bottom, field[1] + 50)
            self.assertLess(abs((left + right) // 2 - SIZE[0] // 2), 10)
            # Below the pointer, and above it where that is off the screen.
            for name in ('accessibility', 'shutdown', 'more'):
                top, bottom, _, right = self.changed(directory, state, tip=[name, 500, 300])
                self.assertEqual((top, bottom), (318, bottom), name)
                self.assertLess(bottom, 345, name)
                top, bottom, _, _ = self.changed(directory, state, tip=[name, 500, SIZE[1] - 5])
                self.assertLess(bottom, SIZE[1] - 5, name)
                _, _, _, right = self.changed(directory, state, tip=[name, SIZE[0] - 2, 300])
                self.assertLess(right, SIZE[0], name)
            self.assertIsNone(self.changed(directory, state, tip=['password', 500, 300]))

    def test_logged_on(self):
        with tempfile.TemporaryDirectory() as directory:
            plain = {'users': [['a', None], ['b', None]]}
            logged = {'users': [['a', None], ['b', None, True]]}
            self.assertNotEqual(self.picture(directory, **plain), self.picture(directory, **logged))
            # Only in the list: the chosen user's screen is the same.
            self.assertEqual(self.picture(directory, user='b', **plain),
                             self.picture(directory, user='b', **logged))

    def test_status(self):
        with tempfile.TemporaryDirectory() as directory:
            pictures = [self.picture(directory, user='tester', status=WELCOME[0], phase=phase)
                        for phase in (0, 5, 18)]
            # 18 frames of the wait animation
            self.assertNotEqual(pictures[0], pictures[1])
            self.assertEqual(pictures[0], pictures[2])
            # Nothing of the screen behind it.
            self.assertEqual(self.picture(directory, users=[['a', None], ['b', None]], status=WELCOME[0]),
                             pictures[0])

    def test_without_the_files(self):
        with tempfile.TemporaryDirectory() as directory:
            done = subprocess.run([RENDER, directory, f'{directory}/a.png', '640x480', '{}'],
                                  capture_output=True, text=True)
            self.assertEqual(done.returncode, 1)
            self.assertIn('missing authui.dll, imageres.dll, basebrd.dll, user.bmp', done.stderr)


class Ease(unittest.TestCase):
    """The Ease of Access window through w7-render."""

    def setUp(self):
        if not has_ease():
            self.skipTest('no Utilman.exe in ASSETS')
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.path = Path(temporary.name) / 'a.png'
        names = ['window', 'cancel', 'apply', 'close'] + [f'option:{i}' for i in range(6)]
        self.rects = render(self.path, user='tester', ease={}, rects=names)['rects']
        self.rects['ok'] = ease_ok(self.rects)

    def ease(self, **ease):
        return render(self.path, user='tester', ease=ease)['ease']

    def click(self, *names, on=0):
        return self.ease(on=on, points=[list(centre(self.rects[name])) for name in names])

    def test_places(self):
        self.assertEqual(self.rects['window'], [100, 100, 506, 407])
        options = [self.rects[f'option:{i}'] for i in range(6)]
        self.assertEqual([b[1] - a[1] for a, b in zip(options, options[1:])], [45] * 5)
        self.assertEqual(self.rects['cancel'], [431, 466, 76, 23])
        self.assertEqual(self.rects['apply'], [512, 466, 76, 23])
        # On a small screen it is moved onto it.
        small = render(self.path, (500, 400), user='tester', ease={}, rects=['window'])['rects']
        self.assertEqual(small['window'][:2], [0, 0])
        if OUT:
            OUT.mkdir(parents=True, exist_ok=True)
            render(OUT / 'ease.png', user='tester', ease={'on': STICKY})

    def test_mouse(self):
        # Narrator, Magnifier, High Contrast and the On-Screen Keyboard cannot be chosen.
        for i in range(4):
            self.assertEqual(self.click(f'option:{i}'), {'on': 0, 'answers': [EASE_NOTHING]}, i)
        self.assertEqual(self.click('option:4'), {'on': STICKY, 'answers': [EASE_NOTHING]})
        self.assertEqual(self.click('option:4', 'option:5', 'ok'),
                         {'on': STICKY | FILTER, 'answers': [EASE_NOTHING, EASE_NOTHING, EASE_OK]})
        self.assertEqual(self.click('option:4', on=STICKY)['on'], 0)
        # OK and Apply are grey while nothing changed; Apply again once it is done.
        self.assertEqual(self.click('ok', 'apply')['answers'], [EASE_NOTHING] * 2)
        self.assertEqual(self.click('option:5', 'apply', 'apply', 'ok')['answers'],
                         [EASE_NOTHING, EASE_APPLY, EASE_NOTHING, EASE_NOTHING])
        self.assertEqual(self.click('cancel', 'close')['answers'], [EASE_CANCEL] * 2)

    def test_keys(self):
        # The focus starts on Cancel; Tab passes what is grey.
        self.assertEqual(self.ease(keys=['space'])['answers'], [EASE_CANCEL])
        self.assertEqual(self.ease(keys=['Return'])['answers'], [EASE_CANCEL])
        self.assertEqual(self.ease(keys=['Escape'])['answers'], [EASE_CANCEL])
        # Return on an option is the default button, OK.
        self.assertEqual(self.ease(keys=['Tab', 'space', 'Return']),
                         {'on': STICKY, 'answers': [EASE_NOTHING, EASE_NOTHING, EASE_OK]})
        self.assertEqual(self.ease(keys=['Tab', 'Tab', 'space', 'Return']),
                         {'on': FILTER, 'answers': [EASE_NOTHING] * 3 + [EASE_OK]})
        # Back from the first option to Apply.
        self.assertEqual(self.ease(keys=['Tab', 'space', 'ISO_Left_Tab', 'space', 'Return'])['answers'],
                         [EASE_NOTHING] * 3 + [EASE_APPLY, EASE_CANCEL])

    def test_drawing(self):
        def picture(**ease):
            render(self.path, user='tester', **ease)
            return self.path.read_bytes()

        self.assertEqual(len({picture(), picture(ease={}), picture(ease={'on': STICKY}),
                              picture(ease={'on': FILTER}), picture(ease={'keys': ['Tab']})}), 5)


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


@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
class SplashEnd(screens.Display):
    def test_behind_the_desktop(self):
        """The user's desktop stays on the root window, where the logon screen left "Welcome"."""
        (self.dir / 'user.reg').write_text(
            'WINE REGISTRY Version 2\n\n[Control Panel\\\\Colors] 1\n"Background"="200 30 40"\n')
        subprocess.run([SPLASH, 'desktop'], env=dict(self.env, WINEPREFIX=str(self.dir)), check=True, timeout=30)
        self.assertEqual({row[at:at + 3] for row in screens.pixels(self.shown('behind')) for at in (0, 1500, 3069)},
                         {bytes((200, 30, 40))})


@unittest.skipIf(Path('/etc/win4wine/win7-greeter.json').is_file(), 'the greeter is set up on this computer')
@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Greeter(screens.Greeter):
    NAME = 'win7-greeter'
    render = staticmethod(render)

    def setUp(self):
        super().setUp()
        # Not in name order: the greeter sorts them.
        self.fake = {'users': [{'name': 'ben', 'password': 'b pw', 'session': 'xp-shell'},
                               {'name': 'Anna', 'password': 'apw',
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

    def test_full_names(self):
        """The full name is shown; the order is by login name, which the session is started for."""
        self.start(users=[{'name': 'zed', 'display': 'Adam Brown', 'password': 'z'},
                          {'name': 'amy', 'display': 'Zoe Young', 'password': 'a'},
                          {'name': 'ben', 'password': 'b'}])
        # w7-render draws a user's name: here the one that is to be shown.
        self.users = [['Zoe Young', None], ['ben', None], ['Adam Brown', None]]
        self.check('full-list', focus='tiles', selected=0)
        self.xdo('key', 'End', 'Return')
        self.check('full-user', user='Adam Brown')
        self.xdo('type', 'z')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session zed windows7-shell'])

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

    def submitted(self, session):
        """The greeter started SESSION and left "Welcome" on the screen."""
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged([session])
        got = screens.pixels(self.shown('welcome'))
        for line in WELCOME:
            render(self.dir / 'w.png', **self.state(status=line))
            if screens.pixels(self.dir / 'w.png') == got:
                return
        self.fail('the screen left behind is not "Welcome"')

    def without_a_password(self):
        self.users = [['Anna', None], ['ben', None]]
        self.start(users=[self.fake['users'][1], {'name': 'ben', 'password': ''}])
        self.check('list', focus='tiles', selected=0)

    def test_without_a_password_the_keyboard(self):
        self.without_a_password()
        self.xdo('key', 'Right')
        self.xdo('key', 'Return')
        self.submitted('session ben windows7-shell')

    def test_without_a_password_the_mouse(self):
        self.without_a_password()
        x, y = centre(self.rect('tile:1', focus='tiles'))
        self.xdo('mousemove', x, y, 'click', 1)
        self.submitted('session ben windows7-shell')

    def test_the_only_user_without_a_password(self):
        """Shown, not logged on by itself: that would bring back a session just logged off."""
        self.users = [['ben', None]]
        self.start(users=[{'name': 'ben', 'password': ''}])
        self.check('small', listing=True, focus='tiles', selected=0)
        time.sleep(1.5)
        self.assertIsNone(self.greeter.poll())
        self.assertEqual(self.log(), [])
        self.xdo('key', 'Return')
        self.submitted('session ben windows7-shell')

    def test_logged_on(self):
        self.users = [['Anna', None, False], ['ben', None, True]]
        self.start(users=[self.fake['users'][1], dict(self.fake['users'][0], logged_in=True)])
        self.check('list', focus='tiles', selected=0)

    def test_the_menu_over_the_buttons(self):
        self.start(can_suspend=False)
        x, y = centre(self.rect('more', focus='tiles'))
        self.xdo('mousemove', x, y, 'click', 1)
        self.check('menu', focus='more', selected=0, hover='more', menu=menu(sleep=False))

    def test_tooltips_and_caps_lock(self):
        self.start(select='Anna')
        x, y = centre(self.rect('accessibility', user='Anna'))
        self.xdo('mousemove', x, y)
        time.sleep(0.3)
        self.check('tip', user='Anna', hover='accessibility', tip=['accessibility', x, y])
        # Gone with the pointer, and with a key.
        self.xdo('mousemove', 5, 5)
        self.check('gone', user='Anna')
        self.xdo('mousemove', x, y)
        time.sleep(0.3)
        self.xdo('key', 'x')
        self.check('key', user='Anna', password='x', hover='accessibility')
        self.xdo('key', 'Caps_Lock')
        self.check('caps', user='Anna', password='x', hover='accessibility', caps_lock=True)
        self.xdo('key', 'Caps_Lock')
        self.check('caps-off', user='Anna', password='x', hover='accessibility')

    @unittest.skipIf(ctypes.util.find_library('X11') is None, 'no libX11')
    def test_ease_of_access(self):
        if not has_ease():
            # The button then does nothing.
            self.start()
            x, y = centre(self.rect('accessibility', focus='tiles'))
            self.xdo('mousemove', x, y, 'click', 1)
            self.assertIsNone(self.greeter.poll())
            self.skipTest('no Utilman.exe in ASSETS')
        self.start(users=[{'name': 'Anna', 'password': 'A'}, {'name': 'ben', 'password': ''}])
        self.assertEqual(key_help(self.display), 0)
        x, y = centre(self.rect('accessibility', focus='tiles'))
        rects = render(self.dir / 'r.png', **self.state(
            ease={}, rects=['option:4', 'option:5', 'cancel', 'apply']))['rects']
        rects['ok'] = ease_ok(rects)

        def click(name):
            self.xdo('mousemove', *centre(rects[name]), 'click', 1)

        def open_window():
            self.xdo('mousemove', x, y, 'click', 1)

        open_window()
        # The focus stays on the button under the window; the pointer is on that button.
        self.check('ease', focus='accessibility', selected=0, hover='accessibility', ease={})
        # Cancel changes nothing.
        click('option:5')
        click('cancel')
        self.assertEqual(key_help(self.display), 0)
        open_window()
        click('option:5')
        click('apply')
        self.assertEqual(key_help(self.display), FILTER)
        click('option:5')
        click('option:4')
        click('ok')
        self.assertEqual(key_help(self.display), STICKY)
        # Really on: Shift, let go, then the letter is a capital one, which is Anna's password.
        # (No keys together before that: they turn Sticky Keys off, as in Windows.)
        x, y = centre(self.rect('tile:0', focus='tiles'))
        self.xdo('mousemove', x, y, 'click', 1)
        self.xdo('key', 'shift')
        self.xdo('key', 'a')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session Anna windows7-shell'])
        # Off again for the session.
        self.assertEqual(key_help(self.display), 0)

    def test_the_usual_greeter_where_it_cannot_run(self):
        self.assertIn('win7-greeter: the logon screen is not available (missing',
                      self.usual_greeter(GREETER, '--assets', str(self.dir / 'none')))
        self.assertIn('cannot start (no display)',
                      self.usual_greeter(GREETER, '--assets', str(ASSETS), DISPLAY=None))


def key_help(display):
    """Sticky Keys (1) and Filter Keys (2) of the X server, as its keyboard extension has them."""
    class Mods(ctypes.Structure):
        _fields_ = [('mask', ctypes.c_ubyte), ('real_mods', ctypes.c_ubyte), ('vmods', ctypes.c_ushort)]

    class Controls(ctypes.Structure):   # the start of XkbControlsRec
        _fields_ = [('mk_dflt_btn', ctypes.c_ubyte), ('num_groups', ctypes.c_ubyte),
                    ('groups_wrap', ctypes.c_ubyte), ('internal', Mods), ('ignore_lock', Mods),
                    ('enabled_ctrls', ctypes.c_uint)]

    class Keyboard(ctypes.Structure):   # the start of XkbDescRec
        _fields_ = [('dpy', ctypes.c_void_p), ('flags', ctypes.c_ushort), ('device_spec', ctypes.c_ushort),
                    ('min_key_code', ctypes.c_ubyte), ('max_key_code', ctypes.c_ubyte),
                    ('ctrls', ctypes.POINTER(Controls))]

    x = ctypes.CDLL(ctypes.util.find_library('X11'))
    x.XOpenDisplay.restype = ctypes.c_void_p
    x.XOpenDisplay.argtypes = [ctypes.c_char_p]
    x.XkbGetMap.restype = ctypes.POINTER(Keyboard)
    x.XkbGetMap.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint]
    x.XkbGetControls.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(Keyboard)]
    x.XkbFreeKeyboard.argtypes = [ctypes.POINTER(Keyboard), ctypes.c_uint, ctypes.c_int]
    x.XCloseDisplay.argtypes = [ctypes.c_void_p]
    server = x.XOpenDisplay(display.encode())
    assert server, display
    try:
        keyboard = x.XkbGetMap(server, 0, 0x100)   # XkbUseCoreKbd
        assert keyboard and x.XkbGetControls(server, 0xf8001fff, keyboard) == 0
        enabled = keyboard.contents.ctrls.contents.enabled_ctrls
        x.XkbFreeKeyboard(keyboard, 0, True)
    finally:
        x.XCloseDisplay(server)
    # XkbStickyKeysMask, XkbBounceKeysMask
    return (STICKY if enabled & 1 << 3 else 0) | (FILTER if enabled & 1 << 2 else 0)


@unittest.skipIf(CONFIG.exists(), 'the greeter is set up on this computer')
@unittest.skipUnless(os.access(CONFIG.parent, os.W_OK), f'{CONFIG.parent} is not writable')
@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
class CtrlAltDelete(screens.Greeter):
    """"ctrl_alt_del": true in the configuration."""
    NAME = 'win7-greeter'
    render = staticmethod(render)
    start, state, rect, check, submitted = (Greeter.start, Greeter.state, Greeter.rect, Greeter.check,
                                            Greeter.submitted)

    def setUp(self):
        super().setUp()
        CONFIG.write_text(json.dumps({'assets': str(ASSETS), 'ctrl_alt_del': True}))
        self.addCleanup(CONFIG.unlink)
        self.fake = {'users': [{'name': 'Anna', 'password': 'apw'}, {'name': 'ben', 'password': ''}],
                     'sessions': ['windows7-shell'], 'default': 'windows7-shell', 'can_suspend': True}
        self.users = [['Anna', None], ['ben', None]]

    def check(self, name, **state):
        Greeter.check(self, name, secure=True, **state)

    def rect(self, name, **state):
        return Greeter.rect(self, name, secure=True, **state)

    def press(self):
        self.xdo('key', 'ctrl+alt+Delete')

    def test_users(self):
        self.start()
        self.check('press', attention=True)
        # Nothing of the list is there yet.
        self.xdo('key', 'Return')
        self.check('still', attention=True)
        self.press()
        self.check('list', focus='tiles', selected=0)
        self.xdo('key', 'Escape')
        self.check('escaped', attention=True)
        self.press()
        x, y = centre(self.rect('cancel', focus='tiles'))
        self.xdo('mousemove', x, y, 'click', 1)
        self.check('cancelled', attention=True)
        self.xdo('mousemove', 5, 5)
        self.press()
        self.xdo('key', 'Return')
        # A chosen user: Switch User back to the list.
        self.check('anna', user='Anna')
        self.xdo('key', 'Escape')
        self.check('back', focus='tiles', selected=0)
        self.xdo('type', ' ')
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session Anna windows7-shell'])

    def test_one_user(self):
        self.users = [['Anna', None]]
        self.start(users=[self.fake['users'][0]])
        self.check('press', attention=True)
        self.press()
        self.check('anna', user='Anna')
        self.xdo('key', 'Escape')
        self.check('escaped', attention=True)
        self.press()
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session Anna windows7-shell'])

    def test_one_user_without_a_password(self):
        self.users = [['ben', None]]
        self.start(users=[self.fake['users'][1]])
        self.check('press', attention=True)
        self.press()
        self.check('small', listing=True, focus='tiles', selected=0)
        self.assertEqual(self.log(), [])
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session ben windows7-shell'])


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    ASSETS = Path(sys.argv.pop(1)).resolve(strict=True)
    # OUTDIR, not a test's name (Layout.test_places, Greeter...)
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-') and \
            sys.argv[1].split('.')[0] not in ('Layout', 'Ease', 'Splash', 'SplashEnd', 'Greeter', 'CtrlAltDelete'):
        OUT = Path(sys.argv.pop(1))
    for program in (GREETER, RENDER, SPLASH):
        if not os.access(program, os.X_OK):
            sys.exit(f'{program} is not built (bridge-wm/build.sh)')
    unittest.main()
