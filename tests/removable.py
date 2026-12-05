#!/usr/bin/env python3
"""session/removable.c against a stand-in for UDisks2 on a private bus: which
devices are mounted and when, XP's "not formatted" message, and encrypted
sticks: the password dialog, unlocking, and locking again at the end.

    tests/removable.py

It runs .local/bridge/removable (bridge-wm/build.sh), or $WIN4WINE_REMOVABLE,
with a made-up "wine" that stands for xptray.exe. Needs dbus-daemon and
python3-gi; no UDisks2, no Wine, no root.
"""
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import warnings

from gi.repository import Gio, GLib

ROOT = Path(__file__).resolve().parents[1]
REMOVABLE = os.environ.get('WIN4WINE_REMOVABLE', str(ROOT / '.local/bridge/removable'))
UDISKS, MANAGER_PATH = 'org.freedesktop.UDisks2', '/org/freedesktop/UDisks2'
BLOCKS, DRIVES = '/org/freedesktop/UDisks2/block_devices/', '/org/freedesktop/UDisks2/drives/'
BLOCK, FILESYSTEM, DRIVE, ENCRYPTED = (UDISKS + '.' + name for name in ('Block', 'Filesystem', 'Drive', 'Encrypted'))
METHODS = {
    FILESYSTEM: '''<method name="Mount"><arg type="a{sv}" direction="in"/><arg type="s" direction="out"/></method>
                   <method name="Unmount"><arg type="a{sv}" direction="in"/></method>''',
    ENCRYPTED: '''<method name="Unlock"><arg type="s" direction="in"/><arg type="a{sv}" direction="in"/>
                  <arg type="o" direction="out"/></method>
                  <method name="Lock"><arg type="a{sv}" direction="in"/></method>''',
    BLOCK: '', DRIVE: ''}
SECRET = b'pass word'

# xptray.exe's stand-in, run as "wine C:\xp\bin\xptray.exe ...": it notes its
# arguments as N.args and what it reads as N.in, and does what the test writes
# into N.ctl ("say TEXT", "exit STATUS").
FAKE_WINE = r'''#!/usr/bin/env python3
import os, sys, threading, time
directory = os.path.join(os.path.dirname(os.path.abspath(sys.argv[0])), 'dialogs')
os.makedirs(directory, exist_ok=True)
if sys.argv[2] == '--not-formatted':
    open(os.path.join(directory, 'not-formatted'), 'a').write(sys.argv[3] + '\n')
    sys.exit(0)
base = os.path.join(directory, str(len([n for n in os.listdir(directory) if n.endswith('.args')]) + 1))
def heard():
    for line in sys.stdin.buffer:
        open(base + '.in', 'ab').write(line)
threading.Thread(target=heard, daemon=True).start()
open(base + '.args.new', 'w').write('\n'.join(sys.argv[1:]))
os.replace(base + '.args.new', base + '.args')
while True:
    if os.path.exists(base + '.ctl'):
        data = open(base + '.ctl', 'rb').read()
        os.unlink(base + '.ctl')
        if data.startswith(b'exit '):
            sys.stdout.flush()
            os._exit(int(data[5:]))
        sys.stdout.buffer.write(data)
        sys.stdout.flush()
    time.sleep(0.01)
'''


def v(kind, value):
    return GLib.Variant(kind, value)


def block(node, drive='Stick', usage='filesystem', size=8589934592, uuid='266E-80E4', ignore=False, system=False,
          mounts=(), label='HOLIDAY', kind=None, backing='/', device=None):
    interfaces = {BLOCK: {
        'Device': v('ay', (device or f'/dev/{node}').encode() + b'\0'), 'Drive': v('o', DRIVES + drive if drive else '/'),
        'HintIgnore': v('b', ignore), 'HintSystem': v('b', system), 'IdLabel': v('s', label),
        'IdType': v('s', kind if kind is not None else ('vfat' if usage == 'filesystem' else '')),
        'IdUUID': v('s', uuid), 'IdUsage': v('s', usage), 'Size': v('t', size),
        'CryptoBackingDevice': v('o', backing)}}
    if usage == 'filesystem':
        interfaces[FILESYSTEM] = {'MountPoints': v('aay', [m.encode() + b'\0' for m in mounts])}
    return BLOCKS + node, interfaces


