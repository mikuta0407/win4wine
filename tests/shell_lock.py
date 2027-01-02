#!/usr/bin/env python3
"""Windows 7's and ReactOS's lock screens (greeter/shell-lock.c) without X:
the pictures of their states (--render), and what it says where it cannot lock.

    tests/shell_lock.py WIN7_ASSETS REACTOS_ASSETS   (`w4w extract-win7`'s and `w4w extract-reactos`'s output)

The pictures were compared pixel for pixel with the Python version before it
went; here each state must draw, and the states must differ where the screen
does. It runs .local/bridge/shell-lock (bridge-wm/build.sh). The logon screen's
configuration (--config) and passwd, which says whether the user has a
password, are the tests' own.

Switch User is tried on an X server of its own (Xvfb, with xdotool and
ImageMagick), where the lock screen is set up (/etc/pam.d/win4wine-lock); no
password is typed and dm-tool is not run.
"""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
import screens  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
LOCK = str(ROOT / '.local/bridge/shell-lock')
ASSETS = {}


def picture(directory, shell, state, lang='en', size='1024x768', user='tester', config=None,
            password=True):
    passwd = Path(directory) / ('P' if password else 'NP') / 'passwd'
    passwd.parent.mkdir(exist_ok=True)
    # `passwd -S NAME`: "NAME P ..." with a password, "NAME NP ..." without
    passwd.write_text(f'#!/bin/sh\necho "$2 {passwd.parent.name} 01/01/2027 0 99999 7 -1"\n')
    passwd.chmod(0o755)
    out = Path(directory) / f'{shell}-{state}-{lang}-{size}.png'
    # Without CONFIG one that is not there, not the computer's
    subprocess.run([LOCK, '--shell', shell, '--config', str(config or Path(directory) / 'none.json'), '--assets', str(ASSETS[shell]), '--lang', lang, '--render', str(out),
                    '--size', size, '--state', state, '--user', user], check=True, timeout=60,
                   env=dict(os.environ, XDG_CACHE_HOME=str(Path(directory) / 'cache'),
                            PATH=f'{passwd.parent}:{os.environ["PATH"]}'))
    data = out.read_bytes()
    assert data.startswith(b'\x89PNG'), out
    return hashlib.sha256(data).hexdigest()


class Render(unittest.TestCase):
    def test_windows7(self):
        with tempfile.TemporaryDirectory() as directory:
            pictures = {state: picture(directory, 'win7', state) for state in ('locked', 'unlock', 'wrong')}
            # Without "ctrl_alt_del" Windows 7 asks for none: "unlock" is the locked screen.
            self.assertEqual(pictures['locked'], pictures['unlock'])
            self.assertNotEqual(pictures['locked'], pictures['wrong'])
            self.assertNotEqual(picture(directory, 'win7', 'locked', size='1280x800'), pictures['locked'])
            self.assertNotEqual(picture(directory, 'win7', 'locked', user='ユーザー'), pictures['locked'])

    def test_windows7_ctrl_alt_delete(self):
        with tempfile.TemporaryDirectory() as directory:
            def draw(state, setting, **options):
                config = Path(directory) / f'{setting}.json'
                config.write_text('{"assets": "/nowhere", "ctrl_alt_del": %s}\n' % setting)
                return picture(directory, 'win7', state, config=config, **options)

            unset = picture(directory, 'win7', 'locked')
            self.assertEqual(draw('locked', 'false'), unset)
            # "Press CTRL + ALT + DELETE...", then the password field with Cancel.
            locked, unlock = draw('locked', 'true'), draw('unlock', 'true')
            self.assertEqual(len({locked, unlock, unset}), 3)
            self.assertNotEqual(draw('wrong', 'true'), unlock)
            # It says who locked the computer.
            self.assertNotEqual(draw('locked', 'true', user='other'), locked)

    def test_windows7_without_a_password(self):
        with tempfile.TemporaryDirectory() as directory:
            unset = picture(directory, 'win7', 'locked')
            # The small tile, to be chosen.
            small = picture(directory, 'win7', 'locked', password=False)
            self.assertNotEqual(small, unset)
            # PAM decides: where it refuses the empty password, the field is there.
            self.assertEqual(picture(directory, 'win7', 'wrong', password=False), unset)
            config = Path(directory) / 'true.json'
            config.write_text('{"ctrl_alt_del": true}\n')
            # After Ctrl+Alt+Delete the small tile, with Cancel for Switch User.
            opened = picture(directory, 'win7', 'unlock', password=False, config=config)
            self.assertEqual(len({opened, small, picture(directory, 'win7', 'unlock', config=config),
                                  picture(directory, 'win7', 'locked', password=False, config=config)}), 4)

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

