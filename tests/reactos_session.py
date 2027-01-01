#!/usr/bin/env python3
"""Check a running ReactOS shell session (session.json "shell": "reactos").

Run on the display of a session that session/supervisor.c --config CONFIG
started, with the same CONFIG; build the probes first (tests/build.sh). It
checks that ReactOS's explorer is the taskbar and the desktop, that a folder
opened by running explorer.exe opens in ReactOS's explorer (Wine patch explorer-external-folder-shell),
what a user does first (the Start menu, Run, a file of an unknown type, My Computer
on the desktop, Show Desktop with a Linux window), that the shell did not restart
meanwhile, and that a log off ends the session (patch user32-external-session-request).
Needs python3-xlib, xdotool and xterm, and an untouched session in English. The session ends."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
from Xlib import X, display, error, protocol

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('config', type=Path)
args = parser.parse_args()
config = json.loads(args.config.read_text())
if config.get('shell') != 'reactos':
    raise SystemExit('Expected a ReactOS shell session configuration')
prefix = Path(config['prefix']).resolve(strict=True)
state = Path(config.get('state', str(Path.home() / '.local/state/win4wine')))
env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all', WIN4WINE_EXTERNAL_SHELL='1',
           WIN4WINE_FOLDER_SHELL=r'C:\ros\ros-explorer.exe',
           WIN4WINE_SESSION_REQUEST='Z:' + str((state / 'session-request').resolve()).replace('/', '\\'))
env.pop('WINEARCH', None)
d = display.Display()
class_atom = d.intern_atom('_WIN4WINE_CLASS')


def wait(predicate, label, timeout=60):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        if predicate():
            return
        time.sleep(.2)
    raise AssertionError(label)


def status():
    try:
        return json.loads((state / 'status.json').read_text())
    except (OSError, ValueError):
        return {}


def windows(win32_class):
    """Viewable top-level X windows of this Win32 class, with their X class."""
    found = []
    for w in d.screen().root.query_tree().children:
        try:
            if w.get_attributes().map_state != X.IsViewable:
                continue
            p = w.get_full_property(class_atom, X.AnyPropertyType)
            if p and bytes(p.value).rstrip(b'\0').lower() == win32_class.lower().encode():
                found.append((w, (w.get_wm_class() or ('', ''))[0]))
        except error.XError:
            pass
    return found


def xdotool(*arguments):
    subprocess.run(['xdotool', *map(str, arguments)], check=True)


def opened(win32_class, action, label):
    """The window of this class that ACTION opens."""
    old = {w.id for w, _ in windows(win32_class)}
    action()
    wait(lambda: {w.id for w, _ in windows(win32_class)} - old, label)
    return next(w for w, _ in windows(win32_class) if w.id not in old)


def close(window):
    window.send_event(protocol.event.ClientMessage(window=window, client_type=d.intern_atom('WM_PROTOCOLS'),
                                                   data=(32, [d.intern_atom('WM_DELETE_WINDOW'), X.CurrentTime, 0, 0, 0])))
    d.flush()


def use_the_shell():
    """What a user does first, with the keyboard and the mouse."""
    size = d.screen().root.get_geometry()
    opened('BaseBar', lambda: xdotool('key', 'super'), 'the Start menu, from the Windows key')
    xdotool('mousemove', size.width // 2, size.height // 2, 'click', 1)
    wait(lambda: not windows('BaseBar'), 'the Start menu closes at a click on the desktop')

    with tempfile.NamedTemporaryFile(suffix='.win4wine-unknown') as file:
        run = opened('#32770', lambda: xdotool('key', 'super+r'), 'the Run dialog')
        time.sleep(1)  # until it has the keyboard
        xdotool('type', 'Z:' + file.name.replace('/', '\\'))
        ask = opened('#32770', lambda: xdotool('key', 'Return'), 'an answer to a file of an unknown type')
        assert ask.get_wm_name() == 'Open With', f'"{ask.get_wm_name()}" for a file of an unknown type'
        assert run.id not in {w.id for w, _ in windows('#32770')}, 'the Run dialog closes'
        close(ask)
        wait(lambda: not windows('#32770'), 'Open With closes')

    # The second icon of the desktop
    opened('CabinetWClass', lambda: xdotool('mousemove', 37, 90, 'click', '--repeat', 2, '--delay', 80, 1),
           'My Computer, from the desktop')

    linux = subprocess.Popen(['xterm'])
    try:
        shown = lambda: (bool(windows('CabinetWClass')), bool(windows('Win4WineProxy')))
        wait(lambda: shown() == (True, True), 'a Linux window with its frame')
        for _ in range(2):
            xdotool('key', 'super+d')
            wait(lambda: shown() == (False, False), 'Show Desktop minimizes the windows')
            xdotool('key', 'super+d')
            wait(lambda: shown() == (True, True), 'Show Desktop brings the windows back')
    finally:
        linux.kill()
    wait(lambda: not windows('Win4WineProxy'), 'the frame of a killed Linux window goes')
    for w, _ in windows('CabinetWClass'):
        close(w)


try:
    wait(lambda: status().get('state') == 'xp-shell', 'shell readiness')
    for name in ('Shell_TrayWnd', 'Progman'):
        wait(lambda: windows(name), name)
        assert all(owner == 'ros-explorer.exe' for _, owner in windows(name)), f'{name} of ReactOS explorer'
    before = {w.id for w, _ in windows('CabinetWClass')}
    subprocess.Popen([config['wine'], 'explorer.exe', 'C:\\'], env=env)
    wait(lambda: {w.id for w, _ in windows('CabinetWClass')} - before, 'folder window')
    for w, owner in windows('CabinetWClass'):
        if w.id not in before:
            assert owner == 'ros-explorer.exe', f'folder window of {owner}'
            close(w)
    assert not windows('ExplorerWClass'), "Wine's own folder browser"
    wait(lambda: not windows('CabinetWClass'), 'the folder window closes')
    use_the_shell()
    assert status()['attempt'] == 1, 'the shell did not restart'
    subprocess.run([config['wine'], str(ROOT / '.local/bridge/exit-windows-test.exe'), 'logoff'], env=env, timeout=60)
    wait(lambda: status().get('state') == 'stopped', 'session end after log off', timeout=90)
    assert (state / 'session-request').read_text().strip() == 'logoff'
    print('PASS: ReactOS taskbar and desktop, folders in ReactOS explorer, Start menu, Run, Open With, My Computer, '
          'Show Desktop, log off')
finally:
    d.close()
