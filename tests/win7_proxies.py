#!/usr/bin/env python3
"""prefix/win7.py's proxies(): Windows 7's interface proxies and the in-process
servers of its DLLs' classes registered again after a Wine update. A stand-in
Prefix records the .reg files; no Wine.

    tests/win7_proxies.py
"""
import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'prefix'))
spec = importlib.util.spec_from_file_location('win7', ROOT / 'prefix/win7.py')
win7 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(win7)

CLSID = win7.PROXIES[2]
REGISTRY = ('Windows Registry Editor Version 5.00\r\n\r\n'
            '[HKEY_CLASSES_ROOT\\Interface\\{000214E2-0000-0000-C000-000000000046}\\]\r\n@="IShellBrowser"\r\n\r\n'
            '[HKEY_CLASSES_ROOT\\Interface\\{000214E2-0000-0000-C000-000000000046}\\ProxyStubClsid32\\]\r\n'
            f'@="{CLSID}"\r\n\r\n'
            '[HKEY_CLASSES_ROOT\\Interface\\{000214E3-0000-0000-C000-000000000046}\\ProxyStubClsid32]\r\n'
            f'@="{CLSID}"\r\n\r\n'
            # Another proxy DLL's interface stays as it is.
            '[HKEY_CLASSES_ROOT\\Interface\\{00000001-0000-0000-C000-000000000046}\\ProxyStubClsid32\\]\r\n'
            '@="{00000320-0000-0000-C000-000000000046}"\r\n\r\n')


SHELL32 = 'hex(2):' + ','.join(f'{b:02x}' for b in '%SystemRoot%\\system32\\shell32.dll\0'.encode('utf-16-le'))
CLASSES = ('[HKEY_CLASSES_ROOT\\CLSID\\{9ac9fbe1-e0a2-4ad6-b4ee-e212013ea917}\\InProcServer32]\r\n'
           f'@={SHELL32}\r\n"ThreadingModel"="Both"\r\n\r\n'
           '[HKEY_CLASSES_ROOT\\CLSID\\{2227A280-3AEA-1069-A2DE-08002B30309D}\\InProcServer32\\]\r\n'
           '@="C:\\\\Windows\\\\system32\\\\prnfldr.dll"\r\n"ThreadingModel"="Apartment"\r\n\r\n'
           # A DLL that is not extracted keeps Wine's registration.
           '[HKEY_CLASSES_ROOT\\CLSID\\{807C1E6C-1D00-453f-B920-B61BB7CDD997}\\InProcServer32]\r\n'
           '@="%SystemRoot%\\\\system32\\\\ieframe.dll"\r\n"ThreadingModel"="Apartment"\r\n\r\n'
           # Nor the proxies' class, which the prefix renames.
           f'[HKEY_CLASSES_ROOT\\CLSID\\{CLSID}\\InProcServer32]\r\n'
           '@="C:\\\\Windows\\\\system32\\\\actxprxy.dll"\r\n"ThreadingModel"="Both"\r\n\r\n')


class Recorder(win7.Prefix):
    def __init__(self):
        self.calls = []

    def run(self, *args, **kwargs):
        unix = args[2][2:].replace('\\', '/')
        self.calls.append((args[0], Path(unix).read_bytes().decode('utf-16')))

    def wait(self):
        pass


class Proxies(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.assets = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_both_views(self):
        (self.assets / 'registry.reg').write_text(REGISTRY, encoding='utf-16')
        (self.assets / 'registry-wow64.reg').write_text(REGISTRY.replace('000214E3', '000214E5'), encoding='utf-16')
        prefix = Recorder()
        prefix.proxies(self.assets)
        self.assertEqual([program for program, _ in prefix.calls], ['regedit', r'C:\windows\syswow64\regedit.exe'])
        native, wow64 = (text for _, text in prefix.calls)
        for text, other in ((native, '000214E3'), (wow64, '000214E5')):
            self.assertTrue(text.startswith('Windows Registry Editor Version 5.00'))
            for iid in ('000214E2', other):
                self.assertIn(f'[HKEY_CLASSES_ROOT\\Interface\\{{{iid}-0000-0000-C000-000000000046}}\\ProxyStubClsid32]'
                              f'\r\n@="{CLSID}"', text)
            self.assertNotIn('00000001-0000', text)
        self.assertNotIn('000214E5', native)

    def test_utf8_and_missing(self):
        (self.assets / 'registry.reg').write_text(REGISTRY, encoding='utf-8')
        prefix = Recorder()
        prefix.proxies(self.assets)
        self.assertEqual(len(prefix.calls), 1)
        self.assertIn('000214E3', prefix.calls[0][1])

    def test_class_servers(self):
        for folder, name in (('system32', 'shell32.dll'), ('system32', 'actxprxy.dll'), ('devices', 'prnfldr.dll')):
            (self.assets / folder).mkdir(exist_ok=True)
            (self.assets / folder / name).write_bytes(b'MZ')
        (self.assets / 'registry.reg').write_text(REGISTRY, encoding='utf-16')
        (self.assets / 'registry-devices.reg').write_text('Windows Registry Editor Version 5.00\r\n\r\n' + CLASSES,
                                                          encoding='utf-16')
        prefix = Recorder()
        prefix.proxies(self.assets)
        self.assertEqual(len(prefix.calls), 1)
        text = prefix.calls[0][1]
        self.assertIn('000214E3', text)
        self.assertIn('[HKEY_CLASSES_ROOT\\CLSID\\{9ac9fbe1-e0a2-4ad6-b4ee-e212013ea917}\\InProcServer32]\r\n'
                      f'@={SHELL32}\r\n"ThreadingModel"="Both"', text)
        self.assertIn('{2227A280-3AEA-1069-A2DE-08002B30309D}\\InProcServer32]\r\n'
                      '@="C:\\\\Windows\\\\system32\\\\prnfldr.dll"', text)
        self.assertNotIn('807C1E6C', text)
        self.assertNotIn(f'CLSID\\{CLSID}', text)

    def test_reg_string(self):
        self.assertEqual(win7.reg_string(SHELL32), '%SystemRoot%\\system32\\shell32.dll')
        self.assertEqual(win7.reg_string('"C:\\\\a\\\\b.dll"'), 'C:\\a\\b.dll')
        self.assertEqual(win7.reg_string('dword:00000001'), '')

    def test_nothing_to_register(self):
        (self.assets / 'registry.reg').write_text('Windows Registry Editor Version 5.00\r\n', encoding='utf-16')
        prefix = Recorder()
        prefix.proxies(self.assets)
        self.assertEqual(prefix.calls, [])


if __name__ == '__main__':
    unittest.main()
