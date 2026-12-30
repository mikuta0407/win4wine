#!/usr/bin/env python3
"""session/dpi.c: the prefix's LogPixels and font smoothing, and the settings Linux applications get from them.

With DISPLAY set (Xvfb is enough), also checks that Xft.dpi, and with
ClearType Xft.rgba, land in the root window's resources next to the ones
already there."""
import os
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tests'))
from c_build import build  # noqa: E402
import ctypes  # noqa: E402

lib = build(['dpi.c'], ('glib-2.0', 'xcb'))
if isinstance(lib, str):
    raise unittest.SkipTest(f'session/dpi.c needs {lib} to build')
lib.dpi_prefix.argtypes = [ctypes.c_char_p, ctypes.c_bool]
lib.dpi_prefix_cleartype.argtypes = [ctypes.c_char_p]
lib.dpi_prefix_cleartype.restype = ctypes.c_bool
lib.dpi_environment.restype = ctypes.POINTER(ctypes.c_char_p)
lib.dpi_environment.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_bool]
lib.dpi_set_xft.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int, ctypes.c_bool, ctypes.c_char_p]


class dpi:
    """session/dpi.c with the names of the Python module it replaced."""

    @staticmethod
    def prefix_dpi(prefix, machine_first=False):
        return lib.dpi_prefix(os.fsencode(prefix), machine_first)

    @staticmethod
    def prefix_cleartype(prefix):
        return lib.dpi_prefix_cleartype(os.fsencode(prefix))

    @staticmethod
    def cursor_size(value):
        return lib.dpi_cursor_size(value)

    @staticmethod
    def environment(value, wayland=False):
        env = lib.dpi_environment(None, value, wayland)
        result, i = {}, 0
        while env[i] is not None:
            name, _, text = env[i].decode().partition('=')
            result[name] = text
            i += 1
        return result

    @staticmethod
    def set_xft(d, value, cleartype=False, cursors=None):
        xcb = ctypes.CDLL('libxcb.so.1')
        xcb.xcb_connect.restype = ctypes.c_void_p
        xcb.xcb_disconnect.argtypes = [ctypes.c_void_p]
        d.sync()  # what the test set first, on its own connection
        connection = xcb.xcb_connect(None, None)
        lib.dpi_set_xft(connection, d.screen().root.id, value, cleartype, cursors and cursors.encode())
        xcb.xcb_get_input_focus_reply.restype = ctypes.c_void_p
        ctypes.CDLL(None).free(ctypes.c_void_p(xcb.xcb_get_input_focus_reply(
            connection, xcb.xcb_get_input_focus(connection), None)))  # done before the test reads
        xcb.xcb_disconnect(connection)

USER = '''WINE REGISTRY Version 2
;; All keys relative to \\\\User\\\\S-1-5-21-0-0-0-1000

#arch=win64

[Control Panel\\\\Desktop] 1791724368
#time=1dd598236b925d0
"ActiveWndTrackTimeout"=dword:00000000
{logpixels}"Wallpaper"="C:\\\\windows\\\\x.bmp"

[Control Panel\\\\Desktop\\\\WindowMetrics] 1791736648
"LogPixels"=dword:000000c0
'''
SYSTEM = '''WINE REGISTRY Version 2

[System\\\\ControlSet001\\\\Hardware Profiles\\\\Current\\\\Software\\\\Fonts] 1791739461
#time=1dd59a55ab20b14
"FONTS.FON"="jvgasys.fon"
{logpixels}
'''


class PrefixDpi(unittest.TestCase):
    def prefix(self, user, system):
        directory = Path(tempfile.mkdtemp())
        (directory / 'user.reg').write_text(USER.format(logpixels=user))
        (directory / 'system.reg').write_text(SYSTEM.format(logpixels=system))
        return directory

    def test_user_value_wins(self):
        self.assertEqual(dpi.prefix_dpi(self.prefix('"LogPixels"=dword:00000078\n', '"LogPixels"=dword:00000090')), 120)

    def test_hardware_profile_fallback(self):
        # A value under another key (WindowMetrics) is not Wine's.
        self.assertEqual(dpi.prefix_dpi(self.prefix('', '"LogPixels"=dword:00000090')), 144)

    def test_machine_first(self):
        # The XP and Windows 2000 shells: Display Properties' font size
        # (font.inf) changes only the hardware profile's value.
        both = self.prefix('"LogPixels"=dword:00000060\n', '"LogPixels"=dword:00000078')
        self.assertEqual(dpi.prefix_dpi(both, True), 120)
        self.assertEqual(dpi.prefix_dpi(self.prefix('"LogPixels"=dword:00000078\n', ''), True), 120)
        self.assertEqual(dpi.prefix_dpi(self.prefix('', ''), True), 96)

    def test_default(self):
        self.assertEqual(dpi.prefix_dpi(self.prefix('', '')), 96)
        self.assertEqual(dpi.prefix_dpi(Path(tempfile.mkdtemp())), 96)


