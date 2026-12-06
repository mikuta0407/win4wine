#!/usr/bin/env python3
"""Apply a setting that a Windows settings dialog made to the Linux system.

  settings.py time SECONDS        set the clock (seconds since 1970, UTC)
  settings.py timezone KEY        set the time zone, by its Windows key name
  settings.py input NAME=VALUE... the mouse and the keyboard, as Windows has them
  settings.py input-prefix PREFIX the same from the prefix's registry (at logon)
  settings.py sleep ACTION        suspend or hibernate the system now
  settings.py display             record the outputs' modes, as Windows keeps them
  settings.py display-restore     set the recorded modes again (at logon)
  settings.py hostname NAME       rename the computer
  settings.py description TEXT    describe it (its "pretty" host name)

The session's Wine runs it (WIN4WINE_SETTINGS names it; Wine patch 0213)
when a program sets the time (SetLocalTime, SetSystemTime) or the time zone
(SetTimeZoneInformation, SetDynamicTimeZoneInformation), as Date and Time
Properties does. systemd-timedated makes the change; polkit asks for an
administrator's password where the system wants one, through the session's
agent (session/polkit-agent.c). Exit status 0 when the change was made.

The clock is not set while the system synchronizes it with network time
servers: timedated refuses, as it would undo the change.

Mouse and Keyboard Properties (Wine patch 0214 passes their values whenever
one changes): speed (pointer speed 1 to 20), accel ("Enhance pointer
precision", 0 or 1), swap (the primary and secondary buttons swapped), delay
(keyboard repeat delay 0 to 3) and rate (repeat rate 0 to 31). On X they
go to libinput's properties of every pointer (xinput) and to the server's
autorepeat (xset), on Wayland into labwc's rc.xml (WIN4WINE_LABWC_RC),
which it reads again on SIGHUP. Linux programs and Windows ones follow
alike; Wine leaves the buttons to the X server then.

Standby and hibernation from Windows (SetSuspendState, as XP's Turn Off
Computer calls it; Wine patch 0215) go to logind through systemctl; logind
has the session lock the screen first (session/logind-watch.c).

Display Properties' screen resolution (Wine patch 0217): Wine sets the mode
through XRandR itself and runs "display" when the mode is kept in the
registry; the outputs' modes, rates and places then go to displays.json in
the session's state directory, and the session sets them again at the next
logon on X ("display-restore"), as Windows starts with its saved mode.
Outputs that are not connected then, or no longer offer the mode, keep
theirs.

System Properties' Computer Name (SetComputerNameEx; Wine patch 0218) renames
the Linux system through systemd-hostnamed, its static host name, which a
host name that DHCP gives does not override. Linux takes letters, digits and
hyphens only, where Windows takes more: the others end with exit status 3,
and Windows says the name is not valid. /etc/hosts keeps the old name;
libnss-myhostname (scripts/setup.sh) resolves the new one. The computer's
description, which Windows keeps for the network, is Linux's "pretty" host
name, a free text; Wine's NetServerSetInfo sets it, NetServerGetInfo reads it.
"""
import os
from pathlib import Path
import re
import signal
import socket
import subprocess
import sys
import xml.etree.ElementTree as ElementTree

from windows_zones import ZONES

# XP's zones that later Windows renamed or merged.
LEGACY = {
    'Mexico Standard Time': 'America/Mexico_City',
    'Mexico Standard Time 2': 'America/Chihuahua',
    'Mid-Atlantic Standard Time': 'Etc/GMT+2',
}
# CLDR keeps the zones' first names; tzdata has them only as links, which
# Debian moved to tzdata-legacy.
RENAMED = {
    'America/Indianapolis': 'America/Indiana/Indianapolis',
    'America/Buenos_Aires': 'America/Argentina/Buenos_Aires',
    'America/Godthab': 'America/Nuuk',
    'Europe/Kiev': 'Europe/Kyiv',
    'Asia/Calcutta': 'Asia/Kolkata',
    'Asia/Katmandu': 'Asia/Kathmandu',
    'Asia/Rangoon': 'Asia/Yangon',
}
TIMEDATE = ('org.freedesktop.timedate1', '/org/freedesktop/timedate1', 'org.freedesktop.timedate1')
HOSTNAME = ('org.freedesktop.hostname1', '/org/freedesktop/hostname1', 'org.freedesktop.hostname1')
# A host name Linux takes: labels of letters, digits and hyphens, not at either end.
LABEL = r'[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?'
HOST_NAME = re.compile(rf'{LABEL}(?:\.{LABEL})*')


