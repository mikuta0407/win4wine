#!/usr/bin/env python3
"""Apply a setting that a Windows settings dialog made to the Linux system.

  settings.py time SECONDS        set the clock (seconds since 1970, UTC)
  settings.py timezone KEY        set the time zone, by its Windows key name
  settings.py input NAME=VALUE... the mouse and the keyboard, as Windows has them
  settings.py input-prefix PREFIX the same from the prefix's registry (at logon)
  settings.py sleep ACTION        suspend or hibernate the system now
  settings.py display             record the outputs' modes, as Windows keeps them
  settings.py display-restore     probe the outputs, set the recorded modes again (at logon)
  settings.py hostname NAME       rename the computer
  settings.py description TEXT    describe it (its "pretty" host name)
  settings.py ipv4-get UUID       a connection's TCP/IP settings, one KEY=VALUE a line
  settings.py ipv4-set UUID KEY=VALUE...  change them (the keys of ipv4-get)
  settings.py adapters FILE       the network adapters and their TCP/IP settings, into FILE
  settings.py ntp-status FILE     network time synchronization, KEY=VALUE lines into FILE
  settings.py ntp on|off          synchronize with network time servers, or not
  settings.py ntp-sync            synchronize now; exit status 0 when it did

The session's Wine runs it (WIN4WINE_SETTINGS names it; Wine patch 0213)
when a program sets the time (SetLocalTime, SetSystemTime) or the time zone
(SetTimeZoneInformation, SetDynamicTimeZoneInformation), as Date and Time
Properties does. systemd-timedated makes the change; polkit asks for an
administrator's password where the system wants one, through the session's
agent (session/polkit-agent.c). Exit status 0 when the change was made.

timedated does not set the clock while the system synchronizes it with
network time servers (it would undo the change): a time set by hand turns
the synchronization off first (exit status 2: Wine then says so to the time
service, so Internet Time shows it off), and on again if the time is not set
after all.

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
logon on X ("display-restore", which first has the X server probe the
outputs: after its reset at logon an output has no EDID until a probe, and
Wine named the monitor without it), as Windows starts with its saved mode.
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

A network connection's Internet Protocol (TCP/IP) Properties, XP's own
dialogs that the notification area's helper shows (xp-explorer/helpers/
netprops.c), are its NetworkManager profile's IPv4 settings. ipv4-get prints
and ipv4-set takes: method (auto, which XP calls "obtain automatically", or
manual), address (IP/PREFIX, repeated), gateway (IP or IP/METRIC, repeated:
the first is the profile's gateway, the others default routes), dns (IP,
repeated), dns-auto (1: the DHCP server's too, 0: these only), search (DNS
suffix, repeated) and metric (the interface metric, -1 automatic); ipv4-get
also device and active. With method auto the addresses and the gateways are
dropped, as XP drops them for DHCP. An active connection's device takes the
new settings (nmcli device reapply), or the connection is activated again,
without waiting for it. NetworkManager asks polkit for an administrator's
password where the system wants one. Exit status 0 when the change was made,
3 for a value NetworkManager does not take.

ReactOS's Network Connections (its netshell.dll and netcfgx.dll) list the
network adapters that Wine's setupapi.dll makes of the Linux interfaces
(Wine patch 0261), from adapters: a block of KEY=VALUE lines for each
Ethernet or wireless interface, the blocks apart by an empty line, with
index (the interface's index, which Wine's adapter has too), name, model
(the device's, from udev), uuid (the NetworkManager profile that the
interface uses or would use, or none) and that profile's ipv4-get settings
with active (whether the profile is active; a disabled connection's device
stays disabled until it is). The TCP/IP settings that ReactOS's dialogs change go back with ipv4-set.

Enabling or disabling a network connection (Wine's netman.dll, the XP and
Windows 7 Network Connections' Enable and Disable) is device NAME up or
down: the interface's NetworkManager device connects (activating its
profile) or disconnects, which keeps it from connecting by itself again
until it is connected. Exit status 0 when NetworkManager did it.

XP's Network Connections' Repair: device NAME renew (Wine's dhcpcsvc.dll,
the adapter's lease taken again) connects the device again, which activates
its profile again; neigh-flush NAME (Wine's FlushIpNetTable) clears the
interface's ARP cache through /usr/local/libexec/win4wine-network
(session/network_root.py, installed by session/account_setup.py), which
pkexec runs after an administrator's password. Exit status 0 when it was done.

Internet Time (Wine's w32time.dll, Wine patch 0237, the Windows Time
service that Date and Time asks): ntp-status writes can (the system has an
NTP client that systemd-timedated drives), enabled (it runs), synchronized
(the kernel's clock is), server (the server systemd-timesyncd uses, or the
first it is given; empty for other clients), last (systemd-timesyncd's last
synchronization, seconds since 1970; 0 when not known) and poll (its
seconds between synchronizations; 0 when not known). ntp turns the client
on or off through timedated; ntp-sync has it synchronize again (restarting
systemd-timesyncd, or turning another client off and on), waiting up to 15
seconds. polkit asks for an administrator's password where the system wants
one.
"""
import json
import os
from pathlib import Path
import re
import signal
import socket
import shutil
import subprocess
import sys
import time
import ipaddress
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
TIMESYNC = ('org.freedesktop.timesync1', '/org/freedesktop/timesync1', 'org.freedesktop.timesync1.Manager')
# Touched by systemd-timesyncd at each synchronization.
TIMESYNC_CLOCK = Path('/var/lib/systemd/timesync/clock')
SYSTEMD = ('org.freedesktop.systemd1', '/org/freedesktop/systemd1', 'org.freedesktop.systemd1.Manager')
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
    """Set the clock; the exit status: 0 when set, 2 when set with network
    time synchronization turned off, 1 when not set. timedated refuses while
    NTP is on ("Automatic time synchronization is enabled"): a time set by
    hand turns synchronization off first (Wine patch 0213 then writes the
    time service's setting, which Internet Time shows), and on again if the
    time is not set after all."""
    ntp = bool(get_property(TIMEDATE, 'NTP'))
    if ntp:
        log('turning NTP off for a time set by hand')
        if not set_ntp(False):
            return 1
    if timedate('SetTime', 'xbb', round(float(seconds) * 1000000), 'false', 'true'):
        return 2 if ntp else 0
    if ntp:
        set_ntp(True)
    return 1


