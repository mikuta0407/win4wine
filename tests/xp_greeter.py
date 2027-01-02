#!/usr/bin/env python3
"""greeter/xp-greeter.c on an X server of its own (Xvfb), with a stand-in for
LightDM (WIN4WINE_GREETER_FAKE, greeter/ldm.c): what the mouse and the keyboard
do, a wrong and a right password, an account without one yet, the session it starts, "Turn off computer",
and the usual greeter where it cannot run. What it shows is compared with
greeter/welcome.c's picture of that state (tests/welcome-render.c), whose
layout tests/greeter_layout.py checks against XP.

    tests/xp_greeter.py ASSETS

ASSETS is `w4w extract`'s output. It runs .local/bridge/xp-greeter and
welcome-render (bridge-wm/build.sh), or $WIN4WINE_XP_GREETER, and needs Xvfb,
xdotool and ImageMagick's import. Skipped where the greeter is set up
(/etc/win4wine/greeter.json): its files would be the ones drawn.
"""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
import screens  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
GREETER = os.environ.get('WIN4WINE_XP_GREETER', str(ROOT / '.local/bridge/xp-greeter'))
CLASSIC = os.environ.get('WIN4WINE_XP_CLASSIC_GREETER', str(ROOT / '.local/bridge/win2k-greeter'))
RENDER = str(ROOT / '.local/bridge/welcome-render')
W2K_RENDER = str(ROOT / '.local/bridge/w2k-render')
ASSETS = None


