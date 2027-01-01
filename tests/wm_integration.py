#!/usr/bin/env python3
"""Run against an isolated X display where bridge-wm is already running."""
import os
import subprocess
from pathlib import Path
import time
from Xlib import X, Xatom, display, protocol

ipc = Path(os.environ['XP_BRIDGE_DIR'])
d = display.Display()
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

def prop(w, name):
    p = w.get_full_property(atom(name), X.AnyPropertyType)
    return list(p.value) if p else []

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

windows = []
try:
    g = root.get_geometry()
    desktop = make('test desktop', 0, 0, g.width, g.height, 'PROGMAN')
    dock = make('test tray', 0, g.height-32, g.width, 32, 'Shell_TrayWnd')
    first = make('native first', 30, 40, 300, 200)
    second = make('native second', 360, 40, 300, 200)
    windows = [desktop, dock, first, second]
    second.set_wm_protocols([atom('WM_DELETE_WINDOW')])
    wait(lambda: prop(root, '_NET_WORKAREA') == [0, 0, g.width, g.height-32], 'taskbar workarea')
    wait(lambda: f'{first.id:x}\t' in (ipc / 'windows.tsv').read_text(), 'native snapshot')
    assert f'{dock.id:x}\t' not in (ipc / 'windows.tsv').read_text()
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [second.id], 'initial focus')
    first.configure(x=70, y=80)
    d.flush()
    def configured():
        found = False
        while d.pending_events():
            event = d.next_event()
            if event.type == X.ConfigureNotify and event.window.id == first.id and event.send_event:
                found |= (event.x, event.y, event.width, event.height) == (70, 80, 300, 200)
        return found
    wait(configured, 'synthetic ConfigureNotify has root coordinates')
    subprocess.run(['xdotool', 'key', 'alt+Tab'], check=True)
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [first.id], 'Alt+Tab cycles native windows')
    subprocess.run(['xdotool', 'key', 'alt+shift+Tab'], check=True)
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [second.id], 'reverse Alt+Tab')
    # Under a native client the Windows key and Ctrl+Esc go to the proxy,
    # which enters them into Wine; the client keeps the keyboard.
    def shell_keys(text):
        path = ipc / 'shellkeys.tsv'
        return lambda: path.exists() and path.read_text() == text
    subprocess.run(['xdotool', 'key', 'super+r'], check=True)
    wait(shell_keys('windows 52\n'), 'Win+R passed to the proxy')
    subprocess.run(['xdotool', 'key', 'super'], check=True)
    wait(shell_keys('windows 52\nwindows\n'), 'Windows key passed to the proxy')
    subprocess.run(['xdotool', 'key', 'ctrl+Escape'], check=True)
    wait(shell_keys('windows 52\nwindows\nctrl-escape\n'), 'Ctrl+Esc passed to the proxy')
    assert d.get_input_focus().focus.id == second.id, 'native client keeps the keyboard'
    # A click on the desktop gives it the keyboard, and no task stays active.
    subprocess.run(['xdotool', 'mousemove', str(g.width - 100), str(g.height - 100), 'click', '1'], check=True)
    wait(lambda: d.get_input_focus().focus.id == desktop.id, 'desktop click takes the keyboard')
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [0], 'no active task on the desktop')
    subprocess.run(['xdotool', 'key', 'super'], check=True)
    time.sleep(.3)
    assert (ipc / 'shellkeys.tsv').read_text().endswith('\nctrl-escape\n'), 'Wine windows get the Windows key themselves'
    # Alt+F4 with only the desktop holding the keyboard: XP's "Turn off
    # computer", which the proxy asks the desktop for.
    subprocess.run(['xdotool', 'key', 'alt+F4'], check=True)
    wait(shell_keys('windows 52\nwindows\nctrl-escape\nalt-f4\n'), 'Alt+F4 on the desktop passed to the proxy')
    # XP's Show Desktop raises a WorkerW as large as the screen, which Wine
    # puts in full screen: it stays below the taskbar, and Alt+F4 on it is
    # the desktop's, as closing it would take the icons with it.
    worker = root.create_window(0, 0, g.width, g.height, 0, X.CopyFromParent, X.InputOutput, X.CopyFromParent)
    worker.change_property(atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, b'WorkerW')
    worker.change_property(atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [worker.id])
    worker.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32, [atom('_NET_WM_STATE_FULLSCREEN')])
    worker.map()
    windows.append(worker)
    d.flush()
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [worker.id], 'Show Desktop window focused')
    def above(upper, lower):
        order = [w.id for w in root.query_tree().children]
        return order.index(upper.id) > order.index(lower.id)
    wait(lambda: above(dock, worker) and above(worker, desktop), 'taskbar above the Show Desktop window')
    subprocess.run(['xdotool', 'key', 'alt+F4'], check=True)
    wait(shell_keys('windows 52\nwindows\nctrl-escape\nalt-f4\nalt-f4\n'), 'Alt+F4 on Show Desktop passed to the proxy')
    worker.destroy()
    windows.remove(worker)
    d.flush()
    for index, (op, target) in enumerate((('minimize', first), ('activate', first), ('close', second))):
        (ipc / f'test-{index}.tmp').write_text(f'{op} {target.id:x}\n')
        (ipc / f'test-{index}.tmp').replace(ipc / f'test-{index}.cmd')
        if op == 'minimize':
            wait(lambda: prop(target, 'WM_STATE')[:1] == [3], 'minimize')
            wait(lambda: f'{target.id:x}\t1\t' in (ipc / 'windows.tsv').read_text(), 'retain iconic identity')
        elif op == 'activate':
            wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [target.id], 'restore/focus')
            assert target.get_attributes().map_state == X.IsViewable
        else:
            def received_close():
                found = False
                while d.pending_events():
                    event = d.next_event()
                    if event.type == X.ClientMessage and event.client_type == atom('WM_PROTOCOLS'):
                        found |= event.data[1][0] == atom('WM_DELETE_WINDOW')
                return found
            wait(received_close, 'WM_DELETE_WINDOW delivered')
    second.destroy()
    windows.remove(second)
    d.flush()
    wait(lambda: f'{second.id:x}\t' not in (ipc / 'windows.tsv').read_text(), 'second removed')
    # A click in the owner of a modal dialog leaves the dialog active, and the
    # owner is next once it closes, not the window that was used before.
    # Wine marks its disabled owners by the functions in _MOTIF_WM_HINTS.
    for kind in ('Linux', 'Wine'):
        cls = 'Test' if kind == 'Wine' else None
        owner = make(f'{kind} owner', 400, 300, 300, 200, cls)
        windows.append(owner)
        wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [owner.id], f'{kind} owner active')
        dialog = root.create_window(600, 420, 200, 120, 0, X.CopyFromParent, X.InputOutput, X.CopyFromParent)
        windows.append(dialog)
        dialog.set_wm_transient_for(owner)
        if kind == 'Wine':
            dialog.change_property(atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, b'#32770')
            dialog.change_property(atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [dialog.id])
            hints = atom('_MOTIF_WM_HINTS')
            owner.change_property(hints, hints, 32, [3, 4, 0, 0, 0])
            dialog.change_property(hints, hints, 32, [3, 4 | 32, 0, 0, 0])
        else:
            dialog.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32, [atom('_NET_WM_STATE_MODAL')])
        dialog.map()
        d.flush()
        wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [dialog.id], f'{kind} dialog active')
        subprocess.run(['xdotool', 'mousemove', '100', '250', 'click', '1'], check=True)
        wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [first.id], 'other window active')
        for _ in range(2):
            subprocess.run(['xdotool', 'mousemove', '430', '330', 'click', '1'], check=True)
            time.sleep(.3)
            wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [dialog.id], f'{kind} dialog active after a click in its owner')
            assert d.get_input_focus().focus.id == dialog.id
        if kind == 'Wine': owner.change_property(hints, hints, 32, [3, 4 | 32, 0, 0, 0])
        dialog.destroy()
        windows.remove(dialog)
        d.flush()
        wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [owner.id], f'{kind} owner active after its dialog')
        owner.destroy()
        windows.remove(owner)
        d.flush()
        wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [first.id], f'{kind} owner closed')
    # Explorer asks for its taskbar as it closes the Start menu, just after a
    # click elsewhere: the clicked window stays active. After a key it may.
    def ask_for_taskbar():
        root.send_event(protocol.event.ClientMessage(window=dock, client_type=atom('_NET_ACTIVE_WINDOW'),
                                                     data=(32, [2, 0, 0, 0, 0])),
                        event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
        d.flush()
        time.sleep(.3)
    subprocess.run(['xdotool', 'mousemove', '10', str(g.height - 10), 'click', '1'], check=True)
    wait(lambda: d.get_input_focus().focus.id == dock.id, 'taskbar clicked')
    subprocess.run(['xdotool', 'mousemove', '100', '250', 'click', '1'], check=True)
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [first.id], 'window clicked from the taskbar')
    ask_for_taskbar()
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [first.id] and d.get_input_focus().focus.id == first.id,
         'the clicked window stays active')
    subprocess.run(['xdotool', 'key', 'super'], check=True)
    ask_for_taskbar()
    wait(lambda: d.get_input_focus().focus.id == dock.id, 'the taskbar gets the keyboard after the Windows key')
    d.set_input_focus(X.PointerRoot, X.RevertToPointerRoot, X.CurrentTime)
    d.flush()
    (ipc / 'single.tmp').write_text(f'minimize {first.id:x}\n')
    (ipc / 'single.tmp').replace(ipc / 'single.cmd')
    wait(lambda: prop(first, 'WM_STATE')[:1] == [3], 'single window stays minimized')
    time.sleep(.3)
    assert first.get_attributes().map_state != X.IsViewable
    print('PASS: workarea, native snapshot, Alt+Tab, shell keys, desktop focus, Alt+F4 on the desktop, Show Desktop, minimize, restore, '
          'activation, close, modal dialogs, '
          'a click out of the taskbar')
finally:
    for w in windows:
        try:
            w.destroy()
        except Exception:
            pass
    d.flush()
    d.close()
