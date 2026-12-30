#!/usr/bin/env python3
"""Check that the tray host takes the watcher name from a stale host left by
an ended session, and leaves the name to another live win4wine session.

A stale host has no proxy.lock held and no supervisor.pid; its session ended.
A live session has supervisor.pid (written by session/supervisor.c). The
second host ends the stale one and owns the watcher itself; a third host
defers to the live session. Runs on a private session bus.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
TRAY = Path(os.environ.get('WIN4WINE_TRAY', ROOT / '.local/bridge/tray'))
if not os.environ.get('TRAY_TAKEOVER_TEST_BUS'):
    os.environ['TRAY_TAKEOVER_TEST_BUS'] = '1'
    os.execvp('dbus-run-session', ['dbus-run-session', '--', sys.executable, *sys.argv])

import gi
gi.require_version('Gio', '2.0')
from gi.repository import Gio, GLib

failures = []

ITEM_XML = '''<node>
<interface name="org.kde.StatusNotifierItem">
<method name="Activate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
<method name="SecondaryActivate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
<method name="ContextMenu"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
<property name="Id" type="s" access="read"/><property name="Title" type="s" access="read"/>
<property name="Status" type="s" access="read"/><property name="IconName" type="s" access="read"/>
<property name="IconPixmap" type="a(iiay)" access="read"/>
<property name="ToolTip" type="(sa(iiay)ss)" access="read"/>
<property name="ItemIsMenu" type="b" access="read"/><property name="Menu" type="o" access="read"/>
</interface></node>'''


class Item:
    """A StatusNotifierItem for the stale host to list before it goes."""

    def __init__(self, bus):
        self.props = {
            'Id': GLib.Variant('s', 'takeover-test'), 'Title': GLib.Variant('s', 'Takeover item'),
            'Status': GLib.Variant('s', 'Active'), 'IconName': GLib.Variant('s', ''),
            'IconPixmap': GLib.Variant('a(iiay)', []), 'ToolTip': GLib.Variant('(sa(iiay)ss)', ('', [], 'Takeover item', '')),
            'ItemIsMenu': GLib.Variant('b', False), 'Menu': GLib.Variant('o', '/Menu')}
        node = Gio.DBusNodeInfo.new_for_xml(ITEM_XML)
        bus.register_object('/StatusNotifierItem', node.interfaces[0], self.method, self.prop, None)

    def method(self, bus, sender, path, iface, name, params, invocation):
        invocation.return_value(None)

    def prop(self, bus, sender, path, iface, name):
        return self.props[name]


def check(condition, message):
    print(('PASS: ' if condition else 'FAIL: ') + message)
    if not condition:
        failures.append(message)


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


def owner(bus):
    try:
        return bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                             'GetConnectionUnixProcessID', GLib.Variant('(s)', ('org.kde.StatusNotifierWatcher',)),
                             None, Gio.DBusCallFlags.NONE, 1000, None).unpack()[0]
    except GLib.Error:
        return None


def main():
    work = Path(tempfile.mkdtemp(prefix='tray-takeover-'))
    stale, live, other = work / 'stale', work / 'live', work / 'other'
    for directory in (stale, live, other):
        directory.mkdir()
    environment = dict(os.environ)
    environment.pop('DISPLAY', None)
    logs = [(work / name).open('w') for name in ('stale.log', 'live.log', 'other.log')]
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    item_bus = Gio.DBusConnection.new_for_address_sync(
        Gio.dbus_address_get_for_bus_sync(Gio.BusType.SESSION, None),
        Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
    item = Item(item_bus)
    item_name = Gio.bus_own_name_on_connection(item_bus, 'org.example.TakeoverTest', 0, None, None)
    first = subprocess.Popen([str(TRAY), '--ipc', str(stale)], stdout=logs[0], stderr=subprocess.STDOUT,
                             env=environment)
    second = third = None
    try:
        check(wait(lambda: owner(bus) == first.pid), 'the first host owns the watcher')
        bus.call_sync('org.kde.StatusNotifierWatcher', '/StatusNotifierWatcher', 'org.kde.StatusNotifierWatcher',
                      'RegisterStatusNotifierItem', GLib.Variant('(s)', ('org.example.TakeoverTest',)),
                      None, Gio.DBusCallFlags.NONE, -1, None)
        check(wait(lambda: 'Takeover item' in (stale / 'tray.tsv').read_text()), 'the item is listed by the first host')
        second = subprocess.Popen([str(TRAY), '--ipc', str(live)], stdout=logs[1], stderr=subprocess.STDOUT,
                                  env=environment)
        check(wait(lambda: first.poll() is not None), 'the stale host ends')
        check(wait(lambda: owner(bus) == second.pid), 'the second host takes the watcher')
        check(wait(lambda: (live / 'tray.tsv').exists()), 'the second host writes its own tray.tsv')
        check(wait(lambda: 'Takeover item' in (live / 'tray.tsv').read_text()),
              'the stale host\'s item is registered by the second host')

        # A session that is still alive keeps the name: supervisor.pid names a
        # process that exists (this test).
        (live / 'supervisor.pid').write_text(f'{os.getpid()}\n')
        third = subprocess.Popen([str(TRAY), '--ipc', str(other)], stdout=logs[2], stderr=subprocess.STDOUT,
                                 env=environment)
        third.wait(5)
        check(third.returncode == 0, 'a third host defers to a live session')
    finally:
        for process in (first, second, third):
            if process and process.poll() is None:
                process.terminate()
                process.wait(5)
        Gio.bus_unown_name(item_name)
        item_bus.close_sync(None)
        for log in logs:
            log.close()
    other_text = (work / 'other.log').read_text()
    check('another StatusNotifierWatcher' in other_text, 'the live session keeps the watcher: %r' % other_text)
    check(not (live / 'tray.tsv').exists(), 'live tray.tsv removed when the host stops')
    if failures:
        for name in ('stale.log', 'live.log', 'other.log'):
            print('--- %s' % name)
            print((work / name).read_text())
        sys.exit(1)
    print('PASS: tray takeover')


main()