class Greeter(screens.Greeter):
    NAME = 'xp-greeter'

    def setUp(self):
        super().setUp()
        self.beach = str(ASSETS / 'pictures/beach.bmp')
        self.users = [('anna', 'Anna Lee', self.beach, ''), ('ben', 'ben', self.beach, ''),
                      ('cleo', 'Cleo', self.beach, '')]
        self.fake = {'users': [{'name': 'anna', 'display': 'Anna Lee', 'password': 'apw', 'session': 'xp-shell-wayland'},
                               {'name': 'ben', 'password': 'b pw', 'session': 'windows7-shell'},
                               {'name': 'cleo', 'display': 'Cleo', 'password': 'c', 'image': str(self.dir / 'none')}],
                     'sessions': ['xp-shell', 'xp-shell-wayland', 'windows7-shell'], 'default': 'xp-shell',
                     'can_suspend': True}

    def start(self, **changes):
        self.launch(GREETER, '--assets', str(ASSETS), **changes)

    def render(self, path, **state):
        done = subprocess.run([RENDER, str(ASSETS), str(path), '%dx%d' % self.SIZE, '96',
                               json.dumps(dict(state, users=self.users))],
                              env=self.env, capture_output=True, text=True, check=True)
        return [json.loads(line) for line in done.stdout.splitlines()]

    def geometry(self, **state):
        """What the library says of a state: the accounts under POINTS, and the rectangles."""
        lines = self.render(self.dir / 'g.png', **state, points=[[0, 0]])
        names = ('found', 'power', 'edit', 'go', 'frame', 'standby', 'off', 'restart', 'cancel')
        return dict(zip(names, lines))

    def check(self, name, **state):
        """The screen is the library's picture of STATE."""
        # The caret of a password box.
        blinking = state.get('selected') is not None and state.get('prompt', True) and not state.get('dialog')
        self.compare(name, state, blinking)

    def account(self, index):
        """A point on account INDEX's picture (the list is centred around the middle of the content)."""
        return self.SIZE[0] // 2 + 60, (80 + self.SIZE[1] - 96) // 2 - 120 + 80 * index + 40

    def test_mouse_and_passwords(self):
        self.start()
        self.check('list', prompt=False)
        self.xdo('mousemove', *self.account(1))
        self.check('hover', prompt=False, hover=1)
        self.xdo('click', 1)
        self.check('selected', selected=1, hover=1)
        self.xdo('type', 'wrong')
        self.xdo('key', 'BackSpace')
        self.check('typed', selected=1, hover=1, password='wron')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        # XP: the balloon says the password was wrong; the box is empty again.
        self.check('error', selected=1, hover=1, error=True)
        self.xdo('type', 'b pw')
        self.check('again', selected=1, hover=1, password='b pw')
        # The green button, as Enter.
        go = self.geometry(selected=1)['go']
        self.xdo('mousemove', go[0] + 5, go[1] + 5)
        self.xdo('click', 1)
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        # The saved session of another shell is not kept: the greeter's own.
        self.assertEqual(self.log(), ['session ben xp-shell'])
        # The Welcome screen stays on the root window while the session starts.
        self.assertIn('ESETROOT_PMAP_ID(PIXMAP)', self.tool('xprop', '-root'))
        self.check('logon', mode='logon', selected=1, prompt=False, status=self.status_line())

    def test_no_password_yet(self):
        """An account that is locked until it gets a password (session/account-root.c's list) says so, unless a
        password was set since (/etc/shadow is newer)."""
        etc = self.dir / 'etc'
        (etc / 'win4wine').mkdir(parents=True)
        listed, shadow = etc / 'win4wine/no-password-yet', etc / 'shadow'
        shadow.write_text('')
        listed.write_text('anna\nben\n')
        os.utime(shadow, (1000, 1000))
        self.env['WIN4WINE_GREETER_ETC'] = str(etc)
        japanese = 'このアカウントにはまだパスワードがありません。', '[ユーザー アカウント] で設定してください。'
        english = 'This account has no password yet.', 'Set one in User Accounts.'
        title, text = japanese if (ASSETS / 'fonts/msgothic.ttc').is_file() and not \
            (ASSETS / 'fonts/framd.ttf').is_file() else english
        self.start()
        self.xdo('mousemove', *self.account(1))
        self.xdo('click', 1)
        self.xdo('type', 'x')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        self.check('none', selected=1, hover=1, error=True, error_title=title, error_text=text)
        os.utime(shadow)
        os.utime(listed, (1000, 1000))
        self.xdo('type', 'x')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        self.check('wrong', selected=1, hover=1, error=True)

    def status_line(self):
        """winlogon's status line at a logon (string 1682), as xp-splash shows its lines."""
        done = subprocess.run([str(ROOT / '.local/bridge/xp-splash'), 'logoff', '--assets', str(ASSETS),
                               '--print-string', '1682'], env=self.env, capture_output=True, text=True, check=True)
        return done.stdout.rstrip('\n')

    def test_keyboard(self):
        self.start()
        self.xdo('mousemove', 5, 5)
        self.xdo('key', 'Down')
        self.check('first', prompt=False, hover=0)
        self.xdo('key', 'Down', 'Down', 'Down', 'Up')
        self.check('second', prompt=False, hover=1)
        self.xdo('key', 'Up', 'Return')
        self.check('selected', selected=0, hover=0)
        self.xdo('key', 'Escape')
        self.check('escaped', prompt=False, hover=0)
        self.xdo('key', 'space')
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        # The same shell's Wayland session, as the user last chose.
        self.assertEqual(self.log(), ['session anna xp-shell-wayland'])

    def test_one_account(self):
        """XP SP3 with one account: the password box is open from the start; a click elsewhere closes it."""
        self.users = self.users[:1]
        self.xdo('mousemove', 5, 5)
        self.start(users=self.fake['users'][:1])
        self.check('open', selected=0)
        self.xdo('click', 1)
        self.check('closed', prompt=False)
        self.xdo('key', 'Return')
        self.xdo('type', 'apw')
        self.check('typed', selected=0, password='apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.assertEqual(self.log(), ['session anna xp-shell-wayland'])

    def test_one_account_without_a_password(self):
        """Nobody is logged on before they click."""
        self.users = self.users[:1]
        self.xdo('mousemove', 5, 5)
        self.start(users=[{'name': 'anna', 'display': 'Anna Lee', 'password': ''}])
        self.check('list', prompt=False)
        self.assertEqual(self.log(), [])
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.assertEqual(self.log(), ['session anna xp-shell'])

    def test_many_accounts(self):
        """More than fit: they scroll, as XP's do (measured at 800x600; 1252 pixels of 15 accounts in 592 here)."""
        names = [f'user{i:02}' for i in range(13)] + ['w' * 60, 'zoe']
        self.users = [(name, name, self.beach, '') for name in names]
        self.start(users=[{'name': name, 'password': 'z'} for name in names])
        self.check('top', prompt=False)
        self.xdo('mousemove', 5, 5)
        self.xdo('click', 5)
        self.check('wheel', prompt=False, scroll=30)
        self.xdo('click', 4, 'click', 4)
        self.check('wheel-up', prompt=False)
        # The bar: 17 wide, its right edge the panel's, from the upper band to the lower one.
        x, top, bottom = self.SIZE[0] // 2 - 1 + 384 - 9, 80, self.SIZE[1] - 96
        self.xdo('mousemove', x, bottom - 5, 'click', 1, 'mousemove', 5, 5)
        self.check('arrow', prompt=False, scroll=10)
        self.xdo('mousemove', x, bottom - 40, 'click', 1, 'mousemove', 5, 5)
        self.check('page', prompt=False, scroll=592)
        self.xdo('mousemove', x, bottom - 60, 'mousedown', 1, 'mousemove', x, top + 1, 'mouseup', 1, 'mousemove', 5, 5)
        self.check('thumb', prompt=False)
        # Held down, the arrow goes on, to the end.
        self.xdo('mousemove', x, bottom - 5, 'mousedown', 1)
        time.sleep(4.5)
        self.xdo('mouseup', 1, 'mousemove', 5, 5)
        self.check('held', prompt=False, scroll=660)
        self.xdo('click', '--repeat', 40, '--delay', 5, 4)
        # The keyboard shows the account it goes to; its password box works there.
        self.xdo('key', *['Down'] * 15)
        self.check('last', prompt=False, hover=14, scroll=634)
        self.xdo('key', 'Return')
        self.check('selected', selected=14, hover=14, scroll=634)
        self.xdo('type', 'z')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.assertEqual(self.log(), ['session zoe xp-shell'])

    def test_hibernate(self):
        """Shift turns standby into hibernation where the computer can do it (measured on XP SP3)."""
        self.start(can_hibernate=True)
        power = self.geometry()['power']
        self.xdo('mousemove', power[0] + 10, power[1] + 10, 'click', 1, 'mousemove', 5, 5)
        time.sleep(4.5)   # the screen fades
        state = dict(prompt=False, dialog=True, can_standby=True, can_hibernate=True, power_hover=True)
        self.check('dialog', **state)
        x, y = (n + 8 for n in self.geometry(**state)['standby'][:2])
        self.xdo('mousemove', x, y)
        time.sleep(0.8)
        state.update(dialog_hover='standby', tooltip=['standby', x, y])
        self.check('standby', **state)
        self.xdo('keydown', 'shift')
        self.check('shift', shift=True, **state)
        self.xdo('keyup', 'shift')
        self.check('released', **state)
        self.xdo('keydown', 'shift', 'click', 1, 'keyup', 'shift')
        self.assertEqual(self.log(), ['hibernate'])
        # H does it without Shift, S is standby.
        for letter, action in (('h', 'hibernate'), ('s', 'suspend')):
            self.xdo('mousemove', power[0] + 10, power[1] + 10, 'click', 1)
            self.xdo('key', letter)
            self.assertEqual(self.log()[-1], action)

    def test_turn_off_computer(self):
        self.start()
        power = self.geometry()['power']
        self.xdo('mousemove', power[0] + 10, power[1] + 10)
        self.check('power-hover', prompt=False, power_hover=True)
        self.xdo('click', 1)
        self.xdo('mousemove', 5, 5)
        time.sleep(4.5)   # the screen fades for 3.5 s; behind the dialog it stays as it was when that opened
        self.check('dialog', prompt=False, dialog=True, can_standby=True, power_hover=True)
        self.xdo('key', 'Left')
        self.check('focus', prompt=False, dialog=True, can_standby=True, dialog_focus='standby', power_hover=True)
        rects = self.geometry(dialog=True, can_standby=True)
        self.xdo('mousemove', rects['restart'][0] + 8, rects['restart'][1] + 8)
        self.check('hover', prompt=False, dialog=True, can_standby=True, dialog_focus='standby',
                   dialog_hover='restart', power_hover=True)
        time.sleep(0.8)   # the button explains itself
        self.check('tooltip', prompt=False, dialog=True, can_standby=True, dialog_focus='standby',
                   dialog_hover='restart', power_hover=True, tooltip=['restart', rects['restart'][0] + 8, rects['restart'][1] + 8])
        self.xdo('mousemove', rects['cancel'][0] + 8, rects['cancel'][1] + 8)
        self.xdo('click', 1)
        self.xdo('mousemove', 5, 5)
        self.check('closed', prompt=False)
        self.assertEqual(self.log(), [])
        # By the keyboard: standby closes the dialog, restart asks LightDM.
        self.xdo('mousemove', power[0] + 10, power[1] + 10)
        self.xdo('click', 1)
        self.xdo('key', 's')
        self.assertEqual(self.log(), ['suspend'])
        self.xdo('click', 1)
        self.xdo('key', 'Right', 'Return')
        self.logged(['suspend', 'restart'])
        self.shutting_down('restart')
        self.xdo('click', 1)
        self.xdo('key', 'u')
        self.assertEqual(self.log(), ['suspend', 'restart'])
        # LightDM ends it before the X server does.
        self.greeter.send_signal(signal.SIGTERM)
        time.sleep(0.5)
        self.assertIsNone(self.greeter.poll())
        self.greeter.kill()
        self.greeter.wait()
        time.sleep(0.3)
        self.shutting_down('left')   # on the root window

    def shutting_down(self, name):
        """The screen is the one that the session ends with."""
        path = self.dir / 'shutdown.png'
        subprocess.run([str(ROOT / '.local/bridge/xp-splash'), 'logoff', '--assets', str(ASSETS), '--render', str(path),
                        '--size', '%dx%d' % self.SIZE, '--word', 'shutdown'], env=self.env, check=True)
        self.assertEqual(screens.pixels(self.shown(name)), screens.pixels(path))

    def test_a_refused_shutdown(self):
        """logind refuses while someone else is logged on: back to the accounts."""
        self.start(refuses=True)
        power = self.geometry()['power']
        self.xdo('mousemove', power[0] + 10, power[1] + 10)
        self.xdo('click', 1)
        self.xdo('mousemove', 5, 5)
        self.xdo('key', 'u')
        self.logged(['shutdown'])
        self.check('refused', prompt=False)

    def test_ctrl_alt_delete_twice_opens_the_classic_logon(self):
        self.start()
        self.xdo('mousemove', 5, 5)
        self.xdo('key', 'ctrl+alt+Delete')
        self.check('once', prompt=False)
        self.xdo('key', 'ctrl+alt+Delete')
        self.wait_for_window('win2k-greeter')
        self.assertNotIn('"xp-greeter"', self.tool('xwininfo', '-root', '-children'))
        self.xdo('key', 'Escape')
        self.wait_for_window('"xp-greeter"')
        self.check('back', prompt=False)
        self.xdo('key', 'ctrl+alt+Delete', 'ctrl+alt+Delete')
        self.wait_for_window('win2k-greeter')
        self.xdo('key', 'shift+Tab')
        self.xdo('type', 'ben')
        self.xdo('key', 'Tab')
        self.xdo('type', 'b pw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.assertEqual(self.log(), ['session ben xp-shell'])

    def test_the_password_is_edited(self):
        self.start()
        self.xdo('mousemove', *self.account(0))
        self.xdo('click', 1)
        self.xdo('type', 'xpwz')
        self.xdo('key', 'BackSpace', 'Home', 'shift+Right')
        self.xdo('type', 'a')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.assertEqual(self.log(), ['session anna xp-shell-wayland'])

    def test_without_standby(self):
        self.start(can_suspend=False)
        power = self.geometry()['power']
        self.xdo('mousemove', power[0] + 10, power[1] + 10)
        self.xdo('click', 1)
        self.xdo('key', 's')
        self.xdo('key', 'Left')   # from "off" around to "restart"
        self.xdo('mousemove', 5, 5)
        time.sleep(4.5)
        self.check('dialog', prompt=False, dialog=True, dialog_focus='restart', power_hover=True)
        self.assertEqual(self.log(), [])

    def test_the_usual_greeter_where_it_cannot_run(self):
        self.assertIn('xp-greeter: the Welcome screen is not available (missing',
                      self.usual_greeter(GREETER, '--assets', str(self.dir / 'none')))
        fake = self.dir / 'fake.json'
        fake.write_text(json.dumps(dict(self.fake, users=[])))
        self.assertIn('LightDM lists no users',
                      self.usual_greeter(GREETER, '--assets', str(ASSETS), WIN4WINE_GREETER_FAKE=str(fake)))


class MessageBox(unittest.TestCase):
    """The classic logon's message boxes, as XP SP3 (English, Luna) has them."""

    def box(self, size, title, text, page='logon'):
        with tempfile.TemporaryDirectory() as directory:
            done = subprocess.run([W2K_RENDER, str(ASSETS), 'xp', f'{directory}/a.png', size,
                                   json.dumps({'page': page, 'message': [title, text]})],
                                  capture_output=True, text=True, check=True, env=dict(os.environ, HOME=directory))
        return json.loads(done.stdout)['message']

    def test_size_and_place(self):
        wrong = ('The system could not log you on.  Make sure your User name and domain are correct, then type your '
                 'password again.  Letters in passwords must be typed using the correct case.')
        self.assertEqual(self.box('640x480', 'Logon Message', wrong), [128, 202, 392, 133])
        self.assertEqual(self.box('800x600', 'Logon Message', wrong)[2:], [494, 133])
        self.assertEqual(self.box('1024x768', 'Logon Message', wrong), [209, 349, 614, 126])
        self.assertEqual(self.box('1024x768', 'Computer Locked.', 'The password is incorrect.  Please retype your '
                                  'password.  Letters in passwords must be typed using the correct case.', 'unlock'),
                         [207, 349, 615, 126])

    def test_the_text_is_drawn_as_measured(self):
        """No line breaks again when it is drawn: as many lines as the box has room for, from its place."""
        for size, name, box in (('878x617', 'OLIVER-2DB36F42', [188, 275, 509, 126]), ('1280x800', 'X201', None)):
            text = f'This computer is locked.  Only {name}\\oliver or an administrator can unlock this computer.'
            with tempfile.TemporaryDirectory() as directory:
                picture = Path(directory, 'a.png')
                done = subprocess.run([W2K_RENDER, str(ASSETS), 'xp', str(picture), size,
                                       json.dumps({'page': 'unlock', 'message': ['Computer Locked.', text]})],
                                      capture_output=True, text=True, check=True, env=dict(os.environ, HOME=directory))
                x, y, w, h = json.loads(done.stdout)['message']
                rows = screens.pixels(picture)
            if box:
                self.assertEqual([x, y, w, h], box)   # the real one's size
            step = len(rows[0]) // int(size.split('x')[0])
            inside = [row[(x + 63) * step:(x + w - 8) * step] for row in rows[y + 32:y + 82]]
            ink = [i for i, row in enumerate(inside) if row != inside[0]]
            lines = 1 + sum(b - a > 1 for a, b in zip(ink, ink[1:]))
            self.assertEqual((lines, ink[0] < 17), (2, True) if box else (1, False), size)

    def test_the_title_fits(self):
        self.assertEqual(self.box('1024x768', 'Logon Message', 'Short')[2:], [132, 126])
        self.assertEqual(self.box('800x600', 'A longer title than Logon Message', 'Short')[2:], [248, 126])


class Classic(screens.Greeter):
    """The classic logon (greeter/win2k-greeter.c --xp)."""
    NAME = 'win2k-greeter'

    def test_the_strip_moves_while_the_password_is_checked(self):
        self.fake = {'users': [{'name': 'ben', 'password': 'b', 'session': 'xp-shell'}], 'sessions': ['xp-shell'],
                     'default': 'xp-shell', 'check_ms': '3000'}
        self.launch(CLASSIC, '--xp', '--assets', str(ASSETS))
        self.xdo('type', 'wrong')
        before = screens.pixels(self.shown('before'))
        self.xdo('key', 'Return')
        time.sleep(0.3)
        shots = [screens.pixels(self.shown(f'checking-{i}')) for i in range(3)]
        moved = {y for shot in shots[1:] for y, row in enumerate(shot) if row != shots[0][y]}
        self.assertEqual(len(moved), 5)   # the strip's rows and no other
        self.assertEqual(max(moved) - min(moved), 4)
        # The controls below it are greyed meanwhile.
        self.assertTrue(any(row != before[y] for y, row in enumerate(shots[0]) if y > max(moved)))
        time.sleep(4)   # the message box, and the strip at rest
        self.assertEqual(screens.pixels(self.shown('wrong')), screens.pixels(self.shown('wrong-still')))

    def classic(self, *options):
        self.fake = {'users': [{'name': 'ben', 'password': 'b c', 'session': 'xp-shell'}], 'sessions': ['xp-shell'],
                     'default': 'xp-shell'}
        self.launch(CLASSIC, '--xp', *options, '--assets', str(ASSETS))
        self.xdo('mousemove', 1, 1)

    def box(self, name):
        """The rectangle on the screen that is not the desktop's colour."""
        rows = screens.pixels(self.shown(name))
        size = len(rows[0]) // self.SIZE[0]
        plain = rows[-1][:size]
        ys = [y for y, row in enumerate(rows) if row != plain * self.SIZE[0]]
        xs = [x for x in range(self.SIZE[0]) if any(rows[y][x * size:(x + 1) * size] != plain for y in ys)]
        return xs[0], ys[0], xs[-1] - xs[0] + 1, ys[-1] - ys[0] + 1

    def test_logon_help(self):
        self.classic('--ctrl-alt-del')
        welcome = screens.pixels(self.shown('welcome'))
        x, y, w, _ = self.box('welcome')
        self.xdo('key', 'Return')
        self.assertEqual(self.box('help')[:2], (x, y))   # the welcome dialog stays behind it
        self.assertGreater(self.box('help')[2], w)
        shots = [screens.pixels(self.shown(f'help-{i}')) for i in range(6)]
        self.assertTrue(any(shot != shots[0] for shot in shots[1:]))   # the keys are pressed
        self.xdo('key', 'Escape')
        self.assertEqual(screens.pixels(self.shown('closed')), welcome)

    def test_dialogs_are_dragged(self):
        self.classic('--ctrl-alt-del')
        x, y, w, h = self.box('welcome')
        self.xdo('mousemove', x + 100, y + 12, 'mousedown', 1)
        self.xdo('mousemove', x + 40, y + 92, 'mouseup', 1)
        self.assertEqual(self.box('dragged'), (x - 60, y + 80, w, h))
        self.xdo('mousemove', 1, 1)
        self.xdo('key', 'ctrl+alt+Delete')
        self.assertEqual(self.box('logon')[:3], (x - 60, y + 80, w))   # in the welcome dialog's place
        self.xdo('key', 'Escape')
        self.assertEqual(self.box('again'), (x, y, w, h))

    def test_shut_down_stays(self):
        """As on Windows (measured): its title bar does not move it."""
        self.classic()
        self.xdo('key', 'alt+o')
        self.xdo('key', 'alt+s')
        x, y, w, _ = self.box('shutdown')
        self.xdo('mousemove', x + 100, y + 12, 'mousedown', 1)
        self.xdo('mousemove', x + 40, y + 92, 'mouseup', 1)
        self.xdo('mousemove', 1, 1)
        self.assertEqual(self.box('dragged')[:3], (x, y, w))

    def test_the_status_dialog_is_dragged(self):
        """While the session starts the greeter is gone, and the session's splash goes on where the dialog is."""
        self.classic()
        self.xdo('type', 'b c')
        self.xdo('key', 'Return')
        self.wait_for(lambda: any('session' in line for line in self.log()), 'the session')
        self.greeter.kill()
        self.greeter.wait()
        time.sleep(1)
        x, y, w, h = self.box('status')
        self.xdo('mousemove', x + 100, y + 12, 'mousedown', 1)
        self.xdo('mousemove', x + 60, y + 72)
        self.xdo('mousemove', x + 40, y + 92)
        self.assertEqual(self.box('dragged'), (x - 60, y + 80, w, h))
        splash = subprocess.Popen([str(ROOT / '.local/bridge/w2k-splash'), 'logon', '--xp', '--assets', str(ASSETS)],
                                  env={k: v for k, v in self.env.items() if k != 'WINEPREFIX'})
        self.addCleanup(self.stop, splash)
        self.wait_for_window('win4wine-splash')
        self.assertEqual(self.box('splash'), (x - 60, y + 80, w, h))
        self.xdo('mousemove', x + 100, y + 132)   # the button is still down
        self.assertEqual(self.box('held'), (x, y + 120, w, h))
        self.xdo('mouseup', 1)
        self.xdo('mousemove', 1, 1)
        self.assertEqual(self.box('let-go'), (x, y + 120, w, h))

    def test_the_fields_are_edited(self):
        self.classic()
        self.xdo('key', 'shift+Tab')   # the name, selected
        self.xdo('type', 'xbeno')
        self.xdo('key', 'BackSpace', 'Home', 'Delete')
        self.xdo('key', 'End', 'shift+Home', 'ctrl+c', 'End', 'ctrl+v', 'ctrl+z')
        self.xdo('key', 'Tab')
        self.xdo('type', 'b cxx')
        self.xdo('key', 'shift+Left', 'shift+Left', 'BackSpace', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.assertEqual(self.log(), ['session ben xp-shell'])


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    ASSETS = Path(sys.argv.pop(1)).resolve()
    for program in (GREETER, CLASSIC, RENDER):
        if not os.access(program, os.X_OK):
            sys.exit(f'{program} is not built (bridge-wm/build.sh)')
    if Path('/etc/win4wine/greeter.json').is_file():
        sys.exit('skipped: the greeter is set up on this computer')
    unittest.main()
