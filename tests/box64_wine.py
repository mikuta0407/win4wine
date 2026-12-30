#!/usr/bin/env python3
"""Check scripts/box64-wine.sh with a stand-in Wine and Box64: the session's
and the prefix tools' lookups (wineserver beside wine, Wine's lib/ and share/
beside its bin/) find the wrappers, and the wrappers run Wine's programs
through box64 with WINELOADER, WINESERVER and BOX64_LD_LIBRARY_PATH; and
win4wine-wine (session/wine.c, .local/bridge/win4wine-wine) runs the wrapper
with its bin/ first in PATH. scripts/box64-libs.sh refuses a wrong download, and
scripts/setup.sh stops at once on ARM64 without a Box64 that is new enough."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / 'scripts/box64-wine.sh'
LIBS = ROOT / 'scripts/box64-libs.sh'
SETUP = ROOT / 'scripts/setup.sh'
WINE = ROOT / '.local/bridge/win4wine-wine'


def executable(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    path.chmod(0o755)


class Box64WineTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        root = Path(self.temp.name)
        self.install, self.libs, self.out = root / 'wine-install', root / 'x86_64-linux-gnu', root / 'box64-wine'
        for name in ('wine', 'wineserver'):
            # Wine's x86-64 programs, which the stand-in box64 runs as scripts.
            executable(self.install / 'bin' / name,
                       f'#!/bin/sh\necho "{name} $BOX64_RAN|$WINELOADER|$WINESERVER|$BOX64_LD_LIBRARY_PATH|$*"\n'
                       'echo "PATH=$PATH" >&2\n')
        for arch in ('i386-windows', 'x86_64-windows'):
            dll = self.install / 'lib/wine' / arch / 'win4wine-controls.dll'
            dll.parent.mkdir(parents=True)
            dll.write_text('')
        (self.install / 'share/wine').mkdir(parents=True)
        (self.install / 'share/wine/wine.inf').write_text('')
        (self.install / 'win4wine-patches').write_text('digest\n')
        self.libs.mkdir()
        self.box64 = root / 'box64/box64'
        executable(self.box64, '#!/bin/sh\nexport BOX64_RAN=yes\nexec "$@"\n')

    def tearDown(self):
        self.temp.cleanup()

    def run_script(self, *arguments, check=True):
        return subprocess.run([str(SCRIPT), *map(str, arguments)], capture_output=True, text=True, check=check)

    def test_wrappers(self):
        output = self.run_script(self.install, self.out, '--libs', self.libs, '--box64', self.box64).stdout
        self.assertIn('wine yes|', output)
        wine = self.out / 'bin/wine'
        # Files, not links: Path.resolve() in the session must stay on them.
        self.assertFalse(wine.is_symlink())
        self.assertEqual(wine.resolve(), wine)
        self.assertEqual(wine.resolve().with_name('wineserver'), self.out / 'bin/wineserver')
        # `w4w create`, `stage`, `reactos` and `win7`: Wine's lib/ and share/ beside bin/.
        self.assertTrue((wine.parent.parent / 'lib/wine/x86_64-windows/win4wine-controls.dll').is_file())
        self.assertTrue((wine.parent.parent / 'share/wine/wine.inf').is_file())
        # scripts/setup.sh --wine-install compares the patches the Wine was built with.
        self.assertEqual((self.out / 'win4wine-patches').read_text(), 'digest\n')
        for name in ('wine', 'wineserver'):
            line = subprocess.run([str(self.out / 'bin' / name), 'a b', 'c'], capture_output=True, text=True,
                                  env=dict(os.environ, BOX64_LD_LIBRARY_PATH='/extra'), check=True).stdout
            self.assertEqual(line.strip(), f'{name} yes|{self.out}/bin/wine|{self.out}/bin/wineserver|'
                                           f'{self.libs}:/extra|a b c')

    def test_session_environment(self):
        if not os.access(WINE, os.X_OK):
            self.skipTest(f'{WINE} is not built (bridge-wm/build.sh)')
        self.run_script(self.install, self.out, '--box64', self.box64)
        prefix = Path(self.temp.name) / 'prefix'
        prefix.mkdir()
        (prefix / 'xp-shell.json').write_text('{}')
        config = Path(self.temp.name) / 'config'
        (config / 'win4wine').mkdir(parents=True)
        (config / 'win4wine/session.json').write_text(json.dumps({'wine': str(self.out / 'bin/wine'),
                                                                  'prefix': str(prefix)}))
        env = {k: v for k, v in os.environ.items() if k not in ('WINEPREFIX', 'WIN4WINE_EXTERNAL_SHELL')}
        done = subprocess.run([str(WINE), 'a', 'b'], capture_output=True, text=True, check=True,
                              env=dict(env, PATH='/usr/bin:/bin', XDG_CONFIG_HOME=str(config)))
        self.assertTrue(done.stdout.startswith('wine yes|'), done.stdout)
        self.assertTrue(done.stdout.strip().endswith('|a b'), done.stdout)
        path = next(line for line in done.stderr.splitlines() if line.startswith('PATH='))
        self.assertEqual(path[len('PATH='):].split(os.pathsep)[0], str(self.out / 'bin'))

    def test_refusals(self):
        self.out.mkdir()
        self.assertNotEqual(self.run_script(self.install, self.out, '--box64', self.box64, check=False).returncode, 0)
        self.assertNotEqual(self.run_script(self.libs, self.out / 'x', '--box64', self.box64,
                                            check=False).returncode, 0)

    def test_libraries_wrong_download(self):
        commands = Path(self.temp.name) / 'commands'
        # The last argument but one is -o's file.
        executable(commands / 'curl', '#!/bin/bash\necho wrong > "${@: -2:1}"\n')
        out = Path(self.temp.name) / 'libs'
        done = subprocess.run([str(LIBS), str(out)], capture_output=True, text=True,
                              env=dict(os.environ, PATH=f'{commands}:{os.environ["PATH"]}'))
        self.assertNotEqual(done.returncode, 0)
        self.assertIn('is not the expected file', done.stderr)
        self.assertEqual(list(out.iterdir()), [])

    def setup_on_arm64(self, box64):
        commands = Path(self.temp.name) / 'commands'
        executable(commands / 'uname', '#!/bin/sh\necho aarch64\n')
        # Reached only if setup.sh goes on: it must not change this machine.
        executable(commands / 'sudo', '#!/bin/sh\necho "sudo was run" >&2\nexit 1\n')
        executable(commands / 'box64', f'#!/bin/sh\n{box64}\n')
        return subprocess.run([str(SETUP), '--shell', 'reactos', '--lang', 'en'], capture_output=True, text=True,
                              env=dict(os.environ, PATH=f'{commands}:{os.environ["PATH"]}'))

    @unittest.skipIf(os.geteuid() == 0, 'setup.sh does not run as root')
    def test_setup_old_box64(self):
        for line in ('[BOX64] Box64 with Dynarec v0.3.4 nogit built on Apr 24 2025 09:54:47',
                     'Box64 arm64 v0.2.8 2f130fa with Dynarec built on Dec 28 2026 21:52:53'):
            done = self.setup_on_arm64(f'echo "{line}"')
            self.assertEqual(done.returncode, 1, done.stderr)
            self.assertIn('cannot run this Wine', done.stderr)
            self.assertNotIn('=== Packages', done.stdout)
            self.assertNotIn('sudo was run', done.stderr)


if __name__ == '__main__':
    unittest.main()
