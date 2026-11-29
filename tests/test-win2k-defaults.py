#!/usr/bin/env python3
"""Check filtering of local Windows 2000 setup defaults with synthetic data."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'prefix'))
import win2k_defaults as defaults


class DefaultsTests(unittest.TestCase):
    def build(self, rows, user, encoding='utf-16', **options):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'setup.inf'
            source.write_bytes(('\r\n'.join(rows) + '\r\n').encode(encoding))
            return defaults.build_inf(source, user, 'ja', **options)

    def test_user_defaults_preserve_choices_and_supply_default_user_sounds(self):
        inf = self.build([
            '[SetupDefaults]',
            r'HKCU,"AppEvents\Schemes\Apps\.Default\Demo\.Default",,0,"%DemoSound%"',
            r'HKCU,"Control Panel\PowerCfg","Policy",0x00030003,11,',
            r'  22',
            r'HKCU,"AppEvents","DeleteMe",0x00000004',
            r'HKCU,"Software\Other","Excluded",0,"value"',
            '[Strings]', 'DemoSound="sample.wav"',
        ], True)
        self.assertIn(r'HKCU,"AppEvents\Schemes\Apps\.Default\Demo\.Default",,0x00000002,"%DemoSound%"', inf)
        self.assertIn(r'HKU,".Default\AppEvents\Schemes\Apps\.Default\Demo\.Default",,0x00000002,"%DemoSound%"', inf)
        self.assertIn(r'HKCU,"Control Panel\PowerCfg","Policy",0x00030003,11,', inf)
        self.assertIn('DemoSound="sample.wav"', inf)
        self.assertNotIn('Excluded', inf)
        self.assertNotIn('DeleteMe', inf)

    def test_machine_defaults_write_both_views(self):
        root = defaults.NT_ROOT
        inf = self.build([
            '[SetupDefaults]',
            fr'HKLM,"{root}\FontSubstitutes","テスト",0,"Some Font"',
            fr'HKLM,"{root}\Time Zones\Test Zone","Display",0x00000002,"GMT+01:00"',
            fr'HKLM,"{root}\FontSubstitutesExtra","Excluded",0,"value"',
        ], False, encoding='cp932')
        for view in ('0x00001002', '0x00004002'):
            self.assertIn(f'"テスト",{view},"Some Font"', inf)
        for view in ('0x00001000', '0x00004000'):
            self.assertIn(f'"Display",{view},"GMT+01:00"', inf)
        self.assertNotIn('Excluded', inf)

    def test_system_defaults_only_install_layouts(self):
        inf = self.build([
            '[SetupDefaults]',
            r'HKLM,"SYSTEM\CurrentControlSet\Control\Keyboard Layouts\00000411","Layout Text",0x2,"%Demo%"',
            r'HKLM,"SYSTEM\CurrentControlSet\Services\Demo","Start",0x00010001,2',
            '[Strings.0411]', 'Demo="テスト"',
        ], False, machine_roots=defaults.SYSTEM_ROOTS)
        self.assertIn('"Layout Text",0x00001002,"%Demo%"', inf)
        self.assertIn('[Strings.0411]', inf)
        self.assertNotIn('Services', inf)


if __name__ == '__main__':
    unittest.main()
