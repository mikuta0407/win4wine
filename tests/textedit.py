#!/usr/bin/env python3
"""greeter/textedit.c: Ctrl+Z in a text field, and in a password field with and without what
scripts/setup.sh --retain-xp-insecure-behaviors makes. Needs gcc and the development files of GLib and Cairo.

    tests/textedit.py
"""
import ctypes
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class GString(ctypes.Structure):
    _fields_ = [('str', ctypes.c_char_p), ('len', ctypes.c_size_t), ('allocated', ctypes.c_size_t)]


class TextEdit(ctypes.Structure):
    _fields_ = [('at', ctypes.c_int), ('anchor', ctypes.c_int), ('held', ctypes.c_int), ('erased', ctypes.c_char_p),
                ('changed', ctypes.c_int), ('inserted', ctypes.c_int), ('left', ctypes.c_int)]


class Undo(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temporary.cleanup)
        cls.flag = Path(temporary.name) / 'retain'
        library = Path(temporary.name) / 'libtest.so'
        flags = subprocess.run(['pkg-config', '--cflags', '--libs', 'glib-2.0', 'cairo'], check=True,
                               capture_output=True, text=True).stdout.split()
        subprocess.run(['gcc', '-std=gnu11', '-shared', '-fPIC', f'-DRETAIN_XP_INSECURE="{cls.flag}"', '-o', library,
                        str(ROOT / 'greeter/textedit.c'), *flags], check=True)
        cls.library = ctypes.CDLL(str(library))
        cls.library.g_string_new.restype = ctypes.POINTER(GString)

    def setUp(self):
        self.flag.unlink(missing_ok=True)
        self.edit, self.text = TextEdit(), self.library.g_string_new(b'')

    def key(self, name, character=0, ctrl=False, secret=True):
        return self.library.text_edit_key(ctypes.byref(self.edit), self.text, name.encode(), character, ctrl, False,
                                          127, secret)

    def cleared_and_undone(self, secret):
        """The field after "pw" is typed and erased, and after Ctrl+Z."""
        for c in 'pw':
            self.key(c, ord(c), secret=secret)
        self.assertEqual(self.text.contents.str, b'pw')
        for _ in 'pw':
            self.key('BackSpace', secret=secret)
        cleared = self.text.contents.str
        self.assertTrue(self.key('z', ctrl=True, secret=secret))   # the field's key all the same
        return cleared, self.text.contents.str

    def test_text(self):
        self.assertEqual(self.cleared_and_undone(False), (b'', b'pw'))

    def test_password(self):
        self.assertEqual(self.cleared_and_undone(True), (b'', b''))
        self.assertIsNone(self.edit.erased)

    def test_password_as_on_xp(self):
        self.flag.write_text('')
        self.assertEqual(self.cleared_and_undone(True), (b'', b'pw'))
        # Not any more once the file is gone, not even what was erased before.
        self.key('BackSpace')
        self.flag.unlink()
        self.key('z', ctrl=True)
        self.assertEqual(self.text.contents.str, b'')


if __name__ == '__main__':
    unittest.main()