def set_timezone(key):
    zone = ZONES.get(key) or LEGACY.get(key)
    zone = RENAMED.get(zone, zone)
    if not zone:
        log(f'no Linux time zone for {key!r}')
        return False
    return timedate('SetTimezone', 'sb', zone, 'true')


def get_property(service, name):
    """A property of a systemd service, or None."""
    done = subprocess.run(['busctl', 'get-property', '--json=short', *service, name],
                          capture_output=True, text=True)
    if done.returncode:
        return None
    try:
        return json.loads(done.stdout)['data']
    except (ValueError, KeyError):
        return None


def clock_time():
    try:
        return TIMESYNC_CLOCK.stat().st_mtime
    except OSError:
        return None


def ntp_status(path):
    can, enabled = get_property(TIMEDATE, 'CanNTP'), get_property(TIMEDATE, 'NTP')
    # Not asked while off: D-Bus would start systemd-timesyncd.
    server = (get_property(TIMESYNC, 'ServerName') if enabled else None) or ''
    if not server and enabled:
        for name in ('LinkNTPServers', 'SystemNTPServers', 'FallbackNTPServers'):
            servers = get_property(TIMESYNC, name)
            if servers:
                server = servers[0]
                break
    # the last synchronization holds while the client is off, as on Windows
    last = clock_time()
    lines = [f'can={int(bool(can))}', f'enabled={int(bool(enabled))}',
             f'synchronized={int(bool(get_property(TIMEDATE, "NTPSynchronized")))}',
             f'server={server}', f'last={int(last or 0)}',
             f'poll={((get_property(TIMESYNC, "PollIntervalUSec") if enabled else None) or 0) // 1000000}']
    Path(path).write_text('\n'.join(lines) + '\n')
    return True


def set_ntp(on):
    return timedate('SetNTP', 'bb', 'true' if on else 'false', 'true')


def ntp_sync():
    """Restart the NTP client, then wait for it to synchronize."""
    if not get_property(TIMEDATE, 'NTP'):
        return False
    start = time.time()
    # One request, so that polkit asks once: systemd-timesyncd synchronizes
    # when it starts; another client is turned off and on through timedated.
    if get_property(TIMESYNC, 'PollIntervalUSec') is not None:
        if not call(SYSTEMD, 'RestartUnit', 'ss', 'systemd-timesyncd.service', 'replace'):
            return False
    elif not set_ntp(False) or not set_ntp(True):
        return False
    while time.time() - start < 15:
        last = clock_time()
        if (last is not None and last >= int(start)) or (last is None and get_property(TIMEDATE, 'NTPSynchronized')):
            return True
        time.sleep(0.5)
    log('ntp-sync: not synchronized')
    return False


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


