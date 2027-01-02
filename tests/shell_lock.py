#!/usr/bin/env python3
"""Windows 7's and ReactOS's lock screens (greeter/shell-lock.c) without X:
the pictures of their states (--render), and what it says where it cannot lock.

    tests/shell_lock.py WIN7_ASSETS REACTOS_ASSETS   (`w4w extract-win7`'s and `w4w extract-reactos`'s output)

The pictures were compared pixel for pixel with the Python version before it
went; here each state must draw, and the states must differ where the screen
does. Fast User Switching is read from /etc/win4wine/greeter.json: that test
writes its own in a mount namespace (unshare -rm). It runs .local/bridge/shell-lock (bridge-wm/build.sh).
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


# In a mount namespace: /etc as it is, but with $2 as its win4wine/greeter.json. $1 is an empty folder.
OWN_CONFIG = ('mount --rbind /etc "$1" && mount -t tmpfs tmpfs /etc && ln -s "$1"/* /etc/ && '
              'rm -f /etc/win4wine && mkdir /etc/win4wine && cp "$2" /etc/win4wine/greeter.json && shift 2 && exec "$@"')


def can_unshare():
    try:
        return not subprocess.run(['unshare', '-rm', 'mount', '-t', 'tmpfs', 'tmpfs', '/mnt'],
                                  capture_output=True).returncode
    except OSError:
        return False


def picture(directory, shell, state, lang='en', size='1024x768', user='tester', config=None):
    out = Path(directory) / f'{shell}-{state}-{lang}-{size}.png'
    prefix = []
    if config is not None:
        etc, file = Path(directory) / 'etc', Path(directory) / 'greeter.json'
        etc.mkdir(exist_ok=True)
        file.write_text(config)
        prefix = ['unshare', '-rm', 'sh', '-c', OWN_CONFIG, 'sh', str(etc), str(file)]
    subprocess.run([*prefix, LOCK, '--shell', shell, '--assets', str(ASSETS[shell]), '--lang', lang, '--render', str(out),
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

    @unittest.skipUnless(can_unshare(), 'cannot make a mount namespace (unshare -rm)')
    def test_windows7_fast_user_switching(self):
        with tempfile.TemporaryDirectory() as directory:
            on, off, classic = (picture(directory, 'win7', 'locked', config=config) for config in (
                '{"fast_user_switching": true, "classic_logon": false}\n',
                '{"fast_user_switching": false, "classic_logon": false}\n',
                '{"classic_logon": true}\n'))
            # Without Fast User Switching there is no Switch User button.
            self.assertNotEqual(on, off)
            self.assertEqual(off, classic)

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
        done = subprocess.run([LOCK, '--shell', 'xp', '--assets', '/'], capture_output=True, text=True)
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
