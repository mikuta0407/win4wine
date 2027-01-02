#!/usr/bin/env python3
"""Windows 2000's logon screens: their layout (greeter/w2kdialog.c, through
tests/w2k-render.c), the greeter (greeter/win2k-greeter.c) on an X server of
its own (Xvfb) with a stand-in for LightDM (WIN4WINE_GREETER_FAKE,
greeter/ldm.c), the session's Ctrl+Alt+Delete dialog
(greeter/win2k-security.c) and the other programs' pictures: the status
dialog (greeter/w2k-splash.c), the lock screen (greeter/shell-lock.c --shell
win2k) and the permission prompt (greeter/permission-w2k.c).

    tests/win2k_greeter.py ASSETS [OUTDIR]   (`w4w extract-win2k`'s output)

The dialogs are laid out from msgina.dll's templates by the rules yuyukkuri
measured on Windows 2000 for PR #14; at 1024x768 in Japanese the frames'
places below are those of the PR's pictures, which the C drawing matches to
the pixel. What the greeter shows is compared with the library's picture of
that state. With OUTDIR the pages are also written as PNG files.

It runs .local/bridge/{win2k-greeter,w2k-render,win2k-security,w2k-splash,
shell-lock,xp-permission} (bridge-wm/build.sh) and needs Xvfb, xdotool and
ImageMagick's import for the greeter's part, which is skipped where the
greeter is set up (/etc/win4wine/win2k-greeter.json): its files would be the
ones drawn.
"""
import json
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
import screens  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
BRIDGE = ROOT / '.local/bridge'
GREETER = os.environ.get('WIN4WINE_WIN2K_GREETER', str(BRIDGE / 'win2k-greeter'))
RENDER = str(BRIDGE / 'w2k-render')
ASSETS = OUT = None
LANG = 'ja'
SIZE = (1024, 768)
OK, CANCEL = 1, 2
SHUTDOWN, USERNAME, PASSWORD, DOMAIN, DIALUP, OPTIONS = 1501, 1502, 1503, 1504, 1505, 1514
ACTION = 2201
HELP = 2410  # the welcome dialog's link
LOCK, LOGOFF, SHUTDOWN_DIALOG, CHANGE_PASSWORD, TASK_MANAGER = range(1800, 1805)
WRONG = [1501, 1505]  # msgina's "Logon Message" and the message of a wrong password


def render(path, size=SIZE, **state):
    done = subprocess.run([RENDER, str(ASSETS), LANG, str(path), '%dx%d' % size, json.dumps(state)],
                          capture_output=True, text=True, check=True, env=dict(os.environ, HOME=tempfile.gettempdir()))
    return json.loads(done.stdout)


def keep(path, name):
    if OUT:
        OUT.mkdir(parents=True, exist_ok=True)
        shutil.copy(path, OUT / name)


