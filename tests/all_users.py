#!/usr/bin/env python3
"""The shells for all users of the computer (setup.sh --all-users): the copy that
scripts/system-install.sh makes, and win4wine-wine, which leaves each shell to
the install that it belongs to. In temporary folders, without root.

    tests/all_users.py   (after bridge-wm/build.sh)"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = ROOT / '.local/bridge/win4wine-wine'
MARKERS = {'xp': 'xp-shell.json', 'win7': 'win7-shell.json', 'win2k': 'win2k-shell.json'}
CONFIGS = {'xp': 'session.json', 'win7': 'win7-session.json', 'win2k': 'win2k-session.json'}
LOCALES = {'xp': 'en_US.UTF-8', 'win2k': 'ja_JP.UTF-8'}
ASSETS = {'xp': 'assets', 'win2k': 'assets-win2k'}


class AllUsers(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.top = Path(temporary.name).resolve()
        self.checkout, self.home, self.base = self.top / 'checkout', self.top / 'home', self.top / 'opt/win4wine'
        self.base.parent.mkdir()
        local = self.checkout / '.local'
        for shell in LOCALES:
            marker = {'home': '/home/a', 'x': f'{local}/{ASSETS[shell]}'}
            self.put(local / f'shells/{shell}' / MARKERS[shell], json.dumps(marker, indent=1))
            self.put(local / f'shells/{shell}/.staged.json', '{}')
            self.put(local / ASSETS[shell] / 'a', shell)
        self.put(local / 'wine-install/bin/wine', '#!/bin/sh\necho "$0 $WINEPREFIX $*${WIN4WINE_SHELL:+ as $WIN4WINE_SHELL}"\n', 0o755)
        for name in ('bridge/supervisor', 'bin/w4w'):
            self.put(local / name, '#!/bin/sh\n', 0o755)
        self.put(self.checkout / 'scripts/system-install.sh', (ROOT / 'scripts/system-install.sh').read_text(), 0o755)
        self.env = {'HOME': str(self.home), 'PATH': os.environ['PATH'], 'LANG': 'C.UTF-8',
                    'WIN4WINE_SYSTEM_BASE': str(self.base)}

    def put(self, path, text, mode=0o644):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        path.chmod(mode)
        return path

    def run_it(self, *command):
        done = subprocess.run(list(map(str, command)), env=self.env, stdin=subprocess.DEVNULL, capture_output=True,
                              text=True, timeout=60)
        return done.returncode, (done.stdout + done.stderr).strip()

    def system_install(self, *shells):
        return self.run_it(self.checkout / 'scripts/system-install.sh', *shells)

    def install(self):
        code, said = self.system_install(*(f'{shell}={locale}' for shell, locale in LOCALES.items()))
        self.assertEqual(code, 0, said)
        return self.base.resolve()

    def test_copy(self):
        first = self.install()
        for shell, locale in LOCALES.items():
            with self.subTest(shell=shell):
                template = self.base / '.local/shells' / shell
                self.assertFalse((template / '.staged.json').exists())
                settings = json.loads((self.base / '.local' / CONFIGS[shell]).read_text())
                self.assertEqual([settings[key] for key in ('shell', 'locale', 'template', 'checkout')],
                                 [shell, locale, str(template), str(self.checkout)])
                self.assertEqual((self.base / '.local' / ASSETS[shell] / 'a').read_text(), shell)
                self.assertEqual(json.loads((template / MARKERS[shell]).read_text()),
                                 {'x': f'{self.base}/.local/{ASSETS[shell]}'})
                self.assertEqual(json.loads((template / '.win4wine-system.json').read_text())['dir'], str(template))
        time.sleep(1.1)  # the folder's name has the second
        self.assertNotEqual(self.install(), first)
        self.assertFalse(first.exists())

    def test_not_set_up(self):
        for shell in ('nope', 'win7'):
            with self.subTest(shell=shell):
                code, said = self.system_install('xp=en_US.UTF-8', f'{shell}=en_US.UTF-8')
                self.assertEqual((code, said), (1, f'Run scripts/setup.sh --shell {shell} first'))
                self.assertFalse(self.base.exists())

    def session(self, shell, install, prefix, written):
        """SHELL is set up from INSTALL, and its programs in PREFIX were last used at WRITTEN."""
        self.put(prefix / MARKERS[shell], '{}')
        self.put(prefix / '.win4wine/state.json', json.dumps({'active': shell}))
        os.utime(self.put(prefix / 'user.reg', ''), (written, written))
        self.put(self.home / '.config/win4wine' / CONFIGS[shell], json.dumps({
            'wine': f'{install}/.local/wine-install/bin/wine', 'prefix': str(prefix), 'shell': shell,
            'locale': 'en_US.UTF-8', 'template': f'{install}/.local/shells/{shell}'}))

    @unittest.skipUnless(PROGRAM.exists(), 'needs bridge-wm/build.sh')
    def test_wine_shared(self):
        """Two shells for all users, in the user's one prefix: the one whose part is there counts."""
        shutil.copy2(PROGRAM, self.checkout / '.local/bridge/win4wine-wine')
        new = self.install()
        mine = self.home / '.local/share/win4wine/prefix'
        for shell in LOCALES:
            self.session(shell, self.base, mine, time.time())
        for active in LOCALES:
            self.put(mine / '.win4wine/state.json', json.dumps({'active': active}))
            for install in (self.base, self.checkout):
                with self.subTest(active=active, install=install):
                    code, said = self.run_it(install / '.local/bridge/win4wine-wine', 'a')
                    suffix = '' if active == 'xp' else f' as {active}'
                    self.assertEqual((code, said.splitlines()[-1:]),
                                     (0, [f'{new}/.local/wine-install/bin/wine {mine} a{suffix}']), said)

    @unittest.skipUnless(PROGRAM.exists(), 'needs bridge-wm/build.sh')
    def test_wine(self):
        shutil.copy2(PROGRAM, self.checkout / '.local/bridge/win4wine-wine')
        new = self.install()
        mine, shared = self.home / '.local/share/win4wine/prefix', self.checkout / '.local/shared'
        now = time.time()
        for last, before in (('xp', 'win7'), ('win7', 'xp')):
            self.session('xp', self.base, mine, now - (last != 'xp') * 60)
            self.session('win7', self.checkout, shared, now - (last != 'win7') * 60)
            expected = {'xp': f'{new}/.local/wine-install/bin/wine {mine} a b',
                        'win7': f'{self.checkout}/.local/wine-install/bin/wine {shared} a b as win7'}
            for install in (self.base, self.checkout):  # /usr/local/bin's and ~/.local/bin's
                program = install / '.local/bridge/win4wine-wine'
                with self.subTest(last=last, install=install):
                    for shell, run in (('xp', ['--shell', 'xp']), ('win7', ['--shell=win7']), (last, [])):
                        code, said = self.run_it(program, *run, 'a', 'b')
                        self.assertEqual((code, said.splitlines()[-1:]), (0, [expected[shell]]), said)


if __name__ == '__main__':
    unittest.main()
