#!/usr/bin/env python3
"""session/shell_verbs.py with a stand-in for wine and a made-up prefix. No Wine.

    tests/shell_verbs.py
"""
import importlib.util
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('shell_verbs', ROOT / 'session/shell_verbs.py')
verbs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(verbs)

# Records each call; "reg query HKCR\.iso /ve" answers with $ISO_CLASS (none when empty),
# regedit copies the .reg file it is given beside the record.
FAKE_WINE = r'''#!/bin/sh
log="$FAKE_LOG"
printf "%s\n" "$*" >> "$log"
if [ "$1" = reg ]; then
    if [ -n "$ISO_CLASS" ]; then printf '\r\nHKEY_CLASSES_ROOT\\.iso\r\n    (Default)    REG_SZ    %s\r\n' "$ISO_CLASS"; exit 0; fi
    echo 'ERROR: The system was unable to find the specified registry key or value.' >&2; exit 1
fi
case "$1" in *regedit*)
    unix=$(printf '%s' "$3" | sed 's|^Z:||; s|\\|/|g')
    n=$(ls "$log".reg.* 2>/dev/null | wc -l)
    cp "$unix" "$log.reg.$n";;
esac
'''


class ShellVerbs(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        base = Path(self.tmp.name)
        self.prefix = base / 'prefix'
        (self.prefix / 'drive_c/windows/syswow64').mkdir(parents=True)
        (self.prefix / 'drive_c/windows/syswow64/regedit.exe').write_bytes(b'')
        (self.prefix / 'win7-shell.json').write_text('{}')
        self.wine = base / 'wine'
        self.wine.write_text(FAKE_WINE)
        self.wine.chmod(self.wine.stat().st_mode | stat.S_IXUSR)
        self.log = base / 'log'
        os.environ['FAKE_LOG'] = str(self.log)
        os.environ['ISO_CLASS'] = ''

    def tearDown(self):
        self.tmp.cleanup()

    def regs(self):
        return [p.read_bytes().decode('utf-16') for p in sorted(self.log.parent.glob('log.reg.*'))]

    def test_install_both_views_and_files(self):
        self.assertTrue(verbs.install(self.prefix, str(self.wine)))
        calls = self.log.read_text().splitlines()
        self.assertTrue(calls[0].startswith('reg query HKCR\\.iso'))
        self.assertTrue(calls[1].startswith('regedit /S '))
        self.assertTrue(calls[2].startswith('C:\\windows\\syswow64\\regedit.exe /S '))
        regs = self.regs()
        self.assertEqual(len(regs), 2)
        text = regs[0]
        self.assertTrue(text.startswith('Windows Registry Editor Version 5.00\r\n'))
        self.assertIn('[HKEY_CLASSES_ROOT\\Directory\\Background\\shell\\LinuxTerminal\\command]', text)
        self.assertIn('--terminal \\"%V\\"', text)
        self.assertIn('--mount-iso \\"%1\\"', text)
        self.assertIn('[HKEY_CLASSES_ROOT\\.iso]\r\n@="Win4Wine.DiscImage"', text)
        # Never on folders or drives themselves: it would become their default verb.
        self.assertNotIn('[HKEY_CLASSES_ROOT\\Directory\\shell', text)
        self.assertNotIn('[HKEY_CLASSES_ROOT\\Drive\\shell', text)
        state = self.prefix / verbs.STATE
        for name in ('iso_mount.py', 'iso-disc.ico'):
            self.assertTrue((state / name).is_file(), name)
        self.assertEqual(json.loads((state / 'shell-verbs.json').read_text()), {'version': verbs.VERSION, 'lang': 'en'})
        self.assertIn('@="Open in Linux Terminal"', text)
        self.assertIn('@="&Mount"', text)

    def test_language_of_the_shell(self):
        # The verbs in the shell's language; a change of language registers them again.
        verbs.install(self.prefix, str(self.wine))
        (self.prefix / 'win7-shell.json').write_text('{"lang": "ja"}')
        self.assertTrue(verbs.install(self.prefix, str(self.wine)))
        text = self.regs()[-1]
        self.assertIn('@="Linux の端末で開く"', text)
        self.assertIn('@="マウント(&M)"', text)

    def test_second_run_does_nothing(self):
        verbs.install(self.prefix, str(self.wine))
        self.log.unlink()
        self.assertFalse(verbs.install(self.prefix, str(self.wine)))
        self.assertFalse(self.log.exists())

    def test_program_class_kept(self):
        os.environ['ISO_CLASS'] = 'PowerISO.iso'
        verbs.install(self.prefix, str(self.wine))
        text = self.regs()[0]
        self.assertNotIn('[HKEY_CLASSES_ROOT\\.iso]', text)
        self.assertIn('[HKEY_CLASSES_ROOT\\Win4Wine.DiscImage\\shell\\mount\\command]', text)

    def test_own_class_taken_again(self):
        os.environ['ISO_CLASS'] = verbs.ISO_CLASS
        verbs.install(self.prefix, str(self.wine))
        self.assertIn('[HKEY_CLASSES_ROOT\\.iso]', self.regs()[0])

    def test_remove(self):
        verbs.install(self.prefix, str(self.wine))
        verbs.remove(self.prefix, str(self.wine))
        text = self.regs()[-1]
        self.assertIn('[-HKEY_CLASSES_ROOT\\Directory\\Background\\shell\\LinuxTerminal]', text)
        self.assertIn('[-HKEY_CLASSES_ROOT\\Win4Wine.DiscImage]', text)
        self.assertFalse((self.prefix / verbs.STATE / 'shell-verbs.json').exists())

    def test_reactos_menu_handler(self):
        # ReactOS's shell32 runs no static verb on a background: linuxcols.dll's
        # handler, copied beside linux-launch.exe, gives the item there.
        (self.prefix / 'win7-shell.json').unlink()
        (self.prefix / 'reactos-shell.json').write_text('{}')
        dll = Path(self.tmp.name) / 'linuxcols.dll'
        dll.write_bytes(b'MZ stand-in')
        saved = verbs.HANDLER_FILES
        verbs.HANDLER_FILES = ((dll, 'linuxcols.dll'),)
        try:
            self.assertTrue(verbs.install(self.prefix, str(self.wine)))
            text = self.regs()[0]
            self.assertEqual((self.prefix / verbs.STATE / 'linuxcols.dll').read_bytes(), b'MZ stand-in')
            self.assertIn('[-HKEY_CLASSES_ROOT\\Directory\\Background\\shell\\LinuxTerminal]', text)
            self.assertNotIn('[HKEY_CLASSES_ROOT\\Directory\\Background\\shell\\LinuxTerminal]', text)
            for key in ('Directory', 'Drive', 'Directory\\Background'):
                self.assertIn(f'[HKEY_CLASSES_ROOT\\{key}\\shellex\\ContextMenuHandlers\\LinuxTerminal]\r\n'
                              f'@="{verbs.LINUX_TERMINAL}"', text)
            self.assertIn('@="C:\\\\xp\\\\linux-apps\\\\linuxcols.dll"', text)
            self.assertIn(f'"{verbs.LINUX_TERMINAL}"="Open in Linux Terminal"', text)
            # A newer DLL is copied again.
            self.log.unlink()
            for reg in Path(self.tmp.name).glob('log.reg.*'):
                reg.unlink()
            self.assertFalse(verbs.install(self.prefix, str(self.wine)))
            dll.write_bytes(b'MZ newer')
            self.assertTrue(verbs.install(self.prefix, str(self.wine)))
            self.assertEqual((self.prefix / verbs.STATE / 'linuxcols.dll').read_bytes(), b'MZ newer')
            verbs.remove(self.prefix, str(self.wine))
            self.assertFalse((self.prefix / verbs.STATE / 'linuxcols.dll').exists())
            self.assertIn('[-HKEY_CLASSES_ROOT\\Directory\\Background\\shellex\\ContextMenuHandlers\\LinuxTerminal]',
                          self.regs()[-1])
        finally:
            verbs.HANDLER_FILES = saved

    def test_xp_prefix_refused(self):
        (self.prefix / 'win7-shell.json').unlink()
        (self.prefix / 'xp-shell.json').write_text('{}')
        result = subprocess.run([sys.executable, str(ROOT / 'session/shell_verbs.py'), str(self.prefix),
                                 '--wine', str(self.wine)], capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(self.log.exists())


if __name__ == '__main__':
    unittest.main()
