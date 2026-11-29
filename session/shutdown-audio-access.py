#!/usr/bin/python3
"""Preserve the selected ALSA output while a Win2k shutdown sound drains."""

import grp
import json
import os
from pathlib import Path
import pwd
import signal
import socket
import stat
import struct
import subprocess

from gi.repository import Gio, GLib


LOGIN = 'org.freedesktop.login1'
MANAGER = '/org/freedesktop/login1'
PROPERTIES = 'org.freedesktop.DBus.Properties'
REQUEST = '/run/win4wine-shutdown-audio/prepare'
CREDENTIALS = struct.Struct('iII')


def active_account(bus):
    def properties(path, method, parameters):
        result = bus.call_sync(LOGIN, path, PROPERTIES, method, parameters, None,
                               Gio.DBusCallFlags.NONE, 200, None)
        return result.unpack()[0]

    _, path = properties(f'{MANAGER}/seat/seat0', 'Get',
                         GLib.Variant('(ss)', (LOGIN + '.Seat', 'ActiveSession')))
    if path == '/':
        return None
    session = properties(path, 'GetAll', GLib.Variant('(s)', (LOGIN + '.Session',)))
    if not session.get('Active') or session.get('Desktop') not in ('win2k-shell', 'win2k-shell-wayland'):
        return None
    uid, _ = session['User']
    if uid == 0:
        return None
    account = pwd.getpwuid(uid)
    group = grp.getgrgid(account.pw_gid)
    # The additional ACL must never grant access to another account.
    if group.gr_name != account.pw_name or set(group.gr_mem) - {account.pw_name} or any(
            p.pw_gid == account.pw_gid and p.pw_uid != uid for p in pwd.getpwall()):
        return None
    return uid, account.pw_gid


def pulse(uid, gid, *args):
    runtime = f'/run/user/{uid}'
    return subprocess.check_output(['/usr/bin/pactl', *args], user=uid, group=gid,
                                   extra_groups=[], timeout=0.15,
                                   env={'XDG_RUNTIME_DIR': runtime, 'HOME': runtime, 'LC_ALL': 'C',
                                        'PULSE_SERVER': f'unix:{runtime}/pulse/native'})


def output_devices(uid, gid):
    selected = pulse(uid, gid, 'get-default-sink').decode().strip()
    sinks = json.loads(pulse(uid, gid, '--format=json', 'list', 'sinks'))
    sink = next((item for item in sinks if item['name'] == selected), None)
    if sink is None:
        return None
    props = sink['properties']
    card = str(props.get('alsa.card', ''))
    if not card.isascii() or not card.isdecimal():
        return None
    # PipeWire removes the card if access to any of its PCM or offload
    # devices is lost, even while a playback-only stream is running.
    directory = Path('/dev/snd')
    card = int(card)
    paths = [directory / f'controlC{card}', *directory.glob(f'pcmC{card}D*'),
             *directory.glob(f'comprC{card}D*')]
    for path in paths:
        device = path.lstat()
        if not stat.S_ISCHR(device.st_mode) or os.major(device.st_rdev) != 116:
            return None
        acl = subprocess.check_output(['/usr/bin/getfacl', '-cpn', str(path)], text=True).splitlines()
        if f'user:{uid}:rw-' not in acl or 'mask::rw-' not in acl:
            return None  # Preserve only access which the active seat already granted.
        if any(entry.startswith(f'group:{gid}:') for entry in acl):
            return None  # The administrator already manages access for this group.
    return paths


def main():
    bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
    loop = GLib.MainLoop()
    paths = None
    gid = None
    pidfd = None
    watch = timeout = 0
    granted = shutting_down = False

    def release(*_):
        nonlocal paths, gid, pidfd, watch, timeout, granted
        if granted:
            try:
                subprocess.run(['/usr/bin/setfacl', '-n', '-x', f'g:{gid}', '--', *paths],
                               check=True, timeout=1)
                print('Released Win2k shutdown audio device access', flush=True)
            except (OSError, subprocess.SubprocessError) as failure:
                print(f'Could not release Win2k shutdown audio device access: {failure}', flush=True)
        granted = False
        paths = None
        if watch:
            GLib.source_remove(watch)
            watch = 0
        if timeout:
            GLib.source_remove(timeout)
            timeout = 0
        if pidfd is not None:
            os.close(pidfd)
            pidfd = None
        gid = None
        return GLib.SOURCE_REMOVE

    def preserve():
        nonlocal granted
        if not paths or granted:
            return
        # Clean up both paths even if setfacl succeeds for only one.
        granted = True
        subprocess.run(['/usr/bin/setfacl', '-n', '-m', f'g:{gid}:rw', '--', *paths],
                       check=True, timeout=0.15)
        print(f'Preserved ALSA output on {paths[0].name} for Win2k shutdown sound', flush=True)

    def prepare(_bus, _sender, _path, _interface, _name, parameters):
        nonlocal shutting_down
        shutting_down, = parameters.unpack()
        if not shutting_down:
            release()
            return
        try:
            preserve()
        except (OSError, subprocess.SubprocessError) as failure:
            print(f'Could not preserve Win2k shutdown audio: {failure}', flush=True)
            release()

    def prepare_player(*_):
        nonlocal paths, gid, pidfd, watch, timeout
        data, credentials, _, _ = listener.recvmsg(2, socket.CMSG_SPACE(CREDENTIALS.size))
        if data != b'1' or pidfd is not None:
            return GLib.SOURCE_CONTINUE
        try:
            for level, kind, value in credentials:
                if (level, kind) != (socket.SOL_SOCKET, socket.SCM_CREDENTIALS):
                    continue
                pid, uid, _ = CREDENTIALS.unpack(value)
                account = active_account(bus)
                if not account or account[0] != uid:
                    break
                paths = output_devices(*account)
                if not paths:
                    break
                gid = account[1]
                pidfd = os.pidfd_open(pid)
                if Path(f'/proc/{pid}').stat().st_uid != uid:
                    release()
                    break
                watch = GLib.unix_fd_add_full(GLib.PRIORITY_DEFAULT, pidfd, GLib.IO_IN, release)
                timeout = GLib.timeout_add_seconds(6, release)
                # Registration can arrive on either side of logind's notice.
                # An unprivileged request alone never changes device access.
                if shutting_down:
                    preserve()
                break
        except (OSError, KeyError, ValueError, GLib.Error, subprocess.SubprocessError) as failure:
            print(f'Could not prepare Win2k shutdown audio: {failure}', flush=True)
            release()
        return GLib.SOURCE_CONTINUE

    def stop():
        release()
        loop.quit()
        return GLib.SOURCE_REMOVE

    bus.signal_subscribe(LOGIN, LOGIN + '.Manager', 'PrepareForShutdown', MANAGER,
                         None, Gio.DBusSignalFlags.NONE, prepare)
    GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGTERM, stop)
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as listener:
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_PASSCRED, 1)
        Path(REQUEST).unlink(missing_ok=True)
        listener.bind(REQUEST)
        os.chmod(REQUEST, 0o666)
        GLib.unix_fd_add_full(GLib.PRIORITY_DEFAULT, listener.fileno(), GLib.IO_IN, prepare_player)
        loop.run()


if __name__ == '__main__':
    main()
