#!/usr/bin/env python3
"""Which files of the folder that every user may write in the Welcome screen takes as an account's picture
(greeter/welcome.c), built with a folder of the test's own. Needs gcc and the greeter's development files.

    tests/chosen_picture.py
"""
import ctypes
import os
from pathlib import Path
import pwd
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
ME = pwd.getpwuid(os.getuid()).pw_name
SIZE = 54 + 48 * 48 * 3


def bitmap(width=48, height=48, bits=24, size=SIZE, compression=0):
    return (b'BM' + struct.pack('<IHHI', SIZE, 0, 0, 54) +
            struct.pack('<IiiHHIIiiII', 40, width, height, 1, bits, compression, 0, 0, 0, 0, 0)).ljust(size, b'\x7f')


class ChosenPicture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temporary.cleanup)
        cls.dir = Path(temporary.name).resolve() / 'pictures'
        cls.dir.mkdir()
        library = cls.dir.parent / 'libtest.so'
        flags = subprocess.run(['pkg-config', '--cflags', '--libs', 'pangocairo', 'gdk-pixbuf-2.0'], check=True,
                               capture_output=True, text=True).stdout.split()
        subprocess.run(['gcc', '-std=gnu11', '-shared', '-fPIC', f'-DWELCOME_SHARED="{cls.dir}"', '-o', str(library),
                        str(ROOT / 'greeter/welcome.c'), str(ROOT / 'greeter/res.c'), *flags, '-lm'], check=True)
        loaded = ctypes.CDLL(str(library))
        loaded.welcome_chosen_picture.restype = ctypes.c_char_p
        cls.chosen = staticmethod(lambda name: loaded.welcome_chosen_picture(name.encode()))

    def setUp(self):
        self.file = self.dir / ME
        self.addCleanup(self.file.unlink, missing_ok=True)

    def test_what_user_accounts_writes(self):
        self.assertIsNone(self.chosen(ME))
        self.file.write_bytes(bitmap())
        self.assertEqual(self.chosen(ME), os.fsencode(self.file))

    def test_other_files(self):
        for name, data in (('empty', b''), ('text', b'x' * SIZE), ('short', bitmap()[:-1]), ('long', bitmap() + b'x'),
                           ('wide', bitmap(width=4800)), ('upside down', bitmap(height=-48)), ('8 bits', bitmap(bits=8)),
                           ('compressed', bitmap(compression=1)), ('png', b'\x89PNG\r\n\x1a\n'.ljust(SIZE, b'x'))):
            with self.subTest(name):
                self.file.write_bytes(data)
                self.assertIsNone(self.chosen(ME))

    def test_not_a_file_of_the_account(self):
        target = self.dir.parent / 'target'
        target.write_bytes(bitmap())
        self.file.symlink_to(target)
        self.assertIsNone(self.chosen(ME))
        self.file.unlink()
        os.mkfifo(self.file)   # must not wait for a writer either
        self.assertIsNone(self.chosen(ME))
        # Another account's name on a file of ours.
        other = self.dir / ('daemon' if ME != 'daemon' else 'nobody')
        other.write_bytes(bitmap())
        self.addCleanup(other.unlink)
        self.assertIsNone(self.chosen(other.name))


if __name__ == '__main__':
    unittest.main()