class Layout(unittest.TestCase):
    def test_pages(self):
        # The frames' outer rectangles at 1024x768 in Japanese, as in the PR's pictures (the
        # locked and unlock dialogs are inferred: no Windows 2000 was at hand to measure them).
        expected = {'welcome': [269, 185, 486, 213], 'logon': [269, None, 486, 221],   # its top: below
                    'shutdown': [269, 170, 486, 257], 'locked': [269, 182, 486, 222],
                    'unlock': [269, 161, 486, 283], 'security': [269, 162, 486, 281],
                    'logoff': [344, 217, 335, 115]}
        with tempfile.TemporaryDirectory() as directory:
            for page, outer in expected.items():
                name = f'{LANG}-{page}.png'
                info = render(Path(directory) / name, page=page, user='user', domain='HOST')
                if LANG == 'ja':
                    self.assertEqual([a if b is not None else b for a, b in zip(info['outer'], outer)], outer, page)
                    self.assertEqual(info['base'], [7, 12], 'MS UI Gothic 9 pt')
                x, y = info['outer'][:2]
                self.assertEqual(info['client'], [x + 3, y + 22], page)
                keep(Path(directory) / name, name)
            info = render(Path(directory) / 'expanded.png', page='logon', expanded=True)
            keep(Path(directory) / 'expanded.png', f'{LANG}-logon-expanded.png')
            self.assertEqual(info['tab'], [USERNAME, PASSWORD, DIALUP, OK, SHUTDOWN, OPTIONS])
            # Options does not move the dialog (measured on Windows 2000 SP4 in English).
            self.assertEqual(info['outer'][:3], render(Path(directory) / 'a.png', page='logon')['outer'][:3])
            self.assertEqual(render(Path(directory) / 'a.png', page='logon')['tab'], [USERNAME, PASSWORD, OK, OPTIONS])
            self.assertEqual(render(Path(directory) / 'a.png', page='security')['tab'],
                             [LOCK, LOGOFF, SHUTDOWN_DIALOG, CHANGE_PASSWORD, TASK_MANAGER, CANCEL])
            self.assertEqual(render(Path(directory) / 'a.png', page='unlock')['tab'], [1953, 1954, OK, CANCEL])

    def test_hits(self):
        with tempfile.TemporaryDirectory() as directory:
            info = render(Path(directory) / 'a.png', page='logon', expanded=True)
            x, y, w, h = info['outer']
            points = [[px, py] for py in range(y, y + h, 4) for px in range(x, x + w, 4)]
            hits = render(Path(directory) / 'a.png', page='logon', expanded=True, points=points)['hits']
            # Cancel is disabled in msgina's logon dialog.
            self.assertEqual(set(hits), {0, USERNAME, PASSWORD, DIALUP, OK, SHUTDOWN, OPTIONS})
            # Nothing sticks out of the dialog, whatever the media's language.
            x, y, w, h = info['outer']
            beside = [[x + w + 2, row] for row in range(y, y + h)]
            self.assertEqual(set(render(Path(directory) / 'a.png', page='logon', points=beside)['hits']), {0})
            self.assertEqual(set(render(Path(directory) / 'a.png', page='welcome', points=points)['hits']), {0, HELP})
            self.assertEqual(set(render(Path(directory) / 'a.png', page='none', points=points)['hits']), {0})

    def test_without_the_files(self):
        with tempfile.TemporaryDirectory() as directory:
            done = subprocess.run([RENDER, directory, 'ja', f'{directory}/a.png', '640x480', '{}'],
                                  capture_output=True, text=True, env=dict(os.environ, HOME=directory))
            self.assertEqual(done.returncode, 1)
            self.assertIn('missing system32/msgina.dll, fonts/tahoma.ttf, fonts/tahomabd.ttf', done.stderr)


