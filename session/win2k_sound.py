"""Play the Win2k exit event independently of the Wine session."""

import os
from pathlib import Path, PureWindowsPath
import re
import shutil
import subprocess


def exit_sound(prefix):
    key = r'appevents\\schemes\\apps\\.default\\systemexit\\'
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


def play_exit(prefix, log):
    sound = exit_sound(prefix)
    player = shutil.which('paplay')
    if sound is None or player is None:
        return
    command = [player, '--client-name=Win4Wine', '--stream-name=Windows Logoff', str(sound)]
    if os.environ.get('DBUS_SESSION_BUS_ADDRESS') and shutil.which('systemd-run'):
        # The stop order is the reverse of After=. Only the audio stack stays
        # up until this transient playback unit has drained.
        audio = ('pipewire-pulse.service pipewire-pulse.socket pipewire.service pipewire.socket '
                 'pipewire-session-manager.service pulseaudio.service pulseaudio.socket dbus.service')
        # SIGCONT leaves paplay running while systemd observes its exit.
        # TimeoutStopSec still bounds a stalled stream.
        command = ['systemd-run', '--user', '--collect', '--quiet',
                   '--description=Win4Wine logoff sound',
                   f'--property=After={audio}', '--property=KillSignal=SIGCONT', '--property=TimeoutStopSec=5s',
                   '--', *command]
    with log.open('ab') as output:
        return subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=output,
                                stderr=subprocess.STDOUT, start_new_session=True)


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