def registry_values(prefix, key):
    """The string values of an HKCU key in the prefix's user.reg (Wine's text format)."""
    def unescape(text):
        return re.sub(r'\\(x[0-9a-fA-F]{1,4}|.)',
                      lambda m: chr(int(m.group(1)[1:], 16)) if len(m.group(1)) > 1 else m.group(1), text)
    header = '[' + key.replace('\\', '\\\\') + ']'
    values, inside = {}, False
    try:
        lines = (prefix / 'user.reg').read_text(encoding='utf-8', errors='replace').splitlines()
    except OSError:
        return values
    for line in lines:
        if line.startswith('['):
            # The key's name, which may hold spaces, then the time it was written.
            inside = line[:line.rfind(']') + 1].lower() == header.lower()
        elif inside:
            m = re.match(r'"((?:[^"\\]|\\.)*)"=(?:str\(2\):)?"((?:[^"\\]|\\.)*)"$', line)
            if m:
                values[unescape(m.group(1))] = unescape(m.group(2))
    return values


def prefix_input(prefix):
    """The values from the prefix's registry, as Windows keeps them (Control Panel\\Mouse, Keyboard)."""
    mouse = registry_values(Path(prefix), r'Control Panel\Mouse')
    keys = registry_values(Path(prefix), r'Control Panel\Keyboard')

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


def x_outputs(probe=False):
    """The X server's connected outputs (xrandr): name -> active (mode, rate,
    position, primary; None when off) and the modes it offers. PROBE asks the
    server to probe the outputs first."""
    listing = subprocess.run(['xrandr'] if probe else ['xrandr', '--current'], capture_output=True, text=True,
                             timeout=10)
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
    """Set the recorded outputs' modes again (X); True when nothing was to be done.

    The outputs are probed first, also when nothing was recorded: after the X
    server's reset at logon an output has no EDID property until a probe, and
    Wine, which does not probe, took the monitor for one without EDID
    ("Display1", a Generic Non-PnP Monitor) until the next mode change."""
    import json
    try:
        outputs = x_outputs(probe=True)
        saved = json.loads(displays_file().read_text())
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


IPV4_FIELDS = ('ipv4.method', 'ipv4.addresses', 'ipv4.gateway', 'ipv4.dns', 'ipv4.ignore-auto-dns',
               'ipv4.dns-search', 'ipv4.route-metric', 'ipv4.routes', 'connection.interface-name', 'GENERAL.STATE')
UUID = re.compile(r'[0-9A-Fa-f-]{8,64}')
# A Linux network interface's name: up to 15 bytes, no slash or white space.
INTERFACE = re.compile(r'[^/\s]{1,15}')
SYS_NET = Path('/sys/class/net')


def nmcli(*arguments):
    return subprocess.run(['nmcli', *arguments], capture_output=True, text=True)


def nm_list(value):
    """nmcli's list of values: comma separated, and a space after the comma in some."""
    return [item.strip() for item in value.split(',') if item.strip() and item.strip() != '--']


def default_routes(routes):
    """The profile's routes: the default routes as (gateway, metric), and the others as they are."""
    gateways, others = [], []
    for route in nm_list(routes):
        parts = route.split()
        if parts and parts[0] == '0.0.0.0/0' and len(parts) >= 2 and '=' not in parts[1]:
            metric = parts[2] if len(parts) > 2 and parts[2].isdigit() else None
            gateways.append((parts[1], metric))
        else:
            others.append(route)
    return gateways, others


def ipv4_get(uuid):
    lines = ipv4_lines(uuid)
    if lines is None:
        return 1
    print('\n'.join(lines))
    return 0


def ipv4_lines(uuid):
    done = nmcli('-t', '-g', ','.join(IPV4_FIELDS), 'connection', 'show', 'uuid', uuid)
    if done.returncode:
        log(f'ipv4-get: {done.stderr.strip()}')
        return None
    values = dict(zip(IPV4_FIELDS, done.stdout.split('\n')))
    lines = [f"method={values.get('ipv4.method', '')}"]
    lines += [f'address={address}' for address in nm_list(values.get('ipv4.addresses', ''))]
    gateways, _ = default_routes(values.get('ipv4.routes', ''))
    if values.get('ipv4.gateway', '').strip() not in ('', '--'):
        lines.append(f"gateway={values['ipv4.gateway'].strip()}")
    lines += [f'gateway={gateway}/{metric}' if metric else f'gateway={gateway}' for gateway, metric in gateways]
    lines += [f'dns={server}' for server in nm_list(values.get('ipv4.dns', ''))]
    lines.append(f"dns-auto={0 if values.get('ipv4.ignore-auto-dns', '').strip() == 'yes' else 1}")
    lines += [f'search={suffix}' for suffix in nm_list(values.get('ipv4.dns-search', ''))]
    lines.append(f"metric={values.get('ipv4.route-metric', '-1').strip() or '-1'}")
    device = values.get('connection.interface-name', '').strip()
    lines.append(f"device={'' if device == '--' else device}")
    lines.append(f"active={1 if values.get('GENERAL.STATE', '').strip() == 'activated' else 0}")
    return lines


