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
import subprocess
import sys
import tempfile
import time
import unittest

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
        expected = {'welcome': [269, 185, 486, 213], 'logon': [269, 182, 486, 221],
                    'shutdown': [269, 170, 486, 257], 'locked': [269, 182, 486, 222],
                    'unlock': [269, 161, 486, 283], 'security': [269, 162, 486, 281],
                    'logoff': [344, 217, 335, 115]}
        with tempfile.TemporaryDirectory() as directory:
            for page, outer in expected.items():
                name = f'{LANG}-{page}.png'
                info = render(Path(directory) / name, page=page, user='user', domain='HOST')
                if LANG == 'ja':
                    self.assertEqual(info['outer'], outer, page)
                    self.assertEqual(info['base'], [7, 12], 'MS UI Gothic 9 pt')
                x, y = info['outer'][:2]
                self.assertEqual(info['client'], [x + 3, y + 22], page)
                keep(Path(directory) / name, name)
            info = render(Path(directory) / 'expanded.png', page='logon', expanded=True)
            keep(Path(directory) / 'expanded.png', f'{LANG}-logon-expanded.png')
            self.assertEqual(info['tab'], [USERNAME, PASSWORD, DIALUP, OK, SHUTDOWN, OPTIONS])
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
            self.assertEqual(set(render(Path(directory) / 'a.png', page='welcome', points=points)['hits']), {0})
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
            # The empty status dialog under the greeter's session start is the splash's without its line.
            empty = Path(directory) / 'status.png'
            render(empty, page='status', line='')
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

    def test_splash_without_the_files(self):
        with tempfile.TemporaryDirectory() as home:
            done = subprocess.run([str(BRIDGE / 'w2k-splash'), 'logon'], capture_output=True, text=True,
                                  env=dict({k: v for k, v in os.environ.items() if k != 'WINEPREFIX'}, HOME=home,
                                           XDG_CONFIG_HOME=home))
        if Path('/etc/win4wine/win2k-greeter.json').is_file():
            self.skipTest('the greeter is set up on this computer')
        self.assertEqual(done.returncode, 2)


def pixels(path):
    """The rows of a PNG file as ImageMagick tells them (RGB)."""
    done = subprocess.run(['convert', str(path), '-depth', '8', 'rgb:-'], capture_output=True, check=True)
    stride = len(done.stdout) // SIZE[1]
    return [done.stdout[y * stride:(y + 1) * stride] for y in range(SIZE[1])]


TOOLS = all(shutil.which(tool) for tool in ('Xvfb', 'xdotool', 'import', 'convert', 'xprop', 'xwininfo'))


