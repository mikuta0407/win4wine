#!/usr/bin/env python3
"""XP for all users of the computer (setup.sh --all-users): the copy that
scripts/system-install.sh makes, the options, and win4wine-wine, which leaves
each shell to the install that it belongs to. In temporary folders, without root.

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
MARKERS = {'xp': 'xp-shell.json', 'win7': 'win7-shell.json'}


class AllUsers(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.top = Path(temporary.name).resolve()
        self.checkout, self.home, self.base = self.top / 'checkout', self.top / 'home', self.top / 'opt/win4wine'
        self.base.parent.mkdir()
        local = self.checkout / '.local'
        self.put(local / 'shells/xp/xp-shell.json', json.dumps({'home': '/home/a', 'x': f'{local}/assets'}, indent=1))
        self.put(local / 'shells/xp/.staged.json', '{}')
        self.put(local / 'wine-install/bin/wine', '#!/bin/sh\necho "$0 $WINEPREFIX $*"\n', 0o755)
        for name in ('bridge/supervisor', 'bin/w4w'):
            self.put(local / name, '#!/bin/sh\n', 0o755)
        self.put(local / 'assets/a', 'a')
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

    def install(self):
        code, said = self.run_it(self.checkout / 'scripts/system-install.sh', 'en_US.UTF-8')
        self.assertEqual(code, 0, said)
        return self.base.resolve()

    def test_copy(self):
        first = self.install()
        template = self.base / '.local/shells/xp'
        self.assertFalse((template / '.staged.json').exists())
        settings = json.loads((self.base / '.local/session.json').read_text())
        self.assertEqual((settings['checkout'], settings['locale']), (str(self.checkout), 'en_US.UTF-8'))
        self.assertEqual(json.loads((template / 'xp-shell.json').read_text()), {'x': f'{self.base}/.local/assets'})
        self.assertEqual(json.loads((template / '.win4wine-system.json').read_text())['dir'], str(template))
        self.assertEqual(json.loads((self.base / '.local/session.json').read_text())['template'], str(template))
        time.sleep(1.1)  # the folder's name has the second
        self.assertNotEqual(self.install(), first)
        self.assertFalse(first.exists())

    def test_options(self):
        setup = ROOT / 'scripts/setup.sh'
        self.assertEqual(self.run_it(setup, '--shell', 'win7', '--all-users'), (2, '--all-users is for the XP shell'))

    def session(self, shell, install, prefix, written):
        """SHELL is set up from INSTALL, and its programs in PREFIX were last used at WRITTEN."""
        self.put(prefix / MARKERS[shell], '{}')
        self.put(prefix / '.win4wine/state.json', json.dumps({'active': shell}))
        os.utime(self.put(prefix / 'user.reg', ''), (written, written))
        name = 'session.json' if shell == 'xp' else f'{shell}-session.json'
        self.put(self.home / '.config/win4wine' / name, json.dumps({
            'wine': f'{install}/.local/wine-install/bin/wine', 'prefix': str(prefix), 'shell': shell,
            'locale': 'en_US.UTF-8', 'template': f'{install}/.local/shells/{shell}'}))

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
                        'win7': f'{self.checkout}/.local/wine-install/bin/wine {shared} a b'}
            for install in (self.base, self.checkout):  # /usr/local/bin's and ~/.local/bin's
                program = install / '.local/bridge/win4wine-wine'
                with self.subTest(last=last, install=install):
                    for shell, run in (('xp', ['--shell', 'xp']), ('win7', ['--shell=win7']), (last, [])):
                        code, said = self.run_it(program, *run, 'a', 'b')
                        self.assertEqual((code, said.splitlines()[-1:]), (0, [expected[shell]]), said)


if __name__ == '__main__':
    unittest.main()