class Programs(unittest.TestCase):
    """The pictures of the other programs, drawn without a display."""

    def run_program(self, name, *arguments):
        with tempfile.TemporaryDirectory() as home:
            done = subprocess.run([str(BRIDGE / name), *arguments], capture_output=True, text=True, timeout=60,
                                  env=dict(os.environ, HOME=home, LANG='ja_JP.UTF-8' if LANG == 'ja' else 'en_US.UTF-8'))
        self.assertEqual(done.returncode, 0, done.stderr)
        return done

    def test_pictures(self):
        with tempfile.TemporaryDirectory() as directory:
            pictures = []
            for word in ('logon', 'logoff', 'saving', 'shutdown'):
                path = Path(directory) / f'splash-{word}.png'
                self.run_program('w2k-splash', 'logon', '--assets', str(ASSETS), '--lang', LANG, '--render', str(path),
                                 '--size', '1024x768', '--word', word)
                pictures.append(path)
            for page in ('security', 'logoff', 'shutdown'):
                path = Path(directory) / f'security-{page}.png'
                self.run_program('win2k-security', '--assets', str(ASSETS), '--lang', LANG, '--render', str(path),
                                 '--size', '1024x768', '--page', page, '--logon-time', '1797000000')
                pictures.append(path)
            for state in ('locked', 'unlock', 'wrong'):
                path = Path(directory) / f'lock-{state}.png'
                self.run_program('shell-lock', '--shell', 'win2k', '--assets', str(ASSETS), '--lang', LANG,
                                 '--render', str(path), '--size', '1024x768', '--state', state)
                pictures.append(path)
            path = Path(directory) / 'permission.png'
            request = {'cookie': 'c', 'message': 'Authentication is required to run gparted as the super user',
                       'action': 'org.gnome.gparted', 'program': '/usr/bin/gparted',
                       'users': [{'uid': 1000, 'name': 'anna', 'fullname': ''}]}
            with tempfile.TemporaryDirectory() as home:
                done = subprocess.run([str(BRIDGE / 'xp-permission'), '--assets', str(ASSETS), '--preview', str(path),
                                       '--state', json.dumps({'password': 'abc', 'ready': True, 'caret': True})],
                                      input=json.dumps(request) + '\n', capture_output=True, text=True, timeout=60,
                                      env=dict(os.environ, HOME=home))
            self.assertTrue(path.exists(), done.stdout + done.stderr)
            pictures.append(path)
            for path in pictures:
                self.assertGreater(path.stat().st_size, 4000, path.name)
                keep(path, f'{LANG}-{path.name}')
            # The splash's lines differ; the dialogs around them do not.
            self.assertEqual(len({p.read_bytes() for p in pictures[:4]}), 4)

    def test_starting_up(self):
        """The file that greeter/last-picture.c shows between the boot screen and the logon screen."""
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'starting-up'
            self.run_program('w2k-splash', 'starting-up', str(ASSETS), str(path), LANG)
            data = path.read_bytes()
        magic, _, w, h, x, y, strip_w, strip_h, frames = struct.unpack_from('=9I', data)
        self.assertEqual(magic.to_bytes(4, 'little'), b'WSU1')
        self.assertEqual(len(data), 36 + 4 * (w * h + strip_w * strip_h * frames))
        self.assertTrue(frames > 1 and x + strip_w <= w and y + strip_h <= h)

    def test_the_users_desktop(self):
        """It is behind the status dialog until the settings are saved (seen on Windows 2000 SP4)."""
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / 'user.reg').write_text(
                'WINE REGISTRY Version 2\n\n[Control Panel\\\\Colors] 1\n"Background"="200 30 40"\n')
            for word, color in (('logon', (200, 30, 40)), ('logoff', (200, 30, 40)), ('saving', (200, 30, 40)),
                                ('shutdown', (58, 110, 165))):
                path = Path(directory) / f'{word}.png'
                subprocess.run([str(BRIDGE / 'w2k-splash'), 'logon', '--assets', str(ASSETS), '--lang', LANG, '--render',
                                str(path), '--size', '640x480', '--word', word], check=True, timeout=60,
                               env=dict(os.environ, HOME=directory, WINEPREFIX=directory))
                self.assertEqual(tuple(screens.pixels(path)[0][:3]), color, word)

    def test_splash_without_the_files(self):
        with tempfile.TemporaryDirectory() as home:
            done = subprocess.run([str(BRIDGE / 'w2k-splash'), 'logon'], capture_output=True, text=True,
                                  env=dict({k: v for k, v in os.environ.items() if k != 'WINEPREFIX'}, HOME=home,
                                           XDG_CONFIG_HOME=home))
        if Path('/etc/win4wine/win2k-greeter.json').is_file():
            self.skipTest('the greeter is set up on this computer')
        self.assertEqual(done.returncode, 2)