def log(text):
    print(f'settings: {text}', file=sys.stderr, flush=True)


def call(service, method, signature, *arguments):
    """Call a systemd service; polkit may ask for a password. Whether it worked."""
    done = subprocess.run(['busctl', 'call', '--allow-interactive-authorization=yes', '--timeout=120',
                           *service, method, signature, *map(str, arguments)],
                          capture_output=True, text=True)
    if done.returncode:
        log(f'{method}: {done.stderr.strip()}')
    return done.returncode == 0


def timedate(method, signature, *arguments):
    return call(TIMEDATE, method, signature, *arguments)


def set_time(seconds):
    return timedate('SetTime', 'xbb', round(float(seconds) * 1000000), 'false', 'true')


def set_timezone(key):
    zone = ZONES.get(key) or LEGACY.get(key)
    zone = RENAMED.get(zone, zone)
    if not zone:
        log(f'no Linux time zone for {key!r}')
        return False
    return timedate('SetTimezone', 'sb', zone, 'true')


INPUT_DEFAULTS = {'speed': 10, 'accel': 1, 'swap': 0, 'delay': 1, 'rate': 31, 'seq': 0}


def input_values(arguments):
    """{name: int} of NAME=VALUE arguments, the defaults for the rest; None if one is wrong."""
    values = dict(INPUT_DEFAULTS)
    for argument in arguments:
        name, _, value = argument.partition('=')
        if name not in values or not value.isdigit():
            return None
        values[name] = int(value)
    return values


def pointer_speed(speed):
    """Windows' pointer speed (1 to 20, 10 normal) as libinput's (-1 to 1, 0 normal)."""
    return max(-1.0, min(1.0, (max(1, min(20, speed)) - 10) / 10))


def repeat(values):
    """Windows' keyboard delay (0 to 3) and rate (0 to 31) as milliseconds and repeats a second."""
    delay = 250 * (max(0, min(3, values['delay'])) + 1)
    rate = round(2.5 + max(0, min(31, values['rate'])) * 27.5 / 31)
    return delay, rate


def x_input(values):
    """libinput's properties of each pointer (xinput) and the autorepeat (xset)."""
    ok = True
    if not os.environ.get('DISPLAY'):
        return False
    try:
        devices = subprocess.run(['xinput', 'list', '--id-only'], capture_output=True, text=True,
                                 timeout=10).stdout.split()
    except (OSError, subprocess.TimeoutExpired) as error:
        log(f'xinput: {error}')
        devices, ok = [], False
    for device in devices:
        props = subprocess.run(['xinput', 'list-props', device], capture_output=True, text=True,
                               timeout=10).stdout
        found = {m.group(1): m.group(2).split(', ')
                 for m in re.finditer(r'^\s*(libinput [^(]+?) \(\d+\):\s*(.*)$', props, re.MULTILINE)}
        changes = []
        # A tablet (absolute) has no speed but buttons; a keyboard has neither.
        if 'libinput Accel Speed' in found:
            changes.append(('libinput Accel Speed', [f'{pointer_speed(values["speed"]):.2f}']))
        profile = found.get('libinput Accel Profile Enabled')
        if profile and len(profile) >= 2:
            # adaptive, flat (and custom on newer libinput)
            wanted = ['1', '0'] if values['accel'] else ['0', '1']
            changes.append(('libinput Accel Profile Enabled', wanted + ['0'] * (len(profile) - 2)))
        if 'libinput Left Handed Enabled' in found:
            changes.append(('libinput Left Handed Enabled', [str(1 if values['swap'] else 0)]))
        for name, value in changes:
            done = subprocess.run(['xinput', 'set-prop', device, name, *value], capture_output=True, text=True,
                                  timeout=10)
            if done.returncode:
                log(f'xinput {device} {name}: {done.stderr.strip()}')
                ok = False
    delay, rate = repeat(values)
    if subprocess.run(['xset', 'r', 'rate', str(delay), str(rate)], timeout=10).returncode:
        ok = False
    return ok