def interface_profiles():
    """Interface name -> the UUID of the NetworkManager profile it uses: the
    active one, or else one made for it (the first that names it)."""
    profiles = {}
    done = nmcli('-t', '-f', 'UUID,DEVICE', 'connection', 'show', '--active')
    for line in done.stdout.splitlines() if not done.returncode else []:
        uuid, _, device = line.partition(':')
        if device and device not in profiles:
            profiles[device] = uuid
    done = nmcli('-t', '-g', 'UUID', 'connection', 'show')
    for uuid in done.stdout.split() if not done.returncode else []:
        named = nmcli('-t', '-g', 'connection.interface-name', 'connection', 'show', 'uuid', uuid)
        device = named.stdout.strip() if not named.returncode else ''
        if device and device not in profiles:
            profiles[device] = uuid
    return profiles


def adapters(target):
    """The Ethernet and wireless interfaces (ARPHRD_ETHER, not bridges), with
    their profiles' TCP/IP settings, into TARGET."""
    blocks = []
    profiles = interface_profiles() if shutil.which('nmcli') else {}
    interfaces = []
    for path in SYS_NET.iterdir():
        try:
            if (path / 'type').read_text().strip() == '1' and not (path / 'bridge').exists():
                interfaces.append((int((path / 'ifindex').read_text()), path))
        except (OSError, ValueError):
            continue
    # in the order the system made them, as Windows names new connections
    for index, path in sorted(interfaces):
        model = ''
        done = subprocess.run(['udevadm', 'info', '-q', 'property', '-p', str(path)],
                              capture_output=True, text=True)
        properties = dict(line.partition('=')[::2] for line in done.stdout.splitlines())
        vendor = properties.get('ID_VENDOR_FROM_DATABASE', '')
        model = properties.get('ID_MODEL_FROM_DATABASE', '')
        model = f'{vendor} {model}'.strip() if model else ''
        uuid = profiles.get(path.name, '')
        lines = [f'index={index}', f'name={path.name}', f'model={model}', f'uuid={uuid}',
                 f"wireless={1 if (path / 'wireless').exists() else 0}"]
        settings = ipv4_lines(uuid) if uuid else None
        lines += [line for line in settings or [] if not line.startswith('device=')]
        blocks.append('\n'.join(lines) + '\n')
    try:
        Path(target).write_text('\n'.join(blocks))
    except OSError as error:
        log(f'adapters: {error}')
        return False
    return True


def ipv4_values(arguments):
    """KEY=VALUE arguments of ipv4-set, checked; None when one is wrong."""
    values = {'address': [], 'gateway': [], 'dns': [], 'search': []}
    try:
        for argument in arguments:
            key, _, value = argument.partition('=')
            if key in values:
                if key == 'address':
                    ipaddress.IPv4Interface(value)
                    if '/' not in value:
                        raise ValueError(value)
                elif key == 'gateway':
                    address, _, metric = value.partition('/')
                    ipaddress.IPv4Address(address)
                    if metric and not (metric.isdigit() and 1 <= int(metric) <= 9999):
                        raise ValueError(value)
                elif key == 'dns':
                    ipaddress.IPv4Address(value)
                elif not HOST_NAME.fullmatch(value):
                    raise ValueError(value)
                values[key].append(value)
            elif key == 'method' and value in ('auto', 'manual'):
                values[key] = value
            elif key == 'dns-auto' and value in ('0', '1'):
                values[key] = value == '1'
            elif key == 'metric' and re.fullmatch(r'-1|\d{1,4}', value):
                values[key] = int(value)
            else:
                raise ValueError(argument)
    except ValueError as error:
        log(f'ipv4-set: not a TCP/IP setting: {error}')
        return None
    if 'method' not in values or (values['method'] == 'manual' and not values['address']):
        log('ipv4-set: no method, or no address for a manual one')
        return None
    return values


