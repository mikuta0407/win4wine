#!/usr/bin/env python3
"""session/removable.py with a stand-in for udisksctl and the text udisksctl
prints (taken from udisks 2.10 with tools/bench/udisks-mock.py, and shortened).
No Wine, no UDisks2, no devices.

    tests/removable.py
"""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest
import unittest.mock

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('removable_helper', ROOT / 'session/removable.py')
helper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(helper)


def block(node, drive, usage='filesystem', size=8589934592, uuid='266E-80E4', ignore='false', system='false',
          mounts=None):
    text = f'''/org/freedesktop/UDisks2/block_devices/{node}:
  org.freedesktop.UDisks2.Block:
    Configuration:              []
    Device:                     /dev/{node}
    Drive:                      '/org/freedesktop/UDisks2/drives/{drive}'
    HintIgnore:                 {ignore}
    HintSystem:                 {system}
    IdLabel:                    HOLIDAY
    IdType:                     {'vfat' if usage == 'filesystem' else ''}
    IdUUID:                     {uuid}
    IdUsage:                    {usage}
    Size:                       {size}
    Symlinks:                   /dev/disk/by-diskseq/9
                                /dev/disk/by-id/usb-Generic_Flash_Disk-0:0
'''
    if usage == 'filesystem':
        lines = (mounts or [''])
        text += f'''  org.freedesktop.UDisks2.Filesystem:
    MountPoints:        {lines[0]}
''' + ''.join(f'                        {m}\n' for m in lines[1:]) + f'''    Size:               {size}
'''
    return text + '\n'


def drive(name, removable='true', bus='usb'):
    return f'''/org/freedesktop/UDisks2/drives/{name}:
  org.freedesktop.UDisks2.Drive:
    ConnectionBus:              {bus}
    MediaCompatibility:
    Model:                      Flash Disk
    Removable:                  {removable}
    Vendor:                     Generic

'''


# The EeePC's own disk, a stick with a partition table, and an empty card reader.
DUMP = (block('sda1', 'Disk', system='true', mounts=['/boot']) + drive('Disk', 'false', '') +
        block('sdb', 'Stick', usage='', uuid='') + block('sdb1', 'Stick') +
        block('sdc', 'Reader', usage='', size=0, uuid='') + drive('Stick') + drive('Reader'))


class Parsing(unittest.TestCase):
    def test_dump(self):
        objects = helper.parse_dump(DUMP)
        block = objects['/org/freedesktop/UDisks2/block_devices/sdb1']['org.freedesktop.UDisks2.Block']
        self.assertEqual(block['Device'], '/dev/sdb1')
        self.assertEqual(block['Symlinks'].split('\n')[1], '/dev/disk/by-id/usb-Generic_Flash_Disk-0:0')
        boot = objects['/org/freedesktop/UDisks2/block_devices/sda1']['org.freedesktop.UDisks2.Filesystem']
        self.assertEqual(boot['MountPoints'], '/boot')

    def test_only_removable_file_systems(self):
        found = helper.removable(helper.parse_dump(DUMP))
        self.assertEqual([(d, m) for d, _, m in found.values()], [('/dev/sdb1', False)])

    def test_hints_and_empty(self):
        text = (block('sdb1', 'Stick', ignore='true') + block('sdb2', 'Stick', system='true') +
                block('sdb3', 'Stick', size=0) + block('sdb4', 'Stick', usage='other') + drive('Stick'))
        self.assertEqual(helper.removable(helper.parse_dump(text)), {})

    def test_mounted_twice(self):
        text = block('sdb1', 'Stick', mounts=['/media/cr/HOLIDAY', '/mnt']) + drive('Stick')
        self.assertTrue(helper.removable(helper.parse_dump(text))['/org/freedesktop/UDisks2/block_devices/sdb1'][2])

    def test_monitor_lines(self):
        yes = ['12:34:30.376: Added /org/freedesktop/UDisks2/block_devices/sdb',
               '12:34:31.399: /org/freedesktop/UDisks2/block_devices/sdb1: org.freedesktop.UDisks2.Filesystem: '
               'Properties Changed', '12:34:33.440: Removed /org/freedesktop/UDisks2/block_devices/sdb1']
        no = ['Monitoring the udisks daemon. Press Ctrl+C to exit.',
              '12:34:29.318: The udisks-daemon is running (name-owner :1.71).',
              '12:40:01.000: /org/freedesktop/UDisks2/drives/TOSHIBA: org.freedesktop.UDisks2.Drive.Ata: '
              'Properties Changed',
              '  Drive:                      \'/org/freedesktop/UDisks2/drives/Stick\'',
              '    Partitions:         /org/freedesktop/UDisks2/block_devices/sdb1']
        self.assertTrue(all(map(helper.concerns_devices, yes)))
        self.assertFalse(any(map(helper.concerns_devices, no)))
        self.assertEqual([helper.removed(line) for line in yes],
                         [None, None, '/org/freedesktop/UDisks2/block_devices/sdb1'])


