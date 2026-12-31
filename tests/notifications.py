#!/usr/bin/env python3
"""Check the notification bridge (session/notify.c) against libnotify's
org.freedesktop.Notifications API.

Runs on a private session bus (dbus-run-session) and a temporary IPC
directory: capabilities and server information, a notification's markup,
application icon and notification image, sender PID, actions in
notify.tsv/notify-ID.argb/notify-ID-image.argb/notify-ID.actions, replacing
a notification, the timeout's NotificationClosed, CloseNotification, the
proxy's click/action/closed commands, a second host deferring to the first,
and one taking the name from a host whose session has ended.
"""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import zlib

ROOT = Path(__file__).resolve().parents[1]
NOTIFY = Path(os.environ.get('WIN4WINE_NOTIFY', ROOT / '.local/bridge/notify'))
if not os.environ.get('NOTIFICATIONS_TEST_BUS'):
    os.environ['NOTIFICATIONS_TEST_BUS'] = '1'
    os.execvp('dbus-run-session', ['dbus-run-session', '--', sys.executable, *sys.argv])

import gi
gi.require_version('Gio', '2.0')
from gi.repository import Gio, GLib

failures = []
signals = []
subscription = None


def check(condition, message):
    print(('PASS: ' if condition else 'FAIL: ') + message)
    if not condition:
        failures.append(message)


def read(path):
    try:
        return path.read_text()
    except OSError:
        return None


def wait(predicate, timeout=5.0):
    end = time.monotonic() + timeout
    context = GLib.MainContext.default()
    while time.monotonic() < end:
        while context.pending():
            context.iteration(False)
        if predicate():
            return True
        time.sleep(0.02)
    return False


def png(path, size, rgba):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    rows = b''.join(b'\0' + bytes(rgba) * size for _ in range(size))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b'\x89PNG\r\n\x1a\n' +
                     chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0)) +
                     chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def argb(path):
    data = path.read_bytes()
    width, height = struct.unpack('<II', data[4:12])
    return data[:4], width, height, [struct.unpack('<I', data[12 + i * 4:16 + i * 4])[0] for i in range(width * height)]


def command(ipc, text, number=[0]):
    number[0] += 1
    tmp = ipc / f'test-{number[0]}.tmp'
    tmp.write_text(text + '\n')
    tmp.replace(ipc / f'test-{number[0]}.notify')


def call(bus, method, parameters):
    return bus.call_sync('org.freedesktop.Notifications', '/org/freedesktop/Notifications',
                         'org.freedesktop.Notifications', method, parameters, None,
                         Gio.DBusCallFlags.NONE, 5000, None)


def notify(bus, app='Test App', replaces=0, icon='', summary='Summary', body='Body', actions=(), hints=None,
           timeout=-1):
    parameters = GLib.Variant('(susssasa{sv}i)', (app, replaces, icon, summary, body, list(actions),
                                                 hints or {}, timeout))
    return call(bus, 'Notify', parameters).unpack()[0]


def on_signal(connection, sender, path, interface, name, parameters, data):
    signals.append((name, parameters.unpack()))


def wait_signal(predicate, timeout=5.0):
    return wait(lambda: any(predicate(*s) for s in signals), timeout)


def lines(ipc):
    return (read(ipc / 'notify.tsv') or '').splitlines()


