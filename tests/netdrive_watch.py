#!/usr/bin/env python3
"""session/netdrive_watch.py with made-up servers, mounts and a made-up prefix.
No Wine, no gvfs, no network.

    tests/netdrive_watch.py
"""
import os
from pathlib import Path
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
import io

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'session'))
import netdrive_watch  # noqa: E402
import smb_connect  # noqa: E402

TARGET = '/run/user/1000/gvfs/smb-share:server=laptop,share=public'


class Watching(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.prefix = Path(temporary.name).resolve() / 'prefix'
        self.link = self.prefix / 'dosdevices/unc/laptop/Public'
        self.link.parent.mkdir(parents=True)
        self.link.symlink_to(TARGET)
        self.drive = self.prefix / 'dosdevices/y:'
        self.drive.symlink_to('unc/laptop/Public')
        old = os.environ.get('XDG_RUNTIME_DIR')
        os.environ['XDG_RUNTIME_DIR'] = temporary.name
        self.addCleanup(os.environ.__setitem__ if old is not None else lambda name, _: os.environ.pop(name),
                        'XDG_RUNTIME_DIR', old)
        real = smb_connect.resolve
        self.addCleanup(setattr, smb_connect, 'resolve', real)
        smb_connect.resolve = lambda server: server
        self.up, self.names, self.alive, self.asked, self.mounts = True, ['10.0.0.2'], True, [], []
        self.watch = netdrive_watch.Watch(str(self.prefix), lookup=lambda host: self.names, answers=self.answers,
                                          mounted=lambda target: self.alive, gvfs=lambda: self)

    def answers(self, address, port):
        self.asked.append((address, port))
        return self.up and port == 445

    def mount(self, uri, user, domain, password, save):
        self.mounts.append((uri, user, password))
        if not self.alive:
            raise smb_connect.Refused(smb_connect.LOGON_FAILURE, 'no password')
        return TARGET

    def step(self):
        with redirect_stdout(io.StringIO()):
            self.watch.step()

    def test_gone_and_back(self):
        self.step()
        self.assertTrue(self.link.is_symlink())
        self.up = False
        self.step()
        self.assertFalse(self.link.is_symlink())
        # The letter stays: a drive that fails at once.
        self.assertTrue(self.drive.is_symlink())
        self.step()
        self.assertFalse(self.link.is_symlink())
        self.up = True
        self.step()
        self.assertEqual(os.readlink(self.link), TARGET)
        self.assertEqual(self.mounts, [])

    def test_name_gone_too(self):
        self.step()
        self.up, self.names = False, []
        self.asked.clear()
        self.step()
        self.assertFalse(self.link.is_symlink())
        # Its last address was tried, twice, on both ports.
        self.assertEqual(self.asked, [('10.0.0.2', 445), ('10.0.0.2', 139)] * 2)

    def test_never_seen(self):
        # A server the watch cannot reach by itself (a NetBIOS name, another port) stays.
        self.up = False
        self.step()
        self.assertTrue(self.link.is_symlink())
        self.names = []
        self.step()
        self.assertTrue(self.link.is_symlink())

    def test_disconnected_while_away(self):
        self.step()
        self.up = False
        self.step()
        self.drive.unlink()
        self.up = True
        self.step()
        self.assertFalse(self.link.is_symlink())
        self.assertEqual(self.watch.away, {})

    def test_connected_anew_while_away(self):
        self.step()
        self.up = False
        self.step()
        self.link.symlink_to(TARGET + '-new')
        self.up = True
        self.step()
        self.assertEqual(os.readlink(self.link), TARGET + '-new')
        self.assertEqual(self.watch.away, {})

    def test_mount_gone(self):
        self.step()
        self.up = False
        self.step()
        self.up, self.alive = True, False
        self.step()
        self.assertEqual(self.mounts, [('smb://laptop/Public', '', None)])
        self.assertFalse(self.link.is_symlink())
        # Tried again, until it works.
        self.alive = True
        self.step()
        self.assertTrue(self.link.is_symlink())

    def test_without_a_letter(self):
        self.drive.unlink()
        self.step()
        self.up = False
        self.step()
        self.assertFalse(self.link.is_symlink())
        self.up = True
        self.step()
        self.assertTrue(self.link.is_symlink())


if __name__ == '__main__':
    unittest.main()