class Mounting(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.prefix = Path(temporary.name)
        (self.prefix / 'dosdevices').mkdir()
        self.dump, self.calls, self.fail = DUMP, [], ''
        self.mounter = helper.Mounter(str(self.prefix), 'wine', run=self.run_udisksctl)
        self.told = []
        real = helper.subprocess.Popen
        self.addCleanup(setattr, helper.subprocess, 'Popen', real)
        helper.subprocess.Popen = lambda args, **_: self.told.append(args)

    def run_udisksctl(self, args, **_):
        self.assertEqual(args[0], 'udisksctl')
        if args[1] == 'dump':
            return subprocess.CompletedProcess(args, 0, self.dump, '')
        self.calls.append(args[1:])
        if self.fail:
            return subprocess.CompletedProcess(args, 1, '', self.fail)
        return subprocess.CompletedProcess(args, 0, 'Mounted', '')

    def test_mounts_once(self):
        self.mounter.reconcile()
        # Ejected, and still there (a card in a reader that stays powered).
        self.mounter.reconcile()
        self.assertEqual(self.calls, [['mount', '--no-user-interaction', '-b', '/dev/sdb1']])

    def test_again_after_it_went(self):
        self.mounter.reconcile()
        self.dump = drive('Stick')
        self.mounter.reconcile()
        self.dump = DUMP
        self.mounter.reconcile()
        self.assertEqual(len(self.calls), 2)

    def test_back_before_read(self):
        """Pulled out and put back between two readings."""
        self.mounter.reconcile()
        self.mounter.forget('/org/freedesktop/UDisks2/block_devices/sdb1')
        self.mounter.reconcile()
        self.assertEqual(len(self.calls), 2)

    def test_again_for_another_card(self):
        self.mounter.reconcile()
        self.dump = DUMP.replace('266E-80E4', 'AAAA-0001')
        self.mounter.reconcile()
        self.assertEqual(len(self.calls), 2)

    def test_leaves_the_mounted(self):
        self.dump = block('sdb1', 'Stick', mounts=['/media/cr/HOLIDAY']) + drive('Stick')
        self.mounter.reconcile()
        self.assertEqual(self.calls, [])

    def test_not_formatted(self):
        os.symlink('/dev/sdb1', self.prefix / 'dosdevices/e::')
        self.fail = 'Error mounting /dev/sdb1: GDBus.Error:org.freedesktop.UDisks2.Error.Failed: wrong fs type'
        self.mounter.reconcile()
        self.assertEqual(self.told, [['wine', r'C:\xp\bin\xptray.exe', '--not-formatted', 'E:']])

    def test_already_mounted(self):
        self.fail = 'GDBus.Error:org.freedesktop.UDisks2.Error.AlreadyMounted: already mounted'
        self.mounter.reconcile()
        self.assertEqual(self.told, [])

    def test_drive_letter(self):
        self.assertIsNone(helper.drive_letter(str(self.prefix), '/dev/sdb1', wait=0))
        os.symlink('/dev/sdb1', self.prefix / 'dosdevices/f::')
        self.assertEqual(helper.drive_letter(str(self.prefix), '/dev/sdb1', wait=0), 'F:')


def locked(node, drive, kind='crypto_LUKS', cleartext='/', label=''):
    """An encrypted partition, as UDisks2 shows it."""
    return f'''/org/freedesktop/UDisks2/block_devices/{node}:
  org.freedesktop.UDisks2.Block:
    CryptoBackingDevice:        '/'
    Device:                     /dev/{node}
    Drive:                      '/org/freedesktop/UDisks2/drives/{drive}'
    HintIgnore:                 false
    HintSystem:                 false
    IdLabel:                    {label}
    IdType:                     {kind}
    IdUUID:                     0b6f4f0e-6c1a-4a57-9a52-2f4f3f0a9d11
    IdUsage:                    crypto
    Size:                       8000000000
  org.freedesktop.UDisks2.Encrypted:
    CleartextDevice:            '{cleartext}'
    HintEncryptionType:

'''


def cleartext(backing, mounts=''):
    """What was unlocked: no drive of its own, and a "system" device for UDisks2."""
    return f'''/org/freedesktop/UDisks2/block_devices/dm_2d0:
  org.freedesktop.UDisks2.Block:
    CryptoBackingDevice:        '/org/freedesktop/UDisks2/block_devices/{backing}'
    Device:                     /dev/dm-0
    Drive:                      '/'
    HintIgnore:                 false
    HintSystem:                 true
    IdLabel:                    SECRET
    IdType:                     vfat
    IdUUID:                     1234-ABCD
    IdUsage:                    filesystem
    Size:                       7983222784
  org.freedesktop.UDisks2.Filesystem:
    MountPoints:        {mounts}
    Size:               7983222784

'''


LOCKED = locked('sdb1', 'Stick') + drive('Stick')
UNLOCKED = (locked('sdb1', 'Stick', cleartext='/org/freedesktop/UDisks2/block_devices/dm_2d0') +
            cleartext('sdb1') + drive('Stick'))
SDB1 = '/org/freedesktop/UDisks2/block_devices/sdb1'


class Encrypted(unittest.TestCase):
    def test_locked(self):
        found = helper.containers(helper.parse_dump(LOCKED))
        self.assertEqual([(d, closed, n, size) for d, _, closed, n, size in found.values()],
                         [('/dev/sdb1', True, 'Generic Flash Disk', '8000000000')])
        self.assertEqual(helper.removable(helper.parse_dump(LOCKED)), {})

    def test_label(self):
        found = helper.containers(helper.parse_dump(locked('sdb1', 'Stick', label='VAULT') + drive('Stick')))
        self.assertEqual(found[SDB1][3], 'VAULT')

    def test_no_model(self):
        """A stick on the EeePC: Vendor "090c", Model empty."""
        text = locked('sdb1', 'Stick') + drive('Stick').replace('Flash Disk', '').replace('Generic', '090c')
        self.assertEqual(helper.containers(helper.parse_dump(text))[SDB1][3], '')

    def test_unlocked_counts_as_removable(self):
        objects = helper.parse_dump(UNLOCKED)
        self.assertEqual([d for d, _, _ in helper.removable(objects).values()], ['/dev/dm-0'])
        self.assertFalse(helper.containers(objects)[SDB1][2])

    def test_unlocked_internal_disk(self):
        text = (locked('sda1', 'Disk').replace('HintSystem:                 false', 'HintSystem:                 true')
                + cleartext('sda1') + drive('Disk', 'false', ''))
        self.assertEqual(helper.removable(helper.parse_dump(text)), {})
        self.assertEqual(helper.containers(helper.parse_dump(text)), {})

    def test_backing_gone(self):
        self.assertEqual(helper.removable(helper.parse_dump(cleartext('sdb1') + drive('Stick'))), {})

    def test_only_luks(self):
        text = locked('sdb1', 'Stick', kind='BitLocker') + drive('Stick')
        self.assertEqual(helper.containers(helper.parse_dump(text)), {})


class Pipe:
    def __init__(self, told):
        self.told = told

    def write(self, data):
        self.told.append(data)

    def flush(self):
        pass

    def close(self):
        pass


class FakeDialog:
    """xptray.exe --unlock: what it writes comes from a pipe, what it reads is kept."""

    def __init__(self, command, **_):
        self.command, self.told, self.status = command, [], 0
        read, self.write = os.pipe()
        self.stdout = os.fdopen(read, 'rb', buffering=0)
        self.stdin = Pipe(self.told)

    def says(self, data):
        os.write(self.write, data)

    def close_output(self, status):
        self.status = status
        os.close(self.write)

    def kill(self):
        pass

    def wait(self, timeout=None):
        return self.status

    def poll(self):
        return self.status



class Unlocking(unittest.TestCase):
    def setUp(self):
        self.dump, self.calls, self.secrets, self.dialogs = LOCKED, [], [], []
        self.mounter = helper.Mounter('/nowhere', 'wine', run=self.run_udisksctl, popen=self.popen)

    def popen(self, command, **_):
        dialog = FakeDialog(command)
        self.dialogs.append(dialog)
        return dialog

    def run_udisksctl(self, args, input=None, **_):
        if args[1] == 'dump':
            return subprocess.CompletedProcess(args, 0, self.dump, '')
        self.calls.append(args[1:])
        if args[1] == 'unlock':
            self.secrets.append(input)
            if input != b'pass word':
                return subprocess.CompletedProcess(
                    args, 1, b'', b'Error unlocking /dev/sdb1: GDBus.Error:org.freedesktop.UDisks2.Error.Failed: '
                    b'Error unlocking /dev/sdb1: Failed to activate device: Incorrect passphrase.')
            self.dump = UNLOCKED
            return subprocess.CompletedProcess(args, 0, b'Unlocked /dev/sdb1 as /dev/dm-0.', b'')
        if args[1] == 'unmount':
            self.dump = UNLOCKED
        if args[1] == 'lock':
            self.dump = LOCKED
        if args[1] == 'mount':
            self.dump = self.dump.replace('MountPoints:        \n', 'MountPoints:        /media/cr/SECRET\n')
        return subprocess.CompletedProcess(args, 0, 'Done', '')

    def enter(self, secret):
        self.dialogs[-1].says(b'passphrase:' + secret + b'\n')
        self.mounter.hear()

    def test_asks_once(self):
        self.mounter.reconcile()
        self.mounter.reconcile()
        self.assertEqual([d.command for d in self.dialogs],
                         [['wine', r'C:\xp\bin\xptray.exe', '--unlock', 'Generic Flash Disk', '8000000000', '--quiet']])

    def test_sound_for_a_new_one(self):
        self.dump = drive('Stick')
        self.mounter.reconcile()
        self.dump = LOCKED
        self.mounter.reconcile()
        self.assertNotIn('--quiet', self.dialogs[0].command)

    def test_wrong_then_right(self):
        self.mounter.reconcile()
        with unittest.mock.patch.object(helper, 'log') as log:
            self.enter(b'secret guess')
            self.enter(b'pass word')
        self.assertEqual(self.dialogs[0].told, [b'wrong\n', b'ok\n'])
        self.assertEqual(self.secrets, [b'secret guess', b'pass word'])
        self.assertEqual(self.calls, [
            ['unlock', '--no-user-interaction', '-b', '/dev/sdb1', '--key-file', '/dev/stdin']] * 2 +
            [['mount', '--no-user-interaction', '-b', '/dev/dm-0']])
        logged = ' '.join(str(call) for call in log.call_args_list)
        self.assertNotIn('secret guess', logged)
        self.assertNotIn('pass word', logged)

    def test_line_in_parts(self):
        self.mounter.reconcile()
        self.dialogs[0].says(b'passphrase:pass ')
        self.mounter.hear()
        self.assertEqual(self.secrets, [])
        self.dialogs[0].says(b'word\r\n')
        self.mounter.hear()
        self.assertEqual(self.secrets, [b'pass word'])

    def test_empty(self):
        self.mounter.reconcile()
        self.enter(b'')
        self.assertEqual((self.secrets, self.dialogs[0].told), ([], [b'wrong\n']))

    def test_cancel(self):
        self.mounter.reconcile()
        self.dialogs[0].close_output(1)
        self.mounter.hear()
        self.mounter.reconcile()
        self.assertEqual((len(self.dialogs), self.calls), (1, []))
        self.assertIsNone(self.mounter.dialog_output())

    def test_pulled_out(self):
        self.mounter.reconcile()
        self.mounter.forget(SDB1)
        self.assertEqual(self.dialogs[0].told, [b'gone\n'])
        self.dump = LOCKED
        self.mounter.reconcile()
        self.assertEqual(len(self.dialogs), 2)

    def test_gone_between_readings(self):
        self.mounter.reconcile()
        self.dump = drive('Stick')
        self.mounter.reconcile()
        self.assertEqual(self.dialogs[0].told, [b'gone\n'])

    def test_one_at_a_time(self):
        self.dump = LOCKED + locked('sdb2', 'Stick')
        self.mounter.reconcile()
        self.assertEqual(len(self.dialogs), 1)
        self.dialogs[0].close_output(1)
        self.mounter.hear()
        self.assertEqual(len(self.dialogs), 2)

    def test_unlocked_elsewhere(self):
        self.mounter.reconcile()
        self.dump = UNLOCKED
        self.mounter.reconcile()
        self.assertEqual(self.dialogs[0].told, [b'ok\n'])

    def test_locked_by_eject_is_not_asked_again(self):
        self.mounter.reconcile()
        self.enter(b'pass word')
        self.dump = LOCKED
        self.mounter.reconcile()
        self.assertEqual(len(self.dialogs), 1)

    def test_locks_at_the_end(self):
        self.mounter.reconcile()
        self.enter(b'pass word')
        del self.calls[:]
        self.mounter.close()
        self.assertEqual(self.calls, [['unmount', '--no-user-interaction', '-b', '/dev/dm-0'],
                                      ['lock', '--no-user-interaction', '-b', '/dev/sdb1']])

    def test_leaves_what_others_unlocked(self):
        self.dump = UNLOCKED
        self.mounter.reconcile()
        del self.calls[:]
        self.mounter.close()
        self.assertEqual(self.calls, [])

    def test_follow_with_a_dialog(self):
        """The dialog's output is waited on beside the monitor's."""
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        (root / 'udisksctl').write_text('''#!/bin/sh
echo '12:00:00.000: The udisks-daemon is running (name-owner :1.1).'
sleep 1
''')
        (root / 'udisksctl').chmod(0o755)
        old = os.environ['PATH']
        os.environ['PATH'] = f'{root}:{old}'
        self.addCleanup(os.environ.__setitem__, 'PATH', old)

        def popen(command, **_):
            dialog = self.popen(command)
            dialog.says(b'passphrase:pass word\n')
            return dialog

        self.mounter.popen = popen
        helper.follow(self.mounter)
        self.assertEqual([call[0] for call in self.calls], ['unlock', 'mount'])


# udisksctl: "monitor" tells of a device after a while, "dump" shows it from
# then on, and calls are noted.
FAKE = r'''#!/usr/bin/env python3
import os, sys, time
d = os.path.dirname(os.path.abspath(sys.argv[0]))
if sys.argv[1] == 'monitor':
    print('Monitoring the udisks daemon. Press Ctrl+C to exit.', flush=True)
    print('12:00:00.000: The udisks-daemon is running (name-owner :1.1).', flush=True)
    time.sleep(0.5)
    os.rename(d + '/later', d + '/dump')
    for n in range(3):
        print(f'12:00:00.00{n}: Added /org/freedesktop/UDisks2/block_devices/sdb1\n  Detail: x', flush=True)
        time.sleep(0.05)
    time.sleep(1.5)
elif sys.argv[1] == 'dump':
    print(open(d + '/dump').read() if os.path.exists(d + '/dump') else '', end='')
    open(d + '/calls', 'a').write('dump\n')
else:
    open(d + '/calls', 'a').write(' '.join(sys.argv[1:]) + '\n')
'''


class Following(unittest.TestCase):
    def test_follow(self):
        """One reading at the start, one for a burst of changes, then the mount."""
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        (root / 'udisksctl').write_text(FAKE)
        (root / 'udisksctl').chmod(0o755)
        (root / 'later').write_text(DUMP)
        old = os.environ['PATH']
        os.environ['PATH'] = f'{root}:{old}'
        self.addCleanup(os.environ.__setitem__, 'PATH', old)
        started = time.monotonic()
        helper.follow(helper.Mounter(str(root), 'wine'))
        self.assertLess(time.monotonic() - started, 10)
        self.assertEqual((root / 'calls').read_text().splitlines(),
                         ['dump', 'dump', 'mount --no-user-interaction -b /dev/sdb1'])


if __name__ == '__main__':
    unittest.main()
