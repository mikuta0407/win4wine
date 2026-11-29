#!/usr/bin/env python3
"""Exercise EWMH fullscreen on an owned Xvfb: the XP frame hides, the client
covers the screen above the taskbar, and the frame returns when it ends.

No Microsoft files are needed. The test starts bridge-wm on a private display
and fakes the proxy frame/taskbar with plain X windows.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from Xlib import X, Xatom, display, protocol


ROOT = Path(__file__).resolve().parents[1]


def wait(predicate, label, timeout=10):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        if predicate():
            return
        time.sleep(0.05)
    raise AssertionError(label)


def prop(w, name):
    p = w.get_full_property(atom(name), X.AnyPropertyType)
    return list(p.value) if p else []


def make(root, x, y, width, height, cls=None, hwnd=None):
    w = root.create_window(x, y, width, height, 0, X.CopyFromParent, X.InputOutput, X.CopyFromParent,
                           background_pixel=0x204060, event_mask=X.StructureNotifyMask)
    if cls:
        w.change_property(atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, cls.encode())
    if hwnd:
        w.change_property(atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [hwnd])
    w.map()
    return w


def stack_index(root, w):
    return [child.id for child in root.query_tree().children].index(w.id)


def main():
    global d, atom
    with tempfile.TemporaryDirectory(prefix='fullscreen-') as directory:
        base = Path(directory)
        ipc = base / 'ipc'
        ipc.mkdir(mode=0o700)
        log = (base / 'wm.log').open('w')
        read_fd, write_fd = os.pipe()
        with (base / 'xvfb.log').open('w') as xlog:
            xvfb = subprocess.Popen(['Xvfb', '-displayfd', str(write_fd), '-screen', '0',
                                     '1280x800x24', '-nolisten', 'tcp'],
                                    pass_fds=(write_fd,), stdout=xlog, stderr=xlog)
        os.close(write_fd)
        wm = None
        try:
            with os.fdopen(read_fd) as number:
                chosen = number.readline().strip()
            if not chosen or xvfb.poll() is not None:
                raise AssertionError((base / 'xvfb.log').read_text())
            env = dict(os.environ, DISPLAY=':' + chosen)
            d = display.Display(env['DISPLAY'])
            atom = d.intern_atom
            root = d.screen().root
            wm = subprocess.Popen([sys.executable, str(ROOT / 'bridge-wm/wm.py'), '--ipc', str(ipc),
                                   '--no-composite'], env=env, stdout=log, stderr=log)
            wait(lambda: prop(root, '_NET_SUPPORTED'), 'window manager started')
            assert atom('_NET_WM_STATE_FULLSCREEN') in prop(root, '_NET_SUPPORTED'), 'fullscreen advertised'

            g = root.get_geometry()
            dock = make(root, 0, g.height - 32, g.width, 32, 'Shell_TrayWnd')
            proxy = make(root, 40, 40, 300, 200, 'Win4WineProxy', 0x1234)
            native = make(root, 50, 50, 300, 200)
            (ipc / 'frames.tmp').write_text(f'1234 {native.id:x} 4 4 4 4 0 0 0 0\n')
            (ipc / 'frames.tmp').replace(ipc / 'frames.tsv')
            wait(lambda: proxy.get_attributes().map_state == X.IsViewable, 'proxy frame mapped')
            wait(lambda: dock.get_attributes().map_state == X.IsViewable, 'taskbar mapped')
            time.sleep(0.2)  # let the first placement settle
            before = native.get_geometry()

            def net_state(window, action):
                values = [action, atom('_NET_WM_STATE_FULLSCREEN'), 0, 1, 0]
                ev = protocol.event.ClientMessage(window=window, client_type=atom('_NET_WM_STATE'),
                                                  data=(32, values))
                root.send_event(ev, event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
                d.flush()

            # A toolkit requests fullscreen before it resizes itself (Chrome,
            # GTK); the WM must keep the framed rectangle from before the
            # request, not the screen rectangle the client sets afterwards.
            net_state(native, 1)
            wait(lambda: proxy.get_attributes().map_state != X.IsViewable, 'frame hidden in fullscreen')
            def screen_size():
                r = native.get_geometry()
                return (r.x, r.y, r.width, r.height) == (0, 0, g.width, g.height)
            wait(screen_size, 'client covers the screen')
            native.configure(x=0, y=0, width=g.width, height=g.height - 16)
            d.flush()
            time.sleep(0.2)
            wait(screen_size, 'fullscreen keeps the manager rectangle')
            wait(lambda: prop(native, '_NET_FRAME_EXTENTS') == [0, 0, 0, 0], 'no frame extents')
            wait(lambda: stack_index(root, native) > stack_index(root, dock), 'fullscreen above taskbar')

            net_state(native, 0)
            wait(lambda: proxy.get_attributes().map_state == X.IsViewable, 'frame returns')
            def framed():
                r = native.get_geometry()
                return (r.x, r.y, r.width, r.height) == (before.x, before.y, before.width, before.height)
            wait(framed, 'client returns to its framed rectangle')
            wait(lambda: prop(native, '_NET_FRAME_EXTENTS') == [4, 4, 4, 4], 'frame extents return')
            wait(lambda: stack_index(root, native) < stack_index(root, dock), 'taskbar above the restored window')

            # Wine sets the property directly; the same restoration applies.
            native.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32, [atom('_NET_WM_STATE_FULLSCREEN')])
            d.flush()
            wait(lambda: proxy.get_attributes().map_state != X.IsViewable, 'frame hidden again')
            wait(screen_size, 'client covers the screen again')
            net_state(native, 0)
            wait(lambda: proxy.get_attributes().map_state == X.IsViewable, 'frame returns again')
            wait(framed, 'client returns again')

            # Wine windows have no proxy frame. Both the property and the
            # client message must resize the actual window and preserve its size.
            wine = make(root, 130, 105, 260, 220, 'WineTest', 0x1235)
            wait(lambda: wine.get_attributes().map_state == X.IsViewable, 'Wine window mapped')

            def rect(window):
                r = window.get_geometry()
                return r.x, r.y, r.width, r.height

            before_wine = rect(wine)
            net_state(wine, 1)
            wait(lambda: rect(wine) == (0, 0, g.width, g.height), 'Wine client fills the screen')
            menu = root.create_window(90, 90, 100, 140, 0, X.CopyFromParent, X.InputOutput,
                                      X.CopyFromParent, override_redirect=True)
            menu.map()
            d.sync()
            wine.configure(stack_mode=X.Above)
            d.flush()
            wait(lambda: stack_index(root, menu) > stack_index(root, wine), 'Wine popup stays above its fullscreen owner')
            other = make(root, 180, 180, 320, 240)
            wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [other.id], 'other application activated')
            wait(lambda: stack_index(root, other) > stack_index(root, wine), 'inactive fullscreen yields to foreground')
            wait(lambda: stack_index(root, dock) > stack_index(root, wine), 'inactive fullscreen yields to taskbar')
            menu.destroy()
            net_state(wine, 0)
            wait(lambda: rect(wine) == before_wine, 'Wine client restores after message')
            wine.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32, [atom('_NET_WM_STATE_FULLSCREEN')])
            d.flush()
            wait(lambda: rect(wine) == (0, 0, g.width, g.height), 'Wine property fills the screen')
            net_state(wine, 0)
            wait(lambda: rect(wine) == before_wine, 'Wine client restores after property change')
            print('PASS: fullscreen hides the frame, covers the taskbar, and restores')
        finally:
            if wm:
                wm.terminate()
                try:
                    wm.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    wm.kill()
            xvfb.terminate()
            try:
                xvfb.wait(timeout=5)
            except subprocess.TimeoutExpired:
                xvfb.kill()
            log.close()


if __name__ == '__main__':
    main()