@unittest.skipIf(Path('/etc/win4wine/win2k-greeter.json').is_file(), 'the greeter is set up on this computer')
@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Greeter(screens.Greeter):
    NAME = 'win2k-greeter'
    render = staticmethod(render)

    def setUp(self):
        super().setUp()
        self.fake = {'users': [{'name': 'anna', 'display': 'Anna Lee', 'password': 'apw',
                                'session': 'win2k-shell-wayland'},
                               {'name': 'ben', 'password': 'b pw', 'session': 'xp-shell'}],
                     'sessions': ['win2k-shell', 'win2k-shell-wayland', 'xp-shell'], 'default': 'win2k-shell',
                     'can_suspend': True}
        self.host = socket.gethostname()

    def start(self, *options, **changes):
        self.launch(GREETER, '--assets', str(ASSETS), '--lang', LANG, *options, **changes)

    def check(self, name, **state):
        """The screen is the library's picture of STATE."""
        state = dict({'domain': self.host, 'can_sleep': True}, **state)
        # The caret of an edit blinks (and stays as it was under a message): either of its two pictures.
        blinking = state.get('focus') in (USERNAME, PASSWORD, 1953, 1954)
        self.compare(name, state, blinking)

    def place(self, **state):
        return render(self.dir / 'g.png', **state)['outer'][:2]

    def from_place_of(self, other, **state):
        """STATE's way from its first place to the dialog of the state OTHER: "moved"."""
        return [a - b for a, b in zip(self.place(**other), self.place(**state))]

    def test_passwords(self):
        self.start()
        # msgina's logon dialog at once (no Ctrl+Alt+Delete by default), LightDM's first user.
        self.check('logon', page='logon', user='anna', focus=PASSWORD)
        self.xdo('type', 'wrong')
        self.xdo('key', 'BackSpace')
        self.check('typed', page='logon', user='anna', focus=PASSWORD, password='wron', typed=True)
        self.xdo('key', 'Return')
        time.sleep(0.5)
        # msgina's message box; the dialog behind it is disabled, and keeps the password until it is closed.
        behind = dict(page='logon', user='anna', focus=PASSWORD, password='wron', authenticating=True)
        self.check('message', **behind, message_strings=WRONG)
        self.xdo('type', 'x')  # nothing under the message
        self.check('message-still', **behind, message_strings=WRONG)
        self.xdo('key', 'Return')
        self.check('again', page='logon', user='anna', focus=PASSWORD)
        self.xdo('type', 'apw')
        x, y = self.centre(OK, page='logon')
        self.xdo('mousemove', x, y)
        self.xdo('mousedown', 1)
        self.check('pressed', page='logon', user='anna', focus=OK, pressed=OK, password='apw')
        self.xdo('mouseup', 1)
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session anna win2k-shell-wayland'])
        # msgina's status dialog stays on the root window, moving, until the splash goes on with the same one.
        self.assertIn('ESETROOT_PMAP_ID(PIXMAP)', self.tool('xprop', '-root'))
        splash = self.dir / 'splash.png'
        subprocess.run([str(BRIDGE / 'w2k-splash'), 'logon', '--assets', str(ASSETS), '--lang', LANG, '--render',
                        str(splash), '--size', '%dx%d' % SIZE, '--word', 'logon'],
                       check=True, timeout=60,
                       env=dict({k: v for k, v in os.environ.items() if k != 'WINEPREFIX'}, HOME=str(self.dir)))
        self.moving('status', splash, render(self.dir / 'g.png', page='status', line='')['strip'])

    def moving(self, name, expected, strip):
        """The screen is the picture EXPECTED, but for the rows of the moving STRIP."""
        _, y, _, h = strip
        first, second = [screens.pixels(self.shown(f'{name}-{i}')) for i in range(2)]
        wanted = screens.pixels(expected)
        for got in (first, second):
            self.assertEqual([i for i, row in enumerate(got) if row != wanted[i] and not y <= i < y + h], [], name)
        self.assertNotEqual(first[y:y + h], second[y:y + h], f'{name}: the strip stands still')

    def test_checking_the_password(self):
        # The disabled dialog's strip moves during the check (seen on Windows 2000 SP4).
        self.fake['check_ms'] = '4000'
        self.start()
        self.check('logon', page='logon', user='anna', focus=PASSWORD)
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        time.sleep(0.3)
        behind = self.dir / 'behind.png'
        state = dict(page='logon', user='anna', domain=self.host, can_sleep=True, focus=PASSWORD, password='apw',
                     authenticating=True, caret=False)
        render(behind, **state)
        # The strip is under the banner: where two moments differ.
        first, second = [screens.pixels(self.shown(f'checking-{i}')) for i in range(2)]
        rows = [i for i, row in enumerate(first) if row != second[i]]
        self.assertTrue(rows and rows[-1] - rows[0] < 5, rows)
        self.moving('checking', behind, [0, rows[0] - 2, 0, 9])
        self.assertEqual(self.greeter.wait(timeout=10), 0)

    def test_ctrl_alt_delete_and_the_keyboard(self):
        self.start('--ctrl-alt-del', select='ben')
        self.check('welcome', page='welcome', user='ben')
        self.xdo('key', 'a')  # nothing before Ctrl+Alt+Delete
        self.xdo('click', 1)
        self.check('still', page='welcome', user='ben')
        self.xdo('key', 'ctrl+alt+Delete')
        moved = self.from_place_of(dict(page='welcome'), page='logon')   # where the welcome dialog was
        # Cancel goes back (seen on Windows 2000 SP4).
        logon = dict(page='logon', user='ben', focus=PASSWORD, moved=moved, can_cancel=True)
        self.check('logon', **logon)
        self.xdo('key', 'Escape')
        self.check('back', page='welcome', user='ben')
        self.xdo('key', 'ctrl+alt+Delete')
        self.check('logon-again', **logon)
        self.xdo('key', 'shift+Tab')
        self.check('name', **dict(logon, focus=USERNAME))
        for _ in range(3):
            self.xdo('key', 'BackSpace')
        self.xdo('type', 'anna')
        self.xdo('key', 'Tab')
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session anna win2k-shell-wayland'])

    def test_logon_help(self):
        """The welcome dialog's link (seen on Windows 2000 SP4)."""
        self.start('--ctrl-alt-del')
        self.check('welcome', page='welcome', user='anna')
        self.xdo('key', 'Return')
        shots = [screens.pixels(self.shown(f'help-{i}')) for i in range(6)]
        self.assertTrue(any(shot != shots[0] for shot in shots[1:]))   # the keys are pressed
        place = render(self.dir / 'help.png', page='help', under='welcome', user='anna')
        self.assertEqual(place['tab'], [OK])
        drawn = screens.pixels(self.dir / 'help.png')
        x, y = place['outer'][:2]
        self.assertEqual([row[:3 * (x + 50)] for row in shots[0][:y + 40]], [row[:3 * (x + 50)] for row in drawn[:y + 40]])
        self.xdo('key', 'Escape')
        self.check('closed', page='welcome', user='anna')
        closed = screens.pixels(self.shown('before'))
        x, y, w, h = render(self.dir / 'hits.png', page='welcome', user='anna')['outer']
        points = [[px, py] for py in range(y, y + h, 6) for px in range(x, x + w, 12)]
        hits = render(self.dir / 'hits.png', page='welcome', user='anna', points=points)['hits']
        self.xdo('mousemove', *points[hits.index(HELP)], 'click', 1, 'mousemove', 1, 1)
        self.assertNotEqual(screens.pixels(self.shown('clicked')), closed)
        self.xdo('key', 'Escape')
        self.check('closed-again', page='welcome', user='anna')

    def test_the_last_user(self):
        # As Windows 2000: the user who last logged on from this screen, not LightDM's first.
        state = self.dir / 'last-user'
        self.fake['users'].reverse()
        self.start(state=str(state))
        self.check('first', page='logon', user='ben', focus=PASSWORD)
        self.xdo('key', 'shift+Tab')
        for _ in range(3):
            self.xdo('key', 'BackSpace')
        self.xdo('type', 'anna')
        self.xdo('key', 'Tab')
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.assertEqual(state.read_text(), 'anna')
        self.start()
        self.check('again', page='logon', user='anna', focus=PASSWORD)

    def test_moving_the_dialog(self):
        self.start()
        state = dict(page='logon', user='anna', focus=PASSWORD)
        self.check('first', **state)
        x, y = self.place(page='logon')
        # Not by the client area, nor by the frame round the caption
        for name, at in (('client', (x + 20, y + 60)), ('above', (x + 60, y + 2)), ('left', (x + 2, y + 10)),
                         ('below', (x + 60, y + 22))):
            self.xdo('mousemove', *at, 'mousedown', 1, 'mousemove', at[0] + 30, at[1] + 30, 'mouseup', 1)
            self.check(name, **state)
        self.xdo('mousemove', x + 60, y + 10, 'mousedown', 1, 'mousemove', x + 100, y + 40, 'mousemove', x - 40, y + 130)
        self.check('held', **state, moved=[-100, 120])
        self.xdo('mouseup', 1, 'mousemove', x, y)
        self.check('moved', **state, moved=[-100, 120])
        self.xdo('mousemove', *self.centre(OPTIONS, page='logon', moved=[-100, 120]), 'click', 1)
        # Its corner stays.
        moved = self.from_place_of(dict(page='logon', moved=[-100, 120]), page='logon', expanded=True)
        logon = dict(page='logon', user='anna', focus=OPTIONS, expanded=True, moved=moved)
        self.check('expanded', **logon)
        # Shut Down opens at its own place, and cannot be moved.
        self.xdo('mousemove', *self.centre(SHUTDOWN, page='logon', expanded=True, moved=moved), 'click', 1)
        behind = dict(under='logon', under_moved=moved, expanded=True)
        self.check('shutdown', page='shutdown', user='anna', focus=ACTION, **behind)
        x, y = self.place(page='shutdown')
        self.xdo('mousemove', x + 60, y + 10, 'mousedown', 1, 'mousemove', x + 100, y + 40, 'mouseup', 1)
        self.check('shutdown-stays', page='shutdown', user='anna', focus=ACTION, **behind)
        self.xdo('key', 'Escape')
        self.check('cancelled', **dict(logon, focus=SHUTDOWN))

    def test_moving_a_message(self):
        self.start()
        self.xdo('type', 'wrong')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        state = dict(page='logon', user='anna', focus=PASSWORD)
        behind = dict(state, password='wrong', authenticating=True, message_strings=WRONG)
        self.check('message', **behind)
        x, y = self.render(self.dir / 'g.png', domain=self.host, **behind)['message'][:2]
        self.xdo('mousemove', x + 60, y + 10, 'mousedown', 1, 'mousemove', x + 130, y + 90, 'mouseup', 1)
        self.check('moved', **behind, message_moved=[x + 70, y + 80])
        self.xdo('key', 'Return')
        self.check('closed', **state)
        self.xdo('type', 'wrong')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        self.check('again', **behind)   # at its first place

    def test_options_and_shut_down(self):
        self.start()
        self.xdo('key', 'alt+o')
        self.check('expanded', page='logon', user='anna', focus=OPTIONS, expanded=True)
        self.xdo('key', 'alt+d')
        self.check('dialup', page='logon', user='anna', focus=DIALUP, expanded=True, dialup=True)
        x, y = self.centre(SHUTDOWN, page='logon', expanded=True)
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        self.check('shutdown', page='shutdown', user='anna', focus=ACTION)
        self.xdo('key', 'Down')
        self.xdo('key', 'Down')
        self.check('standby', page='shutdown', user='anna', focus=ACTION, action=2)
        self.xdo('key', 'Return')
        self.logged(['suspend'])
        self.check('woken', page='logon', user='anna', focus=PASSWORD, expanded=True, dialup=True)
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        self.xdo('key', 'Escape')
        self.check('cancelled', page='logon', user='anna', focus=SHUTDOWN, expanded=True, dialup=True)
        self.xdo('key', 'space')
        # The drop-down list.
        self.xdo('key', 'alt+Down')
        self.check('open', page='shutdown', user='anna', focus=ACTION, combo_open=True, highlight=0)
        self.xdo('key', 'Down')
        self.xdo('key', 'Return')
        self.check('restart', page='shutdown', user='anna', focus=ACTION, action=1)
        x, y = self.centre(OK, page='shutdown')
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        self.logged(['suspend', 'restart'])
        # The dialog stays until the computer is off, also when LightDM ends its programs.
        self.greeter.terminate()
        time.sleep(0.5)
        self.assertIsNone(self.greeter.poll())
        self.greeter.kill()

    def test_the_usual_greeter_where_it_cannot_run(self):
        self.assertIn('win2k-greeter: the logon screen is not available (missing',
                      self.usual_greeter(GREETER, '--assets', str(self.dir / 'none')))
        self.assertIn('cannot start (no display)',
                      self.usual_greeter(GREETER, '--assets', str(ASSETS), DISPLAY=None))


