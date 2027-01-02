#!/usr/bin/env python3
"""ReactOS's logon screen: its layout (greeter/rosdialog.c, through
tests/ros-render.c) and the greeter (greeter/reactos-greeter.c) on an X server
of its own (Xvfb), with a stand-in for LightDM (WIN4WINE_GREETER_FAKE,
greeter/ldm.c): Ctrl+Alt+Delete, the keyboard and the mouse, a wrong and a
right password, the session it starts, Shut Down, and the usual greeter where
it cannot run. What it shows is compared with the library's picture of that
state.

    tests/reactos_greeter.py ASSETS [OUTDIR]   (`w4w extract-reactos`'s output)

The dialogs are laid out from msgina.dll's templates; at 1024x768 in English
their client areas and places are those measured on ReactOS 0.4.16 (the
Logon dialog's client is the banner's width, 413 pixels). With OUTDIR the
pages are also written as PNG files, in English and Japanese.

It runs .local/bridge/reactos-greeter, ros-splash and ros-render (bridge-wm/build.sh), or
$WIN4WINE_REACTOS_GREETER, and needs Xvfb, xdotool and ImageMagick's import
for the greeter's part, which is skipped where the greeter is set up
(/etc/win4wine/reactos-greeter.json): its files would be the ones drawn.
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
from screens import pixels  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
GREETER = os.environ.get('WIN4WINE_REACTOS_GREETER', str(ROOT / '.local/bridge/reactos-greeter'))
RENDER = str(ROOT / '.local/bridge/ros-render')
SPLASH = str(ROOT / '.local/bridge/ros-splash')
ASSETS = OUT = None
SIZE = (1024, 768)
USERNAME, PASSWORD, DOMAIN, SHUTDOWN, ACTION, OK, CANCEL = 1201, 1202, 1203, 1204, 2001, 1, 2
WRONG = [40015, 40016]  # msgina's IDS_LOGONTITLE and the message of a wrong password


def render(lang, path, size=SIZE, **state):
    done = subprocess.run([RENDER, str(ASSETS), lang, str(path), '%dx%d' % size, json.dumps(state)],
                          capture_output=True, text=True, check=True)
    return json.loads(done.stdout)


class Splash(unittest.TestCase):
    """The status dialog while the shell starts and while the session ends (greeter/ros-splash.c)."""
    def run_splash(self, home, *args):
        return subprocess.run([SPLASH, 'logon', *args], capture_output=True, text=True, timeout=60,
                              env=dict(os.environ, HOME=home, XDG_CACHE_HOME=home))

    def test_lines_and_bar(self):
        with tempfile.TemporaryDirectory() as home:
            pictures = {}
            for lang in ('en', 'ja'):
                for word, phase in (('logon', 0), ('logon', 200), ('logoff', 0), ('saving', 0), ('shutdown', 0)):
                    path = Path(home) / f'{lang}-splash-{word}-{phase}.png'
                    done = self.run_splash(home, '--assets', str(ASSETS), '--lang', lang, '--render', str(path),
                                           '--size', '1024x768', '--word', word, '--phase', str(phase))
                    self.assertEqual((done.returncode, done.stderr), (0, ''))
                    pictures[lang, word, phase] = path.read_bytes()
                    if OUT:
                        OUT.mkdir(parents=True, exist_ok=True)
                        shutil.copy(path, OUT / path.name)
            # Another picture for each line (msgina's and winlogon's words) and for the bar moved.
            self.assertEqual(len(set(pictures.values())), len(pictures))

    def test_bar_for_the_boot_theme(self):
        """boot/install.sh's pictures of the bar: one round of it, and their place."""
        with tempfile.TemporaryDirectory() as home:
            moving = Path(home) / 'bar'
            done = self.run_splash(home, '--assets', str(ASSETS), '--lang', 'en', '--render', f'{home}/a.png',
                                   '--size', '1280x800', '--word', 'shutdown', '--render-moving', str(moving))
            self.assertEqual((done.returncode, done.stderr), (0, ''))
            pictures = sorted(Path(home).glob('bar-*.png'))
            self.assertEqual([p.name for p in pictures], [f'bar-{i:02d}.png' for i in range(41)])
            self.assertEqual(len({p.read_bytes() for p in pictures}), 41)
            x, y = map(int, done.stdout.split())
            self.assertTrue(0 <= x < 1280 and 0 <= y < 800, done.stdout)

    def test_starting_up(self):
        """"ReactOS is starting up...", which greeter/last-picture.c shows between the boot and logon screens."""
        with tempfile.TemporaryDirectory() as home:
            env = dict(os.environ, HOME=home, XDG_CACHE_HOME=home)
            dialogs = set()
            for lang in ('en', 'ja'):
                file = Path(home) / lang
                subprocess.run([SPLASH, 'starting-up', str(ASSETS), str(file), lang], env=env, check=True, timeout=60)
                data = file.read_bytes()
                magic, background, w, h, x, y, strip_w, strip_h, frames = struct.unpack_from('=9I', data)
                self.assertEqual(magic.to_bytes(4, 'little'), b'WSU1')
                self.assertEqual(background, 0x3a6ea5)
                if lang == 'en':
                    self.assertEqual((w, h), (419, 152), 'as measured on ReactOS 0.4.16')
                self.assertEqual(frames, strip_w // 7)
                size = 4 * strip_w * strip_h
                self.assertEqual(len(data), 36 + 4 * w * h + size * frames)
                self.assertTrue(x + strip_w <= w and y + strip_h <= h)
                strips = {data[36 + 4 * w * h + size * i:][:size] for i in range(frames)}
                self.assertEqual(len(strips), frames)
                dialogs.add(data[36:36 + 4 * w * h])
            self.assertEqual(len(dialogs), 2)
            missing = subprocess.run([SPLASH, 'starting-up', home, f'{home}/none', 'en'], env=env,
                                     capture_output=True, timeout=60)
            self.assertNotEqual(missing.returncode, 0)

    @unittest.skipIf(Path('/etc/win4wine/reactos-greeter.json').is_file(), 'the greeter is set up on this computer')
    def test_without_the_files(self):
        with tempfile.TemporaryDirectory() as home:
            done = self.run_splash(home, '--assets', home)
            self.assertEqual(done.returncode, 2)
            self.assertIn('missing', done.stderr)


class Layout(unittest.TestCase):
    def test_pages(self):
        with tempfile.TemporaryDirectory() as directory:
            for lang in ('en', 'ja'):
                for page in ('welcome', 'logon', 'shutdown'):
                    name = f'{lang}-{page}.png'
                    info = render(lang, Path(directory) / name, page=page, user='user', domain='host')
                    x, y, w, h = info['outer']
                    self.assertEqual(w - 6, info['banner'], f'{lang} {page}: the client is as wide as the banner')
                    self.assertEqual(info['client'], [x + 3, y + 22])
                    if OUT:
                        OUT.mkdir(parents=True, exist_ok=True)
                        shutil.copy(Path(directory) / name, OUT / name)
                    if lang == 'en':
                        # Measured on ReactOS 0.4.16 (1024x768): the frames' outer top-left corners.
                        expected = {'welcome': [302, 294], 'logon': [302, 238]}.get(page)
                        if expected:
                            self.assertEqual([x, y], expected, page)
                        self.assertEqual(info['banner'], 413)
                order = render(lang, Path(directory) / 'tab.png', page='logon')['tab']
                self.assertEqual(order[:2], [USERNAME, PASSWORD])
                self.assertEqual(set(order), {USERNAME, PASSWORD, DOMAIN, OK, CANCEL, SHUTDOWN})

    def test_hits(self):
        with tempfile.TemporaryDirectory() as directory:
            info = render('en', Path(directory) / 'a.png', page='logon')
            x, y, w, h = info['outer']
            points = [[px, py] for py in range(y, y + h, 6) for px in range(x, x + w, 6)]
            hits = render('en', Path(directory) / 'a.png', page='logon', points=points)['hits']
            self.assertEqual(set(hits), {0, USERNAME, PASSWORD, DOMAIN, OK, CANCEL, SHUTDOWN})
            self.assertEqual(set(render('en', Path(directory) / 'a.png', page='welcome', points=points)['hits']), {0})
            self.assertEqual(set(render('en', Path(directory) / 'a.png', page='none', points=points)['hits']), {0})

    @unittest.skipUnless(shutil.which('convert'), 'no ImageMagick')
    def test_long_names(self):
        """The locked computer's dialogs with names too long for them: nothing leaves the
        frame or a field, and nothing is drawn over the controls below the message."""
        computer, user = 'DESKTOP-VERYLONGCOMPUTERNAME-0123456789', 'averyveryverylongusername-with-many-letters-0123456789'
        with tempfile.TemporaryDirectory() as directory:
            for lang in ('en', 'ja'):
                for page in ('locked', 'unlock'):
                    name = f'{lang}-{page}-long.png'
                    short, long = Path(directory) / 'short.png', Path(directory) / name
                    render(lang, short, page=page, user='u', caret=False, lock_names=['PC', 'u'])
                    info = render(lang, long, page=page, user=user, password='a' * 80, caret=False,
                                  lock_names=[computer, user])
                    if OUT:
                        OUT.mkdir(parents=True, exist_ok=True)
                        shutil.copy(long, OUT / name)
                    a, b = pixels(short), pixels(long)
                    x, y, w, h = info['outer']
                    cx, cy = info['client']
                    bx, by = info['base']
                    for row in range(SIZE[1]):
                        # The wallpaper and the frame (3 pixels each side).
                        inside = y + 3 <= row < y + h - 3
                        left, right = (x + 3, x + w - 3) if inside else (0, 0)
                        self.assertEqual(a[row][:left * 3], b[row][:left * 3], f'{lang} {page}: left of the frame, row {row}')
                        self.assertEqual(a[row][right * 3:], b[row][right * 3:], f'{lang} {page}: right of the frame, row {row}')
                    # Below the message: on "Computer Locked" the line about Ctrl-Alt-Del (106
                    # dialog units down), on "Unlock Computer" the labels left of the fields
                    # (which start 84 units in, 104 down) and the fields' frames.
                    top = cy + (106 if page == 'locked' else 104) * by // 8
                    end = x + w if page == 'locked' else cx + 84 * bx // 4 + 2
                    for row in range(top, y + h):
                        self.assertEqual(a[row][x * 3:end * 3], b[row][x * 3:end * 3], f'{lang} {page}: below the message, row {row}')
                    if page == 'unlock':
                        # Right of the fields (119 units wide), where the names went on.
                        field = cx + (84 + 119) * bx // 4 + 1
                        for row in range(top, y + h):
                            self.assertEqual(a[row][field * 3:], b[row][field * 3:], f'{lang} {page}: right of the fields, row {row}')
            # The logon dialog's fields.
            short, long = Path(directory) / 'short.png', Path(directory) / 'en-logon-long.png'
            render('en', short, page='logon', user='u', domain='PC', caret=False)
            info = render('en', long, page='logon', user=user, domain=computer, password='a' * 80, caret=False)
            a, b = pixels(short), pixels(long)
            x, y, w, h = info['outer']
            points = [[px, py] for py in range(y, y + h, 6) for px in range(x, x + w, 2)]
            hits = render('en', long, page='logon', points=points)['hits']
            field = max(point[0] for point, hit in zip(points, hits) if hit == USERNAME) + 2
            for row in range(SIZE[1]):
                self.assertEqual(a[row][field * 3:], b[row][field * 3:], f'logon: right of the fields, row {row}')

    def test_without_the_files(self):
        with tempfile.TemporaryDirectory() as directory:
            done = subprocess.run([RENDER, directory, 'en', f'{directory}/a.png', '640x480', '{}'],
                                  capture_output=True, text=True)
            self.assertEqual(done.returncode, 1)
            self.assertIn('missing system32/msgina.dll, wallpaper/Nebula.bmp, fonts/tahoma.ttf', done.stderr)


@unittest.skipIf(Path('/etc/win4wine/reactos-greeter.json').is_file(), 'the greeter is set up on this computer')
@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Greeter(screens.Greeter):
    NAME = 'reactos-greeter'

    def setUp(self):
        super().setUp()
        self.fake = {'users': [{'name': 'anna', 'display': 'Anna Lee', 'password': 'apw', 'session': 'reactos-shell-wayland'},
                               {'name': 'ben', 'password': 'b pw', 'session': 'xp-shell'}],
                     'sessions': ['reactos-shell', 'reactos-shell-wayland', 'xp-shell'], 'default': 'reactos-shell',
                     'can_suspend': True}
        self.host = socket.gethostname()
        self.lang = 'en'

    def start(self, *options, lang='en', **changes):
        self.lang = lang
        self.launch(GREETER, '--assets', str(ASSETS), '--lang', lang, *options, **changes)

    def render(self, path, **state):
        return render(self.lang, path, **state)

    def check(self, name, **state):
        """The screen is the library's picture of STATE."""
        state = dict({'domain': self.host, 'can_sleep': True}, **state)
        # The caret of an edit blinks: either of its two pictures.
        blinking = state.get('page') == 'logon' and state.get('focus') in (USERNAME, PASSWORD) and \
            'message_strings' not in state
        self.compare(name, state, blinking)

    def test_passwords(self):
        self.start()
        self.check('welcome', page='welcome', user='anna')
        self.xdo('key', 'a')  # nothing before Ctrl+Alt+Delete
        self.xdo('click', 1)
        self.check('still', page='welcome', user='anna')
        self.xdo('key', 'ctrl+alt+Delete')
        # LightDM's first user, and the password to type.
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
        # The OK button, with the mouse.
        x, y = self.centre(OK, page='logon')
        self.xdo('mousemove', x, y)
        self.xdo('mousedown', 1)
        self.check('pressed', page='logon', user='anna', focus=OK, pressed=OK, password='apw')
        self.xdo('mouseup', 1)
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        # The saved session of the same shell is kept (X11 or Wayland).
        self.logged(['session anna reactos-shell-wayland'])
        # The wallpaper stays on the root window while the session starts.
        self.assertIn('ESETROOT_PMAP_ID(PIXMAP)', self.tool('xprop', '-root'))
        self.check('wallpaper', page='none')

    def test_another_user_and_the_keyboard(self):
        self.start('--no-ctrl-alt-del', lang='ja', select='ben')
        # LightDM's hint; no "Press Ctrl+Alt+Delete".
        self.check('logon', page='logon', user='ben', focus=PASSWORD)
        self.xdo('key', 'shift+Tab')
        self.check('name', page='logon', user='ben', focus=USERNAME)
        for _ in range(3):
            self.xdo('key', 'BackSpace')
        self.xdo('type', 'carl')
        self.check('typed', page='logon', user='carl', focus=USERNAME)
        self.xdo('key', 'Tab')
        self.xdo('type', 'x')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        # A user LightDM does not list: wrong, as any.
        self.check('unknown', page='logon', user='carl', focus=PASSWORD, message_strings=WRONG)
        self.xdo('key', 'Escape')
        # The other controls, in the template's order.
        order = render('ja', self.dir / 'g.png', page='logon')['tab']
        at = order.index(PASSWORD)
        for step in range(1, len(order)):
            self.xdo('key', 'Tab')
            self.check(f'tab-{step}', page='logon', user='carl', focus=order[(at + step) % len(order)])
        # The mouse puts the focus on what it clicks.
        x, y = self.centre(USERNAME, page='logon')
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        for _ in range(4):
            self.xdo('key', 'BackSpace')
        self.xdo('type', 'ben')
        self.xdo('key', 'Tab')
        self.xdo('type', 'b pw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        # The saved session of another shell is not kept: the greeter's own.
        self.logged(['session ben reactos-shell'])

    def test_the_last_user(self):
        # As Windows (and ReactOS): the user who last logged on from this screen, not LightDM's first.
        state = self.dir / 'last-user'
        self.start('--no-ctrl-alt-del', state=str(state))
        self.check('first', page='logon', user='anna', focus=PASSWORD)
        self.xdo('key', 'shift+Tab')
        for _ in range(4):
            self.xdo('key', 'BackSpace')
        self.xdo('type', 'ben')
        self.xdo('key', 'Tab')
        self.xdo('type', 'b pw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.assertEqual(state.read_text(), 'ben')
        self.start('--no-ctrl-alt-del')
        self.check('again', page='logon', user='ben', focus=PASSWORD)

    def test_shut_down(self):
        self.start()
        self.xdo('key', 'ctrl+alt+Delete')
        self.xdo('key', 'alt+s')
        self.check('shutdown', page='shutdown', user='anna', focus=ACTION)
        self.xdo('key', 'Down')
        self.xdo('key', 'Down')
        self.xdo('key', 'Down')
        self.check('sleep', page='shutdown', user='anna', focus=ACTION, action=2)
        self.xdo('key', 'Return')
        self.logged(['suspend'])
        # After the sleep: the logon dialog.
        self.check('woken', page='logon', user='anna', focus=PASSWORD)
        x, y = self.centre(SHUTDOWN, page='logon')
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        self.xdo('key', 'Up')
        self.check('first', page='shutdown', user='anna', focus=ACTION)
        self.xdo('key', 'Escape')
        self.check('cancelled', page='logon', user='anna', focus=SHUTDOWN)
        self.xdo('key', 'space')
        self.xdo('key', 'Down')
        self.check('restart', page='shutdown', user='anna', focus=ACTION, action=1)
        x, y = self.centre(OK, page='shutdown')
        self.xdo('mousemove', x, y)
        self.xdo('click', 1)
        self.logged(['suspend', 'restart'])
        # Escape from the logon dialog: back to "Press Ctrl+Alt+Delete".
        self.xdo('key', 'Escape')
        self.xdo('key', 'Escape')
        self.check('welcome', page='welcome', user='anna')

    def test_hibernate(self):
        self.start(can_hibernate=True)
        self.xdo('key', 'ctrl+alt+Delete')
        self.xdo('key', 'alt+s')
        self.xdo('key', 'Down', 'Down', 'Down', 'Down')
        self.check('hibernate', page='shutdown', user='anna', focus=ACTION, action=3, can_hibernate=True)
        self.xdo('key', 'Return')
        self.logged(['hibernate'])

    def test_without_sleep_or_users(self):
        self.start(can_suspend=False, users=[])
        self.xdo('key', 'ctrl+alt+Delete')
        # No user to show: the name is typed.
        self.check('logon', page='logon', focus=USERNAME, can_sleep=False)
        self.xdo('key', 'alt+s')
        self.xdo('key', 'Down')
        self.xdo('key', 'Down')
        self.check('restart', page='shutdown', focus=ACTION, action=1, can_sleep=False)
        self.xdo('key', 'Up')
        self.xdo('key', 'Return')
        self.logged(['shutdown'])

    def test_the_usual_greeter_where_it_cannot_run(self):
        self.assertIn('reactos-greeter: the logon screen is not available (missing',
                      self.usual_greeter(GREETER, '--assets', str(self.dir / 'none')))
        self.assertIn('cannot start (no display)',
                      self.usual_greeter(GREETER, '--assets', str(ASSETS), DISPLAY=None))


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    ASSETS = Path(sys.argv.pop(1)).resolve(strict=True)
    # OUTDIR, not a test's name (Layout.test_pages, Greeter...)
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-') and sys.argv[1].split('.')[0] not in ('Layout', 'Greeter'):
        OUT = Path(sys.argv.pop(1))
    for program in (GREETER, RENDER):
        if not os.access(program, os.X_OK):
            sys.exit(f'{program} is not built (bridge-wm/build.sh)')
    unittest.main()
