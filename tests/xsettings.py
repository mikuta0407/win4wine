#!/usr/bin/env python3
"""Check session/xsettings.c, the session's XSETTINGS manager (cursor theme, GTK's scale).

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
sys.path.insert(0, str(ROOT / 'tests'))
from c_build import build  # noqa: E402
import ctypes  # noqa: E402
from Xlib import X, display  # noqa: E402

lib = build(['xsettings.c'], ('glib-2.0', 'xcb'))
if isinstance(lib, str):
    raise unittest.SkipTest(f'session/xsettings.c needs {lib} to build')
xcb = ctypes.CDLL('libxcb.so.1')
xcb.xcb_connect.restype = ctypes.c_void_p
xcb.xcb_connect.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
xcb.xcb_disconnect.argtypes = [ctypes.c_void_p]
lib.xsettings_serve.restype = ctypes.c_uint32
lib.xsettings_serve.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_int]


class xsettings:
    """session/xsettings.c with a connection of its own (it lasts as long as the test)."""
    connections = []

    @classmethod
    def serve(cls, settings, scale=1, dpi=96):
        screen = ctypes.c_int()
        connection = xcb.xcb_connect(None, ctypes.byref(screen))
        cls.connections.append(connection)
        theme = settings.get('Gtk/CursorThemeName')
        return lib.xsettings_serve(connection, screen.value, theme and theme.encode(),
                                   settings.get('Gtk/CursorThemeSize', -1), scale, dpi) or None

    @classmethod
    def close(cls):
        for connection in cls.connections:
            xcb.xcb_disconnect(connection)
        cls.connections.clear()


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
    @classmethod
    def setUpClass(cls):
        # Xvfb starts anew when its last client leaves, as between two tests.
        cls.keep = display.Display()
        cls.addClassCleanup(cls.keep.close)

    def setUp(self):
        self.d = display.Display()
        self.addCleanup(self.d.close)
        self.addCleanup(xsettings.close)

    def check(self, window, wanted):
        self.assertIsNotNone(window)
        other = display.Display()
        self.addCleanup(other.close)
        owner = other.get_selection_owner(other.intern_atom(f'_XSETTINGS_S{other.get_default_screen()}'))
        self.assertEqual(owner.id, window)
        prop = owner.get_full_property(other.intern_atom('_XSETTINGS_SETTINGS'), X.AnyPropertyType)
        self.assertEqual(decode(bytes(prop.value)), wanted)

    def test_scale(self):
        # As GNOME gives them: Xft/DPI with the factor, Gdk/UnscaledDPI without.
        scaled = {'Gdk/WindowScalingFactor': 2, 'Gdk/UnscaledDPI': 108 * 1024, 'Xft/DPI': 216 * 1024}
        cursor = {'Gtk/CursorThemeName': 'win4wine-xp', 'Gtk/CursorThemeSize': 64}
        self.check(xsettings.serve(cursor, 2, 216), {**cursor, **scaled})

    def test_scale_without_theme(self):
        self.check(xsettings.serve({}, 2, 192),
                   {'Gdk/WindowScalingFactor': 2, 'Gdk/UnscaledDPI': 96 * 1024, 'Xft/DPI': 192 * 1024})

    def test_settings(self):
        wanted = {'Gtk/CursorThemeName': 'win4wine-xp', 'Gtk/CursorThemeSize': 32}
        self.check(xsettings.serve(wanted, 1, 144), wanted)
        # Another manager (the user's own) keeps the selection.
        self.assertIsNone(xsettings.serve({'Gtk/CursorThemeName': 'other'}))

    def test_gtk(self):
        probe = ('import gi; gi.require_version("Gtk", "3.0"); from gi.repository import Gtk; '
                 'print(Gtk.Settings.get_default().props.gtk_cursor_theme_name)')
        if subprocess.run([sys.executable, '-c', probe], capture_output=True).returncode:
            self.skipTest('no GTK 3 bindings')
        xsettings.serve({'Gtk/CursorThemeName': 'win4wine-xp'})
        with tempfile.TemporaryDirectory() as config:
            (Path(config) / 'gtk-3.0').mkdir()
            (Path(config) / 'gtk-3.0/settings.ini').write_text('[Settings]\ngtk-cursor-theme-name=breeze_cursors\n')
            done = subprocess.run([sys.executable, '-c', probe], capture_output=True, text=True,
                                  env=dict(os.environ, XDG_CONFIG_HOME=config, GDK_BACKEND='x11'))
        self.assertEqual(done.stdout.strip(), 'win4wine-xp', done.stderr)


if __name__ == '__main__':
    unittest.main()