def drive(name='Stick', removable=True, vendor='Generic', model='Flash Disk'):
    return DRIVES + name, {DRIVE: {'Removable': v('b', removable), 'Vendor': v('s', vendor), 'Model': v('s', model)}}


def locked(node='sdb1', drive='Stick', kind='crypto_LUKS', label='', system=False):
    path, interfaces = block(node, drive, usage='crypto', size=8000000000, uuid='0b6f4f0e', label=label, kind=kind,
                             system=system)
    interfaces[ENCRYPTED] = {'CleartextDevice': v('o', '/')}
    return path, interfaces


def cleartext(backing='sdb1', mounts=()):
    """What was unlocked: no drive of its own, and a "system" device for UDisks2."""
    return block('dm_2d0', None, size=7983222784, uuid='1234-ABCD', system=True, mounts=mounts, label='SECRET',
                 backing=BLOCKS + backing, device='/dev/dm-0')


# The EeePC's own disk, a stick with a partition table, and an empty card reader.
DEVICES = (block('sda1', 'Disk', system=True, mounts=['/boot']), drive('Disk', removable=False),
           block('sdb', usage='', uuid=''), block('sdb1'), block('sdc', 'Reader', usage='', size=0, uuid=''),
           drive(), drive('Reader'))
SDB1 = BLOCKS + 'sdb1'


class UDisks:
    """The objects of UDisks2, their signals, and the calls removable makes."""

    def __init__(self, address):
        self.bus = Gio.DBusConnection.new_for_address_sync(
            address, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION,
            None, None)
        self.objects, self.registered = {}, {}
        self.calls, self.secrets = [], []
        self.mount_error = None     # (D-Bus error name, message) for Mount
        manager = Gio.DBusNodeInfo.new_for_xml(
            '<node><interface name="org.freedesktop.DBus.ObjectManager"><method name="GetManagedObjects">'
            '<arg type="a{oa{sa{sv}}}" direction="out"/></method></interface></node>').interfaces[0]
        self.bus.register_object(MANAGER_PATH, manager, self.on_manager, None, None)
        self.lock = threading.Lock()

    def own(self):
        self.bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus', 'RequestName',
                           v('(su)', (UDISKS, 0)), None, Gio.DBusCallFlags.NONE, -1, None)

    def on_manager(self, connection, sender, path, interface, method, parameters, invocation):
        with self.lock:
            invocation.return_value(v('(a{oa{sa{sv}}})', (self.objects,)))

    def add(self, *items):
        for path, interfaces in items:
            interfaces = {name: dict(values) for name, values in interfaces.items()}
            with self.lock:
                self.objects[path] = interfaces
            for name in interfaces:
                info = Gio.DBusNodeInfo.new_for_xml(f'<node><interface name="{name}">{METHODS[name]}</interface>'
                                                    '</node>').interfaces[0]
                self.registered[path, name] = self.bus.register_object(path, info, self.on_call, None, None)
            self.bus.emit_signal(None, MANAGER_PATH, 'org.freedesktop.DBus.ObjectManager', 'InterfacesAdded',
                                 v('(oa{sa{sv}})', (path, interfaces)))

    def remove(self, path):
        with self.lock:
            interfaces = self.objects.pop(path)
        for name in interfaces:
            self.bus.unregister_object(self.registered.pop((path, name)))
        self.bus.emit_signal(None, MANAGER_PATH, 'org.freedesktop.DBus.ObjectManager', 'InterfacesRemoved',
                             v('(oas)', (path, list(interfaces))))

    def set(self, path, interface, **values):
        with self.lock:
            self.objects[path][interface].update(values)
        self.bus.emit_signal(None, path, 'org.freedesktop.DBus.Properties', 'PropertiesChanged',
                             v('(sa{sv}as)', (interface, values, [])))

    def device(self, path):
        return bytes(self.objects[path][BLOCK]['Device'].unpack()).rstrip(b'\0').decode()

    def on_call(self, connection, sender, path, interface, method, parameters, invocation):
        self.calls.append((method, self.device(path)))
        if method == 'Mount':
            if self.mount_error:
                invocation.return_dbus_error(*self.mount_error)
                return
            self.set(path, FILESYSTEM, MountPoints=v('aay', [b'/media/user/X\0']))
            invocation.return_value(v('(s)', ('/media/user/X',)))
        elif method == 'Unmount':
            self.set(path, FILESYSTEM, MountPoints=v('aay', []))
            invocation.return_value(None)
        elif method == 'Unlock':
            options = parameters.unpack()[1]
            secret = bytes(options.get('keyfile_contents', b''))
            self.secrets.append(secret)
            if secret != SECRET:
                invocation.return_dbus_error('org.freedesktop.UDisks2.Error.Failed',
                                             f'Error unlocking {self.device(path)}: Failed to activate device: '
                                             'Incorrect passphrase.')
                return
            self.add(cleartext(path.rsplit('/', 1)[1]))
            self.set(path, ENCRYPTED, CleartextDevice=v('o', BLOCKS + 'dm_2d0'))
            invocation.return_value(v('(o)', (BLOCKS + 'dm_2d0',)))
        elif method == 'Lock':
            if BLOCKS + 'dm_2d0' in self.objects:
                self.remove(BLOCKS + 'dm_2d0')
            self.set(path, ENCRYPTED, CleartextDevice=v('o', '/'))
            invocation.return_value(None)