def labwc_input(values, rc):
    """labwc's rc.xml: <keyboard>'s repeat and <libinput>'s default device; then SIGHUP."""
    tree = ElementTree.parse(rc)
    root = tree.getroot()

    def child(parent, tag, **attributes):
        for element in parent.findall(tag):
            if all(element.get(k) == v for k, v in attributes.items()):
                return element
        element = ElementTree.SubElement(parent, tag, attributes)
        return element

    delay, rate = repeat(values)
    keyboard = child(root, 'keyboard')
    child(keyboard, 'repeatRate').text = str(rate)
    child(keyboard, 'repeatDelay').text = str(delay)
    device = child(child(root, 'libinput'), 'device', category='default')
    child(device, 'pointerSpeed').text = f'{pointer_speed(values["speed"]):.2f}'
    child(device, 'accelProfile').text = 'adaptive' if values['accel'] else 'flat'
    child(device, 'leftHanded').text = 'yes' if values['swap'] else 'no'
    temporary = Path(rc + '.tmp')
    tree.write(temporary, encoding='unicode')
    temporary.replace(rc)
    pid = os.environ.get('LABWC_PID')
    if pid and pid.isdigit():
        try:
            os.kill(int(pid), signal.SIGHUP)
        except OSError:
            pass
    return True


def set_input(values):
    """Apply VALUES, unless they are older (seq, from Wine) than what was applied
    last: Wine starts this in the background for each change."""
    import fcntl
    runtime = Path(os.environ.get('XDG_RUNTIME_DIR') or '/tmp')
    with open(runtime / f'win4wine-input-{os.getuid()}.lock', 'a+') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        lock.seek(0)
        last = lock.read().strip()
        if values['seq'] and last.isdigit() and int(last) >= values['seq']:
            return True
        rc = os.environ.get('WIN4WINE_LABWC_RC')
        ok = labwc_input(values, rc) if rc else x_input(values)
        if values['seq']:
            lock.seek(0)
            lock.truncate()
            lock.write(str(values['seq']))
        return ok


