#!/usr/bin/env python3
"""Check session/xsettings.py, the session's XSETTINGS manager (cursor theme).

xvfb-run -a python3 tests/xsettings.py

The settings are read back from the selection owner's _XSETTINGS_SETTINGS
and decoded as the XSETTINGS specification lays them out; a second manager
leaves the first one alone. With GTK 3's Python bindings, GTK must take the
cursor theme from XSETTINGS over a settings.ini that names another one (the
reason for the manager).
"""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'session'))
import xsettings  # noqa: E402
from Xlib import X, display  # noqa: E402


def decode(data):
    """The settings in an _XSETTINGS_SETTINGS value: {name: int or str}."""
    order = '<' if data[0] == 0 else '>'
    _, count = struct.unpack_from(order + 'II', data, 4)
    at, settings = 12, {}
    for _ in range(count):
        kind, length = struct.unpack_from(order + 'BxH', data, at)
        name = data[at + 4:at + 4 + length].decode()
        at += 4 + length + (-length % 4) + 4
        if kind == 0:
            settings[name] = struct.unpack_from(order + 'i', data, at)[0]
            at += 4
        else:
            size = struct.unpack_from(order + 'I', data, at)[0]
            settings[name] = data[at + 4:at + 4 + size].decode()
            at += 4 + size + (-size % 4)
    return settings


class XSettings(unittest.TestCase):
    def setUp(self):
        self.d = display.Display()
        self.addCleanup(self.d.close)

    def test_settings(self):
        wanted = {'Gtk/CursorThemeName': 'win4wine-xp', 'Gtk/CursorThemeSize': 32}
        window = xsettings.serve(self.d, wanted)
        self.assertIsNotNone(window)
        other = display.Display()
        self.addCleanup(other.close)
        owner = other.get_selection_owner(other.intern_atom(f'_XSETTINGS_S{other.get_default_screen()}'))
        self.assertEqual(owner.id, window.id)
        prop = owner.get_full_property(other.intern_atom('_XSETTINGS_SETTINGS'), X.AnyPropertyType)
        self.assertEqual(decode(bytes(prop.value)), wanted)
        # Another manager (the user's own) keeps the selection.
        self.assertIsNone(xsettings.serve(other, {'Gtk/CursorThemeName': 'other'}))

    def test_gtk(self):
        probe = ('import gi; gi.require_version("Gtk", "3.0"); from gi.repository import Gtk; '
                 'print(Gtk.Settings.get_default().props.gtk_cursor_theme_name)')
        if subprocess.run([sys.executable, '-c', probe], capture_output=True).returncode:
            self.skipTest('no GTK 3 bindings')
        xsettings.serve(self.d, {'Gtk/CursorThemeName': 'win4wine-xp'})
        with tempfile.TemporaryDirectory() as config:
            (Path(config) / 'gtk-3.0').mkdir()
            (Path(config) / 'gtk-3.0/settings.ini').write_text('[Settings]\ngtk-cursor-theme-name=breeze_cursors\n')
            done = subprocess.run([sys.executable, '-c', probe], capture_output=True, text=True,
                                  env=dict(os.environ, XDG_CONFIG_HOME=config, GDK_BACKEND='x11'))
        self.assertEqual(done.stdout.strip(), 'win4wine-xp', done.stderr)


if __name__ == '__main__':
    unittest.main()