class Removable(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        warnings.simplefilter('ignore', DeprecationWarning)
        cls.loop = GLib.MainLoop()
        threading.Thread(target=cls.loop.run, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.loop.quit()

    def setUp(self):
        self.daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--print-address'],
                                       stdout=subprocess.PIPE, text=True)
        self.addCleanup(self.daemon.wait)
        self.addCleanup(self.daemon.terminate)
        self.addCleanup(self.daemon.stdout.close)
        self.address = self.daemon.stdout.readline().strip()
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.prefix = self.root / 'prefix'
        (self.prefix / 'dosdevices').mkdir(parents=True)
        (self.root / 'wine').write_text(FAKE_WINE)
        (self.root / 'wine').chmod(0o755)
        self.dialogs = self.root / 'dialogs'
        self.udisks = UDisks(self.address)
        self.addCleanup(self.udisks.bus.close_sync, None)
        self.process = None

    def tearDown(self):
        if self.process and self.process.poll() is None:
            self.process.kill()
            self.process.wait()
        subprocess.run(['pkill', '-KILL', '-f', str(self.root / 'wine')], check=False)

    def start(self, *devices, own=True):
        self.udisks.add(*devices)
        if own:
            self.udisks.own()
        self.log = self.root / 'removable.log'
        with self.log.open('w') as log:
            self.process = subprocess.Popen([REMOVABLE, str(self.prefix), '--wine', str(self.root / 'wine')],
                                            stdout=log, stderr=subprocess.STDOUT,
                                            env=dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=self.address))

    def settled(self, seconds=0.8):
        time.sleep(seconds)
        return True

    def stop(self):
        self.process.send_signal(signal.SIGTERM)
        self.assertEqual(self.process.wait(timeout=10), 0)

    def pump(self, condition, what, timeout=10):
        end = time.monotonic() + timeout
        while not condition():
            if time.monotonic() > end:
                self.fail(f'timed out waiting for {what}; calls {self.udisks.calls}, log:\n{self.log.read_text()}')
            time.sleep(0.02)

    def mounts(self):
        return [device for method, device in self.udisks.calls if method == 'Mount']

    def dialog(self, number=1):
        path = self.dialogs / f'{number}.args'
        self.pump(path.exists, f'dialog {number}')
        return path.read_text().splitlines()

    def says(self, number, data):
        self.dialog(number)
        (self.dialogs / f'{number}.tmp').write_bytes(data)
        (self.dialogs / f'{number}.tmp').replace(self.dialogs / f'{number}.ctl')

    def heard(self, number):
        try:
            return (self.dialogs / f'{number}.in').read_bytes().splitlines()
        except FileNotFoundError:
            return []

    # Mounting -------------------------------------------------------

    def test_mounts_once(self):
        self.start(*DEVICES)
        self.pump(lambda: self.mounts(), 'the mount')
        self.assertEqual(self.mounts(), ['/dev/sdb1'])
        # Ejected, and still there (a card in a reader that stays powered).
        self.udisks.set(SDB1, FILESYSTEM, MountPoints=v('aay', []))
        self.settled()
        self.assertEqual(self.mounts(), ['/dev/sdb1'])
        self.assertIn('Mounted /dev/sdb1 at /media/user/X', self.log.read_text())

    def test_again_after_it_went(self):
        self.start(*DEVICES)
        self.pump(lambda: self.mounts(), 'the mount')
        self.udisks.remove(SDB1)
        self.settled()
        self.udisks.add(block('sdb1'))
        self.pump(lambda: len(self.mounts()) == 2, 'the second mount')

    def test_back_before_read(self):
        """Pulled out and put back within the time the changes settle."""
        self.start(*DEVICES)
        self.pump(lambda: self.mounts(), 'the mount')
        self.udisks.remove(SDB1)
        self.udisks.add(block('sdb1'))
        self.pump(lambda: len(self.mounts()) == 2, 'the second mount')

    def test_again_for_another_card(self):
        self.start(*DEVICES)
        self.pump(lambda: self.mounts(), 'the mount')
        self.udisks.set(SDB1, FILESYSTEM, MountPoints=v('aay', []))
        self.udisks.set(SDB1, BLOCK, IdUUID=v('s', 'AAAA-0001'))
        self.pump(lambda: len(self.mounts()) == 2, 'the second mount')

    def test_leaves_the_mounted(self):
        self.start(block('sdb1', mounts=['/media/cr/HOLIDAY', '/mnt']), drive())
        self.settled()
        self.assertEqual(self.udisks.calls, [])

    def test_hints_and_empty(self):
        self.start(block('sdb1', ignore=True), block('sdb2', system=True), block('sdb3', size=0),
                   block('sdb4', usage='other'), drive(), block('sdc1', 'Fixed'), drive('Fixed', removable=False))
        self.settled()
        self.assertEqual(self.udisks.calls, [])

    def test_appears_later(self):
        self.start(drive())
        self.udisks.add(block('sdb1'))
        self.pump(lambda: self.mounts(), 'the mount')

    def test_udisks_starts_later(self):
        self.start(*DEVICES, own=False)
        self.pump(lambda: 'not running' in self.log.read_text(), 'its message')
        self.udisks.own()
        self.pump(lambda: self.mounts(), 'the mount')
        self.assertEqual(self.mounts(), ['/dev/sdb1'])

    def test_not_formatted(self):
        os.symlink('/dev/sdb1', self.prefix / 'dosdevices/e::')
        self.udisks.mount_error = ('org.freedesktop.UDisks2.Error.Failed', 'Error mounting /dev/sdb1: wrong fs type')
        self.start(*DEVICES)
        self.pump((self.dialogs / 'not-formatted').exists, 'the message')
        self.assertEqual((self.dialogs / 'not-formatted').read_text(), 'E:\n')

    def test_already_mounted(self):
        os.symlink('/dev/sdb1', self.prefix / 'dosdevices/e::')
        self.udisks.mount_error = ('org.freedesktop.UDisks2.Error.AlreadyMounted', 'already mounted')
        self.start(*DEVICES)
        self.pump(lambda: self.mounts(), 'the mount')
        self.settled()
        self.assertFalse(self.dialogs.exists())

    # Encrypted sticks -----------------------------------------------

    def test_asks_once(self):
        self.start(locked(), drive())
        self.assertEqual(self.dialog(), [r'C:\xp\bin\xptray.exe', '--unlock', 'Generic Flash Disk', '8000000000',
                                         '--quiet'])
        self.udisks.set(SDB1, BLOCK, HintIgnore=v('b', False))
        self.settled()
        self.assertEqual(sorted(p.name for p in self.dialogs.glob('*.args')), ['1.args'])

    def test_label(self):
        self.start(locked(label='VAULT'), drive())
        self.assertEqual(self.dialog()[2], 'VAULT')

    def test_no_model(self):
        """A stick on the EeePC: Vendor "090c", Model empty."""
        self.start(locked(), drive(vendor='090c', model=''))
        self.assertEqual(self.dialog()[2], '')

    def test_only_luks(self):
        self.start(locked(kind='BitLocker'), drive())
        self.settled()
        self.assertFalse(self.dialogs.exists())

    def test_sound_for_a_new_one(self):
        self.start(drive())
        self.settled()
        self.udisks.add(locked())
        self.assertNotIn('--quiet', self.dialog())

    def test_wrong_then_right(self):
        self.start(locked(), drive())
        self.says(1, b'passphrase:secret guess\n')
        self.pump(lambda: self.heard(1) == [b'wrong'], '"wrong"')
        self.says(1, b'passphrase:' + SECRET + b'\n')
        self.pump(lambda: self.heard(1) == [b'wrong', b'ok'], '"ok"')
        self.assertEqual(self.udisks.secrets, [b'secret guess', SECRET])
        self.pump(lambda: self.mounts(), 'the mount')
        self.assertEqual(self.mounts(), ['/dev/dm-0'])
        log = self.log.read_text()
        self.assertIn('incorrect password', log)
        self.assertNotIn('secret guess', log)
        self.assertNotIn(SECRET.decode(), log)

    def test_line_in_parts(self):
        self.start(locked(), drive())
        self.says(1, b'passphrase:pass ')
        self.settled(0.3)
        self.assertEqual(self.udisks.secrets, [])
        self.says(1, b'word\r\n')
        self.pump(lambda: self.udisks.secrets == [SECRET], 'the unlock')

    def test_bytes_as_they_are(self):
        self.start(locked(), drive())
        self.says(1, b'passphrase:\xff\x00x\n')
        self.pump(lambda: self.udisks.secrets == [b'\xff\x00x'], 'the unlock')

    def test_empty(self):
        self.start(locked(), drive())
        self.says(1, b'passphrase:\n')
        self.pump(lambda: self.heard(1) == [b'wrong'], '"wrong"')
        self.assertEqual(self.udisks.secrets, [])

    def test_cancel(self):
        self.start(locked(), drive())
        self.says(1, b'exit 1')
        self.pump(lambda: 'stays locked' in self.log.read_text(), 'the end of the dialog')
        self.udisks.set(SDB1, BLOCK, HintIgnore=v('b', False))
        self.settled()
        self.assertEqual((sorted(p.name for p in self.dialogs.glob('*.args')), self.udisks.calls), (['1.args'], []))

    def test_pulled_out(self):
        self.start(locked(), drive())
        self.dialog()
        self.udisks.remove(SDB1)
        self.pump(lambda: self.heard(1) == [b'gone'], '"gone"')
        self.udisks.add(locked())
        self.dialog(2)

    def test_one_at_a_time(self):
        self.start(locked(), locked('sdb2'), drive())
        self.dialog()
        self.settled()
        self.assertFalse((self.dialogs / '2.args').exists())
        self.says(1, b'exit 1')
        self.dialog(2)

    def test_unlocked_elsewhere(self):
        self.start(locked(), drive())
        self.dialog()
        self.udisks.add(cleartext())
        self.udisks.set(SDB1, ENCRYPTED, CleartextDevice=v('o', BLOCKS + 'dm_2d0'))
        self.pump(lambda: self.heard(1) == [b'ok'], '"ok"')

    def test_locked_by_eject_is_not_asked_again(self):
        self.start(locked(), drive())
        self.says(1, b'passphrase:' + SECRET + b'\n')
        self.pump(lambda: self.mounts(), 'the mount')
        self.udisks.remove(BLOCKS + 'dm_2d0')
        self.udisks.set(SDB1, ENCRYPTED, CleartextDevice=v('o', '/'))
        self.settled()
        self.assertFalse((self.dialogs / '2.args').exists())

    def test_unlocked_internal_disk(self):
        self.start(locked('sda1', 'Disk', system=True), cleartext('sda1'), drive('Disk', removable=False))
        self.settled()
        self.assertEqual(self.udisks.calls, [])

    def test_locks_at_the_end(self):
        self.start(locked(), drive())
        self.says(1, b'passphrase:' + SECRET + b'\n')
        self.pump(lambda: self.mounts(), 'the mount')
        self.udisks.calls.clear()
        self.stop()
        self.assertEqual(self.udisks.calls, [('Unmount', '/dev/dm-0'), ('Lock', '/dev/sdb1')])

    def test_leaves_what_others_unlocked(self):
        self.start(locked(), cleartext(mounts=['/media/x']), drive())
        self.udisks.set(SDB1, ENCRYPTED, CleartextDevice=v('o', BLOCKS + 'dm_2d0'))
        self.settled()
        self.stop()
        self.assertEqual(self.udisks.calls, [])

    def test_ends_the_dialog_at_the_end(self):
        self.start(locked(), drive())
        self.dialog()
        self.stop()
        self.pump(lambda: subprocess.run(['pgrep', '-f', str(self.root / 'wine')], capture_output=True).returncode,
                  'the dialog to end', 3)

if __name__ == '__main__':
    if not os.access(REMOVABLE, os.X_OK):
        sys.exit(f'{REMOVABLE} is not built (bridge-wm/build.sh)')
    unittest.main()