def ipv4_set(uuid, values):
    done = nmcli('-t', '-g', 'ipv4.routes,GENERAL.STATE,GENERAL.DEVICES', 'connection', 'show', 'uuid', uuid)
    if done.returncode:
        log(f'ipv4-set: {done.stderr.strip()}')
        return 1
    routes, state, device = (done.stdout.split('\n') + ['', '', ''])[:3]
    _, others = default_routes(routes)
    manual = values['method'] == 'manual'
    gateways = values['gateway'] if manual else []
    first = gateways[0].partition('/')[0] if gateways else ''
    for gateway in gateways[1:]:
        address, _, metric = gateway.partition('/')
        others.append(f'0.0.0.0/0 {address}' + (f' {metric}' if metric else ''))
    dns_auto = values.get('dns-auto', True) if not manual else False
    changes = ['ipv4.method', values['method'],
               'ipv4.addresses', ','.join(values['address']) if manual else '',
               'ipv4.gateway', first,
               'ipv4.routes', ','.join(others),
               'ipv4.dns', ','.join(values['dns']),
               'ipv4.ignore-auto-dns', 'no' if dns_auto else 'yes',
               'ipv4.dns-search', ','.join(values['search']),
               'ipv4.route-metric', str(values.get('metric', -1))]
    done = nmcli('connection', 'modify', 'uuid', uuid, *changes)
    if done.returncode:
        log(f'ipv4-set: {done.stderr.strip()}')
        # nmcli's exit status 2 is an argument it does not take; 3 a timeout, 4 activation.
        return 3 if done.returncode == 2 else 1
    if state.strip() in ('activated', 'activating'):
        # The device takes the new settings as it is; when it cannot, the
        # connection comes up again, which with DHCP takes a while that
        # Windows does not wait either.
        done = nmcli('--wait', '10', 'device', 'reapply', device.strip()) if device.strip() else None
        if not done or done.returncode:
            subprocess.Popen(['nmcli', 'connection', 'up', 'uuid', uuid], stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
    return 0


def set_device(name, up):
    done = nmcli('device', 'connect' if up else 'disconnect', name)
    if done.returncode:
        log(f'device {name}: {done.stderr.strip()}')
    return done.returncode == 0


NETWORK_HELPER = '/usr/local/libexec/win4wine-network'


def neigh_flush(name):
    if not os.access(NETWORK_HELPER, os.X_OK):
        log(f'neigh-flush {name}: {NETWORK_HELPER} is not installed (session/account_setup.py)')
        return False
    done = subprocess.run(['pkexec', NETWORK_HELPER, 'neigh-flush', name], capture_output=True, text=True,
                          check=False)
    if done.returncode:
        log(f'neigh-flush {name}: {done.stderr.strip()}')
    return done.returncode == 0


def sleep(action):
    done = subprocess.run(['systemctl', action], capture_output=True, text=True)
    if done.returncode:
        log(f'{action}: {done.stderr.strip()}')
    return done.returncode == 0


def main(arguments):
    if len(arguments) == 2 and arguments[0] == 'time':
        return set_time(arguments[1])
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
    if len(arguments) == 2 and arguments[0] == 'ipv4-get' and UUID.fullmatch(arguments[1]):
        return ipv4_get(arguments[1])
    if len(arguments) >= 2 and arguments[0] == 'ipv4-set' and UUID.fullmatch(arguments[1]):
        values = ipv4_values(arguments[2:])
        return 3 if values is None else ipv4_set(arguments[1], values)
    if len(arguments) == 3 and arguments[0] == 'device' and INTERFACE.fullmatch(arguments[1]) \
            and arguments[2] in ('up', 'down', 'renew'):
        # Connecting an active device activates its profile again: a new lease.
        return 0 if set_device(arguments[1], arguments[2] != 'down') else 1
    if len(arguments) == 2 and arguments[0] == 'neigh-flush' and INTERFACE.fullmatch(arguments[1]):
        return 0 if neigh_flush(arguments[1]) else 1
    if len(arguments) == 2 and arguments[0] == 'adapters':
        return 0 if adapters(arguments[1]) else 1
    if len(arguments) == 2 and arguments[0] == 'ntp-status':
        return 0 if ntp_status(arguments[1]) else 1
    if len(arguments) == 2 and arguments[0] == 'ntp' and arguments[1] in ('on', 'off'):
        return 0 if set_ntp(arguments[1] == 'on') else 1
    if arguments == ['ntp-sync']:
        return 0 if ntp_sync() else 1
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
