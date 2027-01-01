#!/usr/bin/env python3
"""win4wine's labwc without Wine: the bridge's rules with stand-in windows.

Starts the compositor nested on the X display in DISPLAY (Xvfb is enough)
with one output at scale 1.5, then checks with X windows that carry Wine's
identity (_WIN4WINE_CLASS, _WIN4WINE_HWND) and plain X windows (Linux
applications):
- the X space: the output in pixels, the taskbar's edge in the work area
- the IPC: windows.tsv (with whether a window wants a frame), geometry.tsv, commands, frames paired from frames.tsv
- stacking: the desktop at the bottom, the taskbar above windows, a frame right
  below its window, in the scene and in X's order (Xwayland picks by it)
- no restacking for each key and click, and X's order after random changes
- maximizing a framed window into the work area less its frame
- commands that wait together, run in the order the proxy wrote them (9 before 10)
- the work area following the taskbar's size (Windows 7's small icons), with
  Wine's windows left where Wine put them and maximized windows fitted
- a Linux window without a position in Windows' next default-window slot
- X shapes (Wine's window regions) and exact pixel positions at scale 1.5,
  read from the output (the nested compositor's window on DISPLAY)
- Wine's override-redirect windows (tooltips) leaving a Linux window the keyboard
- override-redirect windows in X's order, also when the lower one is shown later
- a Linux window minimized and activated again within milliseconds
- the owner of a modal dialog, clicked or chosen: the dialog keeps the keyboard
- the taskbar's activation after a click out of the Start menu, dropped
- pids.tsv: the process of an X client and of a Wayland client (foot, when installed)
- "kill ID PID": ends the window's process only when PID is that process
- the pointer from an X window into a Wayland window: X knows where it went
- a Wine window that does not answer: in hung.tsv after the user turned to it, its ghost in its place
  until it answers, with the keyboard and where the ghost was moved to
- hung.tsv: a Linux window that does not answer after "close", until it answers or goes
- after the keyboard moved, the messages that wake fcitx5 before 5.1.13 (as tests/input_method_wake.py)

  LABWC=.local/labwc-install/bin/labwc python3 tests/wayland_compositor.py
"""
import os
from pathlib import Path
import random
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from Xlib import X, Xatom, Xutil, display
from Xlib.ext import shape

LABWC = os.environ.get('LABWC', str(Path(__file__).resolve().parents[1] / '.local/labwc-install/bin/labwc'))
SCALE = 1.5
WIDTH, HEIGHT = 1280, 800  # the output in pixels


def wait(predicate, label, timeout=10, show=None):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        value = predicate()
        if value:
            return value
        time.sleep(.05)
    raise AssertionError(label + (f': {show()}' if show else ''))


def main():
    if not os.environ.get('DISPLAY'):
        print('needs an X display (Xvfb) for the nested compositor', file=sys.stderr)
        return 77
    work = Path(tempfile.mkdtemp(prefix='w4w-labwc-'))
    runtime = work / 'runtime'
    ipc = work / 'ipc'
    config = work / 'config'
    runtime.mkdir(mode=0o700)
    ipc.mkdir(mode=0o700)
    config.mkdir()
    root = Path(__file__).resolve().parents[1]
    for name in ('rc.xml', 'menu.xml'):
        shutil.copy(root / 'wayland/labwc' / name, config / name)
    started = work / 'started'
    startup = work / 'startup.sh'
    startup.write_text(f'#!/bin/sh\nwlr-randr --output X11-1 --custom-mode {WIDTH}x{HEIGHT} --scale {SCALE}\n'
                       f'echo "$DISPLAY" > {started}\n')
    startup.chmod(0o755)
    env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), WIN4WINE_IPC=str(ipc), WLR_BACKENDS='x11',
               WLR_X11_OUTPUTS='1', WLR_RENDERER='pixman', WLR_NO_HARDWARE_CURSORS='1')
    log = (work / 'labwc.log').open('w')
    labwc = subprocess.Popen([LABWC, '-C', str(config), '-s', str(startup)], env=env, stdout=log,
                             stderr=subprocess.STDOUT, start_new_session=True)
    try:
        xdisplay = wait(lambda: started.exists() and started.read_text().strip(), 'compositor started', 30)
        time.sleep(1)  # the scale applies
        d = display.Display(xdisplay)
        run(d, ipc, labwc.pid)
        print('ok')
        return 0
    finally:
        os.killpg(labwc.pid, signal.SIGTERM)
        labwc.wait(10)
        log.close()
        if os.environ.get('KEEP'):
            print(f'kept {work}')
        else:
            shutil.rmtree(work, ignore_errors=True)


