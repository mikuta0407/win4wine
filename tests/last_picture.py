#!/usr/bin/env python3
"""greeter/last-picture.c on the logon screen's X server: it goes on moving the strip of the session's
last picture, whichever shell's that was, in step with the other programs' clock. And it removes the
running session's shutdown screen (session/setup-root.c) when that session ends.

  python3 tests/last_picture.py

Needs Xvfb, python-xlib and user namespaces (it has a /run of its own); no Windows files."""
import os
import pathlib
import random
import struct
import subprocess
import sys
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
PROGRAM = ROOT / '.local/bridge/last-picture'
PLACE = pathlib.Path('/run/win4wine-last-picture.strip')
X, Y, W, H = 30, 40, 203, 5
FRAMES, FRAME_MS, GREY = W // 5, 20, 0x808080


def frame_now():
    return int(time.monotonic() * 1000) // FRAME_MS


class Running(unittest.TestCase):
    """/run/win4wine-shutdown-SHELL.png: the shutdown screen of the session that runs, after a switch of shells."""
    FILE = pathlib.Path('/run/win4wine-shutdown-xp.png')

    def run_it(self, *arguments, **changes):
        self.FILE.write_bytes(b'')
        env = {name: value for name, value in os.environ.items() if name not in ('DISPLAY', 'MAINPID')}
        subprocess.run([PROGRAM, *arguments], env=dict(env, **changes), check=True, timeout=10)
        return self.FILE.exists()

    def test_removed_with_the_session(self):
        self.addCleanup(self.FILE.unlink, missing_ok=True)
        # A session starts; a Wayland session ends.
        self.assertFalse(self.run_it('--session'))
        self.assertFalse(self.run_it())
        # LightDM's session-cleanup-script after a wrong password: no session started on this display.
        self.assertTrue(self.run_it(DISPLAY=':99'))


class Strip(unittest.TestCase):
    def setUp(self):
        from Xlib import display
        out, end = os.pipe()
        self.server = subprocess.Popen(['Xvfb', '-displayfd', str(end), '-screen', '0', '320x200x24',
                                        '-nolisten', 'tcp', '-noreset'],
                                       pass_fds=[end], stderr=subprocess.DEVNULL)
        self.addCleanup(self.server.wait)
        self.addCleanup(self.server.terminate)
        os.close(end)
        with os.fdopen(out) as pipe:  # to the newline: Xvfb ends when the pipe is closed before that
            name = ':' + pipe.readline().strip()
        self.env = dict(os.environ, DISPLAY=name)
        self.display = display.Display(name)
        self.addCleanup(self.display.close)
        self.root = self.display.screen().root
        self.root.fill_rectangle(self.root.create_gc(foreground=GREY), 0, 0, 320, 200)
        self.display.sync()
        numbers = random.Random(1)
        self.rows = [[numbers.randrange(1 << 24) for _ in range(W)] for _ in range(H)]

    def leave(self, rows, first):
        """The strip as --hold leaves it: its head, then all the frames."""
        turned = [row[W - W * i // FRAMES:] + row[:W - W * i // FRAMES] for i in range(FRAMES) for row in rows]
        PLACE.write_bytes(struct.pack('=6I', X, Y, W, H, first, FRAMES) +
                          b''.join(struct.pack(f'={W}I', *row) for row in turned))

    def run_it(self):
        subprocess.run([PROGRAM, '--display'], env=self.env, check=True, timeout=10)

    def shown(self, x=X, y=Y, w=W, h=H):
        from Xlib import X as x11
        data = self.root.get_image(x, y, w, h, x11.ZPixmap, 0xffffffff).data
        pixels = [p & 0xffffff for p in struct.unpack(f'={w * h}I', data)]
        return [pixels[i * w:(i + 1) * w] for i in range(h)]

    def frame_of(self, rows):
        for i in range(FRAMES):
            right = W * i // FRAMES
            if rows == [row[W - right:] + row[:W - right] for row in self.rows]:
                return i
        return None

    def test_the_strip_goes_on(self):
        first = frame_now() - 17
        self.leave(self.rows, first)
        self.run_it()
        self.assertFalse(PLACE.exists())
        seen = set()
        time.sleep(0.3)
        for _ in range(12):
            before = frame_now()
            rows = self.shown()
            after = frame_now()
            frame = self.frame_of(rows)
            self.assertIsNotNone(frame, 'not a frame of this strip')
            # Two frames late at most, on a busy computer a few more.
            self.assertLessEqual((after - first - frame) % FRAMES, after - before + 6)
            seen.add(frame)
            time.sleep(0.07)
        self.assertGreater(len(seen), 4)
        around = self.shown(0, 0, 320, Y)
        self.assertEqual({p for row in around for p in row}, {GREY})

    def test_nothing_without_a_strip(self):
        # Nothing, not a head, a head without its frames, and one of no frames.
        for data in (None, b'30 40\n', struct.pack('=6I', X, Y, W, H, 0, 1), struct.pack('=6I', X, Y, W, H, 0, 0)):
            if data is not None:
                PLACE.write_bytes(data)
            self.run_it()
            time.sleep(0.1)
            self.assertEqual({p for row in self.shown() for p in row}, {GREY})


if __name__ == '__main__':
    if os.environ.get('LAST_PICTURE_OWN_RUN') != '1':
        os.environ['LAST_PICTURE_OWN_RUN'] = '1'
        os.execvp('unshare', ['unshare', '-rm', 'sh', '-c', 'mount -t tmpfs none /run && exec "$@"', 'sh',
                              sys.executable, *sys.argv])
    unittest.main()
