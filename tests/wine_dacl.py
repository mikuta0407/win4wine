#!/usr/bin/env python3
"""tests/lib/wine_dacl.py: the stored access list (user.wine.dacl) built and read back, and broken lists
refused. Bytes only, plus the attribute on a temporary file where the file system allows it. No Wine.

    tests/wine_dacl.py
"""
import importlib.util
import os
from pathlib import Path
import shutil
import struct
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('wine_dacl', ROOT / 'tests/lib/wine_dacl.py')
dacl = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dacl)

SYSTEM = 'S-1-5-18'
USER = 'S-1-5-21-0-0-0-1000'
VISITOR = 'S-1-22-1-65534'
ENTRIES = [
    (dacl.ALLOW, dacl.OBJECT_INHERIT | dacl.CONTAINER_INHERIT, 0x1f01ff, SYSTEM),
    (dacl.ALLOW, dacl.OBJECT_INHERIT | dacl.CONTAINER_INHERIT | dacl.INHERITED, 0x1301bf, USER),
    (dacl.DENY, 0, 0x120116, 'S-1-1-0'),
    (dacl.ALLOW, dacl.INHERITED, 0x1200a9, VISITOR),
    (dacl.ALLOW, 0, 0x1200a9, 'S-1-5-21-1-2-3-1000'),  # five sub-authorities
    (dacl.ALLOW, 0, 0x1200a9, 'S-1-5-32-544'),         # two
]


class WineDaclTest(unittest.TestCase):
    def test_build_and_parse_give_the_same_list(self):
        for control in (0, dacl.PROTECTED | dacl.AUTO_INHERITED, dacl.NEW_RULES | dacl.PROTECTED):
            data = dacl.build(control, ENTRIES)
            self.assertEqual(dacl.parse(data), (control, ENTRIES))

    def test_unused_space_after_the_entries_is_allowed(self):
        # Wine's own list: AclSize counts 8 zero bytes after the five entries (task 3's probe).
        data = dacl.build(0, ENTRIES) + b'\0' * 8
        data = data[:6] + struct.pack('<H', len(data) - 4) + data[8:]  # AclSize is at offset 6
        self.assertEqual(dacl.parse(data), (0, ENTRIES))

    def test_an_empty_list_reads_back(self):
        self.assertEqual(dacl.parse(dacl.build(dacl.PROTECTED, [])), (dacl.PROTECTED, []))

    def test_a_cut_off_header_is_malformed(self):
        data = dacl.build(0, ENTRIES)
        with self.assertRaises(dacl.Malformed):
            dacl.parse(data[:10])

    def test_an_acecount_larger_than_the_entries_is_malformed(self):
        data = bytearray(dacl.build(0, ENTRIES[:1]))
        struct.pack_into('<H', data, 8, 2)  # AceCount is at offset 8
        with self.assertRaises(dacl.Malformed):
            dacl.parse(bytes(data))

    def test_entries_past_an_acecount_are_unused_space(self):
        # AceCount 1 of two entries: only the first is read, as Windows does; the second is unused space.
        data = bytearray(dacl.build(0, ENTRIES[:2]))
        struct.pack_into('<H', data, 8, 1)
        self.assertEqual(dacl.parse(bytes(data)), (0, ENTRIES[:1]))

    def test_an_acesize_of_zero_is_malformed(self):
        data = bytearray(dacl.build(0, ENTRIES[:1]))
        struct.pack_into('<H', data, 14, 0)  # the first entry's AceSize is at offset 12 + 2
        with self.assertRaises(dacl.Malformed):
            dacl.parse(bytes(data))

    def test_an_acesize_past_the_end_is_malformed(self):
        data = bytearray(dacl.build(0, ENTRIES[:1]))
        struct.pack_into('<H', data, 14, 0xFFF0)
        with self.assertRaises(dacl.Malformed):
            dacl.parse(bytes(data))

    def test_an_aclsize_that_does_not_fit_is_malformed(self):
        data = bytearray(dacl.build(0, ENTRIES[:1]))
        struct.pack_into('<H', data, 6, len(data))  # AclSize counts the header too: one too many
        with self.assertRaises(dacl.Malformed):
            dacl.parse(bytes(data))

    def test_a_sid_with_a_wrong_revision_is_malformed(self):
        data = bytearray(dacl.build(0, ENTRIES[:1]))
        data[12 + 8] = 2  # the SID's revision
        with self.assertRaises(dacl.Malformed):
            dacl.parse(bytes(data))

    def test_the_attribute_is_read_from_a_file(self):
        directory = tempfile.mkdtemp(prefix='wine-dacl-test-')
        try:
            path = os.path.join(directory, 'file')
            open(path, 'w').close()
            if dacl.read(path) is not None:
                self.fail('a file without the attribute has a list')
            try:
                os.setxattr(path, dacl.ATTRIBUTE, dacl.build(dacl.PROTECTED, ENTRIES))
            except OSError as e:
                self.skipTest('no user attributes here: %s' % os.strerror(e.errno))
            self.assertEqual(dacl.read(path), (dacl.PROTECTED, ENTRIES))
            os.setxattr(path, dacl.ATTRIBUTE, b'\x00' * 12)
            with self.assertRaises(dacl.Malformed):
                dacl.read(path)
        finally:
            shutil.rmtree(directory, ignore_errors=True)


if __name__ == '__main__':
    unittest.main()