class PrefixClearType(unittest.TestCase):
    def prefix(self, values):
        directory = Path(tempfile.mkdtemp())
        (directory / 'user.reg').write_text(USER.format(logpixels=values))
        return directory

    def test_cleartype(self):
        self.assertTrue(dpi.prefix_cleartype(self.prefix(
            '"FontSmoothing"="2"\n"FontSmoothingType"=dword:00000002\n')))

    def test_standard_and_off(self):
        self.assertFalse(dpi.prefix_cleartype(self.prefix(
            '"FontSmoothing"="2"\n"FontSmoothingType"=dword:00000001\n')))
        # XP ignores the type while smoothing is off.
        self.assertFalse(dpi.prefix_cleartype(self.prefix(
            '"FontSmoothing"="0"\n"FontSmoothingType"=dword:00000002\n')))
        self.assertFalse(dpi.prefix_cleartype(self.prefix('')))
        self.assertFalse(dpi.prefix_cleartype(Path(tempfile.mkdtemp())))


class Environment(unittest.TestCase):
    def test_xp_cursor_sizes(self):
        # XP's SM_CXCURSOR at 96, 108, 120, 132, 144, 168, 192 and 216 DPI.
        for value, size in ((96, 32), (108, 32), (120, 32), (132, 32), (144, 32), (168, 64), (192, 64), (216, 64)):
            self.assertEqual(dpi.cursor_size(value), size, value)

    def test_gtk_whole_factors(self):
        self.assertNotIn('GDK_SCALE', dpi.environment(144))
        self.assertEqual(dpi.environment(192)['GDK_SCALE'], '2')
        self.assertEqual(dpi.environment(192)['GDK_DPI_SCALE'], '0.5')
        self.assertEqual(dpi.environment(288)['GDK_SCALE'], '3')

    def test_wayland_leaves_scale_to_outputs(self):
        self.assertNotIn('GDK_SCALE', dpi.environment(192, wayland=True))
        self.assertEqual(dpi.environment(192, wayland=True)['XCURSOR_SIZE'], '64')


@unittest.skipUnless(os.environ.get('DISPLAY'), 'needs an X display')
class XftDpi(unittest.TestCase):
    def test_merge(self):
        from Xlib import Xatom, display
        d = display.Display()
        root = d.screen().root
        atom = d.intern_atom('RESOURCE_MANAGER')
        saved = root.get_full_property(atom, Xatom.STRING)

        def resources():
            value = root.get_full_property(atom, Xatom.STRING).value
            return (value.decode() if isinstance(value, bytes) else value).splitlines()
        try:
            root.change_property(atom, Xatom.STRING, 8, b'*customization:\t-color\nXft.dpi:\t96\n')
            dpi.set_xft(d, 144)
            self.assertEqual(resources(), ['*customization:\t-color', 'Xft.dpi:\t144'])
            dpi.set_xft(d, 120, cleartype=True)
            self.assertEqual(resources(), ['*customization:\t-color', 'Xft.dpi:\t120', 'Xft.rgba:\trgb',
                                           'Xft.lcdfilter:\tlcddefault', 'win4wine.cleartype:\t1'])
            # A later session with standard smoothing on the same server takes them back ...
            dpi.set_xft(d, 96)
            self.assertEqual(resources(), ['*customization:\t-color', 'Xft.dpi:\t96'])
            # The cursor theme, which Qt 6 reads only here, in place of the user's; a session without one
            # takes back only what an earlier session set.
            dpi.set_xft(d, 96, cursors='win4wine-vista')
            self.assertEqual(resources()[1:], ['Xft.dpi:\t96', 'Xcursor.theme:\twin4wine-vista', 'Xcursor.size:\t32'])
            dpi.set_xft(d, 96)
            self.assertNotIn('Xcursor.theme:\twin4wine-vista', resources())
            root.change_property(atom, Xatom.STRING, 8, b'Xcursor.theme:\tAdwaita\n')
            dpi.set_xft(d, 96)
            self.assertIn('Xcursor.theme:\tAdwaita', resources())
            # ... but not the user's own.
            root.change_property(atom, Xatom.STRING, 8, b'Xft.rgba:\tbgr\n')
            dpi.set_xft(d, 96)
            self.assertEqual(resources(), ['Xft.rgba:\tbgr', 'Xft.dpi:\t96'])
        finally:
            if saved:
                root.change_property(atom, Xatom.STRING, 8, saved.value)
            else:
                root.delete_property(atom)
            d.flush()


if __name__ == '__main__':
    unittest.main()