@unittest.skipUnless(screens.TOOLS, 'no Xvfb, xdotool or ImageMagick')
@unittest.skipUnless(Path('/etc/pam.d/win4wine-lock').is_file(), 'the lock screen is not set up on this computer')
class SwitchUser(screens.Display):
    """Windows 7's "Please wait..." instead of the lock page, until a key."""

    def start(self, *options):
        bin_ = self.dir / 'bin'
        bin_.mkdir(exist_ok=True)
        for name, line in (('passwd', 'echo "$2 P 01/01/2027 0 99999 7 -1"'), ('dm-tool', 'exit 0')):
            (bin_ / name).write_text(f'#!/bin/sh\n{line}\n')
            (bin_ / name).chmod(0o755)
        env = dict(self.env, PATH=f'{bin_}:{os.environ["PATH"]}', XDG_CACHE_HOME=str(self.dir / 'cache'))
        env.pop('XDG_VTNR', None)  # no look at the computer's virtual terminals
        lock = subprocess.Popen([LOCK, '--shell', 'win7', '--assets', str(ASSETS['win7']), '--lang', 'en',
                                 '--config', str(self.dir / 'none.json'), *options], env=env, text=True,
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.addCleanup(lock.stdin.close)
        self.addCleanup(lock.stdout.close)
        self.addCleanup(self.stop, lock)
        self.assertEqual(lock.stdout.readline(), 'locked\n')
        return lock

    def picture(self):
        return screens.pixels(self.shown('now'))

    def page(self):
        """The lock page, with and without the caret."""
        found = []
        for _ in range(8):
            now = self.picture()
            if now not in found:
                found.append(now)
            time.sleep(0.15)
        return found

    def send(self, lock, word):
        lock.stdin.write(word + '\n')
        lock.stdin.flush()
        time.sleep(0.4)

    def unlock(self, lock):
        self.send(lock, 'unlock')
        self.assertEqual(lock.wait(timeout=10), 0)

    def shows_page(self, page, wanted=True):
        # Not assertIn: it would print the pictures.
        self.assertEqual(self.picture() in page, wanted, 'the lock page is' + (' not' if wanted else '') + ' shown')

    def test_switch(self):
        lock = self.start()
        time.sleep(0.5)
        page = self.page()
        self.unlock(lock)

        lock = self.start('--switch')
        self.xdo('key', 'a')  # still held from the request: nothing
        self.shows_page(page, False)
        time.sleep(1.5)
        self.xdo('key', 'a')
        self.shows_page(page)  # and the key is not in the password field
        # The same for a lock screen that is there already.
        self.send(lock, 'switch')
        self.shows_page(page, False)
        time.sleep(1.5)
        self.xdo('key', 'a')
        self.shows_page(page)
        self.unlock(lock)


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    ASSETS['win7'] = Path(sys.argv.pop(1)).resolve(strict=True)
    ASSETS['reactos'] = Path(sys.argv.pop(1)).resolve(strict=True)
    if not os.access(LOCK, os.X_OK):
        sys.exit(f'{LOCK} is not built (bridge-wm/build.sh)')
    unittest.main()
