"""Play Win2k sound scheme events through the session's audio server."""

import json
import os
from pathlib import Path, PureWindowsPath
import re
import shutil
import socket
import subprocess
import sys
import time


def event_sound(prefix, event):
    key = r'appevents\\schemes\\apps\\.default\\' + event.lower() + '\\\\'
    values = {}
    scheme = None
    try:
        with (prefix / 'user.reg').open(encoding='utf-8', errors='replace') as registry:
            for line in registry:
                if line.startswith('['):
                    section = line.partition(']')[0][1:].lower()
                    scheme = section.removeprefix(key) if section.startswith(key) else None
                elif scheme in ('.current', '.default'):
                    value = re.fullmatch(r'@=(?:str\(2\):)?"(.*)"\s*', line)
                    if value is not None:
                        values[scheme] = value[1]
    except OSError:
        return None
    value = values.get('.current', values.get('.default'))
    if not value:
        return None

    def unescape(match):
        char = match[1]
        if char.startswith('x') and len(char) > 1:
            return chr(int(char[1:], 16))
        return char

    value = re.sub(r'\\(x[0-9a-fA-F]{1,4}|.)', unescape, value)
    value = re.sub(r'%(?:systemroot|windir)%', lambda _: r'C:\Windows', value, flags=re.I)
    sound = PureWindowsPath(value)
    if not sound.drive and not sound.root:
        sound = PureWindowsPath(r'C:\Windows\Media') / sound
    if not re.fullmatch(r'[a-zA-Z]:', sound.drive) or not sound.root:
        return None
    path = prefix / 'dosdevices' / sound.drive.lower()
    try:
        for part in sound.parts[1:]:
            child = path / part
            if not child.exists():
                child = next((p for p in path.iterdir() if p.name.casefold() == part.casefold()), child)
            path = child
        return path.resolve(strict=True) if path.is_file() else None
    except (OSError, ValueError):
        return None


def playback_command(prefix, event, stream):
    sound = event_sound(prefix, event)
    player = shutil.which('paplay')
    if sound is None or player is None:
        return
    # Use the current mixer selection even when the server remembers a
    # different destination for this application's previous streams.
    return [player, '--verbose', '--device=@DEFAULT_SINK@', '--client-name=Win4Wine',
            f'--stream-name={stream}', str(sound)]


def play_exit(prefix, log, *, shutdown=False):
    stream = 'Windows Shutdown' if shutdown else 'Windows Logoff'
    command = playback_command(prefix, 'SystemExit', stream)
    if command is None:
        return
    if os.environ.get('DBUS_SESSION_BUS_ADDRESS') and shutil.which('systemd-run'):
        if shutdown:
            command = [sys.executable, str(Path(__file__).resolve()), *command]
        # The stop order is the reverse of After=. Only the audio stack stays
        # up until this transient playback unit has drained.
        audio = ('pipewire-pulse.service pipewire-pulse.socket pipewire.service pipewire.socket '
                 'wireplumber.service pipewire-session-manager.service '
                 'pulseaudio.service pulseaudio.socket dbus.service')
        # SIGCONT leaves paplay running while systemd observes its exit.
        # TimeoutStopSec still bounds a stalled stream.
        command = ['systemd-run', '--user', '--collect', '--quiet',
                   f'--description=Win4Wine {stream}',
                   '--property=Type=exec', '--property=SyslogIdentifier=win4wine-logoff-audio',
                   '--property=StandardOutput=journal', '--property=StandardError=journal',
                   f'--property=After={audio}', '--property=KillSignal=SIGCONT', '--property=TimeoutStopSec=5s',
                   # A playback stream may disappear before the audio server exits.
                   '--property=ExecStopPost=/usr/bin/echo Playback result: $SERVICE_RESULT $EXIT_CODE $EXIT_STATUS',
                   '--', *command]
    with log.open('ab') as output:
        return subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=output,
                                stderr=subprocess.STDOUT, start_new_session=True)


def alsa_playback_status():
    pactl = shutil.which('pactl')
    if not pactl:
        return None
    selected = subprocess.check_output([pactl, 'get-default-sink'], text=True, timeout=0.15).strip()
    sinks = json.loads(subprocess.check_output([pactl, '--format=json', 'list', 'sinks'], timeout=0.15))
    for sink in sinks:
        if sink['name'] != selected:
            continue
        props = sink['properties']
        card, device, subdevice = (props.get(key, '') for key in ('alsa.card', 'alsa.device', 'alsa.subdevice'))
        if all(field.isascii() and field.isdecimal() for field in (card, device, subdevice)):
            return Path(f'/proc/asound/card{card}/pcm{device}p/sub{subdevice}/status')
    return None


def drain_alsa_output(path):
    def pcm_status():
        status = {}
        for line in path.read_text().splitlines():
            key, separator, value = line.partition(':')
            if separator:
                status[key.strip()] = value.strip()
        return status

    status = pcm_status()
    owner = status.get('owner_pid')
    if status.get('state') not in ('RUNNING', 'DRAINING') or not owner:
        return
    trigger = status['trigger_time']
    # Pulse can finish draining its stream with samples still queued in the
    # device. Keep the audio stack up until the hardware passes that position.
    end = int(status['hw_ptr']) + int(status['delay'])
    deadline = time.monotonic() + 0.5
    while (status.get('state') in ('RUNNING', 'DRAINING') and status.get('owner_pid') == owner
           and status.get('trigger_time') == trigger and int(status['hw_ptr']) < end
           and time.monotonic() < deadline):
        time.sleep(0.005)
        status = pcm_status()


def start_shutdown_player(command):
    # Keep this PID through playback and device drain so the system service
    # can release the temporary ALSA permissions as soon as both are done.
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM | socket.SOCK_NONBLOCK) as request:
            request.sendto(b'1', '/run/win4wine-shutdown-audio/prepare')
    except OSError:
        pass  # The system service is optional.
    with subprocess.Popen(command) as player:
        try:
            status = alsa_playback_status()
        except (OSError, KeyError, ValueError, subprocess.SubprocessError):
            status = None
        result = player.wait()
        if result == 0 and status is not None:
            try:
                drain_alsa_output(status)
            except (OSError, KeyError, ValueError) as failure:
                print(f'Could not verify ALSA output drain: {failure}', file=sys.stderr)
    return result if result >= 0 else 128 - result


def watch_host_shutdown(prepare_shutdown):
    """Handle logind's notice before the display manager stops."""
    from gi.repository import Gio, GLib

    service = 'org.freedesktop.login1'
    path = '/org/freedesktop/login1'
    interface = service + '.Manager'
    context = GLib.MainContext.new()
    context.push_thread_default()
    try:
        bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
        def prepare(_bus, _sender, _path, _interface, _signal, parameters):
            if parameters.unpack() == (True,):
                prepare_shutdown()

        signal = bus.signal_subscribe(
            service, interface, 'PrepareForShutdown', path, None, Gio.DBusSignalFlags.NONE, prepare,
        )
        try:
            GLib.MainLoop.new(context, False).run()
        finally:
            bus.signal_unsubscribe(signal)
    finally:
        context.pop_thread_default()


if __name__ == '__main__':
    sys.exit(start_shutdown_player(sys.argv[1:]))
