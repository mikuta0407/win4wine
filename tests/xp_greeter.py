#!/usr/bin/env python3
"""greeter/xp-greeter.c on an X server of its own (Xvfb), with a stand-in for
LightDM (WIN4WINE_GREETER_FAKE, greeter/ldm.c): what the mouse and the keyboard
do, a wrong and a right password, the session it starts, "Turn off computer",
and the usual greeter where it cannot run. What it shows is compared with
greeter/welcome.c's picture of that state (tests/welcome-render.c), whose
layout tests/greeter_layout.py checks against XP.

    tests/xp_greeter.py ASSETS

ASSETS is extract/extract.py's output. It runs .local/bridge/xp-greeter and
welcome-render (bridge-wm/build.sh), or $WIN4WINE_XP_GREETER, and needs Xvfb,
xdotool and ImageMagick's import. Skipped where the greeter is set up
(/etc/win4wine/greeter.json): its files would be the ones drawn.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

import cairo

ROOT = Path(__file__).resolve().parents[1]
GREETER = os.environ.get('WIN4WINE_XP_GREETER', str(ROOT / '.local/bridge/xp-greeter'))
RENDER = str(ROOT / '.local/bridge/welcome-render')
ASSETS = None
SIZE = (1024, 768)


def pixels(path):
    surface = cairo.ImageSurface.create_from_png(str(path))
    stride, width = surface.get_stride(), surface.get_width()
    data = bytes(surface.get_data())
    return [bytes(b for i, b in enumerate(data[y * stride:y * stride + 4 * width]) if i % 4 != 3)
            for y in range(surface.get_height())]


class Greeter(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        read, write = os.pipe()
        self.server = subprocess.Popen(['Xvfb', '-displayfd', str(write), '-screen', '0', '%dx%dx24' % SIZE,
                                        '-nolisten', 'tcp', '-noreset'], pass_fds=[write],
                                       stderr=subprocess.DEVNULL)
        os.close(write)
        self.addCleanup(self.stop, self.server)
        self.display = ':' + os.read(read, 16).decode().strip()
        os.close(read)
        self.env = dict(os.environ, DISPLAY=self.display, HOME=str(self.dir / 'home'))
        self.env.pop('XAUTHORITY', None)
        self.beach = str(ASSETS / 'pictures/beach.bmp')
        self.users = [('anna', 'Anna Lee', self.beach, ''), ('ben', 'ben', self.beach, ''),
                      ('cleo', 'Cleo', self.beach, '')]
        self.fake = {'users': [{'name': 'anna', 'display': 'Anna Lee', 'password': 'apw', 'session': 'xp-shell-wayland'},
                               {'name': 'ben', 'password': 'b pw', 'session': 'windows7-shell'},
                               {'name': 'cleo', 'display': 'Cleo', 'password': 'c', 'image': str(self.dir / 'none')}],
                     'sessions': ['xp-shell', 'xp-shell-wayland', 'windows7-shell'], 'default': 'xp-shell',
                     'can_suspend': True, 'log': str(self.dir / 'log')}
        self.greeter = None

    @staticmethod
    def stop(process):
        if process and process.poll() is None:
            process.terminate()
            process.wait(timeout=10)

    def start(self, **changes):
        self.fake.update(changes)
        (self.dir / 'fake.json').write_text(json.dumps(self.fake))
        self.greeter = subprocess.Popen([GREETER, '--assets', str(ASSETS)],
                                        env=dict(self.env, WIN4WINE_GREETER_FAKE=str(self.dir / 'fake.json')),
                                        stderr=subprocess.PIPE, text=True)
        self.addCleanup(self.stop, self.greeter)
        self.wait_for(lambda: 'xp-greeter' in self.tool('xwininfo', '-root', '-children'), 'the window')
        time.sleep(0.5)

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

    def geometry(self, **state):
        """What the library says of a state: the accounts under POINTS, and the rectangles."""
        done = subprocess.run([RENDER, str(ASSETS), str(self.dir / 'g.png'), '%dx%d' % SIZE, '96',
                               json.dumps(dict(state, users=self.users, points=[[0, 0]]))],
                              env=self.env, capture_output=True, text=True, check=True)
        lines = [json.loads(line) for line in done.stdout.splitlines()]
        names = ('found', 'power', 'edit', 'go', 'frame', 'standby', 'off', 'restart', 'cancel')
        return dict(zip(names, lines))

    def check(self, name, **state):
        """The screen is the library's picture of STATE."""
        shown = self.dir / f'{name}.png'
        subprocess.run(['import', '-window', 'root', str(shown)], env=self.env, check=True, timeout=30)
        got = pixels(shown)
        # The caret of a password box blinks: either of its two pictures.
        carets = (True, False) if state.get('selected') is not None and state.get('prompt', True) and \
            not state.get('dialog') else (True,)
        for caret in carets:
            expected = self.dir / f'{name}-expected-{caret}.png'
            subprocess.run([RENDER, str(ASSETS), str(expected), '%dx%d' % SIZE, '96',
                            json.dumps(dict(state, users=self.users, caret=caret))], env=self.env, check=True)
            if got == pixels(expected):
                return
        # Kept for a look, with where they differ.
        kept = ROOT / '.local/xp-greeter'
        kept.mkdir(exist_ok=True)
        (kept / f'{name}-shown.png').write_bytes(shown.read_bytes())
        (kept / f'{name}-expected.png').write_bytes(expected.read_bytes())
        want = pixels(expected)
        rows = [y for y in range(len(got)) if got[y] != want[y]]
        columns = [x for y in rows for x in range(SIZE[0]) if got[y][3 * x:3 * x + 3] != want[y][3 * x:3 * x + 3]]
        self.fail(f'{name}: the screen is not the picture of {state}: rows {rows[0]}-{rows[-1]}, '
                  f'columns {min(columns)}-{max(columns)} differ (.local/xp-greeter)')

    def account(self, index):
        """A point on account INDEX's picture (the list is centred around the middle of the content)."""
        return SIZE[0] // 2 + 60, (80 + SIZE[1] - 96) // 2 - 120 + 80 * index + 40

    def log(self):
        path = self.dir / 'log'
        return path.read_text().splitlines() if path.exists() else []

    def test_mouse_and_passwords(self):
        self.start()
        self.check('list', prompt=False)
        self.xdo('mousemove', *self.account(1))
        self.check('hover', prompt=False, hover=1)
        self.xdo('click', 1)
        self.check('selected', selected=1, hover=1)
        self.xdo('type', 'wrong')
        self.xdo('key', 'BackSpace')
        self.check('typed', selected=1, hover=1, password='wron')
        self.xdo('key', 'Return')
        time.sleep(0.5)
        # XP: the balloon says the password was wrong; the box is empty again.
        self.check('error', selected=1, hover=1, error=True)
        self.xdo('type', 'b pw')
        self.check('again', selected=1, hover=1, password='b pw')
        # The green button, as Enter.
        go = self.geometry(selected=1)['go']
        self.xdo('mousemove', go[0] + 5, go[1] + 5)
        self.xdo('click', 1)
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        # The saved session of another shell is not kept: the greeter's own.
        self.assertEqual(self.log(), ['session ben xp-shell'])
        # The Welcome screen stays on the root window while the session starts.
        self.assertIn('ESETROOT_PMAP_ID(PIXMAP)', self.tool('xprop', '-root'))
        self.check('logon', mode='logon', selected=1, prompt=False, status=self.status_line())

    def status_line(self):
        """winlogon's "Loading your personal settings..." (string 1682), as xp-splash shows its lines."""
        done = subprocess.run([str(ROOT / '.local/bridge/xp-splash'), 'logoff', '--assets', str(ASSETS),
                               '--print-string', '1682'], env=self.env, capture_output=True, text=True, check=True)
        return done.stdout.rstrip('\n')

    def test_keyboard(self):
        self.start()
        self.xdo('mousemove', 5, 5)
        self.xdo('key', 'Down')
        self.check('first', prompt=False, hover=0)
        self.xdo('key', 'Down', 'Down', 'Down', 'Up')
        self.check('second', prompt=False, hover=1)
        self.xdo('key', 'Up', 'Return')
        self.check('selected', selected=0, hover=0)
        self.xdo('key', 'Escape')
        self.check('escaped', prompt=False, hover=0)
        self.xdo('key', 'space')
        self.xdo('type', 'apw')
        self.xdo('key', 'Return')
        self.assertEqual(self.greeter.wait(timeout=10), 0)
        # The same shell's Wayland session, as the user last chose.
        self.assertEqual(self.log(), ['session anna xp-shell-wayland'])

    def test_turn_off_computer(self):
        self.start()
        power = self.geometry()['power']
        self.xdo('mousemove', power[0] + 10, power[1] + 10)
        self.check('power-hover', prompt=False, power_hover=True)
        self.xdo('click', 1)
        self.xdo('mousemove', 5, 5)
        time.sleep(4.5)   # the screen fades for 3.5 s; behind the dialog it stays as it was when that opened
        self.check('dialog', prompt=False, dialog=True, can_standby=True, power_hover=True)
        self.xdo('key', 'Left')
        self.check('focus', prompt=False, dialog=True, can_standby=True, dialog_focus='standby', power_hover=True)
        rects = self.geometry(dialog=True, can_standby=True)
        self.xdo('mousemove', rects['restart'][0] + 8, rects['restart'][1] + 8)
        self.check('hover', prompt=False, dialog=True, can_standby=True, dialog_focus='standby',
                   dialog_hover='restart', power_hover=True)
        time.sleep(0.8)   # the button explains itself
        self.check('tooltip', prompt=False, dialog=True, can_standby=True, dialog_focus='standby',
                   dialog_hover='restart', power_hover=True, tooltip=['restart', rects['restart'][0] + 8, rects['restart'][1] + 8])
        self.xdo('mousemove', rects['cancel'][0] + 8, rects['cancel'][1] + 8)
        self.xdo('click', 1)
        self.xdo('mousemove', 5, 5)
        self.check('closed', prompt=False)
        self.assertEqual(self.log(), [])
        # By the keyboard: standby closes the dialog, restart asks LightDM.
        self.xdo('mousemove', power[0] + 10, power[1] + 10)
        self.xdo('click', 1)
        self.xdo('key', 's')
        self.assertEqual(self.log(), ['suspend'])
        self.xdo('click', 1)
        self.xdo('key', 'Right', 'Return')
        self.assertEqual(self.log(), ['suspend', 'restart'])
        self.xdo('key', 'Escape')
        self.xdo('click', 1)
        self.xdo('key', 'u')
        self.assertEqual(self.log(), ['suspend', 'restart', 'shutdown'])
        self.assertIsNone(self.greeter.poll())

    def test_without_standby(self):
        self.start(can_suspend=False)
        power = self.geometry()['power']
        self.xdo('mousemove', power[0] + 10, power[1] + 10)
        self.xdo('click', 1)
        self.xdo('key', 's')
        self.xdo('key', 'Left')   # from "off" around to "restart"
        self.xdo('mousemove', 5, 5)
        time.sleep(4.5)
        self.check('dialog', prompt=False, dialog=True, dialog_focus='restart', power_hover=True)
        self.assertEqual(self.log(), [])

    def test_the_usual_greeter_where_it_cannot_run(self):
        usual = self.dir / 'bin/lightdm-gtk-greeter'
        usual.parent.mkdir()
        usual.write_text('#!/bin/sh\necho "the usual greeter $*"\n')
        usual.chmod(0o755)
        env = dict(self.env, PATH=f'{usual.parent}:{os.environ["PATH"]}')
        # Without the XP files.
        done = subprocess.run([GREETER, '--assets', str(self.dir / 'none')], env=env, capture_output=True, text=True)
        self.assertEqual((done.returncode, done.stdout), (0, 'the usual greeter \n'))
        self.assertIn('xp-greeter: the Welcome screen is not available (missing', done.stderr)
        # Without users.
        (self.dir / 'fake.json').write_text(json.dumps(dict(self.fake, users=[])))
        done = subprocess.run([GREETER, '--assets', str(ASSETS)],
                              env=dict(env, WIN4WINE_GREETER_FAKE=str(self.dir / 'fake.json')),
                              capture_output=True, text=True)
        self.assertEqual(done.stdout, 'the usual greeter \n')
        self.assertIn('LightDM lists no users', done.stderr)


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    ASSETS = Path(sys.argv.pop(1)).resolve()
    for program in (GREETER, RENDER):
        if not os.access(program, os.X_OK):
            sys.exit(f'{program} is not built (bridge-wm/build.sh)')
    if Path('/etc/win4wine/greeter.json').is_file():
        sys.exit('skipped: the greeter is set up on this computer')
    unittest.main()
