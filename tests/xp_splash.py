#!/usr/bin/env python3
"""greeter/xp-splash.c on an X server of its own (Xvfb): the window it names,
what it shows for each word on its input, that it stays above what is mapped
after it, and what it leaves on the root window when the session ends.

    tests/xp_splash.py ASSETS

ASSETS is `w4w extract`'s output. It runs .local/bridge/xp-splash
(bridge-wm/build.sh), or $WIN4WINE_XP_SPLASH, and needs Xvfb, xprop, xwininfo,
ImageMagick's import and python3-xlib. What the screen is drawn with is
greeter/welcome.c, whose layout tests/greeter_layout.py checks against XP.
"""
import os
from pathlib import Path
import signal
import subprocess
import sys
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
import screens  # noqa: E402
from screens import pixels  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SPLASH = os.environ.get('WIN4WINE_XP_SPLASH', str(ROOT / '.local/bridge/xp-splash'))
ASSETS = None


class Splash(screens.Display):
    SIZE = (800, 600)

    def setUp(self):
        super().setUp()
        self.env['XDG_CACHE_HOME'] = str(self.dir / 'cache')

    def start(self, mode):
        process = subprocess.Popen([SPLASH, mode, '--assets', str(ASSETS)], env=self.env, stdin=subprocess.PIPE,
                                   stderr=subprocess.PIPE)
        self.addCleanup(self.stop, process)
        return process

    def window(self):
        """The id of the splash's window once it is mapped, or None."""
        tree = self.tool('xwininfo', '-root', '-children')
        for line in tree.splitlines():
            if '"win4wine-splash"' in line:
                ident = line.split()[0]
                if 'IsViewable' in self.tool('xwininfo', '-id', ident):
                    return ident
        return None

    def rendered(self, mode, word=None):
        path = self.dir / f'render-{mode}-{word}.png'
        subprocess.run([SPLASH, mode, '--assets', str(ASSETS), '--render', str(path), '--size', '%dx%d' % self.SIZE,
                        *(['--word', word] if word else [])], env=self.env, check=True)
        return path

    def test_logon(self):
        splash = self.start('logon')
        self.wait_for(self.window, 'the window')
        self.assertEqual(pixels(self.shown('logon')), pixels(self.rendered('logon')))
        # It stays above a window that is mapped after it, and one raised over it.
        from Xlib import X, display
        d = display.Display(self.display)
        other = d.screen().root.create_window(10, 10, 300, 200, 0, d.screen().root_depth, override_redirect=True,
                                              background_pixel=0xff0000)
        other.map()
        d.sync()
        time.sleep(0.5)
        self.assertEqual(pixels(self.shown('covered')), pixels(self.rendered('logon')))
        other.configure(stack_mode=X.Above)
        d.sync()
        time.sleep(0.5)
        self.assertEqual(pixels(self.shown('raised')), pixels(self.rendered('logon')))
        splash.send_signal(signal.SIGTERM)
        self.assertEqual(splash.wait(timeout=10), 0)
        # After a logon nothing of it stays: the window that was under it shows.
        time.sleep(0.3)
        self.assertNotEqual(pixels(self.shown('after')), pixels(self.rendered('logon')))
        self.assertNotIn('ESETROOT_PMAP_ID(PIXMAP)', self.tool('xprop', '-root'))
        d.close()

    def test_logon_goes_on_with_the_logon_screen(self):
        """The same picture as xp-greeter leaves: the account stays, as on XP."""
        import json
        import pwd
        entry = pwd.getpwuid(os.getuid())
        name, display = entry.pw_name, entry.pw_gecos.split(',')[0] or entry.pw_name
        pictures = [f'/var/lib/AccountsService/icons/{name}', f'{entry.pw_dir}/.face',
                    f'/var/lib/win4wine/pictures/{name}', str(ASSETS / 'pictures/beach.bmp')]
        status = subprocess.run([SPLASH, 'logoff', '--assets', str(ASSETS), '--print-string', '1682'], env=self.env,
                                capture_output=True, text=True, check=True).stdout.rstrip('\n')
        state = {'mode': 'logon', 'selected': 0, 'prompt': False, 'status': status,
                 'users': [[name, display, next(p for p in pictures if os.access(p, os.R_OK)), '']]}
        path = self.dir / 'greeter.png'
        subprocess.run([str(ROOT / '.local/bridge/welcome-render'), str(ASSETS), str(path), '%dx%d' % self.SIZE, '96',
                        json.dumps(state)], env=self.env, check=True, capture_output=True)
        self.assertEqual(pixels(self.rendered('logon')), pixels(path))

    def frames(self):
        """The compositor, bridge-wm/frames.c."""
        process = subprocess.Popen([str(ROOT / '.local/bridge/frames')], env=self.env)
        self.addCleanup(self.stop, process)
        return process

    def test_root_picture_with_the_compositor(self):
        """Where no window is, it shows the picture on the root window, and not black."""
        splash = self.start('logoff')
        self.wait_for(self.window, 'the window')
        splash.terminate()
        splash.wait(timeout=10)
        frames = self.frames()
        time.sleep(1)
        self.assertIsNone(frames.poll())
        self.tool('import', '-window', 'root', str(self.dir / 'root.png'))
        self.assertTrue(pixels(self.dir / 'root.png') == pixels(self.rendered('logoff')))

    def test_nothing_raised_over_it_shows(self):
        """With the compositor (bridge-wm/frames.c), not even until the splash has raised itself again."""
        from Xlib import X, display
        frames = self.frames()
        splash = self.start('logoff')
        self.wait_for(self.window, 'the window')
        d = display.Display(self.display)
        self.addCleanup(d.close)
        root = d.screen().root
        other = root.create_window(100, 100, 200, 200, 0, d.screen().root_depth, override_redirect=True,
                                   background_pixel=0xffffff)
        other.map()
        d.sync()
        time.sleep(0.5)
        self.assertIsNone(frames.poll())
        seen = 0
        for _ in range(200):
            other.configure(stack_mode=X.Above)
            d.sync()
            for _ in range(20):
                seen += root.get_image(150, 150, 1, 1, X.ZPixmap, 0xffffffff).data[:3] == b'\xff\xff\xff'
        self.assertEqual(seen, 0)
        # And once it is gone, that window does.
        splash.kill()
        self.wait_for(lambda: root.get_image(150, 150, 1, 1, X.ZPixmap, 0xffffffff).data[:3] == b'\xff\xff\xff',
                      'the window below')

    def test_logoff_and_its_words(self):
        splash = self.start('logoff')
        self.wait_for(self.window, 'the window')
        self.assertEqual(pixels(self.shown('logoff')), pixels(self.rendered('logoff')))
        self.assertNotEqual(pixels(self.rendered('logoff')), pixels(self.rendered('logoff', 'saving')))
        for word in ('saving', 'nonsense', 'shutdown'):
            splash.stdin.write(f'{word}\n'.encode())
            splash.stdin.flush()
            time.sleep(0.6)
            expected = self.rendered('logoff', 'saving' if word == 'nonsense' else word)
            self.assertEqual(pixels(self.shown(word)), pixels(expected), word)
        # The supervisor gone: it stays.
        splash.stdin.close()
        time.sleep(0.5)
        self.assertIsNone(splash.poll())
        splash.send_signal(signal.SIGTERM)
        self.assertEqual(splash.wait(timeout=10), 0)
        # The last line stays on the root window until the X server ends.
        time.sleep(0.3)
        self.assertEqual(pixels(self.shown('left')), pixels(self.rendered('logoff', 'shutdown')))
        properties = self.tool('xprop', '-root')
        self.assertIn('ESETROOT_PMAP_ID(PIXMAP)', properties)
        self.assertIn('_XROOTPMAP_ID(PIXMAP)', properties)

    def test_not_set_up(self):
        done = subprocess.run([SPLASH, 'logon', '--assets', str(self.dir / 'none')], env=self.env,
                              capture_output=True, text=True)
        if Path('/etc/win4wine/greeter.json').is_file():
            self.skipTest('the greeter is set up on this computer')
        self.assertEqual(done.returncode, 2)
        self.assertIn('xp-splash: missing', done.stderr)
        self.assertEqual(subprocess.run([SPLASH, 'restart'], env=self.env, capture_output=True).returncode, 2)


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    ASSETS = Path(sys.argv.pop(1)).resolve()
    if not os.access(SPLASH, os.X_OK):
        sys.exit(f'{SPLASH} is not built (bridge-wm/build.sh)')
    unittest.main()
