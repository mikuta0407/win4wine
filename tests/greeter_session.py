#!/usr/bin/env python3
"""The session the logon screens start (greeter/welcome.py login_session):
the screen's own shell, X11 or Wayland as the user last chose. Needs
python3-gi-cairo, as the greeters do."""
import importlib.util
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'greeter'))
spec = importlib.util.spec_from_file_location('welcome', ROOT / 'greeter/welcome.py')
welcome = importlib.util.module_from_spec(spec)
spec.loader.exec_module(welcome)

INSTALLED = {'xp-shell', 'xp-shell-wayland', 'windows7-shell', 'windows7-shell-wayland', 'reactos-shell',
             'lightdm-xsession'}


class LoginSession(unittest.TestCase):
    def session(self, saved, default):
        return welcome.login_session(saved, INSTALLED, default)

    def test_same_shell(self):
        self.assertEqual(self.session('windows7-shell', 'windows7-shell'), 'windows7-shell')
        self.assertEqual(self.session('windows7-shell-wayland', 'windows7-shell'), 'windows7-shell-wayland')
        self.assertEqual(self.session('xp-shell', 'xp-shell-wayland'), 'xp-shell')

    def test_other_shell(self):
        # XP and Windows 7 both installed: the Windows 7 logon screen starts Windows 7
        self.assertEqual(self.session('xp-shell', 'windows7-shell'), 'windows7-shell')
        self.assertEqual(self.session('windows7-shell-wayland', 'xp-shell'), 'xp-shell')
        self.assertEqual(self.session('xp-shell', 'reactos-shell'), 'reactos-shell')

    def test_not_kept(self):
        self.assertEqual(self.session(None, 'windows7-shell'), 'windows7-shell')
        self.assertEqual(self.session('lightdm-xsession', 'xp-shell'), 'xp-shell')
        self.assertEqual(self.session('reactos-shell-wayland', 'reactos-shell'), 'reactos-shell')

    def test_no_default(self):
        self.assertEqual(self.session('xp-shell', None), 'xp-shell')


if __name__ == '__main__':
    unittest.main()
