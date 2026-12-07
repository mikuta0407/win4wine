#!/usr/bin/env python3
"""prefix/reactos.py's defaults for ReactOS's settings dialogs: Power
Options' schemes from ReactOS's registry.inf in the prefix's language,
Volume Control's master line, and the dialogs it places (Wine's w32time.dll
for ReactOS's), with a made-up prefix and no Wine.

    tests/reactos_settings.py [ASSETS]     extract/reactos.py's output,
                                           .local/assets-reactos by default;
                                           without its registry.inf the
                                           schemes are skipped
"""
import importlib.util
from pathlib import Path
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('reactos', ROOT / 'prefix/reactos.py')
reactos = importlib.util.module_from_spec(spec)
spec.loader.exec_module(reactos)
ASSETS = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else ROOT / '.local/assets-reactos'
INF = ASSETS / 'inf/registry.inf'


class Fake(reactos.Prefix):
    """A prefix of two empty hives whose regedit and reg only take notes."""

    def __init__(self, path, lang):
        self.path, self.lang = path, lang
        for hive in ('user.reg', 'system.reg'):
            (path / hive).write_text('WINE REGISTRY Version 2\n')
        self.imported, self.values = [], []

    def run(self, *args, **options):
        if args[0].endswith('regedit.exe'):
            self.imported.append(Path(args[-1][2:].replace('\\', '/')).read_text(encoding='utf-16'))

    def reg(self, key, name, value, kind='REG_SZ', view=None):
        self.values.append((key, name, value, kind))


class InfSection(unittest.TestCase):
    def test_values(self):
        text = '[Strings]\nA = "one"\n; B = no\n[strings.0411]\nA="ichi"\nC = x=y\n[Other]\nA=two\n'
        self.assertEqual(reactos.inf_section(text, 'strings'), {'A': 'one'})
        self.assertEqual(reactos.inf_section(text, 'strings.0411'), {'A': 'ichi', 'C': 'x=y'})
        self.assertEqual(reactos.inf_section(text, 'none'), {})


class VolumeLines(unittest.TestCase):
    def test_master_line_once(self):
        with tempfile.TemporaryDirectory() as temp:
            prefix = Fake(Path(temp), 'en')
            prefix.volume_lines()
            (key, name, value, kind), = prefix.values
            self.assertTrue(key.startswith('HKCU\\') and key.endswith('\\PulseAudio Output\\Master Volume'))
            self.assertEqual((name, kind), ('LineStates', 'REG_BINARY'))
            data = bytes.fromhex(value)
            self.assertEqual(len(data), 4 + 128)
            self.assertEqual(struct.unpack_from('<I', data)[0], 0, 'shown')
            self.assertEqual(data[4:].decode('utf-16-le').rstrip('\0'), 'Master Volume')
            # A choice of the user's stays.
            with (prefix.path / 'user.reg').open('a') as f:
                f.write('\n[' + key[5:].replace('\\', '\\\\') + '] 1\n')
            prefix.values.clear()
            prefix.volume_lines()
            self.assertEqual(prefix.values, [])


class PlaceSettings(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        (root / 'prefix').mkdir()
        self.prefix = Fake(root / 'prefix', 'en')
        self.assets = root / 'assets'
        (self.assets / 'settings').mkdir(parents=True)
        (self.assets / 'settings/timedate.cpl').write_bytes(b'ReactOS timedate')
        (self.assets / 'settings/w32time.dll').write_bytes(b'ReactOS w32time')
        # Wine's 32-bit w32time.dll beside bin/wine, as an installed Wine has it.
        self.prefix.wine = root / 'wine/bin/wine'
        self.builtin = root / 'wine/lib/wine/i386-windows/w32time.dll'
        self.builtin.parent.mkdir(parents=True)
        self.builtin.write_bytes(b'Wine w32time')
        self.prefix.system.mkdir(parents=True)

    def test_new_prefix(self):
        self.prefix.place_settings(self.assets)
        self.assertEqual((self.prefix.system / 'timedate.cpl').read_bytes(), b'ReactOS timedate')
        self.assertFalse((self.prefix.system / 'w32time.dll').exists(), "ReactOS's is not placed")

    def test_reactos_replaced(self):
        """A prefix that had ReactOS's gets Wine's."""
        (self.prefix.system / 'w32time.dll').write_bytes(b'ReactOS w32time')
        self.prefix.place_settings(self.assets)
        self.assertEqual((self.prefix.system / 'w32time.dll').read_bytes(), b'Wine w32time')

    def test_other_kept(self):
        """Anything else there stays (Wine's own, or the user's)."""
        (self.prefix.system / 'w32time.dll').write_bytes(b'another w32time')
        self.prefix.place_settings(self.assets)
        self.assertEqual((self.prefix.system / 'w32time.dll').read_bytes(), b'another w32time')


@unittest.skipUnless(INF.is_file(), f'no {INF}')
class PowerSchemes(unittest.TestCase):
    def schemes(self, lang):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        prefix = Fake(Path(temp.name), lang)
        prefix.power_schemes(ASSETS)
        return prefix

    def test_both_hives(self):
        prefix = self.schemes('en')
        self.assertEqual(len(prefix.imported), 2)
        user, machine = prefix.imported
        self.assertIn('[HKEY_CURRENT_USER\\Control Panel\\PowerCfg]', user)
        self.assertIn('CurrentPowerPolicy', user)
        self.assertIn('[HKEY_CURRENT_USER\\Control Panel\\PowerCfg\\PowerPolicies\\0]', user)
        self.assertIn('Home/Office Desk', user)
        self.assertIn('Controls Folder\\PowerCfg\\GlobalPowerPolicy]', machine)
        for reg in prefix.imported:
            self.assertTrue(reg.startswith('Windows Registry Editor Version 5.00'), reg[:40])
            self.assertNotIn('%', reg.split('\n', 1)[1].replace('%%', ''), 'every string replaced')

    def test_language(self):
        english, japanese = self.schemes('en').imported[0], self.schemes('ja').imported[0]
        self.assertNotEqual(english, japanese)
        self.assertTrue(any(ord(c) > 0x3000 for c in japanese), 'Japanese names')

    def test_kept(self):
        """A prefix with schemes keeps them, hive by hive."""
        with tempfile.TemporaryDirectory() as temp:
            prefix = Fake(Path(temp), 'en')
            with (prefix.path / 'user.reg').open('a') as f:
                f.write('\n[Control Panel\\\\PowerCfg\\\\GlobalPowerPolicy] 1\n')
            prefix.power_schemes(ASSETS)
            self.assertEqual(len(prefix.imported), 1)
            self.assertIn('Controls Folder', prefix.imported[0])


if __name__ == '__main__':
    unittest.main()
