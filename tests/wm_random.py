#!/usr/bin/env python3
"""Give two WMs the same random clicks, maps, unmaps and state changes and
compare the stacking, the active window and the X focus after each step:

    tests/wm_random.py WM-A WM-B [SEED] [STEPS]

Exit 1 on a difference. Starts two Xvfb of its own. No Wine:
plain windows with _WIN4WINE_CLASS and _WIN4WINE_HWND stand in for Wine's,
some of them owned, topmost or full screen, beside Linux windows, a desktop,
a taskbar, a Start menu and an override-redirect menu. Needs python3-xlib."""

import os
import random
import subprocess
import sys
import tempfile
import time

from Xlib import X, Xatom, display, error, protocol
from Xlib.ext import xtest

WIDTH, HEIGHT = 1024, 600


class Side:
    def __init__(self, wm):
        self.name = wm
        out, into = os.pipe()
        self.xvfb = subprocess.Popen(['Xvfb', '-displayfd', str(into), '-screen', '0', f'{WIDTH}x{HEIGHT}x24',
                                      '-nolisten', 'tcp'], pass_fds=[into], stderr=subprocess.DEVNULL)
        os.close(into)
        with os.fdopen(out) as pipe:
            number = int(pipe.readline())
        self.d = display.Display(f':{number}')
        self.d.set_error_handler(lambda *a: None)
        self.root = self.d.screen().root
        self.ipc = tempfile.mkdtemp()
        self.wm = subprocess.Popen([wm, '--ipc', self.ipc], env=dict(os.environ, DISPLAY=f':{number}'))
        time.sleep(.5)
        self.windows, self.names = {}, {}

    def atom(self, name):
        return self.d.intern_atom(name)

    def create(self, name, cls, rect, hwnd=0, owner=None, override=False):
        w = self.root.create_window(*rect, 0, self.d.screen().root_depth, override_redirect=override,
                                    event_mask=X.StructureNotifyMask | X.PropertyChangeMask)
        if cls:
            w.change_property(self.atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, cls.encode())
        if hwnd:
            w.change_property(self.atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [hwnd])
        w.change_property(self.atom('WM_PROTOCOLS'), Xatom.ATOM, 32, [self.atom('WM_TAKE_FOCUS')])
        if owner:
            w.set_wm_transient_for(self.windows[owner])
        self.windows[name], self.names[w.id] = w, name

    def message(self, w, kind, data):
        event = protocol.event.ClientMessage(window=w, client_type=self.atom(kind), data=(32, (data + [0] * 5)[:5]))
        self.root.send_event(event, event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)

    def do(self, op, name, *args):
        w = self.windows.get(name)
        if op == 'map':
            w.map()
        elif op == 'unmap':
            w.unmap()
            self.root.send_event(protocol.event.UnmapNotify(event=self.root, window=w, from_configure=0),
                                 event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
        elif op == 'click':
            xtest.fake_input(self.d, X.MotionNotify, x=args[1], y=args[2])
            xtest.fake_input(self.d, X.ButtonPress, args[0])
            xtest.fake_input(self.d, X.ButtonRelease, args[0])
        elif op == 'state':
            self.message(w, '_NET_WM_STATE', [2, self.atom(args[0])])
        elif op == 'activate':
            self.message(w, '_NET_ACTIVE_WINDOW', [1])
        elif op == 'minimize':
            self.message(w, 'WM_CHANGE_STATE', [3])
        elif op == 'raise':
            w.configure(stack_mode=X.Above)
        elif op == 'usertime':
            w.change_property(self.atom('_NET_WM_USER_TIME'), Xatom.CARDINAL, 32, [args[0]])
        elif op == 'type':
            w.change_property(self.atom('_NET_WM_STATE'), Xatom.ATOM, 32, [self.atom(a) for a in args])

    def state(self):
        def ids(prop):
            p = self.root.get_full_property(self.atom(prop), X.AnyPropertyType)
            return [self.names.get(i, i and 'other') for i in p.value] if p else []
        out = {'stack': [self.names[w.id] for w in self.root.query_tree().children if w.id in self.names],
               'active': ids('_NET_ACTIVE_WINDOW'), 'list': ids('_NET_CLIENT_LIST'),
               'stacking': ids('_NET_CLIENT_LIST_STACKING')}
        focus = self.d.get_input_focus().focus
        out['focus'] = self.names.get(getattr(focus, 'id', focus), 'other')
        for name, w in self.windows.items():
            p = w.get_full_property(self.atom('_NET_WM_STATE'), X.AnyPropertyType)
            out[name] = (w.get_attributes().map_state, sorted(self.d.get_atom_name(a) for a in p.value) if p else [])
        for file in ('windows.tsv', 'hung.tsv'):
            try:
                text = open(os.path.join(self.ipc, file)).read()
                for i, name in self.names.items():
                    text = text.replace(f'{i:x}\t', f'{name}\t')
            except OSError:
                text = None
            out[file] = text
        return out

    def close(self):
        alive = self.wm.poll() is None
        self.wm.kill()
        self.xvfb.kill()
        return alive


def settled(sides, limit=1.5):
    """The states once both have stopped changing and agree, or after LIMIT."""
    end = time.monotonic() + limit
    before = None
    while True:
        states = [s.state() for s in sides]
        if (states[0] == states[1] and states == before) or time.monotonic() > end:
            return states
        before = states
        time.sleep(.004)


def main():
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    steps = int(sys.argv[4]) if len(sys.argv) > 4 else 400
    rng = random.Random(seed)
    sides = [Side(sys.argv[1]), Side(sys.argv[2])]
    windows = [('desktop', 'Progman', (0, 0, WIDTH, HEIGHT), 0x100, None, False),
               ('dock', 'Shell_TrayWnd', (0, 570, WIDTH, 30), 0x102, None, False),
               ('start', 'DV2ControlHost', (0, 270, 200, 300), 0x104, None, False),
               ('menu', '#32768', (150, 200, 200, 300), 0, None, True)]
    normal = []
    for i in range(8):
        owner = f'w{rng.randrange(i)}' if i and rng.random() < .4 else None
        rect = (rng.randrange(0, 600), rng.randrange(0, 300), 300, 230)
        windows.append((f'w{i}', '' if i in (3, 6) else 'Foo', rect, 0 if i in (3, 6) else 0x200 + i * 2, owner, False))
        normal.append(f'w{i}')
    for side in sides:
        for name, cls, rect, hwnd, owner, override in windows:
            side.create(name, cls, rect, hwnd, owner, override)
    script = [('map', 'desktop'), ('map', 'dock')] + [('map', n) for n in normal[:5]]
    rects = {w[0]: w[2] for w in windows}
    failed = 0
    last = None
    clicks = 0
    for step in range(steps):
        if step < len(script):
            op = script[step]
        else:
            kind = rng.choices(['click', 'map', 'unmap', 'above', 'full', 'activate', 'minimize', 'raise', 'usertime'],
                               [50, 12, 6, 5, 3, 6, 4, 6, 2])[0]
            name = rng.choice(normal)
            if kind == 'click':
                name = rng.choice(normal * 2 + ['desktop', 'dock', 'start'])
                active = last['active'][0] if last and last['active'] else 0
                if active in rects and rng.random() < .5:
                    name = active  # often the window in use
                x, y, w, h = rects[name]
                op = ('click', name, rng.choice([1, 1, 3]), x + rng.randrange(w), min(y + rng.randrange(h), HEIGHT - 1))
                clicks += 1
            elif kind in ('map', 'unmap'):
                op = (kind, rng.choice(normal + ['start', 'menu']))
            elif kind == 'above':
                op = ('state', name, '_NET_WM_STATE_ABOVE')
            elif kind == 'full':
                op = ('state', name, '_NET_WM_STATE_FULLSCREEN')
            elif kind == 'usertime':
                op = ('usertime', name, rng.randrange(2))
            else:
                op = (kind, name)
        for side in sides:
            side.do(*op)
            side.d.sync()
        a, b = settled(sides)
        if a != b:
            failed += 1
            print(f'seed {seed} step {step} {op}')
            for key in a:
                if a[key] != b[key]:
                    print(f'  {key}\n    A {a[key]}\n    B {b[key]}')
            if failed >= 3:
                break
        last = a
    alive = [s.close() for s in sides]
    if not all(alive):
        print('a WM exited:', alive)
        failed += 1
    print(f'wm_random: seed {seed}, {step + 1} steps, {clicks} clicks: ' + ('FAIL' if failed else 'PASS'))
    sys.exit(1 if failed else 0)


main()
