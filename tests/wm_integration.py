#!/usr/bin/env python3
"""Run against an isolated X display where bridge-wm is already running."""
import os
from array import array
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
    owner = d.get_selection_owner(atom('_XSETTINGS_S%d' % d.get_default_screen()))
    assert owner != X.NONE, 'XSETTINGS owner'
    settings = bytes(owner.get_full_property(atom('_XSETTINGS_SETTINGS'), X.AnyPropertyType).value)
    assert b'Gtk/DecorationLayout' in settings and settings.endswith(b':\0\0\0'), 'GTK decoration layout'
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
    third = make('native third', 160, 260, 250, 180)
    windows.append(third)
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [third.id], 'third application activated')

    def activate(w):
        command = ipc / 'test-activate.tmp'
        command.write_text(f'activate {w.id:x}\n')
        command.replace(ipc / 'test-activate.cmd')
        wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [w.id], 'application activated')

    activate(second)
    activate(first)
    subprocess.run(['xdotool', 'key', 'alt+Tab'], check=True)
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [second.id], 'Alt+Tab follows last use')
    subprocess.run(['xdotool', 'key', 'alt+Tab'], check=True)
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [first.id], 'Alt+Tab can toggle between two of three')
    subprocess.run(['xdotool', 'key', 'alt+shift+Tab'], check=True)
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [third.id], 'reverse Alt+Tab selects the oldest task')
    activate(second)
    third.destroy()
    windows.remove(third)
    # Under a native client the Windows key and Ctrl+Esc go to the proxy,
    # which enters them into Wine; the client keeps the keyboard.
    def shell_keys(text):
        path = ipc / 'shellkeys.tsv'
        return lambda: path.exists() and path.read_text() == text
    subprocess.run(['xdotool', 'key', 'super+r'], check=True)
    wait(shell_keys('1 windows 52\n'), 'Win+R passed to the proxy')
    subprocess.run(['xdotool', 'key', 'super'], check=True)
    wait(shell_keys('2 windows\n'), 'Windows key passed to the proxy')
    subprocess.run(['xdotool', 'key', 'ctrl+Escape'], check=True)
    wait(shell_keys('3 ctrl-escape\n'), 'Ctrl+Esc passed to the proxy')
    assert d.get_input_focus().focus.id == second.id, 'native client keeps the keyboard'
    # A click on the desktop gives it the keyboard, and no task stays active.
    subprocess.run(['xdotool', 'mousemove', str(g.width - 100), str(g.height - 100), 'click', '1'], check=True)
    wait(lambda: d.get_input_focus().focus.id == desktop.id, 'desktop click takes the keyboard')
    wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [0], 'no active task on the desktop')
    subprocess.run(['xdotool', 'key', 'super'], check=True)
    time.sleep(.3)
    assert (ipc / 'shellkeys.tsv').read_text() == '3 ctrl-escape\n', 'Wine windows get the Windows key themselves'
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
    d.set_input_focus(X.PointerRoot, X.RevertToPointerRoot, X.CurrentTime)
    d.flush()
    (ipc / 'single.tmp').write_text(f'minimize {first.id:x}\n')
    (ipc / 'single.tmp').replace(ipc / 'single.cmd')
    wait(lambda: prop(first, 'WM_STATE')[:1] == [3], 'single window stays minimized')
    time.sleep(.3)
    assert first.get_attributes().map_state != X.IsViewable
    independent = root.create_window(35, 45, 220, 160, 0, X.CopyFromParent)
    windows.append(independent)
    independent.set_wm_name('Independent group-transient')
    independent.set_wm_transient_for(root)
    independent.change_property(atom('_NET_WM_WINDOW_TYPE'), Xatom.ATOM, 32,
                                [atom('_NET_WM_WINDOW_TYPE_NORMAL')])
    icon = atom('_NET_WM_ICON')
    independent.change_property(icon, Xatom.CARDINAL, 32, array('I', [16, 16] + [0xff543210] * 256))
    oversized = array('I', [512, 512]) + array('I', [0xff123456]) * (512 * 512)
    for offset in range(0, len(oversized), 30000):
        independent.change_property(icon, Xatom.CARDINAL, 32, oversized[offset:offset + 30000],
                                    X.PropModeAppend)
    independent.map()
    d.flush()
    listed = lambda: f'{independent.id:x}\t' in (ipc / 'windows.tsv').read_text()
    wait(listed, 'explicitly normal group-transient is listed')
    icon_file = ipc / f'icon-{independent.id:x}.argb'
    wait(icon_file.exists, 'small icon survives an oversized trailing variant')
    assert icon_file.read_bytes()[:12] == b'W4I1\x10\x00\x00\x00\x10\x00\x00\x00'

    def has_icon(prefix):
        try:
            return icon_file.read_bytes().startswith(prefix)
        except FileNotFoundError:
            return False

    large = array('I', [1024, 1024]) + array('I', [0xff123456]) * (1024 * 1024)
    independent.change_property(icon, Xatom.CARDINAL, 32, large[:30000])
    for offset in range(30000, len(large), 30000):
        independent.change_property(icon, Xatom.CARDINAL, 32, large[offset:offset + 30000], X.PropModeAppend)
    d.flush()
    wait(lambda: has_icon(b'W4I1\x20\x00\x00\x00\x20\x00\x00\x00\x56\x34\x12\xff'),
         '1024px source icon scales to the taskbar')
    independent.change_property(icon, Xatom.CARDINAL, 32, array('I', [16, 16] + [0xffabcdef] * 256), X.PropModeAppend)
    d.flush()
    wait(lambda: has_icon(b'W4I1\x10\x00\x00\x00\x10\x00\x00\x00\xef\xcd\xab\xff'),
         'small icon is preferred even after the 1024px variant')
    independent.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32,
                                [atom('_NET_WM_STATE_SKIP_TASKBAR')])
    d.flush()
    wait(lambda: not listed(), 'client requesting skip-taskbar is omitted')
    if os.environ.get('WIN4WINE_SHELL') == 'win2k':
        saved = make('saved off-screen position', g.width + 90, -100, 220, 160, 'Notepad')
        windows.append(saved)
        def placement():
            rect = saved.get_geometry()
            return rect.x, rect.y, rect.width, rect.height

        wait(lambda: placement() == (24, 24, 220, 160), 'recover a saved window off the active outputs')
        for x in range(100, 400, 15):
            saved.configure(x=x, y=101)
        d.flush()
        wait(lambda: placement() == (385, 101, 220, 160), 'a burst of moves keeps the final position')
    print('PASS: workarea, native snapshot, Alt+Tab, shell keys, desktop focus, minimize, restore, activation, close')
finally:
    for w in windows:
        try:
            w.destroy()
        except Exception:
            pass
    d.flush()
    d.close()
