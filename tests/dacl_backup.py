#!/usr/bin/env python3
"""tools/eeepc/dacl-backup.py on a temporary folder: save, change, restore. Needs user.* attributes (the bench).

    tests/dacl_backup.py
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path
import unittest

TOOL = Path(__file__).resolve().parents[1] / 'tools/eeepc/dacl-backup.py'
ATTRIBUTE = 'user.wine.dacl'


class Backup(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.a = self.root / 'a'
        self.a.write_bytes(b'')
        self.sub = self.root / 'sub'
        self.sub.mkdir()
        self.value = bytes(range(16))
        os.setxattr(self.a, ATTRIBUTE, self.value)
        os.setxattr(self.sub, ATTRIBUTE, b'\x01\x02')
        self.file = self.root / 'backup.txt'

    def run_tool(self, *args):
        return subprocess.run([sys.executable, str(TOOL), *args], capture_output=True, text=True)

    def test_save_and_restore(self):
        self.assertEqual(self.run_tool('save', str(self.file), str(self.root)).returncode, 0)
        os.removexattr(self.a, ATTRIBUTE)
        os.removexattr(self.sub, ATTRIBUTE)
        self.assertEqual(self.run_tool('restore', str(self.file)).returncode, 0)
        self.assertEqual(os.getxattr(self.a, ATTRIBUTE), self.value)
        self.assertEqual(os.getxattr(self.sub, ATTRIBUTE), b'\x01\x02')

    def test_missing_path_is_reported(self):
        self.run_tool('save', str(self.file), str(self.root))
        self.a.unlink()
        result = self.run_tool('restore', str(self.file))
        self.assertEqual(result.returncode, 1)
        self.assertIn(str(self.a), result.stderr)

    def test_usage(self):
        self.assertEqual(self.run_tool().returncode, 2)


if __name__ == '__main__':
    unittest.main()
