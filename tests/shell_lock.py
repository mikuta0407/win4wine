#!/usr/bin/env python3
"""Windows 7's and ReactOS's lock screens (greeter/shell-lock.c) without X:
the pictures of their states (--render), and what it says where it cannot lock.

    tests/shell_lock.py WIN7_ASSETS REACTOS_ASSETS   (`w4w extract-win7`'s and `w4w extract-reactos`'s output)

The pictures were compared pixel for pixel with the Python version before it
went; here each state must draw, and the states must differ where the screen
does. It runs .local/bridge/shell-lock (bridge-wm/build.sh).
"""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
LOCK = str(ROOT / '.local/bridge/shell-lock')
ASSETS = {}


def picture(directory, shell, state, lang='en', size='1024x768', user='tester'):
    out = Path(directory) / f'{shell}-{state}-{lang}-{size}.png'
    subprocess.run([LOCK, '--shell', shell, '--assets', str(ASSETS[shell]), '--lang', lang, '--render', str(out),
                    '--size', size, '--state', state, '--user', user], check=True, timeout=60,
                   env=dict(os.environ, XDG_CACHE_HOME=str(Path(directory) / 'cache')))
    data = out.read_bytes()
    assert data.startswith(b'\x89PNG'), out
    return hashlib.sha256(data).hexdigest()


class Render(unittest.TestCase):
    def test_windows7(self):
        with tempfile.TemporaryDirectory() as directory:
            pictures = {state: picture(directory, 'win7', state) for state in ('locked', 'unlock', 'wrong')}
            # Windows 7 has no Ctrl+Alt+Delete page: "unlock" is the locked screen.
            self.assertEqual(pictures['locked'], pictures['unlock'])
            self.assertNotEqual(pictures['locked'], pictures['wrong'])
            self.assertNotEqual(picture(directory, 'win7', 'locked', size='1280x800'), pictures['locked'])
            self.assertNotEqual(picture(directory, 'win7', 'locked', user='ユーザー'), pictures['locked'])

    def test_reactos(self):
        with tempfile.TemporaryDirectory() as directory:
            for lang in ('en', 'ja'):
                pictures = {state: picture(directory, 'reactos', state, lang) for state in ('locked', 'unlock', 'wrong')}
                self.assertEqual(len(set(pictures.values())), 3, lang)

    def test_without_the_files(self):
        with tempfile.TemporaryDirectory() as directory:
            for shell in ('win7', 'reactos'):
                done = subprocess.run([LOCK, '--shell', shell, '--assets', directory, '--render', f'{directory}/a.png'],
                                      capture_output=True, text=True, env=dict(os.environ, XDG_CACHE_HOME=directory))
                self.assertEqual(done.returncode, 2, shell)
                self.assertIn('shell-lock: cannot draw the lock screen: missing', done.stderr)

    def test_arguments(self):
        done = subprocess.run([LOCK, '--shell', 'vista', '--assets', '/'], capture_output=True, text=True)
        self.assertEqual(done.returncode, 2)
        self.assertIn('usage: shell-lock', done.stderr)

    @unittest.skipIf(Path('/etc/pam.d/win4wine-lock').is_file(), 'the lock screen is set up on this computer')
    def test_without_pam(self):
        with tempfile.TemporaryDirectory() as directory:
            done = subprocess.run([LOCK, '--shell', 'win7', '--assets', str(ASSETS['win7'])], capture_output=True,
                                  text=True, env=dict(os.environ, XDG_CACHE_HOME=directory))
            self.assertEqual(done.returncode, 2)
            self.assertIn('/etc/pam.d/win4wine-lock is missing', done.stderr)


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    ASSETS['win7'] = Path(sys.argv.pop(1)).resolve(strict=True)
    ASSETS['reactos'] = Path(sys.argv.pop(1)).resolve(strict=True)
    if not os.access(LOCK, os.X_OK):
        sys.exit(f'{LOCK} is not built (bridge-wm/build.sh)')
    unittest.main()