@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Security(screens.Display):
    """Ctrl+Alt+Delete's dialog in the session: what it asks of the session through the IPC directory."""

    def start(self):
        self.ipc = self.dir / 'ipc'
        self.ipc.mkdir()
        self.dialog = subprocess.Popen([str(BRIDGE / 'win2k-security'), '--ipc', str(self.ipc), '--assets',
                                        str(ASSETS), '--lang', LANG, '--logon-time', '1797000000'], env=self.env,
                                       stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop, self.dialog)
        self.wait_for_window('win2k-security')

    def ended(self):
        self.assertEqual(self.dialog.wait(timeout=10), 0)

    def test_lock(self):
        self.start()
        self.xdo('key', 'Return')  # Lock Computer has the focus
        self.ended()
        self.assertEqual((self.ipc / 'lock-request').read_text(), 'lock\n')

    def corner(self, name):
        """The top left corner of what is on the desktop's colour."""
        rows = screens.pixels(self.shown(name))
        size = len(rows[0]) // self.SIZE[0]
        plain = rows[-1]
        ys = [y for y, row in enumerate(rows) if row != plain]
        return min(i // size for y in ys for i in range(len(plain)) if rows[y][i] != plain[i]), ys[0]

    def drag(self, x, y, dx, dy):
        self.xdo('mousemove', x + 60, y + 10, 'mousedown', 1, 'mousemove', x + 60 + dx, y + 10 + dy, 'mouseup', 1)

    def test_moving_the_dialogs(self):
        self.start()
        x, y = self.corner('security')
        self.drag(x, y, 40, 60)
        self.assertEqual(self.corner('moved'), (x + 40, y + 60))
        self.xdo('key', 'alt+l', 'key', 'Escape')
        self.assertEqual(self.corner('back'), (x + 40, y + 60))

    @unittest.skipUnless(Path('/etc/pam.d/win4wine-lock').is_file(), 'the lock screen is not set up on this computer')
    def test_moving_the_lock_screens_dialogs(self):
        """Computer Locked and Unlock Computer: each opens at its first place, as on Windows (measured)."""
        self.env.pop('WINEPREFIX', None)
        lock = subprocess.Popen([str(BRIDGE / 'shell-lock'), '--shell', 'win2k', '--assets', str(ASSETS), '--lang', LANG],
                                env=self.env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop, lock)
        time.sleep(3)
        locked = self.corner('locked')
        self.drag(*locked, -50, 70)
        self.assertEqual(self.corner('locked-moved'), (locked[0] - 50, locked[1] + 70))
        self.xdo('key', 'ctrl+alt+Delete')
        unlock = self.corner('unlock')
        self.assertEqual(unlock[0], locked[0])
        self.drag(*unlock, 80, 40)
        self.assertEqual(self.corner('unlock-moved'), (unlock[0] + 80, unlock[1] + 40))
        self.xdo('key', 'Escape')
        self.assertEqual(self.corner('locked-again'), locked)
        self.xdo('key', 'ctrl+alt+Delete')
        self.assertEqual(self.corner('unlock-again'), unlock)

    def test_task_manager_and_cancel(self):
        self.start()
        self.xdo('key', 'alt+t')
        self.ended()
        self.assertEqual((self.ipc / 'shellkeys.tsv').read_text(), 'task-manager\n')
        (self.ipc / 'shellkeys.tsv').unlink()
        self.dir, self.ipc = self.dir / 'again', None
        self.dir.mkdir()
        self.start()
        self.xdo('key', 'Escape')
        self.ended()
        self.assertEqual(list(self.ipc.iterdir()), [])

    def test_log_off_and_shut_down(self):
        self.start()
        self.xdo('key', 'alt+l')
        self.xdo('key', 'Escape')  # back to the security dialog
        self.xdo('key', 'alt+s')
        self.xdo('key', 'Down')    # Restart
        self.xdo('key', 'Return')
        self.ended()
        self.assertEqual((self.ipc / 'shellkeys.tsv').read_text(), 'reboot\n')
        self.dir = self.dir / 'again'
        self.dir.mkdir()
        self.start()
        self.xdo('key', 'alt+l')
        self.xdo('key', 'Return')  # Yes
        self.ended()
        self.assertEqual((self.ipc / 'shellkeys.tsv').read_text(), 'logoff\n')


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    ASSETS = Path(sys.argv.pop(1)).resolve(strict=True)
    try:
        LANG = json.loads((ASSETS / 'media.json').read_text()).get('lang', 'en')
    except (OSError, ValueError):
        pass
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-') and \
            sys.argv[1].split('.')[0] not in ('Layout', 'Programs', 'Greeter', 'Security'):
        OUT = Path(sys.argv.pop(1))
    for program in ('win2k-greeter', 'w2k-render', 'win2k-security', 'w2k-splash', 'shell-lock', 'xp-permission'):
        if not os.access(BRIDGE / program, os.X_OK):
            sys.exit(f'{BRIDGE / program} is not built (bridge-wm/build.sh)')
    unittest.main()