def prefix_input(prefix):
    """The values from the prefix's registry, as Windows keeps them (Control Panel\\Mouse, Keyboard)."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import keyboard
    mouse = keyboard.registry_values(Path(prefix), r'Control Panel\Mouse')
    keys = keyboard.registry_values(Path(prefix), r'Control Panel\Keyboard')

    def number(table, name, default):
        try:
            return int(table.get(name, default))
        except ValueError:
            return default
    return {'speed': number(mouse, 'MouseSensitivity', 10), 'accel': 1 if number(mouse, 'MouseSpeed', 1) else 0,
            'swap': 1 if number(mouse, 'SwapMouseButtons', 0) else 0, 'delay': number(keys, 'KeyboardDelay', 1),
            'rate': number(keys, 'KeyboardSpeed', 31), 'seq': 0}


def displays_file():
    state = Path(os.environ.get('XDG_STATE_HOME') or Path.home() / '.local/state')
    return state / 'win4wine/displays.json'


def x_outputs():
    """The X server's connected outputs (xrandr): name -> active (mode, rate,
    position, primary; None when off) and the modes it offers."""
    listing = subprocess.run(['xrandr', '--current'], capture_output=True, text=True, timeout=10)
    outputs, name = {}, None
    for line in listing.stdout.splitlines():
        if not line.startswith(' '):
            name = None
            match = re.match(r'(\S+) connected( primary)?(?: (\d+x\d+)\+(-?\d+)\+(-?\d+))?', line)
            if match:
                name = match.group(1)
                outputs[name] = {'active': None, 'modes': set(), 'primary': bool(match.group(2)),
                                 'position': match.group(3) and f'{match.group(4)},{match.group(5)}'}
            continue
        fields = line.split()
        if not name or not fields or not re.fullmatch(r'\d+x\d+i?', fields[0]):
            continue
        output = outputs[name]
        output['modes'].add(fields[0])
        for rate in fields[1:]:
            if '*' in rate and output['position']:
                output['active'] = {'mode': fields[0], 'rate': rate.strip('*+'), 'position': output['position'],
                                    'primary': output['primary']}
    return outputs


def save_display():
    """Record the outputs as Wine has just set them, for the next logon."""
    if os.environ.get('WIN4WINE_LABWC_RC'):
        log('display: not recorded on Wayland')
        return False
    import fcntl
    import json
    path = displays_file()
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path.with_name('displays.lock'), 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        try:
            outputs = x_outputs()
        except (OSError, subprocess.SubprocessError) as error:
            log(f'display: {error}')
            return False
        active = {name: output['active'] for name, output in outputs.items() if output['active']}
        if not active:
            return False
        temporary = path.with_suffix('.tmp')
        temporary.write_text(json.dumps(active, indent=2, sort_keys=True) + '\n')
        temporary.replace(path)
        log(f'display: {active}')
    return True


def restore_display():
    """Set the recorded outputs' modes again (X); True when nothing was to be done."""
    import json
    try:
        saved = json.loads(displays_file().read_text())
        outputs = x_outputs()
    except FileNotFoundError:
        return True
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        log(f'display-restore: {error}')
        return False
    command = ['xrandr']
    for name, mode in saved.items():
        output = outputs.get(name)
        if not isinstance(mode, dict) or not output or mode.get('mode') not in output['modes']:
            continue
        if output['active'] == mode:
            continue
        command += ['--output', name, '--mode', mode['mode'], '--pos', str(mode.get('position', '0,0')).replace(',', 'x')]
        if mode.get('rate'):
            command += ['--rate', str(mode['rate'])]
        if mode.get('primary'):
            command.append('--primary')
    if len(command) == 1:
        return True
    done = subprocess.run(command, capture_output=True, text=True, timeout=20)
    if done.returncode:
        log(f'display-restore: {" ".join(command)}: {done.stderr.strip()}')
    return done.returncode == 0


def set_hostname(name):
    """Exit status: 0 renamed (or already the name), 1 refused, 3 not a Linux host name."""
    if name == socket.gethostname():
        return 0
    if len(name) > 64 or not HOST_NAME.fullmatch(name):
        log(f'not a Linux host name: {name!r}')
        return 3
    return 0 if call(HOSTNAME, 'SetStaticHostname', 'sb', name, 'true') else 1


def set_description(text):
    return call(HOSTNAME, 'SetPrettyHostname', 'sb', text, 'true')


def sleep(action):
    done = subprocess.run(['systemctl', action], capture_output=True, text=True)
    if done.returncode:
        log(f'{action}: {done.stderr.strip()}')
    return done.returncode == 0


def main(arguments):
    if len(arguments) == 2 and arguments[0] == 'time':
        return 0 if set_time(arguments[1]) else 1
    if len(arguments) == 2 and arguments[0] == 'timezone':
        return 0 if set_timezone(arguments[1]) else 1
    if arguments[:1] == ['input'] and (values := input_values(arguments[1:])) is not None:
        return 0 if set_input(values) else 1
    if len(arguments) == 2 and arguments[0] == 'sleep' and arguments[1] in ('suspend', 'hibernate'):
        return 0 if sleep(arguments[1]) else 1
    if len(arguments) == 2 and arguments[0] == 'hostname':
        return set_hostname(arguments[1])
    if len(arguments) == 2 and arguments[0] == 'description':
        return 0 if set_description(arguments[1]) else 1
    if arguments == ['display']:
        return 0 if save_display() else 1
    if arguments == ['display-restore']:
        return 0 if restore_display() else 1
    if len(arguments) == 2 and arguments[0] == 'input-prefix':
        return 0 if set_input(prefix_input(arguments[1])) else 1
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