class Display(unittest.TestCase):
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

    @staticmethod
    def stop(process):
        if process and process.poll() is None:
            process.terminate()
            process.wait(timeout=10)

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

    def check(self, name, **state):
        """The screen is the library's picture of STATE."""
        state = dict({'domain': self.host, 'can_sleep': True}, **state)
        shown = self.dir / f'{name}.png'
        # The caret of an edit blinks (and stays as it was under a message): either of its two pictures.
        blinking = state.get('focus') in (USERNAME, PASSWORD, 1953, 1954)
        wanted = []
        for caret in (True, False) if blinking else (True,):
            expected = self.dir / f'{name}-expected-{caret}.png'
            render(expected, **dict(state, caret=caret))
            wanted.append(pixels(expected))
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
        kept = ROOT / '.local/win2k-greeter'
        kept.mkdir(exist_ok=True)
        shutil.copy(shown, kept / f'{name}-shown.png')
        shutil.copy(expected, kept / f'{name}-expected.png')
        rows = [y for y in range(len(got)) if got[y] != want[y]]
        self.fail(f'{name}: the screen is not the picture of {state}: rows {rows[0]}-{rows[-1]} differ '
                  '(.local/win2k-greeter)')

    def centre(self, control, **state):
        """A point on a control of the dialog."""
        info = render(self.dir / 'g.png', **state)
        x, y, w, h = info['outer']
        for py in range(y + h - 1, y, -2):
            points = [[px, py] for px in range(x, x + w, 2)]
            hits = render(self.dir / 'g.png', **dict(state, points=points))['hits']
            if hits.count(control) > 4:
                found = [p for p, hit in zip(points, hits) if hit == control]
                return found[len(found) // 2][0], py - 4
        self.fail(f'no control {control}')


@unittest.skipIf(Path('/etc/win4wine/win2k-greeter.json').is_file(), 'the greeter is set up on this computer')
@unittest.skipUnless(TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Greeter(Display):
    def setUp(self):
        super().setUp()
        self.fake = {'users': [{'name': 'anna', 'display': 'Anna Lee', 'password': 'apw',
                                'session': 'win2k-shell-wayland'},
                               {'name': 'ben', 'password': 'b pw', 'session': 'xp-shell'}],
                     'sessions': ['win2k-shell', 'win2k-shell-wayland', 'xp-shell'], 'default': 'win2k-shell',
                     'can_suspend': True, 'log': str(self.dir / 'log')}
        self.host = socket.gethostname()
        self.greeter = None

    def start(self, *options, **changes):
        self.fake.update(changes)
        (self.dir / 'fake.json').write_text(json.dumps(self.fake))
        self.greeter = subprocess.Popen([GREETER, '--assets', str(ASSETS), '--lang', LANG, *options],
                                        env=dict(self.env, WIN4WINE_GREETER_FAKE=str(self.dir / 'fake.json')),
                                        stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop, self.greeter)
        self.wait_for(lambda: 'win2k-greeter' in self.tool('xwininfo', '-root', '-children'), 'the window')
        time.sleep(0.5)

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
        # msgina's logon dialog at once (no Ctrl+Alt+Delete by default), LightDM's first user.
        self.check('logon', page='logon', user='anna', focus=PASSWORD)
        self.xdo('type', 'wrong')
        self.xdo('key', 'BackSpace')
        self.check('typed', page='logon', user='anna', focus=PASSWORD, password='wron')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        # msgina's message box; the password is cleared.
        self.check('message', page='logon', user='anna', focus=PASSWORD, message_strings=WRONG)
        self.xdo('type', 'x')  # nothing under the message
        self.check('message-still', page='logon', user='anna', focus=PASSWORD, message_strings=WRONG)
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
        # msgina's empty status dialog stays on the root window for the splash.
        self.assertIn('ESETROOT_PMAP_ID(PIXMAP)', self.tool('xprop', '-root'))
        self.check('status', page='status', line='')

    def test_ctrl_alt_delete_and_the_keyboard(self):
        self.start('--ctrl-alt-del', select='ben')
        self.check('welcome', page='welcome', user='ben')
        self.xdo('key', 'a')  # nothing before Ctrl+Alt+Delete
        self.xdo('click', 1)
        self.check('still', page='welcome', user='ben')
        self.xdo('key', 'ctrl+alt+Delete')
        self.check('logon', page='logon', user='ben', focus=PASSWORD)
        self.xdo('key', 'shift+Tab')
        self.check('name', page='logon', user='ben', focus=USERNAME)
        for _ in range(3):
            self.xdo('key', 'BackSpace')
        self.xdo('type', 'anna')
        self.xdo('key', 'Tab')
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged(['session anna win2k-shell-wayland'])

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

    def test_the_usual_greeter_where_it_cannot_run(self):
        usual = self.dir / 'bin/lightdm-gtk-greeter'
        usual.parent.mkdir()
        usual.write_text('#!/bin/sh\necho "the usual greeter $*"\n')
        usual.chmod(0o755)
        env = dict(self.env, PATH=f'{usual.parent}:{os.environ["PATH"]}')
        done = subprocess.run([GREETER, '--assets', str(self.dir / 'none')], env=env, capture_output=True, text=True)
        self.assertEqual((done.returncode, done.stdout), (0, 'the usual greeter \n'))
        self.assertIn('win2k-greeter: the logon screen is not available (missing', done.stderr)
        env.pop('DISPLAY')
        done = subprocess.run([GREETER, '--assets', str(ASSETS)], env=env, capture_output=True, text=True)
        self.assertEqual(done.stdout, 'the usual greeter \n')
        self.assertIn('cannot start (no display)', done.stderr)


@unittest.skipUnless(TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Security(Display):
    """Ctrl+Alt+Delete's dialog in the session: what it asks of the session through the IPC directory."""

    def start(self):
        self.ipc = self.dir / 'ipc'
        self.ipc.mkdir()
        self.dialog = subprocess.Popen([str(BRIDGE / 'win2k-security'), '--ipc', str(self.ipc), '--assets',
                                        str(ASSETS), '--lang', LANG, '--logon-time', '1797000000'], env=self.env,
                                       stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop, self.dialog)
        self.wait_for(lambda: 'win2k-security' in self.tool('xwininfo', '-root', '-children'), 'the window')
        time.sleep(0.5)

    def ended(self):
        self.assertEqual(self.dialog.wait(timeout=10), 0)

    def test_lock(self):
        self.start()
        self.xdo('key', 'Return')  # Lock Computer has the focus
        self.ended()
        self.assertEqual((self.ipc / 'lock-request').read_text(), 'lock\n')

    def test_task_manager_and_cancel(self):
        self.start()
        self.xdo('key', 'alt+t')
        self.ended()
        number, kind = (self.ipc / 'shellkeys.tsv').read_text().split()
        self.assertEqual(kind, 'task-manager')
        self.assertGreaterEqual(int(number), 1 << 30)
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
        self.assertEqual((self.ipc / 'shellkeys.tsv').read_text().split()[1], 'reboot')
        self.dir = self.dir / 'again'
        self.dir.mkdir()
        self.start()
        self.xdo('key', 'alt+l')
        self.xdo('key', 'Return')  # Yes
        self.ended()
        self.assertEqual((self.ipc / 'shellkeys.tsv').read_text().split()[1], 'logoff')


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
