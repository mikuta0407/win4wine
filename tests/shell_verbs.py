#!/usr/bin/env python3
"""shell-verbs (session/shell-verbs.c) with a stand-in for wine, a made-up prefix
and made-up files to install. No Wine. Build first: bridge-wm/build.sh.

    tests/shell_verbs.py
"""
import json
import os
from pathlib import Path
import stat
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SHELL_VERBS = ROOT / '.local/bridge/shell-verbs'
VERSION = 8
STATE = 'drive_c/xp/linux-apps'
ISO_CLASS = 'Win4Wine.DiscImage'
LINUX_RUN = '{3BD1F6A4-52C7-4E0B-8D5E-961A7C40E2B8}'
LINUX_SCROLL = '{7C2E5B90-1D4A-4F63-B807-5AE931C64D72}'
LINUX_TERMINAL = '{8524E83F-A4B4-4B25-8120-520029CC6172}'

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
        # What .local/bridge would have.
        self.bridge = base / 'bridge'
        self.bridge.mkdir()
        (self.bridge / 'iso-mount').write_bytes(b'\x7fELF stand-in')
        (self.bridge / 'iso-mount').chmod(0o755)
        (self.bridge / 'iso-disc.ico').write_bytes(b'icon')
        (self.bridge / 'linuxcols.dll').write_bytes(b'MZ stand-in')
        (self.bridge / 'linuxrun.dll').write_bytes(b'MZ 32')
        (self.bridge / 'linuxrun64.dll').write_bytes(b'MZ 64')
        (self.bridge / 'linuxscroll.dll').write_bytes(b'MZ scroll 32')
        (self.bridge / 'linuxscroll64.dll').write_bytes(b'MZ scroll 64')
        os.environ['FAKE_LOG'] = str(self.log)
        os.environ['ISO_CLASS'] = ''
        os.environ['WIN4WINE_BRIDGE'] = str(self.bridge)

    def tearDown(self):
        self.tmp.cleanup()

    def run_verbs(self, *args):
        return subprocess.run([str(SHELL_VERBS), str(self.prefix), '--wine', str(self.wine), *args],
                              capture_output=True, text=True)

    def install(self):
        """Whether it registered the verbs."""
        result = self.run_verbs()
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout == 'shell-verbs: registered\n'

    def remove(self):
        result = self.run_verbs('--remove')
        self.assertEqual((result.returncode, result.stdout), (0, 'shell-verbs: removed\n'), result.stderr)

    def regs(self):
        return [p.read_bytes().decode('utf-16') for p in sorted(self.log.parent.glob('log.reg.*'))]

    def test_install_both_views_and_files(self):
        old = self.prefix / STATE / 'iso_mount.py'
        old.parent.mkdir(parents=True)
        old.write_text('# version 3\n')
        self.assertTrue(self.install())
        calls = self.log.read_text().splitlines()
        self.assertTrue(calls[0].startswith('reg query HKCR\\.iso'))
        self.assertTrue(calls[1].startswith('reg query HKCR\\.desktop'))
        self.assertTrue(calls[2].startswith('regedit /S '))
        self.assertTrue(calls[3].startswith('C:\\windows\\syswow64\\regedit.exe /S '))
        regs = self.regs()
        self.assertEqual(len(regs), 3)
        text = regs[0]
        # The Run dialog's hook, in the view of Windows 7's 64-bit explorer only.
        self.assertEqual(len(calls), 5)
        self.assertTrue(calls[4].startswith('regedit /S '))
        self.assertIn(f'[HKEY_CLASSES_ROOT\\CLSID\\{LINUX_RUN}\\InprocServer32]\r\n'
                      '@="C:\\\\xp\\\\linux-apps\\\\linuxrun64.dll"', regs[2])
        self.assertIn('"EnableShellExecuteHooks"=dword:00000001', regs[2])
        self.assertEqual((self.prefix / STATE / 'linuxrun64.dll').read_bytes(), b'MZ 64')
        self.assertFalse((self.prefix / STATE / 'linuxrun.dll').exists())
        # Mouse Properties' Scrolling page, in the same view: main.cpl is 64-bit too.
        self.assertIn(f'[HKEY_CLASSES_ROOT\\CLSID\\{LINUX_SCROLL}\\InprocServer32]\r\n'
                      '@="C:\\\\xp\\\\linux-apps\\\\linuxscroll64.dll"', regs[2])
        self.assertIn(f'\\Controls Folder\\Mouse\\shellex\\PropertySheetHandlers\\Win4WineScroll]\r\n@="{LINUX_SCROLL}"',
                      regs[2])
        self.assertEqual((self.prefix / STATE / 'linuxscroll64.dll').read_bytes(), b'MZ scroll 64')
        self.assertFalse((self.prefix / STATE / 'linuxscroll.dll').exists())
        self.assertTrue(text.startswith('Windows Registry Editor Version 5.00\r\n'))
        self.assertIn('[HKEY_CLASSES_ROOT\\Directory\\Background\\shell\\LinuxTerminal\\command]', text)
        self.assertIn('--terminal \\"%V\\"', text)
        self.assertIn('--mount-iso \\"%1\\"', text)
        self.assertIn('[HKEY_CLASSES_ROOT\\.iso]\r\n@="Win4Wine.DiscImage"', text)
        self.assertIn('--desktop \\"%1\\"', text)
        self.assertIn('[HKEY_CLASSES_ROOT\\.desktop]\r\n@="Win4Wine.DesktopEntry"', text)
        # Never on folders or drives themselves: it would become their default verb.
        self.assertNotIn('[HKEY_CLASSES_ROOT\\Directory\\shell', text)
        self.assertNotIn('[HKEY_CLASSES_ROOT\\Drive\\shell', text)
        state = self.prefix / STATE
        for name in ('iso-mount', 'iso-disc.ico'):
            self.assertEqual((state / name).read_bytes(), (self.bridge / name).read_bytes(), name)
        # The helper stays a program; what version 3 put there goes.
        self.assertTrue(os.access(state / 'iso-mount', os.X_OK))
        self.assertFalse(old.exists())
        self.assertFalse((state / 'linuxcols.dll').exists())
        self.assertEqual(json.loads((state / 'shell-verbs.json').read_text()), {'version': VERSION, 'lang': 'en'})
        self.assertIn('@="Open in Linux Terminal"', text)
        self.assertIn('@="&Mount"', text)

    def test_language_of_the_shell(self):
        # The verbs in the shell's language; a change of language registers them again.
        self.install()
        (self.prefix / 'win7-shell.json').write_text('{"lang": "ja"}')
        self.assertTrue(self.install())
        text = self.regs()[-3]
        self.assertIn('@="Linux の端末で開く"', text)
        self.assertIn('@="マウント(&M)"', text)

    def test_second_run_does_nothing(self):
        self.install()
        self.log.unlink()
        self.assertFalse(self.install())
        self.assertFalse(self.log.exists())
        # A newer helper is installed again.
        (self.bridge / 'iso-mount').write_bytes(b'\x7fELF newer')
        self.assertTrue(self.install())
        self.assertEqual((self.prefix / STATE / 'iso-mount').read_bytes(), b'\x7fELF newer')

    def test_program_class_kept(self):
        os.environ['ISO_CLASS'] = 'PowerISO.iso'
        self.install()
        text = self.regs()[0]
        self.assertNotIn('[HKEY_CLASSES_ROOT\\.iso]', text)
        self.assertIn('[HKEY_CLASSES_ROOT\\Win4Wine.DiscImage\\shell\\mount\\command]', text)

    def test_key_without_a_class(self):
        # reg.exe says so in the user's language.
        for text in ('(value not set)', '(値の設定なし)'):
            os.environ['ISO_CLASS'] = text
            (self.prefix / STATE / 'shell-verbs.json').unlink(missing_ok=True)
            self.install()
            self.assertIn('[HKEY_CLASSES_ROOT\\.iso]', self.regs()[-3], text)

    def test_own_class_taken_again(self):
        os.environ['ISO_CLASS'] = ISO_CLASS
        self.install()
        self.assertIn('[HKEY_CLASSES_ROOT\\.iso]', self.regs()[0])

    def test_remove(self):
        self.install()
        self.remove()
        text = self.regs()[-1]
        self.assertIn('[-HKEY_CLASSES_ROOT\\Directory\\Background\\shell\\LinuxTerminal]', text)
        self.assertIn('[-HKEY_CLASSES_ROOT\\Win4Wine.DiscImage]', text)
        self.assertIn('[-HKEY_CLASSES_ROOT\\Win4Wine.DesktopEntry]', text)
        self.assertIn(f'[-HKEY_CLASSES_ROOT\\CLSID\\{LINUX_RUN}]', text)
        self.assertIn(f'"{LINUX_RUN}"=-', text)
        self.assertIn(f'[-HKEY_CLASSES_ROOT\\CLSID\\{LINUX_SCROLL}]', text)
        self.assertIn('\\PropertySheetHandlers\\Win4WineScroll]', text)
        for name in ('shell-verbs.json', 'iso-mount', 'iso-disc.ico', 'linuxrun64.dll', 'linuxscroll64.dll'):
            self.assertFalse((self.prefix / STATE / name).exists(), name)

    def test_reactos_menu_handler(self):
        # ReactOS's shell32 runs no static verb on a background: linuxcols.dll's
        # handler, copied beside linux-launch.exe, gives the item there.
        (self.prefix / 'win7-shell.json').unlink()
        (self.prefix / 'reactos-shell.json').write_text('{}')
        self.assertTrue(self.install())
        text = self.regs()[0]
        self.assertEqual((self.prefix / STATE / 'linuxcols.dll').read_bytes(), b'MZ stand-in')
        # The Run dialog's hook, in the 32-bit view only.
        self.assertTrue(self.log.read_text().splitlines()[-1].startswith('C:\\windows\\syswow64\\regedit.exe /S '))
        self.assertIn('linuxrun.dll"', self.regs()[-1])
        self.assertNotIn('EnableShellExecuteHooks', self.regs()[-1])
        self.assertEqual((self.prefix / STATE / 'linuxrun.dll').read_bytes(), b'MZ 32')
        self.assertIn('linuxscroll.dll"', self.regs()[-1])
        self.assertEqual((self.prefix / STATE / 'linuxscroll.dll').read_bytes(), b'MZ scroll 32')
        self.assertIn('[-HKEY_CLASSES_ROOT\\Directory\\Background\\shell\\LinuxTerminal]', text)
        self.assertNotIn('[HKEY_CLASSES_ROOT\\Directory\\Background\\shell\\LinuxTerminal]', text)
        for key in ('Directory', 'Drive', 'Directory\\Background'):
            self.assertIn(f'[HKEY_CLASSES_ROOT\\{key}\\shellex\\ContextMenuHandlers\\LinuxTerminal]\r\n'
                          f'@="{LINUX_TERMINAL}"', text)
        self.assertIn('@="C:\\\\xp\\\\linux-apps\\\\linuxcols.dll"', text)
        self.assertIn(f'"{LINUX_TERMINAL}"="Open in Linux Terminal"', text)
        # A newer DLL is copied again.
        self.log.unlink()
        for reg in Path(self.tmp.name).glob('log.reg.*'):
            reg.unlink()
        self.assertFalse(self.install())
        (self.bridge / 'linuxcols.dll').write_bytes(b'MZ newer')
        self.assertTrue(self.install())
        self.assertEqual((self.prefix / STATE / 'linuxcols.dll').read_bytes(), b'MZ newer')
        self.remove()
        self.assertFalse((self.prefix / STATE / 'linuxcols.dll').exists())
        self.assertIn('[-HKEY_CLASSES_ROOT\\Directory\\Background\\shellex\\ContextMenuHandlers\\LinuxTerminal]',
                      self.regs()[-1])

    def test_xp_prefix_refused(self):
        (self.prefix / 'win7-shell.json').unlink()
        (self.prefix / 'xp-shell.json').write_text('{}')
        result = self.run_verbs()
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(self.log.exists())


if __name__ == '__main__':
    unittest.main()
