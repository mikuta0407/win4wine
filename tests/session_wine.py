#!/usr/bin/env python3
"""win4wine-wine (session/wine.c) started from a terminal of the session whose
PATH has another "wine" first, as Solus's profile leaves it: it runs the
session's Wine, with the environment unchanged.

    tests/session_wine.py

It runs .local/bridge/win4wine-wine (bridge-wm/build.sh), or
$WIN4WINE_WINE_WRAPPER, with stand-ins for both Wines. No Wine, no root.
"""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
WRAPPER = os.environ.get('WIN4WINE_WINE_WRAPPER', str(ROOT / '.local/bridge/win4wine-wine'))
# WIN4WINE_SHELL in the session, its configuration, and the marker in its prefix.
SHELLS = {'xp': (None, 'session.json', 'xp-shell.json'),
          'reactos': ('reactos', 'reactos-session.json', 'reactos-shell.json'),
          'win7': ('win7', 'win7-session.json', 'win7-shell.json'),
          'win2k': ('win2k', 'win2k-session.json', 'win2k-shell.json')}


class SessionWine(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.top = Path(directory.name).resolve()
        for name in ('session', 'other'):
            wine = self.top / name / 'bin/wine'
            wine.parent.mkdir(parents=True)
            wine.write_text(f'#!/bin/sh\nprintf "%s\\n" {name} "$@"\nexec /usr/bin/env -0 >"{self.top}/environment"\n')
            wine.chmod(0o755)
        self.prefix = self.top / 'prefix'
        self.prefix.mkdir()
        (self.top / 'config/win4wine').mkdir(parents=True)

    def set_up(self, key):
        """The shell KEY set up, and the environment of a terminal in its session."""
        name, config, marker = SHELLS[key]
        (self.prefix / marker).write_text('{}')
        (self.top / 'config/win4wine' / config).write_text(json.dumps(
            {'shell': key, 'wine': str(self.top / 'session/bin/wine'), 'prefix': str(self.prefix)}))
        env = {'HOME': str(self.top), 'XDG_CONFIG_HOME': str(self.top / 'config'), 'LANG': 'C.UTF-8',
               'PATH': f'{self.top}/other/bin:/usr/bin:/bin', 'WINEPREFIX': str(self.prefix),
               'WIN4WINE_EXTERNAL_SHELL': '1', 'WINEDLLOVERRIDES': 'explorer=b', 'WIN4WINE_WINDOW_SNAP': '1'}
        if name:
            env['WIN4WINE_SHELL'] = name
        return env

    def run_wrapper(self, env, *arguments):
        """The lines of the Wine that ran: which one, and its arguments."""
        done = subprocess.run([WRAPPER, *arguments], env=env, capture_output=True, text=True, timeout=30)
        self.assertEqual(done.returncode, 0, done.stderr)
        return done.stdout.splitlines()

    def environment(self):
        """Its environment, without what the stand-in's sh adds."""
        text = (self.top / 'environment').read_text()
        values = dict(line.split('=', 1) for line in text.split('\0') if line)
        return {key: value for key, value in values.items() if key not in ('PWD', 'OLDPWD', 'SHLVL', '_')}

    def test_session(self):
        for key in SHELLS:
            with self.subTest(shell=key):
                env = self.set_up(key)
                self.assertEqual(self.run_wrapper(env, 'a b.exe', '/x'), ['session', 'a b.exe', '/x'])
                self.assertEqual(self.environment(), env)

    def test_shell_option(self):
        env = self.set_up('win7')
        self.assertEqual(self.run_wrapper(env, '--shell', 'win7', 'a.exe'), ['session', 'a.exe'])
        self.assertEqual(self.environment()['PATH'], f'{self.top}/session/bin:{env["PATH"]}')

    def test_path_otherwise(self):
        """"wine" from PATH, as before, in a prefix of the user's own and without a configuration."""
        env = self.set_up('win7')
        own = self.top / 'own'
        own.mkdir()
        self.assertEqual(self.run_wrapper(dict(env, WINEPREFIX=str(own)), 'a.exe'), ['other', 'a.exe'])
        (self.top / 'config/win4wine/win7-session.json').unlink()
        self.assertEqual(self.run_wrapper(env, 'a.exe'), ['other', 'a.exe'])


if __name__ == '__main__':
    unittest.main()
