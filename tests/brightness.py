#!/usr/bin/env python3
"""session/brightness.c against a stand-in for logind on a private bus and
made-up backlights.

    tests/brightness.py

It runs .local/bridge/brightness (bridge-wm/build.sh), or $WIN4WINE_BRIGHTNESS.
Needs dbus-daemon and python3-gi; no logind, no system bus and no backlight.
"""
import os
from pathlib import Path
import subprocess
import tempfile
import threading

from gi.repository import Gio, GLib

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = os.environ.get('WIN4WINE_BRIGHTNESS', str(ROOT / '.local/bridge/brightness'))
NAME, PATH = 'org.freedesktop.login1', '/org/freedesktop/login1/session/auto'
XML = '''<node><interface name="org.freedesktop.login1.Session"><method name="SetBrightness">
<arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="u" direction="in"/>
</method></interface></node>'''
calls = []


def call(connection, sender, path, interface, method, parameters, invocation):
    subsystem, device, value = parameters.unpack()
    assert subsystem == 'backlight'
    calls.append(device)
    (lights / device / 'brightness').write_text(f'{value}\n')
    invocation.return_value(None)


def light(name, kind, maximum, level, enabled=None):
    (lights / name / 'device').mkdir(parents=True)
    for file, value in (('type', kind), ('max_brightness', maximum), ('brightness', level)):
        (lights / name / file).write_text(f'{value}\n')
    if enabled:
        (lights / name / 'device/enabled').write_text(enabled + '\n')


def level(name):
    return int((lights / name / 'brightness').read_text())


def run(argument):
    return subprocess.run([PROGRAM, argument], env=environment, timeout=10).returncode


def check(what, condition):
    print('ok' if condition else 'FAILED', what, flush=True)
    if not condition:
        raise SystemExit(1)


with tempfile.TemporaryDirectory() as directory:
    daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--print-address'], stdout=subprocess.PIPE,
                              text=True)
    try:
        address = daemon.stdout.readline().strip()
        lights = Path(directory) / 'lights'
        environment = dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=address, WIN4WINE_BACKLIGHTS=str(lights),
                           XDG_RUNTIME_DIR=directory)
        bus = Gio.DBusConnection.new_for_address_sync(
            address, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION,
            None, None)
        bus.register_object(PATH, Gio.DBusNodeInfo.new_for_xml(XML).interfaces[0], call, None, None)
        bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus', 'RequestName',
                      GLib.Variant('(su)', (NAME, 0)), None, Gio.DBusCallFlags.NONE, -1, None)
        threading.Thread(target=GLib.MainLoop().run, daemon=True).start()

        check('no backlight: nothing to do', run('up') == 0 and not calls)
        lights.mkdir()
        check('no backlight in the directory: nothing to do', run('down') == 0 and not calls)
        light('intel_backlight', 'raw', 7142, 5463, 'enabled')
        check('up from 76 %: 80 %', run('up') == 0 and level('intel_backlight') == 7142 * 16 // 20)
        run('down')
        check('down: 75 %', level('intel_backlight') == 7142 * 15 // 20)
        for _ in range(25):
            run('down')
        check('the lowest is one step, not off', level('intel_backlight') == 7142 // 20)
        for _ in range(25):
            run('up')
        check('the highest is the maximum', level('intel_backlight') == 7142)
        count = len(calls)
        check('no call at the end', run('up') == 0 and len(calls) == count)
        run('cycle')
        check('cycle starts again from the lowest', level('intel_backlight') == 7142 // 20)
        running = [subprocess.Popen([PROGRAM, 'up'], env=environment) for _ in range(8)]
        check('eight at once are eight steps', not any(p.wait(10) for p in running) and
              level('intel_backlight') == 7142 * 9 // 20)
        light('nvidia_0', 'raw', 100, 50, 'disabled')
        run('up')
        check('of two chips, the one in use', level('nvidia_0') == 50)
        light('acpi_video0', 'firmware', 7, 3)
        for expected in (4, 5, 6, 7, 7):
            run('up')
            check(f"the firmware's first, a panel with eight levels: {expected}", level('acpi_video0') == expected)
        for _ in range(9):
            run('down')
        check('and its lowest is 1', level('acpi_video0') == 1)
    finally:
        daemon.terminate()
