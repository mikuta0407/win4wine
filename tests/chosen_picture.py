#!/usr/bin/env python3
"""Which files of the folder that every user may write in the Welcome screen takes as an account's picture
(greeter/welcome.c), when Windows 7's larger one beside it is taken, and how that one shrinks
(greeter/account-picture.h). Built with a folder of the test's own. Needs gcc and the greeter's development files.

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
LARGE = 54 + 380 * 126  # a row of 126 pixels is padded to 380 bytes


def bitmap(width=48, height=48, bits=24, size=SIZE, compression=0):
    return (b'BM' + struct.pack('<IHHI', SIZE, 0, 0, 54) +
            struct.pack('<IiiHHIIiiII', 40, width, height, 1, bits, compression, 0, 0, 0, 0, 0)).ljust(size, b'\x7f')


def picture(side, pixel):
    """The bitmap of account-picture.h of SIDE with pixel(x, y), three bytes, y counted from the bottom."""
    padding = bytes(-side * 3 % 4)
    rows = b''.join(b''.join(bytes(pixel(x, y)) for x in range(side)) + padding for y in range(side))
    return (b'BM' + struct.pack('<IHHI', 54 + len(rows), 0, 0, 54) +
            struct.pack('<IiiHHIIiiII', 40, side, side, 1, 24, 0, 0, 0, 0, 0, 0) + rows)


class ChosenPicture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temporary.cleanup)
        cls.dir = Path(temporary.name).resolve() / 'pictures'
        cls.dir.mkdir()
        library = cls.dir.parent / 'libtest.so'
        # picture_shrink is inline in its header: one function that the test can call.
        shrink = cls.dir.parent / 'shrink.c'
        shrink.write_text('#include "account-picture.h"\n'
                          'void test_shrink(const unsigned char *large, unsigned char *small) '
                          '{ picture_shrink(large, small); }\n')
        flags = subprocess.run(['pkg-config', '--cflags', '--libs', 'pangocairo', 'gdk-pixbuf-2.0'], check=True,
                               capture_output=True, text=True).stdout.split()
        subprocess.run(['gcc', '-std=gnu11', '-shared', '-fPIC', f'-DWELCOME_SHARED="{cls.dir}"', '-o', str(library),
                        f'-I{ROOT / "greeter"}', str(ROOT / 'greeter/welcome.c'), str(ROOT / 'greeter/res.c'), str(shrink),
                        *flags, '-lm'], check=True)
        loaded = ctypes.CDLL(str(library))
        loaded.welcome_chosen_picture.restype = ctypes.c_char_p
        cls.chosen = staticmethod(lambda name: loaded.welcome_chosen_picture(name.encode()))
        loaded.welcome_large_picture.restype = ctypes.c_void_p
        loaded.welcome_large_picture.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_size_t)]

        def large_picture(path):
            size = ctypes.c_size_t()
            data = loaded.welcome_large_picture(os.fsencode(path), ctypes.byref(size))
            return None if data is None else ctypes.string_at(data, size.value)

        def shrunk(large):
            small = ctypes.create_string_buffer(SIZE)
            loaded.test_shrink(large, small)
            return small.raw

        cls.large_picture = staticmethod(large_picture)
        cls.shrunk = staticmethod(shrunk)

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

    def test_shrink_one_colour(self):
        colour = (10, 128, 250)
        self.assertEqual(self.shrunk(picture(126, lambda x, y: colour)), picture(48, lambda x, y: colour))

    def test_shrink_halves(self):
        dark, light = (0, 0, 0), (255, 255, 255)
        self.assertEqual(self.shrunk(picture(126, lambda x, y: dark if x < 63 else light)),
                         picture(48, lambda x, y: dark if x < 24 else light))

    def beside(self):
        """A large picture, and NAME's small one that is the same."""
        large = picture(126, lambda x, y: (x, y, x ^ y))
        self.file.write_bytes(self.shrunk(large))
        beside = self.dir / f'.large-{ME}'
        self.addCleanup(beside.unlink, missing_ok=True)
        return large, beside

    def test_the_larger_one(self):
        large, beside = self.beside()
        small = self.file.read_bytes()
        self.assertEqual((len(large), len(small)), (LARGE, SIZE))
        self.assertEqual(self.large_picture(self.file), small)   # there is none yet
        beside.write_bytes(large)
        self.assertEqual(self.large_picture(self.file), large)

    def test_the_small_one_in_its_place(self):
        large, beside = self.beside()
        small = self.file.read_bytes()
        for name, data in (('another picture', picture(126, lambda x, y: (1, 2, 3))), ('short', large[:-1]),
                           ('long', large + b'x'), ('small size', small), ('no bitmap', b'XX' + large[2:]),
                           ('32 bits', large[:28] + b'\x20' + large[29:]), ('empty', b'')):
            with self.subTest(name):
                beside.write_bytes(data)
                self.assertEqual(self.large_picture(self.file), small)
        beside.unlink()
        target = self.dir.parent / 'large-target'
        target.write_bytes(large)
        beside.symlink_to(target)
        self.assertEqual(self.large_picture(self.file), small)
        # A small picture written later, by XP or an administrator, takes the large one's place.
        beside.unlink()
        beside.write_bytes(large)
        self.file.write_bytes(bitmap())
        self.assertEqual(self.large_picture(self.file), bitmap())

    def test_no_larger_one_without_the_small_one(self):
        large, beside = self.beside()
        small = self.file.read_bytes()
        beside.write_bytes(large)
        outside = self.dir.parent / ME
        outside.write_bytes(small)
        self.addCleanup(outside.unlink)
        self.assertIsNone(self.large_picture(outside))
        (self.dir.parent / f'.large-{ME}').write_bytes(large)
        self.assertIsNone(self.large_picture(outside))
        self.file.unlink()
        self.assertIsNone(self.large_picture(self.file))


if __name__ == '__main__':
    unittest.main()
