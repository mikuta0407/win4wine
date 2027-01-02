#!/usr/bin/env python3
"""The session menu of the logon screens (greeter/sessions.c): the session chosen with the mouse or the
keyboard is the one that starts, without a choice it is the usual one, and with one session there is no menu.
On an X server of its own (Xvfb), with a stand-in for LightDM (WIN4WINE_GREETER_FAKE, greeter/ldm.c).

    tests/session_menu.py SHELL ASSETS     SHELL: xp, win2k, win7 or reactos; ASSETS: what w4w extracted of it

It runs .local/bridge/SHELL-greeter (bridge-wm/build.sh) and needs Xvfb, xdotool and ImageMagick.
"""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
import screens  # noqa: E402
from screens import pixels  # noqa: E402

OPTIONS = {'xp': [], 'win7': [], 'win2k': ['--lang', 'en'], 'reactos': ['--lang', 'en', '--no-ctrl-alt-del']}
SHELL = ASSETS = None


@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
class Menu(screens.Greeter):
    def setUp(self):
        super().setUp()
        self.NAME = f'{SHELL}-greeter'
        # In the list's order, which is by name; the usual one is the second.
        self.fake = {'users': [{'name': 'anna', 'password': 'apw', 'session': 'b-shell'}],
                     'sessions': ['c-shell', 'a-shell', 'b-shell', 'd-shell'], 'default': 'b-shell', 'menu': True}

    def start(self, **changes):
        self.launch(str(screens.ROOT / f'.local/bridge/{SHELL}-greeter'), '--assets', ASSETS, *OPTIONS[SHELL],
                    **changes)

    def log_on(self, session):
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        self.logged([f'session anna {session}'])

    def corner(self, name):
        """The upper right corner, where no caret blinks."""
        return [row[-3 * 300:] for row in pixels(self.shown(name))[:200]]

    def open_list(self):
        """Opens the list with the mouse; the first and the last row of the screen that it covers."""
        self.xdo('mousemove', self.SIZE[0] - 40, 18)
        before = self.corner('closed')
        self.xdo('click', 1)
        rows = [y for y, (a, b) in enumerate(zip(before, self.corner('open'))) if a != b and y > 30]
        self.assertTrue(rows, 'the list did not open')
        return rows[0], rows[-1]

    def test_no_choice(self):
        self.start()
        self.log_on('b-shell')

    def test_mouse(self):
        self.start()
        _, last = self.open_list()
        self.xdo('mousemove', self.SIZE[0] - 40, last - 12)
        self.xdo('click', 1)
        self.log_on('d-shell')

    def test_click_elsewhere(self):
        self.start()
        self.open_list()
        self.xdo('mousemove', 300, 60)
        self.xdo('click', 1)
        # Only the list closed: the password box is still there.
        self.log_on('b-shell')

    def test_keyboard(self):
        self.start()
        self.xdo('key', 'F9')
        self.xdo('type', 'x')  # not for the password
        self.xdo('key', 'Down')
        self.xdo('key', 'Return')
        self.xdo('key', 'F9')  # from the one chosen before, round the end
        self.xdo('key', 'Down', 'Down')
        self.xdo('key', 'Return')
        self.log_on('a-shell')

    def test_escape(self):
        self.start()
        self.xdo('key', 'F9')
        self.xdo('key', 'Up')
        self.xdo('key', 'Escape')
        self.log_on('b-shell')

    def test_one_session(self):
        self.start(sessions=['b-shell'])
        before = self.corner('one')
        self.xdo('mousemove', self.SIZE[0] - 40, 18)
        self.xdo('click', 1)
        self.xdo('key', 'F9')
        self.assertEqual(self.corner('one-after'), before)


if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] not in OPTIONS:
        sys.exit(__doc__)
    SHELL, ASSETS = sys.argv[1], str(Path(sys.argv[2]).resolve())
    unittest.main(argv=[sys.argv[0], *sys.argv[3:]])
