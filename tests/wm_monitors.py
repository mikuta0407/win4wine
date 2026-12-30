#!/usr/bin/env python3
"""Two monitors, without Wine: maximizing a Linux window covers the work area
of the monitor it is on, and Win+Shift+arrows reach the proxy with their Shift.

Run on an empty X display of at least 1600x600 (Xvfb :99 -screen 0 1600x600x24)
where bridge-wm is not running yet; XP_BRIDGE_DIR is its IPC directory. The
monitors are made with xrandr --setmonitor. Needs python3-xlib and xdotool."""
import os
from pathlib import Path
import subprocess
import sys
import time
from Xlib import X, Xatom, display, protocol

root_dir = Path(__file__).resolve().parents[1]
ipc = Path(os.environ['XP_BRIDGE_DIR'])
d = display.Display()  # first: Xvfb forgets the monitors when its last client leaves
for name, where in (('left', '800/200x600/150+0+0'), ('right', '800/200x500/125+800+0')):
    subprocess.run(['xrandr', '--setmonitor', name, where, 'screen' if name == 'left' else 'none'], check=True)
wm = subprocess.Popen([str(root_dir / '.local/bridge/wm'), '--ipc', str(ipc)])
time.sleep(1)
root = d.screen().root
atom = d.intern_atom


def wait(predicate, label):
    until = time.monotonic() + 5
    while time.monotonic() < until:
        d.sync()
        if predicate():
            return
        time.sleep(.05)
    raise AssertionError(label)


def make(title, x, y, width, height, cls=None):
    w = root.create_window(x, y, width, height, 0, X.CopyFromParent, X.InputOutput, X.CopyFromParent,
                           background_pixel=0x406080, event_mask=X.StructureNotifyMask)
    w.set_wm_name(title)
    if cls:
        w.change_property(atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, cls.encode())
        w.change_property(atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [w.id])
    w.map()
    d.flush()
    return w


def place(w):
    g = w.get_geometry()
    return g.x, g.y, g.width, g.height


def maximize(w, on):
    data = [on, atom('_NET_WM_STATE_MAXIMIZED_VERT'), atom('_NET_WM_STATE_MAXIMIZED_HORZ'), 1, 0]
    root.send_event(protocol.event.ClientMessage(window=w, client_type=atom('_NET_WM_STATE'), data=(32, data)),
                    event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
    d.flush()


try:
    make('tray', 0, 570, 800, 30, 'Shell_TrayWnd')
    window = make('native', 100, 50, 300, 200)
    wait(lambda: window.get_attributes().map_state == X.IsViewable, 'mapped')
    # The taskbar takes room on its own monitor only.
    for x, area in ((100, (0, 0, 800, 570)), (900, (800, 0, 800, 500))):
        window.configure(x=x, y=50)
        wait(lambda: place(window) == (x, 50, 300, 200), f'moved to {x}')
        maximize(window, 1)
        wait(lambda: place(window) == area, f'maximized at {x}: {place(window)} instead of {area}')
        line = next(l for l in (ipc / 'geometry.tsv').read_text().splitlines() if l.startswith(f'{window.id:x} '))
        assert tuple(map(int, line.split()[6:])) == area, line
        maximize(window, 0)
        wait(lambda: place(window) == (x, 50, 300, 200), f'restored at {x}')
    window.set_input_focus(X.RevertToPointerRoot, X.CurrentTime)
    d.sync()
    for keys, expected in (('super+Left', 'windows 25'), ('super+shift+Left', 'windows 125')):
        subprocess.run(['xdotool', 'key', keys], check=True)
        wait(lambda: (ipc / 'shellkeys.tsv').exists() and
             (ipc / 'shellkeys.tsv').read_text().split(None, 1)[1].strip() == expected, keys)
    print('PASS: maximized on each of two monitors, Win+Shift+arrow')
finally:
    d.close()
    wm.terminate()
    wm.wait()
