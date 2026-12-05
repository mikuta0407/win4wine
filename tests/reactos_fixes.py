#!/usr/bin/env python3
"""prefix/reactos.py's fix_dlls(): the byte fixes to ReactOS's DLLs in
C:\\ros\\native. With ASSETS (from extract/reactos.py), the release's own
shell32.dll too.

    tests/reactos_fixes.py [ASSETS]
"""
import hashlib
import importlib.util
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('reactos', ROOT / 'prefix/reactos.py')
reactos = importlib.util.module_from_spec(spec)
spec.loader.exec_module(reactos)
ASSETS = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else ROOT / '.local/assets-reactos'


def sha(data):
    return hashlib.sha256(data).hexdigest()


class Fixes(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.native = Path(self.tmp.name)
        self.saved = dict(reactos.FIXES)

    def tearDown(self):
        reactos.FIXES.clear()
        reactos.FIXES.update(self.saved)
        self.tmp.cleanup()

    def stand_in(self, data, changes):
        fixed = bytearray(data)
        for offset, old, new in changes:
            fixed[offset:offset + len(new)] = new
        reactos.FIXES.clear()
        reactos.FIXES['test'] = (sha(data), changes, sha(bytes(fixed)))
        (self.native / 'test.dll').write_bytes(data)
        return bytes(fixed)

    def test_fixed_once(self):
        fixed = self.stand_in(b'MZ' + bytes(30) + b'\x81\xe2\xe0\x81\x05\x0c', [(34, b'\xe0\x81', b'\xe0\x80')])
        reactos.fix_dlls(self.native)
        self.assertEqual((self.native / 'test.dll').read_bytes(), fixed)
        reactos.fix_dlls(self.native)  # a fixed file has another digest: left as it is
        self.assertEqual((self.native / 'test.dll').read_bytes(), fixed)

    def test_other_files_untouched(self):
        self.stand_in(b'MZ' + bytes(40), [(10, b'\x00', b'\x01')])
        other = b'MZ another build' + bytes(30)
        (self.native / 'test.dll').write_bytes(other)
        reactos.fix_dlls(self.native)
        self.assertEqual((self.native / 'test.dll').read_bytes(), other)

    def test_missing_file(self):
        self.stand_in(b'MZ' + bytes(40), [(10, b'\x00', b'\x01')])
        (self.native / 'test.dll').unlink()
        reactos.fix_dlls(self.native)

    def test_wrong_bytes_refused(self):
        self.stand_in(b'MZ' + bytes(40), [(10, b'\x07', b'\x01')])
        with self.assertRaises(SystemExit):
            reactos.fix_dlls(self.native)

    @unittest.skipUnless((ASSETS / 'system32/shell32.dll').is_file(), 'no extracted ReactOS assets')
    def test_release_shell32(self):
        shutil.copyfile(ASSETS / 'system32/shell32.dll', self.native / 'shell32.dll')
        original, changes, fixed = reactos.FIXES['shell32']
        self.assertEqual(sha((self.native / 'shell32.dll').read_bytes()), original)
        reactos.fix_dlls(self.native)
        data = (self.native / 'shell32.dll').read_bytes()
        self.assertEqual(sha(data), fixed)
        # SHCNE_GLOBALEVENTS 0x0C0581E0 without SHCNE_DRIVEADD (0x100), and nothing else.
        self.assertEqual(data[0x15ee0:0x15ee6], bytes.fromhex('81e2e080050c'))
        self.assertEqual(sum(a != b for a, b in zip(data, (ASSETS / 'system32/shell32.dll').read_bytes())), 1)


if __name__ == '__main__':
    unittest.main()