def run(d, ipc, compositor):
    root = d.screen().root
    atom = d.intern_atom

    def prop(w, name):
        p = w.get_full_property(atom(name), X.AnyPropertyType)
        return list(p.value) if p else []

    def make(title, x, y, width, height, cls=None, hwnd=None, pixel=0x406080, positioned=True, override=False,
             mapped=True, functions=None, transient=None, modal=False):
        w = root.create_window(x, y, width, height, 0, X.CopyFromParent, X.InputOutput, X.CopyFromParent,
                               background_pixel=pixel, override_redirect=override)
        w.set_wm_name(title)
        # Wine gives its windows' positions (labwc would place them otherwise)
        w.set_wm_normal_hints(flags=(Xutil.USPosition if positioned else 0) | Xutil.USSize,
                              x=x, y=y, width=width, height=height)
        if cls:
            # Wine's windows draw their own frames (no decorations)
            # (and, as winex11, the functions: all but "close" for a disabled window)
            flags, allowed = (2, 0) if functions is None else (3, functions)
            w.change_property(atom('_MOTIF_WM_HINTS'), atom('_MOTIF_WM_HINTS'), 32, [flags, allowed, 0, 0, 0])
            w.change_property(atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, cls.encode())
            w.change_property(atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [hwnd or w.id])
        if transient:
            w.set_wm_transient_for(transient)
        if modal:
            w.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32, [atom('_NET_WM_STATE_MODAL')])
        if mapped:
            w.map()
        d.flush()
        return w

    def geometry(w):
        g = w.get_geometry()
        t = w.translate_coords(root, 0, 0)
        return (-t.x, -t.y, g.width, g.height)

    def stacking():
        return [c.id for c in root.query_tree().children if c.get_attributes().map_state == X.IsViewable]

    def read(name):
        try:
            return (ipc / name).read_text()
        except FileNotFoundError:
            return ''

    def shown(x, y):
        """The output's pixel at X, Y (the nested compositor's window at 0,0 on DISPLAY;
        another connection in a process of its own, which python-xlib needs)"""
        return int(subprocess.run([sys.executable, '-c', PIXEL, str(x), str(y)], check=True,
                                  capture_output=True, text=True).stdout)

    def focus():
        f = d.get_input_focus().focus
        return f.id if hasattr(f, 'id') else f

    def move(x, y):
        """The pointer of the nested compositor's output to pixel X Y."""
        subprocess.run([sys.executable, '-c', MOVE, str(x), str(y)], check=True)
        time.sleep(.1)

    def click(x, y):
        """A click at X, Y of the output (the pointer of DISPLAY; a press right after
        the motion, in one batch of events, did not always reach the window)"""
        subprocess.run([sys.executable, '-c', CLICK, str(x), str(y)], check=True)

    def minimized(w):
        return f'{w.id:x}\t1\t' in read('windows.tsv')

    def command(text):
        temporary = ipc / 'test.tmp'
        temporary.write_text(text + '\n')
        temporary.replace(ipc / f'{time.monotonic_ns()}.cmd')

    # The output is in pixels for X; the root is that big.
    wait(lambda: root.get_geometry().width == WIDTH and root.get_geometry().height == HEIGHT, 'X space in pixels')

    desktop = make('desktop', 0, 0, WIDTH, HEIGHT, 'Progman')
    dock = make('taskbar', 0, HEIGHT - 45, WIDTH, 45, 'Shell_TrayWnd')
    wait(lambda: prop(root, '_NET_WORKAREA') == [0, 0, WIDTH, HEIGHT - 45], 'work area less the taskbar',
         show=lambda: prop(root, '_NET_WORKAREA'))
    wait(lambda: prop(root, '_GTK_WORKAREAS_D0') == [0, 0, WIDTH, HEIGHT - 45], 'work area per output',
         show=lambda: prop(root, '_GTK_WORKAREAS_D0'))

    native = make('native', 300, 200, 600, 300)
    wait(lambda: f'{native.id:x}\t0\t' in read('windows.tsv'), 'a Linux window is a task')
    assert f'{desktop.id:x}\t' not in read('windows.tsv') and f'{dock.id:x}\t' not in read('windows.tsv')
    wait(lambda: f'{native.id:x} 300 200 600 300 0 0 0 {WIDTH} {HEIGHT - 45}' in read('geometry.tsv'),
         'geometry in Win32 coordinates, exact X pixels')
    order = stacking()
    assert order.index(desktop.id) < order.index(native.id) < order.index(dock.id), ('stacking', order)

    # A frame from the proxy: its HWND in frames.tsv pairs it with the window.
    frame_hwnd = 0x400a0
    frame = make('frame', -32000, -32000, 1, 1, 'Win4WineProxy', frame_hwnd)
    (ipc / 'frames.tmp').write_text(f'{frame_hwnd:x} {native.id:x} 5 5 44 5 0 0 5 5\n')
    (ipc / 'frames.tmp').replace(ipc / 'frames.tsv')
    wait(lambda: geometry(frame) == (295, 156, 610, 349), 'the frame around its window')
    order = stacking()
    assert order.index(frame.id) + 1 == order.index(native.id), ('frame below its window', order)

    command(f'geometry {native.id:x} 100 120 500 250')
    wait(lambda: geometry(native) == (100, 120, 500, 250), 'geometry command')
    wait(lambda: geometry(frame) == (95, 76, 510, 299), 'the frame follows')

    # A window that asks for no decorations (a GTK header bar) says so to the
    # proxy and shows without a frame; one that wants them again has it back.
    x, y = 97, 200  # on the frame's left border
    wait(lambda: f'{native.id:x}\t0\t1\t1\tnative' in read('windows.tsv')
         or f'{native.id:x}\t0\t0\t1\tnative' in read('windows.tsv'), 'a frame wanted',
         show=lambda: read('windows.tsv'))
    frame.change_attributes(background_pixel=0x20c020)
    frame.clear_area()
    d.flush()
    wait(lambda: shown(x, y) == 0x20c020, 'the frame shows', show=lambda: hex(shown(x, y)))
    motif = atom('_MOTIF_WM_HINTS')
    for decorations, wanted, pixel in ((0, 0, 0x406080), (1, 1, 0x20c020), (2, 1, 0x20c020)):
        native.change_property(motif, motif, 32, [2, 0, decorations, 0, 0])
        d.flush()
        wait(lambda: any(line.split('\t')[0::3][:2] == [f'{native.id:x}', str(wanted)]
                         for line in read('windows.tsv').splitlines()), f'decorations {decorations}: {wanted}',
             show=lambda: read('windows.tsv'))
        wait(lambda: shown(x, y) == pixel, f'decorations {decorations}: the frame shown or not',
             show=lambda: hex(shown(x, y)))
        assert geometry(native) == (100, 120, 500, 250), ('the window stays', geometry(native))

    command(f'maximize {native.id:x}')
    # The work area less the frame, whose outer border goes past it when maximized (5 5 hidden)
    wait(lambda: geometry(native) == (0, 39, WIDTH, HEIGHT - 45 - 39), 'maximized into the work area')
    wait(lambda: f'{native.id:x} 0 39 {WIDTH} {HEIGHT - 45 - 39} 1 ' in read('geometry.tsv'), 'maximized flag')
    command(f'restore {native.id:x}')
    wait(lambda: geometry(native) == (100, 120, 500, 250), 'restored')
    # The same two as the proxy's 9th and 10th commands, both there when labwc looks
    os.kill(compositor, signal.SIGSTOP)
    (ipc / '32-9.cmd').write_text(f'maximize {native.id:x}\n')
    (ipc / '32-10.cmd').write_text(f'restore {native.id:x}\n')
    os.kill(compositor, signal.SIGCONT)
    wait(lambda: not list(ipc.glob('*.cmd')), 'commands taken')
    time.sleep(.3)
    assert geometry(native) == (100, 120, 500, 250), ('command 9 before 10', geometry(native))

    command(f'minimize {native.id:x}')
    wait(lambda: f'{native.id:x}\t1\t' in read('windows.tsv'), 'minimized')
    command(f'activate {native.id:x}')
    wait(lambda: f'{native.id:x}\t0\t' in read('windows.tsv'), 'activated again')

    # Wine writes the time of each key and click on its window: the stacking,
    # already right, is not written again. Then windows are activated and
    # minimized at random: X's order follows (minimized ones below the desktop).
    windows = [native] + [make(f'stack{i}', 300 + 20 * i, 300, 200, 100) for i in range(5)]
    for w in windows[1:]:
        wait(lambda: w.id in stacking(), 'a window for the stacking test')
    time.sleep(.5)
    root.change_attributes(event_mask=X.PropertyChangeMask)
    d.sync()

    def stacking_writes():
        d.sync()
        events = [d.next_event() for _ in range(d.pending_events())]
        return sum(e.type == X.PropertyNotify and e.atom == atom('_NET_CLIENT_LIST_STACKING') for e in events)

    stacking_writes()
    for i in range(10):
        windows[-1].change_property(atom('_NET_WM_USER_TIME'), Xatom.CARDINAL, 32, [1000 + i])
        d.sync()
        time.sleep(.02)
    time.sleep(.3)
    writes = stacking_writes()
    assert not writes, ('stacking written for keys and clicks', writes)
    chance = random.Random(203)
    up = [i for i in stacking() if i in {w.id for w in windows}]
    down = set()
    writes = 0
    for step in range(40):
        time.sleep(.55)  # sooner, an activation may count as the answer to the last one
        w = chance.choice(windows)
        if w.id in up and len(up) > 2 and chance.random() < .4:
            command(f'minimize {w.id:x}')
            up.remove(w.id)
            down.add(w.id)
        else:
            command(f'activate {w.id:x}')
            up = [i for i in up if i != w.id] + [w.id]
            down.discard(w.id)

        def follows():
            order = [i for i in stacking() if i != frame.id]
            at = order.index(desktop.id)
            seen = [i for i in order[at:] if i in up]
            return (set(order[:at]) == down and order[-1] == dock.id
                    and (seen == up or (w.id not in up and sorted(seen) == sorted(up))))
        wait(follows, f'stacking after step {step}', 3, show=lambda: (stacking(), desktop.id, up, down))
        up = [i for i in stacking() if i in up]  # the window activated after a minimized one
        order = stacking()
        if native.id in up:
            assert order.index(frame.id) + 1 == order.index(native.id), ('frame below its window', step, order)
        writes += stacking_writes()
        if os.environ.get('W4W_TRACE'):
            print('order', step, *[f'{i & 0xff:x}' for i in order])
    print(f'{writes} stacking updates for 40 changes of {len(windows)} windows')
    for w in windows[1:]:
        w.unmap()
    command(f'activate {native.id:x}')
    wait(lambda: native.id in stacking() and stacking().index(native.id) > stacking().index(desktop.id), 'activated')
    root.change_attributes(event_mask=0)

    # A Win32 topmost window stays above the others
    topmost = make('topmost', 50, 50, 200, 100, 'Topmost')
    d.flush()
    root.send_event(_state_message(d, topmost, 1, '_NET_WM_STATE_ABOVE'),
                    event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
    d.flush()
    wait(lambda: atom('_NET_WM_STATE_ABOVE') in prop(topmost, '_NET_WM_STATE'), 'above state kept')
    native.configure(stack_mode=X.Above)
    d.flush()
    command(f'activate {native.id:x}')
    time.sleep(.5)
    order = stacking()
    assert order.index(native.id) < order.index(topmost.id), ('topmost above', order)
    assert order[0] == desktop.id, ('desktop at the bottom', order)
    topmost.unmap()

    # The taskbar gets smaller: the work area follows, a maximized Linux window
    # with it, and Wine's own windows stay where Wine put them.
    wine = make('wine', 600, 600, 300, 180, 'Notepad')
    wait(lambda: geometry(wine) == (600, 600, 300, 180), 'a Wine window placed')
    command(f'maximize {native.id:x}')
    wait(lambda: geometry(native) == (0, 39, WIDTH, HEIGHT - 45 - 39), 'maximized again')
    # (Wine gives a window without a sizing frame its size as the smallest and largest)
    dock.set_wm_normal_hints(flags=Xutil.USPosition | Xutil.USSize | Xutil.PMinSize | Xutil.PMaxSize,
                             x=0, y=HEIGHT - 30, width=WIDTH, height=30, min_width=WIDTH, min_height=30,
                             max_width=WIDTH, max_height=30)
    dock.configure(y=HEIGHT - 30, height=30)
    d.flush()
    wait(lambda: prop(root, '_NET_WORKAREA') == [0, 0, WIDTH, HEIGHT - 30], 'the work area follows the taskbar',
         show=lambda: prop(root, '_NET_WORKAREA'))
    wait(lambda: geometry(native) == (0, 39, WIDTH, HEIGHT - 30 - 39), 'the maximized window follows',
         show=lambda: geometry(native))
    time.sleep(.5)
    assert geometry(dock) == (0, HEIGHT - 30, WIDTH, 30), ('the taskbar stays', geometry(dock))
    assert geometry(wine) == (600, 600, 300, 180), ('Wine places its windows', geometry(wine))
    assert prop(root, '_NET_WORKAREA') == [0, 0, WIDTH, HEIGHT - 30], 'the work area settles'
    command(f'restore {native.id:x}')

    # A Linux window without a position takes Windows' next default-window slot
    # once its frame is known (6 and 45 pixels: 4 and 30 in layout coordinates).
    placed = make('placed', 0, 0, 300, 200, positioned=False)
    wait(lambda: f'{placed.id:x}\t0\t' in read('windows.tsv'), 'another Linux window')
    (ipc / 'frames.tmp').write_text(f'{frame_hwnd:x} {native.id:x} 5 5 44 5 0 0 5 5\n'
                                    f'{frame_hwnd + 4:x} {placed.id:x} 6 6 45 6 0 0 6 6\n')
    (ipc / 'frames.tmp').replace(ipc / 'frames.tsv')
    make('frame2', -32000, -32000, 1, 1, 'Win4WineProxy', frame_hwnd + 4)
    # layout: 22 right and 29 down from the work area, inside the frame's borders
    wait(lambda: geometry(placed)[:2] == (int((22 + 4) * SCALE + .5), int((29 + 30) * SCALE + .5)),
         'the first default-window slot', show=lambda: geometry(placed))

    # One without decorations takes the next slot, as far on as a framed one.
    bare = make('bare', 0, 0, 300, 200, positioned=False, mapped=False)
    bare.change_property(motif, motif, 32, [2, 0, 0, 0, 0])
    bare.map()
    d.flush()
    wait(lambda: f'{bare.id:x}\t0\t' in read('windows.tsv'), 'a window without decorations')
    (ipc / 'frames.tmp').write_text(f'{frame_hwnd:x} {native.id:x} 5 5 44 5 0 0 5 5\n'
                                    f'{frame_hwnd + 4:x} {placed.id:x} 6 6 45 6 0 0 6 6\n'
                                    f'{frame_hwnd + 8:x} {bare.id:x} 0 0 0 0 0 0 0 0\n')
    (ipc / 'frames.tmp').replace(ipc / 'frames.tsv')
    make('frame3', -32000, -32000, 1, 1, 'Win4WineProxy', frame_hwnd + 8)
    wait(lambda: geometry(bare)[:2] == (int(44 * SCALE + .5), int(58 * SCALE + .5)),
         'the second default-window slot', show=lambda: geometry(bare))
    bare.unmap()

    # Wine's window regions: only the shape shows (the desktop shows around
    # it), at its exact pixel on the scale 1.5 output (101 is between two
    # layout pixels).
    for w in (native, placed, wine):
        w.unmap()
    shaped = make('shaped', 101, 101, 60, 60, 'Region', pixel=0xc02020)
    shaped.shape_rectangles(shape.SO.Set, shape.SK.Bounding, X.Unsorted, 0, 0, [(0, 0, 30, 60)])
    d.flush()
    wait(lambda: shown(101 + 10, 101 + 10) == 0xc02020, 'a shaped window shows',
         show=lambda: hex(shown(111, 111)))
    wait(lambda: shown(101 + 45, 101 + 10) == 0x406080, 'nothing outside its shape',
         show=lambda: hex(shown(146, 111)))
    assert shown(101, 101) == 0xc02020 and shown(100, 101) == 0x406080 and shown(101, 100) == 0x406080, \
        ('exact pixel position', hex(shown(100, 101)), hex(shown(101, 100)), hex(shown(101, 101)))
    shaped.unmap()

    # A Wine tooltip (override-redirect) leaves a Linux window the keyboard.
    native.map()
    d.flush()
    command(f'activate {native.id:x}')
    wait(lambda: d.get_input_focus().focus == native, 'the Linux window has the keyboard',
         show=lambda: d.get_input_focus().focus)
    tip = make('tooltip', 400, 400, 80, 20, override=True)
    time.sleep(.5)
    assert d.get_input_focus().focus == native, ('the keyboard stays', d.get_input_focus().focus, tip)

    # The windows so far go: the next tests click.
    for child in root.query_tree().children:
        if child.id not in (desktop.id, dock.id) and child.get_attributes().map_state == X.IsViewable:
            child.unmap()
    d.flush()
    time.sleep(.5)

    # A Linux window minimized and activated again within milliseconds
    # (its taskbar button): shown and active, not left minimized.
    other = make('other', 700, 100, 300, 200)
    wait(lambda: f'{other.id:x}\t0\t' in read('windows.tsv'), 'other')
    native = make('native', 300, 200, 300, 200)
    wait(lambda: f'{native.id:x}\t0\t' in read('windows.tsv'), 'native')
    command(f'activate {native.id:x}')
    wait(lambda: focus() == native.id, 'native has the keyboard', show=focus)
    bad = 0
    for i in range(10):
        command(f'minimize {native.id:x}')
        time.sleep(.003)
        command(f'activate {native.id:x}')
        time.sleep(.5)
        if minimized(native) or focus() != native.id:
            bad += 1
            command(f'activate {native.id:x}')
            wait(lambda: focus() == native.id, 'native has the keyboard again', show=focus)
    assert not bad, ('left minimized or inactive', bad, 'of 10')
    # An activation older than the user's move to another window is still dropped
    temporary = ipc / 'test.tmp'
    temporary.write_text(f'activate {native.id:x}\n')
    time.sleep(.05)
    click(800, 200)
    wait(lambda: focus() == other.id, 'a click gives the keyboard', show=focus)
    temporary.replace(ipc / f'{time.monotonic_ns()}.cmd')
    time.sleep(.4)
    assert focus() == other.id, ('an older activation is dropped', focus())
    other.unmap(); native.unmap(); d.flush()
    time.sleep(.3)

    def activate_message(w):
        """Wine asks the window manager to activate W"""
        from Xlib.protocol import event
        root.send_event(event.ClientMessage(window=w, client_type=atom('_NET_ACTIVE_WINDOW'),
                                            data=(32, [1, X.CurrentTime, 0, 0, 0])),
                        event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
        d.flush()

    def above(a, b):
        order = stacking()
        return order.index(a.id) > order.index(b.id)

    # The owner of a modal dialog, clicked: it comes to the front with the
    # dialog, which keeps the keyboard. A Wine owner is disabled (no "close"
    # among _MOTIF_WM_HINTS's functions); a Linux dialog is _NET_WM_STATE_MODAL.
    bystander = make('bystander', 850, 400, 300, 200)
    for kind in ('wine', 'linux'):
        wine = kind == 'wine'
        owner = make('owner', 100, 100, 500, 400, 'Notepad' if wine else None, functions=0x3e if wine else None)
        wait(lambda: owner.id in stacking(), 'owner')
        if wine:
            activate_message(owner)
        else:
            wait(lambda: f'{owner.id:x}\t0\t' in read('windows.tsv'), 'owner is a task')
            command(f'activate {owner.id:x}')
        wait(lambda: focus() == owner.id, f'{kind}: the owner has the keyboard', show=focus)
        if wine:
            owner.change_property(atom('_MOTIF_WM_HINTS'), atom('_MOTIF_WM_HINTS'), 32, [3, 0x1e, 0, 0, 0])
        dialog = make('dialog', 250, 200, 200, 150, '#32770' if wine else None, pixel=0x804020,
                      functions=0x3e if wine else None, transient=owner, modal=not wine)
        wait(lambda: dialog.id in stacking(), 'dialog')
        if wine:
            activate_message(dialog)
        wait(lambda: focus() == dialog.id, f'{kind}: the dialog has the keyboard', show=focus)
        for step in ('click', 'click again'):
            click(120, 120)  # the owner, beside the dialog
            time.sleep(.4)
            assert focus() == dialog.id, (kind, step, 'the dialog keeps the keyboard', hex(focus()),
                                          hex(owner.id), hex(dialog.id))
            assert above(dialog, owner), (kind, step, 'the dialog stays above its owner')
        # From another window: the owner's click brings both up, the dialog active
        click(900, 450)
        wait(lambda: focus() == bystander.id, f'{kind}: another window takes the keyboard', show=focus)
        wait(lambda: above(bystander, dialog), f'{kind}: another window above')
        click(120, 120)
        wait(lambda: focus() == dialog.id, f'{kind}: back to the dialog by its owner', show=lambda: hex(focus()))
        wait(lambda: above(dialog, owner) and above(owner, bystander), f'{kind}: both in front')
        if not wine:
            # the taskbar button and Alt+Tab choose the owner too
            for op in ('activate', 'switch'):
                click(900, 450)
                wait(lambda: focus() == bystander.id, f'{kind}: another window again', show=focus)
                command(f'{op} {owner.id:x}')
                wait(lambda: focus() == dialog.id, f'{kind}: {op} of the owner gives the dialog',
                     show=lambda: hex(focus()))
        else:
            # Wine's own request for the owner is Wine's business
            activate_message(owner)
            wait(lambda: focus() == owner.id, 'wine: Wine may activate the owner', show=lambda: hex(focus()))
            time.sleep(.6)  # not an answer to the dialog's last activation (late_answer)
            activate_message(dialog)
            wait(lambda: focus() == dialog.id, 'wine: and the dialog again', show=lambda: hex(focus()))
        # The dialog closes: the owner is enabled and active again
        if wine:
            owner.change_property(atom('_MOTIF_WM_HINTS'), atom('_MOTIF_WM_HINTS'), 32, [3, 0x3e, 0, 0, 0])
        dialog.unmap()
        d.flush()
        if wine:
            activate_message(owner)
        wait(lambda: focus() == owner.id, f'{kind}: the owner after the dialog', show=lambda: hex(focus()))
        click(120, 120)
        time.sleep(.3)
        assert focus() == owner.id, (kind, 'an enabled owner takes its click')
        owner.unmap()
        d.flush()
        time.sleep(.3)
    bystander.unmap()
    d.flush()

    # The Start menu open for a while, then a click on a window: Explorer
    # closes the menu and activates the taskbar, and Wine asks for it just
    # after the click. The clicked window keeps the keyboard.
    app = make('app', 100, 100, 300, 200)
    wait(lambda: f'{app.id:x}\t0\t' in read('windows.tsv'), 'app')
    frame = make('frame', -32000, -32000, 1, 1, 'Win4WineProxy', 0x500a0)  # the proxy's, for the app
    (ipc / 'frames.tmp').write_text(f'500a0 {app.id:x} 5 5 44 5 0 0 5 5\n')
    (ipc / 'frames.tmp').replace(ipc / 'frames.tsv')
    wait(lambda: frame.get_geometry().width == 310, 'the frame around the app')
    wineapp = make('wineapp', 500, 100, 300, 200, 'Notepad')
    wait(lambda: wineapp.id in stacking(), 'wineapp')
    root.change_attributes(event_mask=X.PropertyChangeMask)

    def named():
        """How often the root's _NET_ACTIVE_WINDOW was written since"""
        d.sync()
        events = [d.next_event() for _ in range(d.pending_events())]
        return sum(e.type == X.PropertyNotify and e.atom == atom('_NET_ACTIVE_WINDOW') for e in events)

    for managed in (True, False):  # XP's menu takes the keyboard; ReactOS's leaves it to the taskbar
        for target, x in ((app, 150), (wineapp, 550)):
            label = f'menu {"managed" if managed else "unmanaged"}, {target.get_wm_name()}'
            click(20, HEIGHT - 20)  # the Start button
            wait(lambda: focus() == dock.id, f'{label}: the taskbar has the keyboard', show=lambda: hex(focus()))
            menu = make('menu', 0, HEIGHT - 45 - 300, 200, 300, 'DV2ControlHost' if managed else 'BaseBar',
                        pixel=0xc0c0c0, override=not managed)
            wait(lambda: menu.id in stacking(), 'menu')
            if managed:
                activate_message(menu)
                wait(lambda: focus() == menu.id, f'{label}: the menu has the keyboard', show=lambda: hex(focus()))
            time.sleep(1.2)
            click(x, 150)
            wait(lambda: focus() == target.id, f'{label}: the clicked window has the keyboard',
                 show=lambda: hex(focus()))
            menu.unmap()
            named()
            activate_message(dock)
            time.sleep(.4)
            assert focus() == target.id, (label, 'the taskbar took the keyboard back', hex(focus()))
            assert named(), (label, 'the window is named to Wine again')
            # after the user's next move, the taskbar's request is its own again
            click(x, 150)
            time.sleep(.2)
            activate_message(dock)
            wait(lambda: focus() == dock.id, f'{label}: the taskbar asks later', show=lambda: hex(focus()))
            click(x, 150)
            wait(lambda: focus() == target.id, f'{label}: back', show=lambda: hex(focus()))
            time.sleep(.6)
    root.change_attributes(event_mask=0)
    app.unmap(); frame.unmap(); wineapp.unmap(); d.flush()

    # Menus and tooltips keep X's order: the lower one, shown last, stays below.
    low = make('low', 600, 300, 200, 120, cls='Tip', hwnd=0x71, pixel=0xc02020, override=True, mapped=False)
    high = make('high', 640, 330, 60, 60, cls='Tip', hwnd=0x72, pixel=0x20c020, override=True)
    wait(lambda: shown(660, 350) == 0x20c020, 'menus: the upper one', show=lambda: hex(shown(660, 350)))
    low.map(); d.flush()
    wait(lambda: shown(620, 310) == 0xc02020, 'menus: the lower one', show=lambda: hex(shown(620, 310)))
    time.sleep(.3)
    assert stacking().index(low.id) < stacking().index(high.id) and shown(660, 350) == 0x20c020, \
        ('menus: the order on the screen', hex(shown(660, 350)), stacking())
    low.destroy(); high.destroy(); d.flush()

    # pids.tsv: each Linux window's process (Task Manager's "Go To Process"),
    # as the X server and the compositor know it, not as the client says
    # (_NET_WM_PID); Wine's windows are not in it; a closed window's line goes.
    def pids():
        return dict(line.split('\t') for line in read('pids.tsv').splitlines())

    def listed():
        return [line.split('\t')[0] for line in read('windows.tsv').splitlines()]

    mine = make('mine', 100, 100, 200, 100)
    wait(lambda: pids().get(f'{mine.id:x}') == str(os.getpid()), 'pids.tsv: this process', show=pids)
    assert f'{dock.id:x}' not in pids() and f'{desktop.id:x}' not in pids(), ('Wine windows in pids.tsv', pids())
    client = subprocess.Popen([sys.executable, '-c', XCLIENT], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              text=True, env=dict(os.environ, DISPLAY=d.get_display_name()))
    try:
        xid = f'{int(client.stdout.readline()):x}'
        wait(lambda: pids().get(xid) == str(client.pid), 'pids.tsv: an X client', show=pids)
        assert sorted(pids()) == sorted(listed()), ('pids.tsv has the windows of windows.tsv', pids(), listed())
    finally:
        client.stdin.close()
        client.wait(10)
    wait(lambda: xid not in pids() and xid not in listed(), 'pids.tsv: the closed X window goes', show=pids)
    assert pids().get(f'{mine.id:x}') == str(os.getpid()), pids()

    foot = shutil.which('foot')
    if foot:
        runtime = ipc.parent / 'runtime'
        socket = [p.name for p in runtime.glob('wayland-*') if not p.name.endswith('.lock')][0]
        app_id = 'w4w-pid-test'

        def wayland_id():
            return [line.split('\t')[0] for line in read('classes.tsv').splitlines() if line.endswith('\t' + app_id)]

        env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), WAYLAND_DISPLAY=socket)
        env.pop('DISPLAY', None)
        client = subprocess.Popen([foot, '--config=/dev/null', f'--app-id={app_id}', 'sleep', '600'], env=env,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            wid = wait(wayland_id, 'a Wayland client is a task', 20, show=lambda: read('classes.tsv'))[0]
            wait(lambda: pids().get(wid) == str(client.pid), 'pids.tsv: a Wayland client', show=pids)
            # Out of an X window (a Wine tooltip or taskbar button) into the
            # Wayland one: X's pointer goes along (Wine asks where it is), and
            # does not stay where the last motion in the window was.
            box = next(line.split() for line in read('geometry.tsv').splitlines() if line.startswith(wid))
            inside = int(box[1]) + int(box[3]) // 2, int(box[2]) + int(box[4]) // 2
            button = make('button', 20, 20, 60, 40, cls='Button', hwnd=0x777, override=True)
            move(30, 30)
            move(40, 40)
            wait(lambda: (root.query_pointer().root_x, root.query_pointer().root_y) == (40, 40), 'pointer in the X window')
            move(*inside)
            wait(lambda: abs(root.query_pointer().root_x - inside[0]) <= 1
                 and abs(root.query_pointer().root_y - inside[1]) <= 1, 'pointer in the Wayland window',
                 show=lambda: (root.query_pointer(), inside))
            button.unmap(); d.flush()
        finally:
            client.terminate()
            client.wait(10)
        wait(lambda: wid not in pids() and wid not in listed(), 'pids.tsv: the closed Wayland window goes',
             show=pids)
    else:
        print('pids.tsv: no foot, a Wayland client is not checked')

    # "kill ID PID" (Task Manager's "End Task" for a window that does not
    # answer): nothing unless PID is the window's process as pids.tsv has it;
    # then the process is killed and its window goes. Never a Wine window.
    def kill_checks(label, client, wid):
        for wrong in (client.pid + 1, 1, 0, -1, os.getpid()):
            command(f'kill {wid} {wrong}')
        command(f'kill {wid}')
        command(f'kill {dock.id:x} {client.pid}')
        command(f'kill {mine.id:x} {client.pid}')
        time.sleep(1)
        assert client.poll() is None, (label, 'killed by a kill that names another process', client.poll())
        assert wid in listed() and pids().get(wid) == str(client.pid), (label, pids(), listed())
        command(f'kill {wid} {client.pid}')
        assert client.wait(10) == -signal.SIGKILL, (label, 'not killed', client.returncode)
        wait(lambda: wid not in pids() and wid not in listed(), f'{label}: the killed window goes', show=pids)

    client = subprocess.Popen([sys.executable, '-c', XCLIENT], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              text=True, env=dict(os.environ, DISPLAY=d.get_display_name()))
    try:
        xid = f'{int(client.stdout.readline()):x}'
        wait(lambda: pids().get(xid) == str(client.pid), 'kill: an X client', show=pids)
        kill_checks('kill: an X client', client, xid)
    finally:
        client.kill()
        client.wait(10)
    if foot:
        client = subprocess.Popen([foot, '--config=/dev/null', f'--app-id={app_id}', 'sleep', '600'], env=env,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            wid = wait(wayland_id, 'kill: a Wayland client is a task', 20, show=lambda: read('classes.tsv'))[0]
            wait(lambda: pids().get(wid) == str(client.pid), 'kill: a Wayland client', show=pids)
            kill_checks('kill: a Wayland client', client, wid)
        finally:
            client.kill()
            client.wait(10)
    else:
        print('kill: no foot, a Wayland client is not checked')
    wait(lambda: pids().get(f'{mine.id:x}') == str(os.getpid()), 'kill: the other windows stay', show=pids)

    # hung.tsv: a window that is asked to close and does not answer the ping
    # after it within a second, as "ID 0 CLOSES 0", until it answers or goes.
    # Neither one that answers but stays open, nor one that knows no pings.
    def hung():
        return {line.split('\t')[0]: line.split('\t')[1:] for line in read('hung.tsv').splitlines()} \
            if (ipc / 'hung.tsv').exists() else {}

    clients = {}
    try:
        for kind, program in (('answers', XPING), ('no pings', XCLIENT)):
            client = subprocess.Popen([sys.executable, '-c', program], stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, text=True,
                                      env=dict(os.environ, DISPLAY=d.get_display_name()))
            clients[f'{int(client.stdout.readline()):x}'] = client
        xid, silent = clients
        if foot:
            client = subprocess.Popen([foot, '--config=/dev/null', f'--app-id={app_id}', 'sleep', '600'], env=env,
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            wid = wait(wayland_id, 'hung: a Wayland client is a task', 20, show=lambda: read('classes.tsv'))[0]
            clients[wid] = client
        wait(lambda: all(c in listed() for c in clients), 'hung: the clients are tasks',
             show=lambda: (listed(), {c: p.poll() for c, p in clients.items()}, [hex(c) for c in stacking()]))
        command(f'close {xid}')
        time.sleep(1.5)
        assert not hung() and clients[xid].poll() is None, ('hung: a window that answers', hung())
        stopped = [c for c in clients if c != silent]
        for client in clients.values():
            client.send_signal(signal.SIGSTOP)
        time.sleep(.2)
        # (a window without WM_DELETE_WINDOW is not asked but killed by the X server)
        for c in stopped:
            command(f'close {c}')
        wait(lambda: sorted(hung()) == sorted(stopped), 'hung: the stopped windows', 4, show=hung)
        assert hung()[xid] == ['0', '1', '0'], hung()
        command(f'close {xid}')
        wait(lambda: hung()[xid] == ['0', '2', '0'], 'hung: asked again', 4, show=hung)
        until = time.monotonic() + 11  # wlroots gives a ping up after 10 seconds
        while time.monotonic() < until:
            assert sorted(hung()) == sorted(stopped), ('hung: still stopped', hung())
            time.sleep(.1)
        clients[xid].send_signal(signal.SIGCONT)
        wait(lambda: xid not in hung(), 'hung: it answers again', 4, show=hung)
        if foot:
            assert wid in hung(), hung()
            clients[wid].kill()
        wait(lambda: not hung(), 'hung: the killed window goes', 4, show=hung)
    finally:
        for client in clients.values():
            client.kill()
            client.wait(10)

    # A Wine window whose thread hangs: pinged when it becomes active, listed
    # with its HWND, then covered by the ghost that the proxy names in
    # ghosts.tsv, until it answers.
    client = subprocess.Popen([sys.executable, '-c', XPING, '0x9a'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              text=True, env=dict(os.environ, DISPLAY=d.get_display_name()))
    ghost = None
    try:
        wine = d.create_resource_object('window', int(client.stdout.readline()))
        wid = f'{wine.id:x}'
        wait(lambda: focus() == wine.id, 'ghost: the Wine window is active', show=focus)
        time.sleep(1.5)
        assert not hung(), ('ghost: it answers', hung())
        client.send_signal(signal.SIGSTOP)
        click(350, 350)
        wait(lambda: hung() == {wid: ['9a', '0', '0']}, 'ghost: listed', 4, show=hung)
        (ipc / 'ghosts.tsv').write_text('9b 9a\n')
        ghost = make('ghost', 300, 300, 200, 100, cls='Ghost', hwnd=0x9b)
        wait(lambda: hung() == {wid: ['9a', '0', '1']} and focus() == ghost.id, 'ghost: in its place, active', 4,
             show=lambda: (hung(), focus()))
        wait(lambda: stacking().index(wine.id) < stacking().index(ghost.id), 'ghost: above', 4, show=stacking)
        ghost.configure(x=420, y=360)
        d.flush()
        wait(lambda: geometry(ghost)[:2] == (420, 360), 'ghost: moved', 4, show=lambda: geometry(ghost))
        client.send_signal(signal.SIGCONT)
        wait(lambda: not hung() and focus() == wine.id and geometry(wine)[:2] == (420, 360),
             'ghost: the window is back where it was', 4, show=lambda: (hung(), focus(), geometry(wine)))
        ghost.destroy()
        ghost = None
        d.flush()
        # A ghost that goes first (the program was ended) leaves nothing behind.
        client.send_signal(signal.SIGSTOP)
        click(450, 400)
        wait(lambda: wid in hung(), 'ghost: listed again', 4, show=hung)
        client.kill()
        wait(lambda: not hung(), 'ghost: the ended program goes', 4, show=hung)
    finally:
        if ghost:
            ghost.destroy()
            d.flush()
        client.kill()
        client.wait(10)
    mine.unmap(); d.flush()
    wait(lambda: f'{mine.id:x}' not in pids(), 'pids.tsv: the unmapped window goes', show=pids)

    # fcitx5 before 5.1.13 can leave a request in its queue until its next event
    server = root.create_window(-5, -5, 1, 1, 0, X.CopyFromParent, override_redirect=True)
    server.set_selection_owner(atom('@server=fcitx'), X.CurrentTime)
    d.sync()

    def wakes(seconds):
        started, times = time.monotonic(), []
        while time.monotonic() - started < seconds:
            while d.pending_events():
                e = d.next_event()
                if e.type == X.ClientMessage and e.window == server and e.client_type == atom('_WIN4WINE_WAKE'):
                    times.append(round(time.monotonic() - started, 2))
            time.sleep(.01)
        return times

    wakes(2)
    assert wakes(1.5) == [], 'the keyboard stays: no message'
    make('Wake', 300, 200, 200, 150, 'Wake', 0x7001)
    times = wakes(2.5)
    assert 2 <= len(times) <= 4 and .1 < times[0] < 1 and .9 < times[-1] < 2, times


XCLIENT = '''import sys
from Xlib import X, Xatom, display
d = display.Display()
w = d.screen().root.create_window(700, 100, 200, 100, 0, X.CopyFromParent, X.InputOutput, X.CopyFromParent,
                                  background_pixel=0x804020)
w.set_wm_name('xclient')
w.change_property(d.intern_atom('_NET_WM_PID'), Xatom.CARDINAL, 32, [1])  # not what it says
w.map()
d.sync()
print(w.id, flush=True)
sys.stdin.read()
'''

XPING = '''import sys
from Xlib import X, Xatom, display
from Xlib.protocol import event
d = display.Display()
root = d.screen().root
w = root.create_window(300, 300, 200, 100, 0, X.CopyFromParent, X.InputOutput, X.CopyFromParent,
                       background_pixel=0x208040)
w.set_wm_name('xping')
w.set_wm_protocols([d.intern_atom('WM_DELETE_WINDOW'), d.intern_atom('_NET_WM_PING')])
if len(sys.argv) > 1:  # stands for a Wine window with this HWND
    w.set_wm_normal_hints(flags=3, x=300, y=300, width=200, height=100)
    w.change_property(d.intern_atom('_MOTIF_WM_HINTS'), d.intern_atom('_MOTIF_WM_HINTS'), 32, [2, 0, 0, 0, 0])
    w.change_property(d.intern_atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, b'App')
    w.change_property(d.intern_atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [int(sys.argv[1], 16)])
w.map()
d.sync()
print(w.id, flush=True)
while True:
    e = d.next_event()
    if e.type == X.ClientMessage and e.data[1][0] == d.intern_atom('_NET_WM_PING'):
        root.send_event(event.ClientMessage(window=root, client_type=e.client_type, data=e.data),
                        event_mask=X.SubstructureNotifyMask | X.SubstructureRedirectMask)
        d.flush()
'''

CLICK = '''import sys, time
from Xlib import X, display
from Xlib.ext import xtest
x, y = map(int, sys.argv[1:])
d = display.Display()
xtest.fake_input(d, X.MotionNotify, x=x, y=y)
d.sync()
time.sleep(.1)
xtest.fake_input(d, X.ButtonPress, 1)
d.sync()
time.sleep(.05)
xtest.fake_input(d, X.ButtonRelease, 1)
d.sync()
'''

MOVE = '''import sys
from Xlib import X, display
from Xlib.ext import xtest
d = display.Display()
xtest.fake_input(d, X.MotionNotify, x=int(sys.argv[1]), y=int(sys.argv[2]))
d.sync()
'''

PIXEL = '''import sys
from Xlib import X, display
x, y = map(int, sys.argv[1:])
image = display.Display().screen().root.get_image(x, y, 1, 1, X.ZPixmap, 0xffffffff)
print(int.from_bytes(image.data[:4], 'little') & 0xffffff)
'''


def _state_message(d, w, action, name):
    from Xlib.protocol import event
    return event.ClientMessage(window=w, client_type=d.intern_atom('_NET_WM_STATE'),
                               data=(32, [action, d.intern_atom(name), 0, 1, 0]))


if __name__ == '__main__':
    sys.exit(main())