def main():
    global subscription
    work = Path(tempfile.mkdtemp(prefix='notifications-'))
    ipc = work / 'ipc'
    ipc.mkdir()
    png(work / 'data/icons/hicolor/32x32/apps/notify-test-app.png', 32, (0, 200, 0, 255))
    log = (work / 'notify.log').open('w')
    environment = dict(os.environ, XDG_DATA_HOME=str(work / 'data'))
    host = subprocess.Popen([str(NOTIFY), '--ipc', str(ipc)], stdout=log, stderr=subprocess.STDOUT,
                            env=environment)
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    subscription = bus.signal_subscribe('org.freedesktop.Notifications', 'org.freedesktop.Notifications', None,
                                        '/org/freedesktop/Notifications', None,
                                        Gio.DBusSignalFlags.NONE, on_signal, None)
    following = None
    try:
        check(wait(lambda: bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                                         'NameHasOwner', GLib.Variant('(s)', ('org.freedesktop.Notifications',)),
                                         None, 0, -1, None).unpack()[0]),
              'host owns org.freedesktop.Notifications')

        capabilities = call(bus, 'GetCapabilities', None).unpack()[0]
        check({'actions', 'body', 'body-markup', 'icon-static'} <= set(capabilities),
              'capabilities: %r' % capabilities)
        information = call(bus, 'GetServerInformation', None).unpack()
        check(information[0] == 'win4wine' and information[3] == '1.2',
              'server information: %r' % (information,))

        first = notify(bus, app='Test App', icon='notify-test-app', summary='<b>Build</b> done',
                       body='Line 1\nLine 2 &amp; more', actions=('default', 'Open', 'reply', 'Reply'),
                       hints={'urgency': GLib.Variant('y', 2),
                              'image-data': GLib.Variant('(iiibiiay)', (4, 4, 16, True, 8, 4,
                                                                       bytes((255, 0, 0, 255)) * 16))},
                       timeout=0)
        check(first == 1, 'Notify returns id 1: %r' % first)
        tsv = ipc / 'notify.tsv'
        check(wait(lambda: len(lines(ipc)) == 1 and lines(ipc)[0].startswith('1\t1\t0\tae\t')),
              'notification in notify.tsv: %r' % lines(ipc))
        fields = lines(ipc)[0].split('\t')
        check(fields[:4] == ['1', '1', '0', 'ae'] and fields[4] == str(os.getpid()) and
              fields[5:8] == ['Test App', 'Build done', 'Line 1 Line 2 & more'] and fields[8] == '',
              'markup stripped, whitespace folded, sender pid: %r' % fields)
        icon = ipc / 'notify-1.argb'
        image = ipc / 'notify-1-image.argb'
        check(wait(icon.exists), 'application icon written')
        check(wait(image.exists), 'notification image written')
        if icon.exists():
            magic, width, height, pixels = argb(icon)
            check((magic, width, height) == (b'W4I1', 32, 32), 'W4I1 32x32')
            check(pixels[16 * 32 + 16] == 0xff00c800, 'application icon pixel: %08x' % pixels[16 * 32 + 16])
        if image.exists():
            check(argb(image)[3][16 * 32 + 16] == 0xffff0000,
                  'notification image pixel: %08x' % argb(image)[3][16 * 32 + 16])
        actions = ipc / 'notify-1.actions'
        check(wait(lambda: read(actions) == '1\n0\tOpen\n1\tReply\n'),
              'actions written: %r' % read(actions))

        second = notify(bus, replaces=first, summary='Changed', body='Again', timeout=1000)
        check(second == first, 'replacing keeps the id')
        check(wait(lambda: lines(ipc) and lines(ipc)[0].startswith('1\t2\t1000\t')),
              'replacement has a new sequence and no actions: %r' % lines(ipc))
        check(not actions.exists(), 'actions of the replaced notification removed')
        command(ipc, f'shown {second} 2')
        check(wait_signal(lambda name, args: name == 'NotificationClosed' and args == (first, 1), 3.0),
              'shown notification timeout closes it (reason 1)')

        paused = notify(bus, summary='Menu', timeout=1000)
        wait(lambda: read(ipc / 'notify.tsv'))
        sequence = read(ipc / 'notify.tsv').split('\t')[1]
        command(ipc, f'shown {paused} {sequence}')
        command(ipc, f'menu {paused} {sequence}')
        check(not wait_signal(lambda name, args: name == 'NotificationClosed' and args[0] == paused, 2.0),
              'no timeout while the actions menu is open')
        command(ipc, f'shown {paused} {sequence}')
        check(wait_signal(lambda name, args: name == 'NotificationClosed' and args == (paused, 1)),
              'the timeout starts again after the menu')

        critical = notify(bus, summary='Critical', hints={'urgency': GLib.Variant('y', 2)}, timeout=1000)
        wait(lambda: read(ipc / 'notify.tsv'))
        sequence = read(ipc / 'notify.tsv').split('\t')[1]
        command(ipc, f'shown {critical} {sequence}')
        check(not wait_signal(lambda name, args: name == 'NotificationClosed' and args[0] == critical, 2.0),
              'a critical notification does not expire')
        command(ipc, f'closed {critical} {sequence} 2')
        check(wait_signal(lambda name, args: name == 'NotificationClosed' and args == (critical, 2)),
              'a critical notification closes when dismissed')
        check(wait(lambda: not lines(ipc)), 'expired notification removed')

        third = notify(bus, summary='Close me', timeout=0)
        call(bus, 'CloseNotification', GLib.Variant('(u)', (third,)))
        check(wait_signal(lambda name, args: name == 'NotificationClosed' and args == (third, 3)),
              'CloseNotification closes it (reason 3)')

        fourth = notify(bus, summary='Click me', actions=('reply', 'Reply', 'default', 'Open'), timeout=0)
        check(wait(lambda: lines(ipc) and lines(ipc)[0].split('\t')[0] == str(fourth)),
              'fourth notification is active')
        sequence = int(lines(ipc)[0].split('\t')[1])
        command(ipc, f'click {fourth} {sequence}')
        check(wait_signal(lambda name, args: name == 'ActionInvoked' and args == (fourth, 'default')),
              'click invokes the default action')
        check(wait_signal(lambda name, args: name == 'NotificationClosed' and args == (fourth, 2)),
              'click closes the notification (reason 2)')

        fifth = notify(bus, summary='Choose me', actions=('default', 'Open', 'reply', 'Reply'), timeout=0)
        check(wait(lambda: lines(ipc) and lines(ipc)[0].split('\t')[0] == str(fifth)),
              'fifth notification is active')
        sequence = int(lines(ipc)[0].split('\t')[1])
        command(ipc, f'action {fifth} {sequence} 1')
        check(wait_signal(lambda name, args: name == 'ActionInvoked' and args == (fifth, 'reply')),
              'action command invokes the chosen action')
        check(wait_signal(lambda name, args: name == 'NotificationClosed' and args == (fifth, 2)),
              'action command closes the notification')

        sixth = notify(bus, summary='No default', actions=('reply', 'Reply'), timeout=0)
        check(wait(lambda: lines(ipc) and lines(ipc)[0].split('\t')[0] == str(sixth)),
              'sixth notification is active')
        before = len(signals)
        sequence = int(lines(ipc)[0].split('\t')[1])
        command(ipc, f'click {sixth} {sequence}')
        check(wait_signal(lambda name, args: name == 'NotificationClosed' and args == (sixth, 2)),
              'click without default action only dismisses')
        time.sleep(0.2)
        check(not any(name == 'ActionInvoked' and args[0] == sixth for name, args in signals[before:]),
              'click without default action does not invoke an action')

        seventh = notify(bus, summary='Stale', timeout=0)
        check(wait(lambda: lines(ipc) and lines(ipc)[0].split('\t')[0] == str(seventh)),
              'seventh notification is active')
        before = len(signals)
        command(ipc, f'click {seventh} 0')
        command(ipc, f'closed {seventh} 0 2')
        time.sleep(0.3)
        check(len(signals) == before, 'stale commands are ignored')

        # image-data, as libnotify sends a pixbuf: 4x4 red, RGB byte order
        # with alpha last.
        pixels = bytes((255, 0, 0, 255)) * 16
        image = GLib.Variant('(iiibiiay)', (4, 4, 16, True, 8, 4, pixels))
        eighth = notify(bus, summary='Pixmap', hints={'image-data': image}, timeout=0)
        icon = ipc / f'notify-{eighth}.argb'
        check(wait(icon.exists), 'image-data icon written')
        if icon.exists():
            check(argb(icon)[3][16 * 32 + 16] == 0xffff0000,
                  'image-data pixel: %08x' % argb(icon)[3][16 * 32 + 16])

        persistent = notify(bus, summary='Persistent', timeout=0)
        check(wait(lambda: any(line.split('\t')[0] == str(persistent) for line in lines(ipc))),
              'persistent notification is listed')
        time.sleep(0.3)
        check(any(line.split('\t')[0] == str(persistent) for line in lines(ipc)),
              'timeout 0 is not expired by the host')
        call(bus, 'CloseNotification', GLib.Variant('(u)', (persistent,)))
        check(wait(lambda: not any(line.split('\t')[0] == str(persistent) for line in lines(ipc))),
              'persistent notification closes when asked')

        # supervisor.pid names a process that exists (this test): a live session.
        (ipc / 'supervisor.pid').write_text(f'{os.getpid()}\n')
        marker = ipc / 'notify-999.argb'
        marker.write_bytes(b'x')
        other = subprocess.run([str(NOTIFY), '--ipc', str(ipc)], capture_output=True, text=True, timeout=10,
                               env=environment)
        check(other.returncode == 0 and 'another notification daemon' in other.stderr,
              'a second host defers to the first')
        check(marker.exists(), 'a host that defers leaves the other daemon\'s files alone')

        # Without it the first host's session has ended, and the next session's host takes over.
        (ipc / 'supervisor.pid').unlink()
        (work / 'next').mkdir()
        following = subprocess.Popen([str(NOTIFY), '--ipc', str(work / 'next')], stdout=log,
                                     stderr=subprocess.STDOUT, env=environment)
        check(wait(lambda: host.poll() is not None), 'the stale host ends')
        check(wait((work / 'next/notify.tsv').exists), 'the next session\'s host takes the name')
    finally:
        bus.signal_unsubscribe(subscription)
        for process in (host, following):
            if process and process.poll() is None:
                process.terminate()
                process.wait(5)
        log.close()
    check(not (ipc / 'notify.tsv').exists(), 'notify.tsv removed when the host stops')
    if failures:
        print((work / 'notify.log').read_text())
        sys.exit(1)
    print('PASS: notifications')


main()
