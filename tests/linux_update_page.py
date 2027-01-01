#!/usr/bin/env python3
"""The pages of "Linux Update" (session/linux-update-page.c) while PackageKit is
slow or never answers: tests/linux-update-page.c shows them, with the real
helper and the stand-in for PackageKit of tests/linux_update.py on a private
bus.

    tests/linux_update_page.py [--wine WINE]

WINE is .local/wine-install/bin/wine without it. It makes a prefix of its own
in .local and needs bridge-wm/build.sh, Xvfb, mingw-w64, dbus-daemon and
python3-gi; no Windows files and no PackageKit.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import linux_update
from linux_update import HELPER, NEVER, NORMAL, ROOT

WINE = ROOT / '.local/wine-install/bin/wine'


class Pages(linux_update.Bus):
    @classmethod
    def setUpClass(cls):
        directory = tempfile.TemporaryDirectory(prefix='linux-update-page-', dir=ROOT / '.local')
        cls.addClassCleanup(directory.cleanup)
        cls.base = Path(directory.name)
        cls.program = cls.base / 'linux-update-page-test.exe'
        subprocess.run(['x86_64-w64-mingw32-gcc', '-std=gnu11', '-O2', '-municode', f'-I{ROOT}/xp-explorer/helpers',
                        str(ROOT / 'tests/linux-update-page.c'), '-o', str(cls.program), '-lcomctl32', '-luxtheme',
                        '-lgdi32', '-lole32', '-lshell32', '-ladvapi32', '-luuid'], check=True)
        read_fd, write_fd = os.pipe()
        xvfb = subprocess.Popen(['Xvfb', '-displayfd', str(write_fd), '-screen', '0', '1024x768x24', '-nolisten', 'tcp'],
                                pass_fds=(write_fd,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        cls.addClassCleanup(xvfb.wait)
        cls.addClassCleanup(xvfb.terminate)
        os.close(write_fd)
        with os.fdopen(read_fd) as number:
            display = ':' + number.readline().strip()
        cls.env = {**os.environ, 'WINEPREFIX': str(cls.base / 'prefix'), 'WINEDEBUG': '-all', 'DISPLAY': display,
                   'LANG': 'en_US.UTF-8', 'LC_ALL': 'en_US.UTF-8',
                   'WINEDLLOVERRIDES': 'mscoree,mshtml=;winemenubuilder.exe=d'}
        for option in ('-w', '-k'):     # run in the reverse order
            cls.addClassCleanup(subprocess.run, [WINE.with_name('wineserver'), option], env=cls.env)
        subprocess.run([WINE, 'wineboot', '-i'], env=cls.env, check=True, timeout=300, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)

    def show(self, what, seconds=60):
        """Run the program; the page's texts at the end."""
        helper = self.base / 'linux-update'
        helper.write_text(f'#!/bin/sh\necho seconds={seconds} >> "$1"\n'
                          f'DBUS_SYSTEM_BUS_ADDRESS="{self.address}" exec "{HELPER}" "$1"\n')
        helper.chmod(0o755)
        done = subprocess.run([WINE, self.program, what], env=self.env, timeout=60, stdout=subprocess.PIPE, text=True,
                              stderr=subprocess.DEVNULL)
        self.assertEqual(done.returncode, 0, done.stdout)
        return dict(line.split('=', 1) for line in done.stdout.splitlines() if '=' in line)

    def slow(self):
        service = self.packagekit()
        service.single = [(NORMAL, 'zlib;1.3-2;x86_64;Solus', '')]
        service.delays = {'GetUpdates Finished': 2, 'RefreshCache Finished': 2}
        return service

    def test_click(self):
        """A check that is wanted while the list is read comes after it, once."""
        service = self.slow()
        self.assertEqual(self.show('click')['head'], '1 update is available')
        self.assertEqual(service.calls, ['GetUpdates', 'RefreshCache', 'GetUpdates'])

    def test_click_while_checking(self):
        service = self.slow()
        self.show('check')
        self.assertEqual(service.calls, ['GetUpdates', 'RefreshCache', 'GetUpdates'])

    def test_close(self):
        service = self.slow()
        self.assertEqual(self.show('close')['head'], '1 update is available')
        self.assertEqual(service.calls, ['GetUpdates', 'RefreshCache', 'GetUpdates'])

    def test_never_answers(self):
        for what in ('CreateTransaction', 'GetUpdates', 'GetUpdates Finished'):
            with self.subTest(what):
                service = self.packagekit()
                service.delays[what] = NEVER
                self.assertEqual(self.show('error', 3),
                                 {'head': 'Could not check for updates', 'why': 'PackageKit took too long'})
                service.release()


if __name__ == '__main__':
    if '--wine' in sys.argv:
        i = sys.argv.index('--wine')
        WINE = Path(sys.argv[i + 1]).resolve()
        del sys.argv[i:i + 2]
    unittest.main()
