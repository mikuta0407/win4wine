#!/usr/bin/env python3
"""greeter/xp-splash.c on an X server of its own (Xvfb): the window it names,
what it shows for each word on its input, that it stays above what is mapped
after it, and what it leaves on the root window when the session ends.

    tests/xp_splash.py ASSETS

ASSETS is extract/extract.py's output. It runs .local/bridge/xp-splash
(bridge-wm/build.sh), or $WIN4WINE_XP_SPLASH, and needs Xvfb, xprop, xwininfo,
ImageMagick's import and python3-xlib. What the screen is drawn with is
greeter/welcome.c, whose layout tests/greeter_layout.py checks against XP.
"""
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest

import cairo

ROOT = Path(__file__).resolve().parents[1]
SPLASH = os.environ.get('WIN4WINE_XP_SPLASH', str(ROOT / '.local/bridge/xp-splash'))
ASSETS = None
SIZE = (800, 600)


def pixels(path):
    surface = cairo.ImageSurface.create_from_png(str(path))
    stride, width = surface.get_stride(), surface.get_width()
    data = bytes(surface.get_data())
    # Without the unused byte, which the two writers fill differently.
    return [bytes(b for i, b in enumerate(data[y * stride:y * stride + 4 * width]) if i % 4 != 3)
            for y in range(surface.get_height())]


class Splash(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        read, write = os.pipe()
        # -noreset: as under a display manager, the server stays when its last client goes.
        self.server = subprocess.Popen(['Xvfb', '-displayfd', str(write), '-screen', '0', '%dx%dx24' % SIZE,
                                        '-nolisten', 'tcp', '-noreset'], pass_fds=[write],
                                       stderr=subprocess.DEVNULL)
        os.close(write)
        self.addCleanup(self.stop, self.server)
        self.display = ':' + os.read(read, 16).decode().strip()
        os.close(read)
        self.env = dict(os.environ, DISPLAY=self.display, XDG_CACHE_HOME=str(self.dir / 'cache'))
        self.env.pop('XAUTHORITY', None)

    @staticmethod
    def stop(process):
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)

    def start(self, mode):
        process = subprocess.Popen([SPLASH, mode, '--assets', str(ASSETS)], env=self.env, stdin=subprocess.PIPE,
                                   stderr=subprocess.PIPE)
        self.addCleanup(self.stop, process)
        return process

    def run_tool(self, *command):
        return subprocess.run(command, env=self.env, capture_output=True, text=True, timeout=30).stdout

    def window(self):
        """The id of the splash's window once it is mapped, or None."""
        tree = self.run_tool('xwininfo', '-root', '-children')
        for line in tree.splitlines():
            if '"win4wine-splash"' in line:
                ident = line.split()[0]
                if 'IsViewable' in self.run_tool('xwininfo', '-id', ident):
                    return ident
        return None

    def wait_for(self, condition, what):
        end = time.monotonic() + 20
        while not condition():
            self.assertLess(time.monotonic(), end, what)
            time.sleep(0.05)

    def shown(self, name):
        """The screen's picture, as a PNG file."""
        path = self.dir / f'{name}.png'
        subprocess.run(['import', '-window', 'root', str(path)], env=self.env, check=True, timeout=30)
        return path

    def rendered(self, mode, word=None):
        path = self.dir / f'render-{mode}-{word}.png'
        subprocess.run([SPLASH, mode, '--assets', str(ASSETS), '--render', str(path), '--size', '%dx%d' % SIZE,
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
        self.assertNotIn('ESETROOT_PMAP_ID(PIXMAP)', self.run_tool('xprop', '-root'))
        d.close()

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
        properties = self.run_tool('xprop', '-root')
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
