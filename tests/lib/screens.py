"""What the tests of the logon and splash screens share: an X server of its own for each test (Xvfb), its
mouse and keyboard, the comparison of what it shows with a picture, and a greeter with a stand-in for
LightDM (WIN4WINE_GREETER_FAKE, greeter/ldm.c). Nothing runs from the command line."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
TOOLS = all(shutil.which(tool) for tool in ('Xvfb', 'xdotool', 'import', 'convert', 'xprop', 'xwininfo'))


def pixels(path):
    """The rows of a PNG file as ImageMagick tells them (RGB)."""
    done = subprocess.run(['convert', str(path), '-strip', '-depth', '8', 'ppm:-'], capture_output=True, check=True)
    _, size, _, data = done.stdout.split(b'\n', 3)
    stride = 3 * int(size.split()[0])
    return [data[at:at + stride] for at in range(0, len(data), stride)]


class Display(unittest.TestCase):
    SIZE = (1024, 768)

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        read, write = os.pipe()
        # -noreset: as under a display manager, the server stays when its last client goes.
        server = subprocess.Popen(['Xvfb', '-displayfd', str(write), '-screen', '0', '%dx%dx24' % self.SIZE,
                                   '-nolisten', 'tcp', '-noreset'], pass_fds=[write], stderr=subprocess.DEVNULL)
        os.close(write)
        self.addCleanup(self.stop, server)
        with os.fdopen(read) as pipe:  # to the newline: Xvfb ends when the pipe is closed before it has written that
            self.display = ':' + pipe.readline().strip()
        self.env = dict(os.environ, DISPLAY=self.display, HOME=str(self.dir / 'home'))
        self.env.pop('XAUTHORITY', None)

    @staticmethod
    def stop(process):
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)

    def tool(self, *command):
        return subprocess.run(command, env=self.env, capture_output=True, text=True, timeout=30).stdout

    def xdo(self, *words):
        subprocess.run(['xdotool', *map(str, words)], env=self.env, check=True, timeout=30)
        time.sleep(0.4)

    def wait_for(self, condition, what):
        end = time.monotonic() + 20
        while not condition():
            self.assertLess(time.monotonic(), end, what)
            time.sleep(0.05)

    def wait_for_window(self, name):
        self.wait_for(lambda: name in self.tool('xwininfo', '-root', '-children'), 'the window')
        time.sleep(0.5)

    def shown(self, name):
        """The screen's picture, as a PNG file."""
        path = self.dir / f'{name}.png'
        subprocess.run(['import', '-window', 'root', str(path)], env=self.env, check=True, timeout=30)
        return path


class Greeter(Display):
    """A test sets NAME (the greeter's) and FAKE (LightDM's users and sessions), and has render(path, **state),
    which draws the library's picture of STATE and returns what it says of it."""
    NAME = None

    def launch(self, *command, **changes):
        """Starts the greeter, with CHANGES to the stand-in for LightDM."""
        self.fake.update(changes)
        fake = self.dir / 'fake.json'
        fake.write_text(json.dumps(dict(self.fake, log=str(self.dir / 'log'))))
        self.greeter = subprocess.Popen(command, env=dict(self.env, WIN4WINE_GREETER_FAKE=str(fake)),
                                        stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop, self.greeter)
        self.wait_for_window(self.NAME)

    def compare(self, name, state, blinking):
        """The screen is the library's picture of STATE; where a caret is BLINKING, either of its two."""
        # Taken before the pictures are made: a state can be a short one (a
        # button's hover, before its tooltip).
        got = pixels(self.shown(name))
        wanted = []
        for caret in (True, False) if blinking else (True,):
            expected = self.dir / f'{name}-expected-{caret}.png'
            self.render(expected, **dict(state, caret=caret))
            wanted.append(pixels(expected))
        # The greeter draws after it has read what waits: until it has.
        end = time.monotonic() + 5
        while got not in wanted:
            if time.monotonic() > end:
                break
            time.sleep(0.2)
            got = pixels(self.shown(name))
        else:
            return
        # Kept for a look, with where they differ.
        kept = ROOT / '.local' / self.NAME
        kept.mkdir(exist_ok=True)
        shutil.copy(self.dir / f'{name}.png', kept / f'{name}-shown.png')
        shutil.copy(expected, kept / f'{name}-expected.png')
        rows = [y for y, row in enumerate(got) if row != wanted[-1][y]]
        self.fail(f'{name}: the screen is not the picture of {state}: rows {rows[0]}-{rows[-1]} differ '
                  f'(.local/{self.NAME})')

    def centre(self, control, **state):
        """A point on a control of the dialog."""
        info = self.render(self.dir / 'g.png', **state)
        x, y, w, h = info['outer']
        for py in range(y + h - 1, y, -2):
            points = [[px, py] for px in range(x, x + w, 2)]
            hits = self.render(self.dir / 'g.png', **dict(state, points=points))['hits']
            if hits.count(control) > 4:
                found = [p for p, hit in zip(points, hits) if hit == control]
                return found[len(found) // 2][0], py - 4
        self.fail(f'no control {control}')

    def log(self):
        path = self.dir / 'log'
        return path.read_text().splitlines() if path.exists() else []

    def logged(self, lines):
        """What the stand-in for LightDM was asked to do, once the greeter got to it."""
        end = time.monotonic() + 5
        while self.log() != lines and time.monotonic() < end:
            time.sleep(0.1)
        self.assertEqual(self.log(), lines)

    def usual_greeter(self, *command, **env):
        """COMMAND, a greeter that cannot run, runs the usual greeter instead; what it says about it. A variable
        given as None is not set."""
        usual = self.dir / 'bin/lightdm-gtk-greeter'
        usual.parent.mkdir(exist_ok=True)
        usual.write_text('#!/bin/sh\necho "the usual greeter $*"\n')
        usual.chmod(0o755)
        env = dict(self.env, PATH=f'{usual.parent}:{os.environ["PATH"]}', **env)
        done = subprocess.run(command, env={k: v for k, v in env.items() if v is not None},
                              capture_output=True, text=True)
        self.assertEqual((done.returncode, done.stdout), (0, 'the usual greeter \n'))
        return done.stderr
