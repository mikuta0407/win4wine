#!/usr/bin/env python3
"""Without Wine and fcitx5: after the focus changes, the WM sends the owner of
the selection @server=fcitx a message, soon and once more a second later (fcitx5
before 5.1.13 can leave a request in its queue until the next event).

Run on an empty X display (Xvfb :99) where bridge-wm is not running yet;
XP_BRIDGE_DIR is its IPC directory. Needs python3-xlib."""
import os
from pathlib import Path
import subprocess
import time
from Xlib import X, Xatom, display

root_dir = Path(__file__).resolve().parents[1]
d = display.Display()
wm = subprocess.Popen([os.environ.get('XP_WM', str(root_dir / '.local/bridge/wm')), '--ipc', os.environ['XP_BRIDGE_DIR']])
time.sleep(1)
root = d.screen().root
server = root.create_window(-5, -5, 1, 1, 0, X.CopyFromParent, override_redirect=True)
selection, wake = d.intern_atom('@server=fcitx'), d.intern_atom('_WIN4WINE_WAKE')


def make(title, x):
    w = root.create_window(x, 50, 200, 150, 0, X.CopyFromParent, event_mask=X.StructureNotifyMask)
    w.set_wm_name(title)
    w.map()
    d.sync()
    time.sleep(.5)
    return w


def wakes(seconds):
    """When the messages came, in seconds from now."""
    started, times = time.monotonic(), []
    while time.monotonic() - started < seconds:
        while d.pending_events():
            e = d.next_event()
            if e.type == X.ClientMessage and e.window == server and e.client_type == wake:
                times.append(round(time.monotonic() - started, 2))
        time.sleep(.01)
    return times


try:
    one, two = make('one', 20), make('two', 300)
    assert wakes(1.5) == [], 'no input method, no message'
    server.set_selection_owner(selection, X.CurrentTime)
    assert wakes(1.5) == [], 'no focus change, no message'
    one.set_input_focus(X.RevertToParent, X.CurrentTime)
    d.sync()
    times = wakes(2.5)
    print('after a focus change:', times)
    assert len(times) == 2 and .1 < times[0] < .5 and .9 < times[1] < 1.4, times
    for i in range(10):  # changes in a row: not one message for each
        (two if i % 2 else one).set_input_focus(X.RevertToParent, X.CurrentTime)
        d.sync()
        time.sleep(.02)
    times = wakes(2.5)
    print('after ten changes:', times)
    assert 2 <= len(times) <= 3, times
    print('input_method_wake: PASS')
finally:
    wm.terminate()
    wm.wait()
