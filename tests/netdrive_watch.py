#!/usr/bin/env python3
"""session/netdrive-watch.c: network drives taken off line while their server
does not answer, and put back when it does.

    tests/netdrive_watch.py

It runs .local/bridge/netdrive-watch (bridge-wm/build.sh), or
$WIN4WINE_NETDRIVE_WATCH, a step for each line on its input (--steps). The
server is 127.0.0.1 under the name "laptop" (--hosts), its SMB ports two
local ones that this test opens and closes (--ports), and smb-connect a
stand-in that records what it is asked (--connect).
"""
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
WATCH = os.environ.get('WIN4WINE_NETDRIVE_WATCH', str(ROOT / '.local/bridge/netdrive-watch'))

# smb-connect's stand-in: it answers a mount when the folder "alive" names exists.
CONNECT = r'''
import os, sys
from pathlib import Path
here = Path(__file__).parent
request = dict(line.split('=', 1) for line in Path(sys.argv[1]).read_text().splitlines() if '=' in line)
os.unlink(sys.argv[1])
with open(here / 'mounts.log', 'a') as log:
    log.write(' '.join(f'{k}={request.get(k, "")}' for k in ('op', 'server', 'share', 'user', 'domain', 'password'))
              + '\n')
target = (here / 'target').read_text()
if os.path.isdir(target):
    link = Path(os.environ['WINEPREFIX'], 'dosdevices/unc', request['server'], request['share'])
    link.symlink_to(target)
    answer = 'ok\nunc/x/y\n'
else:
    answer = 'error\n1326\nno password\n'
Path(request['result']).write_text(answer)
'''


class Watching(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name).resolve()
        self.prefix = self.dir / 'prefix'
        self.target = self.dir / 'gvfs/smb-share:server=laptop,share=public'
        self.target.mkdir(parents=True)
        (self.dir / 'target').write_text(str(self.target))
        self.link = self.prefix / 'dosdevices/unc/laptop/Public'
        self.link.parent.mkdir(parents=True)
        self.link.symlink_to(self.target)
        self.drive = self.prefix / 'dosdevices/y:'
        self.drive.symlink_to('unc/laptop/Public')
        self.hosts = self.dir / 'hosts'
        self.hosts.write_text('laptop 127.0.0.1\n')
        (self.dir / 'connect.py').write_text(f'#!{sys.executable}\n' + CONNECT)
        (self.dir / 'connect.py').chmod(0o755)
        self.ports = []
        self.listening = []
        for _ in range(2):
            s = socket.socket()
            s.bind(('127.0.0.1', 0))
            self.ports.append(s.getsockname()[1])
            s.close()
        self.up = False
        self.set_up(True)
        self.addCleanup(self.set_up, False)
        self.watch = subprocess.Popen(
            [WATCH, '--steps', '--hosts', str(self.hosts), '--ports', f'{self.ports[0]},{self.ports[1]}',
             '--connect', str(self.dir / 'connect.py'), str(self.prefix)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
            env=dict(os.environ, XDG_RUNTIME_DIR=str(self.dir)))
        self.addCleanup(self.stop)

    def stop(self):
        self.watch.stdin.close()
        self.watch.stdout.close()
        self.watch.wait(timeout=10)

    def set_up(self, up):
        """The server answers on its first SMB port, or not at all."""
        if up and not self.up:
            s = socket.socket()
            s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            s.bind(('127.0.0.1', self.ports[0]))
            s.listen(16)
            self.listening.append(s)
        elif not up:
            for s in self.listening:
                s.close()
            self.listening.clear()
        self.up = up

    def step(self):
        self.watch.stdin.write('\n')
        self.watch.stdin.flush()
        while True:
            line = self.watch.stdout.readline()
            self.assertTrue(line, 'netdrive-watch ended')
            if line.strip() == 'stepped':
                return

    def mounts(self):
        try:
            return (self.dir / 'mounts.log').read_text().splitlines()
        except FileNotFoundError:
            return []

    def test_gone_and_back(self):
        self.step()
        self.assertTrue(self.link.is_symlink())
        self.set_up(False)
        self.step()
        self.assertFalse(self.link.is_symlink())
        # The letter stays: a drive that fails at once.
        self.assertTrue(self.drive.is_symlink())
        self.step()
        self.assertFalse(self.link.is_symlink())
        self.set_up(True)
        self.step()
        self.assertEqual(os.readlink(self.link), str(self.target))
        self.assertEqual(self.mounts(), [])

    def test_name_gone_too(self):
        self.step()
        self.set_up(False)
        self.hosts.write_text('')
        self.step()
        # Its last address was tried.
        self.assertFalse(self.link.is_symlink())
        self.hosts.write_text('laptop 127.0.0.1\n')
        self.set_up(True)
        self.step()
        self.assertTrue(self.link.is_symlink())

    def test_never_seen(self):
        # A server the watch cannot reach by itself (a NetBIOS name, another port) stays.
        self.set_up(False)
        self.step()
        self.assertTrue(self.link.is_symlink())
        self.hosts.write_text('')
        self.step()
        self.assertTrue(self.link.is_symlink())

    def test_mdns_name(self):
        # Found only as laptop.local: that is the name looked up.
        self.hosts.write_text('laptop.local 127.0.0.1\n')
        self.step()
        self.set_up(False)
        self.step()
        self.assertFalse(self.link.is_symlink())

    def test_disconnected_while_away(self):
        self.step()
        self.set_up(False)
        self.step()
        self.drive.unlink()
        self.set_up(True)
        self.step()
        self.assertFalse(self.link.is_symlink())
        self.step()
        self.assertFalse(self.link.is_symlink())

    def test_connected_anew_while_away(self):
        self.step()
        self.set_up(False)
        self.step()
        other = Path(str(self.target) + '-new')
        other.mkdir()
        self.link.symlink_to(other)
        self.set_up(True)
        self.step()
        self.assertEqual(os.readlink(self.link), str(other))

    def test_mount_gone(self):
        self.step()
        self.set_up(False)
        self.step()
        self.set_up(True)
        self.target.rmdir()
        self.step()
        self.assertEqual(self.mounts(), ['op=mount server=laptop share=Public user= domain= password='])
        self.assertFalse(self.link.is_symlink())
        # Tried again, until it works.
        self.target.mkdir()
        self.step()
        self.assertTrue(self.link.is_symlink())

    def test_mount_gone_with_a_user(self):
        user = self.dir / 'gvfs/smb-share:domain=HOME,server=laptop,share=public,user=J%C3%BCrgen'
        user.mkdir()
        self.link.unlink()
        self.link.symlink_to(user)
        self.step()
        self.set_up(False)
        self.step()
        self.set_up(True)
        user.rmdir()
        self.step()
        self.assertEqual(self.mounts(), ['op=mount server=laptop share=Public user=Jürgen domain=HOME password='])

    def test_without_a_letter(self):
        self.drive.unlink()
        self.step()
        self.set_up(False)
        self.step()
        self.assertFalse(self.link.is_symlink())
        self.set_up(True)
        self.step()
        self.assertTrue(self.link.is_symlink())

    def test_log(self):
        self.step()
        self.set_up(False)
        self.watch.stdin.write('\n')
        self.watch.stdin.flush()
        self.assertEqual(self.watch.stdout.readline().strip(),
                         '\\\\laptop\\Public: the computer does not answer; disconnected')


if __name__ == '__main__':
    if not os.access(WATCH, os.X_OK):
        sys.exit(f'{WATCH} is not built (bridge-wm/build.sh)')
    unittest.main()
