#!/usr/bin/env python3
"""session/smb-share.c (.local/bridge/smb-share, bridge-wm/build.sh, or
$WIN4WINE_SMB_SHARE) with stand-ins for "net" and systemctl and a made-up
usershare folder, home folder and account for the visitors. No Samba, no root.
Needs a file system with POSIX ACLs and user attributes.

    tests/smb_share.py
"""
import importlib.util
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SHARE = os.environ.get('WIN4WINE_SMB_SHARE', str(ROOT / '.local/bridge/smb-share'))
# Samba's services as the helper names them on this machine: Debian's smbd and
# nmbd when their unit is installed, smb and nmb (Arch Linux, Fedora) otherwise.
DEBIAN = any(Path(d, 'smbd.service').exists()
             for d in ('/usr/lib/systemd/system', '/lib/systemd/system', '/etc/systemd/system'))
SMB, NMB = ('smbd.service', 'nmbd.service') if DEBIAN else ('smb.service', 'nmb.service')


def load(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tests/lib' / f'{name}.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


posix_acl = load('posix_acl')
wine_dacl = load('wine_dacl')

# Windows' error codes, netapi32's among them.
ACCESS_DENIED, UNEXP_NET_ERR, INVALID_PARAMETER, INVALID_NAME = 5, 59, 87, 123
SERVER_NOT_STARTED, UNKNOWN_DIRECTORY, NAME_NOT_FOUND = 2114, 2116, 2310

# A made-up account for the visitors: its own uid and group.
VISITOR = 65534
USER_SID = 'S-1-5-21-0-0-0-1000'
ADMINS = 'S-1-5-32-544'
SYSTEM = 'S-1-5-18'

# "net usershare" and systemctl over a usershare folder: one script under both
# names. It notes its calls in "calls" and the services that run in "active",
# and fails with what "net_error" or "systemctl_error" holds.
COMPUTER = r"""import json, os, sys
from pathlib import Path
here = Path(sys.argv[0]).resolve().parent
command = [os.path.basename(sys.argv[0]), *sys.argv[1:]]
with open(here / 'calls', 'a') as log:
    log.write(json.dumps(command) + '\n')
assert os.environ['LC_ALL'] == 'C.UTF-8'


def word(name):
    return (here / name).read_text() if (here / name).exists() else ''


error = ''
if command[:2] == ['net', 'usershare']:
    verb, dash, name, *rest = command[2:]
    assert dash == '--'
    file = Path(os.environ['WIN4WINE_USERSHARES']) / name.lower()
    if word('net_error'):
        error = word('net_error')
    elif verb == 'add':
        file.write_text(f'path={rest[0]}\ncomment={rest[1]}\nusershare_acl={rest[2]}\n{rest[3]}\n')
    elif file.exists():
        file.unlink()
    else:
        error = f'net usershare delete: unable to remove usershare {file}. Error was No such file'
else:
    assert command[:2] == ['systemctl', '--no-ask-password']
    verb, *units = [word for word in command[2:] if not word.startswith('-')]
    active = set(json.loads(word('active') or '[]'))
    if word('systemctl_error'):
        error = word('systemctl_error')
    elif verb == 'start':
        active.update(units)
    else:
        active.difference_update(units)
    (here / 'active').write_text(json.dumps(sorted(active)))
if error:
    sys.exit(error)
"""


def stored_list(path, control, entries):
    """Writes Wine's stored list of PATH (wine_dacl's format)."""
    os.setxattr(path, wine_dacl.ATTRIBUTE, wine_dacl.build(control, entries))


def private_list(path):
    """A list that gives the owner and SYSTEM only: a private folder."""
    stored_list(path, wine_dacl.PROTECTED | wine_dacl.NEW_RULES,
                [(wine_dacl.ALLOW, 0, 0x1f01ff, USER_SID), (wine_dacl.ALLOW, 0, 0x1f01ff, SYSTEM)])


def unshared_list(path):
    """A list with Administrators, as an unshared folder of the owner has: not private."""
    stored_list(path, wine_dacl.PROTECTED | wine_dacl.NEW_RULES,
                [(wine_dacl.ALLOW, 0, 0x1f01ff, USER_SID), (wine_dacl.ALLOW, 0, 0x1f01ff, SYSTEM),
                 (wine_dacl.ALLOW, 0, 0x1f01ff, ADMINS)])


def mode(path):
    return stat.S_IMODE(os.stat(path).st_mode)


class Sharing(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        os.chmod(self.root, 0o755)  # a temporary folder is 0700, and no visitor could pass through it
        self.usershares = self.root / 'usershares'
        self.folder = self.root / 'Holiday Photos'
        self.usershares.mkdir()
        self.folder.mkdir()
        self.bin = self.root / 'bin'
        self.bin.mkdir()
        for name in ('net', 'systemctl'):
            (self.bin / name).write_text(f'#!{sys.executable}\n' + COMPUTER)
            (self.bin / name).chmod(0o755)
        self.home = self.root / 'home' / 'cr'
        self.home.mkdir(parents=True)
        os.chmod(self.home, 0o700)
        self.state = self.root / 'state' / 'win4wine' / 'share-entries.json'
        # Only the stand-ins are in $PATH: no "net" of a Samba that is installed.
        self.env = dict(os.environ, PATH=str(self.bin), XDG_RUNTIME_DIR=str(self.root),
                        XDG_STATE_HOME=str(self.root / 'state'), WIN4WINE_USERSHARES=str(self.usershares),
                        WIN4WINE_SHARE_HOME=str(self.home), WIN4WINE_SHARE_VISITOR=f'{VISITOR}:{VISITOR}')
        self.number = 0
        self.log = ''

    def answer(self, **request):
        """The lines of the answer to REQUEST, as linuxshare.dll asks."""
        self.number += 1
        file, result = self.root / f'request{self.number}', self.root / f'result{self.number}'
        file.write_text(''.join(f'{key}={value}\n' for key, value in request.items()) + f'result={result}\n')
        done = subprocess.run([SHARE, str(file)], env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertFalse(file.exists())
        self.log = done.stderr
        return result.read_text().split('\n')

    def share(self, name='Photos', **more):
        return self.answer(op='add', name=name, path=str(self.folder), **more)

    def start(self):
        done = subprocess.run([SHARE, '--start'], env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        return done.stdout

    @property
    def calls(self):
        path = self.bin / 'calls'
        return [json.loads(line) for line in path.read_text().splitlines()] if path.exists() else []

    @property
    def active(self):
        path = self.bin / 'active'
        return set(json.loads(path.read_text())) if path.exists() else set()

    def load(self):
        """The entries on the folders above shares: {folder: [share names]}."""
        return json.loads(self.state.read_text())['folders'] if self.state.exists() else {}

    def test_add(self):
        link = self.root / 'link'
        link.symlink_to(self.folder)
        reply = self.answer(op='add', name='Photos', path=str(link), comment='-my \t photos')
        # The folder's real path, for the share and for the answer.
        self.assertEqual(reply[:2], ['ok', str(self.folder)])
        self.assertEqual(self.calls[0], ['net', 'usershare', 'add', '--', 'Photos', str(self.folder),
                                                  '-my photos', 'S-1-1-0:R', 'guest_ok=y'])
        self.assertEqual(self.active, {SMB, NMB})
        self.share(writable='1')
        self.assertIn('S-1-1-0:F', (self.usershares / 'photos').read_text())

    def test_names(self):
        for name in ('', 'a/b', 'a%b', 'a=b', '-x', '.x', ':x', 'x' * 81, 'a\x01b'):
            self.assertEqual(self.share(name)[1], str(INVALID_NAME), repr(name))
        self.assertEqual(self.calls, [])

    def test_folders(self):
        self.assertEqual(self.answer(op='add', name='x', path='relative')[1], str(INVALID_PARAMETER))
        self.assertEqual(self.answer(op='add', name='x', path=str(self.root / 'none'))[1],
                         str(UNKNOWN_DIRECTORY))

    def test_home(self):
        link = self.root / 'link'
        link.symlink_to(self.home)
        for path in (self.home, f'{self.home}/', link, self.home.parent, self.root, '/'):
            for more in ({}, {'writable': '1'}):
                self.assertEqual(self.answer(op='add', name='x', path=str(path), **more)[:2],
                                 ['error', str(ACCESS_DENIED)], str(path))
        self.assertEqual(self.calls, [])
        # What is in it can be shared, and so can a folder beside it.
        for folder in (self.home / 'Pictures', self.root / 'home' / 'cr2'):
            folder.mkdir()
            self.assertEqual(self.answer(op='add', name='x', path=str(folder))[0], 'ok', str(folder))

    def test_home_shared_before(self):
        (self.usershares / 'mine').write_text(f'path={self.home}\nusershare_acl=S-1-1-0:F\n')
        (self.usershares / 'photos').write_text(f'path={self.folder}\n')
        (self.usershares / 'gone').write_text(f'path={self.root}/gone\n')
        log = self.start()
        self.assertEqual([line for line in log.split('\n') if 'home folder' in line],
                         ['"mine" shares the home folder, or a folder it is in: stop sharing it'])
        # It can be removed.
        self.assertEqual(self.answer(op='delete', name='mine')[0], 'ok')

    def test_net_errors(self):
        for message, code in (
                ('net usershare add: share name cr is already a valid system user name', INVALID_NAME),
                ('net usershare add: cannot share path /usr as we are restricted to only sharing directories we own.',
                 ACCESS_DENIED),
                ('net usershare add: cannot open x. Error was Permission denied', ACCESS_DENIED),
                ('something new', UNEXP_NET_ERR)):
            (self.bin / 'net_error').write_text(message)
            reply = self.share()
            self.assertEqual(reply[:2], ['error', str(code)], message)
        self.assertEqual(self.active, set())

    def test_no_samba(self):
        (self.bin / 'net').unlink()
        self.assertEqual(self.share()[1], str(SERVER_NOT_STARTED))

    def test_samba_does_not_start(self):
        (self.bin / 'systemctl_error').write_text('Interactive authentication required.')
        reply = self.share()
        self.assertEqual(reply[:2], ['error', str(SERVER_NOT_STARTED)])
        self.assertEqual(os.listdir(self.usershares), [])  # nobody could reach it
        # A share there already was stays as it was changed.
        (self.usershares / 'photos').write_text('old\n')
        self.share()
        self.assertEqual(os.listdir(self.usershares), ['photos'])

    def test_delete(self):
        self.share('Photos')
        self.share('Music')
        self.assertEqual(self.answer(op='delete', name='photos')[0], 'ok')
        self.assertIn(SMB, self.active)
        self.assertEqual(self.answer(op='delete', name='Music')[0], 'ok')
        self.assertEqual(self.active, set())
        self.assertEqual(self.answer(op='delete', name='Music')[1], str(NAME_NOT_FOUND))
        self.assertEqual(self.answer(op='rename', name='Music')[1], str(INVALID_PARAMETER))

    def test_start(self):
        # Files "net" is writing and folders are no shares.
        (self.usershares / ':tmpAbc').write_text('')
        (self.usershares / 'folder').mkdir()
        self.start()
        self.assertEqual(self.calls, [])
        (self.usershares / 'photos').write_text('')
        self.start()
        self.assertEqual(self.active, {SMB, NMB})

    def test_request_file(self):
        reply = self.answer(op='nothing', name='Photos')
        self.assertEqual(reply[:2], ['error', str(INVALID_PARAMETER)])
        self.assertIn("nothing 'Photos': error 87 Unknown request: 'nothing'", self.log)

    # Entries on the folders above a share.

    def test_home_entry(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.assertEqual(self.answer(op='add', name='Pictures', path=str(pictures))[0], 'ok')
        self.assertEqual(mode(self.home), 0o710)
        self.assertIn((posix_acl.USER, VISITOR, 1), posix_acl.read(str(self.home)))
        self.assertTrue(self.state.exists())
        self.assertEqual(mode(self.state), 0o600)
        self.assertEqual(self.state.read_text(), '{\n "folders": {\n  "%s": [\n   "pictures"\n  ]\n }\n}' % self.home)
        self.assertEqual(self.answer(op='delete', name='Pictures')[0], 'ok')
        self.assertEqual(mode(self.home), 0o700)
        self.assertFalse(any(tag == posix_acl.USER for tag, _, _ in posix_acl.read(str(self.home))))

    def test_two_shares_below_a_folder(self):
        pictures, music = self.home / 'Pictures', self.home / 'Music'
        pictures.mkdir()
        music.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        self.answer(op='add', name='Music', path=str(music))
        self.assertEqual({folder: set(names) for folder, names in self.load().items()},
                         {str(self.home): {'music', 'pictures'}})
        self.assertEqual(self.answer(op='delete', name='music')[0], 'ok')
        self.assertEqual(mode(self.home), 0o710)  # still needed for Pictures
        self.assertEqual(self.answer(op='delete', name='Pictures')[0], 'ok')
        self.assertEqual(mode(self.home), 0o700)
        self.assertEqual(self.load(), {})

    def test_nested_share_and_symlink(self):
        pictures = self.home / 'Pictures'
        inner = pictures / 'Old'
        inner.mkdir(parents=True)
        link = self.root / 'to-pictures'
        link.symlink_to(pictures)
        self.assertEqual(self.answer(op='add', name='Old', path=str(inner))[0], 'ok')
        self.assertEqual(self.answer(op='add', name='Via', path=str(link / 'Old'))[0], 'ok')
        self.assertEqual(mode(self.home), 0o710)
        self.assertEqual(set(self.load()[str(self.home)]), {'old', 'via'})
        self.assertEqual(self.answer(op='delete', name='Old')[0], 'ok')
        self.assertEqual(mode(self.home), 0o710)
        self.assertEqual(self.answer(op='delete', name='Via')[0], 'ok')
        self.assertEqual(mode(self.home), 0o700)

    def test_unshared_folder_above_gets_an_entry(self):
        vault = self.root / 'vault'
        vault.mkdir()
        os.chmod(vault, 0o700)
        unshared_list(str(vault))
        (vault / 'x').mkdir()
        self.assertEqual(self.answer(op='add', name='x', path=str(vault / 'x'))[0], 'ok')
        self.assertEqual(mode(vault), 0o710)

    def test_private_folder_above_is_refused(self):
        safe = self.root / 'safe'
        safe.mkdir()
        os.chmod(safe, 0o700)
        private_list(str(safe))
        (safe / 'inner').mkdir()
        reply = self.answer(op='add', name='inner', path=str(safe / 'inner'))
        self.assertEqual(reply[:2], ['error', str(ACCESS_DENIED)])
        self.assertIn('is private', reply[2])
        self.assertEqual(mode(safe), 0o700)
        self.assertEqual(self.calls, [])

    def test_unshared_folder_can_be_shared(self):
        vault = self.root / 'vault'
        vault.mkdir()
        os.chmod(vault, 0o700)
        unshared_list(str(vault))
        self.assertEqual(self.answer(op='add', name='vault', path=str(vault))[0], 'ok')

    def test_private_folder_cannot_be_shared(self):
        safe = self.root / 'safe'
        safe.mkdir()
        os.chmod(safe, 0o700)
        private_list(str(safe))
        reply = self.answer(op='add', name='safe', path=str(safe))
        self.assertEqual(reply[:2], ['error', str(ACCESS_DENIED)])
        self.assertEqual(self.calls, [])

    def test_made_private_after_a_share_below(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        # What the tab's "Make this folder private" leaves: the mode 0700 and a private list, no named entries.
        posix_acl.set_user(str(self.home), VISITOR, 0)
        os.chmod(self.home, 0o700)
        private_list(str(self.home))
        log = self.start()
        self.assertIn('"%s" is private: pictures cannot be reached' % self.home, log)
        self.assertEqual(self.load(), {})
        self.assertEqual(mode(self.home), 0o700)
        self.assertTrue((self.usershares / 'pictures').exists())  # the share is still there

    def test_share_removed_outside(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        (self.usershares / 'pictures').unlink()  # "net usershare delete" from outside
        self.start()
        self.assertEqual(self.load(), {})
        self.assertEqual(mode(self.home), 0o700)

    def test_chmod_of_the_home_folder_is_put_back(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        os.chmod(self.home, 0o700)  # what "chmod 700 ~" does to the entry
        self.start()
        self.assertEqual(mode(self.home), 0o710)
        self.assertEqual(self.load(), {str(self.home): ['pictures']})

    def test_folder_of_another_user_refused(self):
        vault = self.root / 'theirs'
        vault.mkdir()
        os.chmod(vault, 0o700)
        (vault / 'x').mkdir()
        self.env['WIN4WINE_SHARE_UID'] = str(os.getuid() + 1)  # the folder is not this account's
        reply = self.answer(op='add', name='x', path=str(vault / 'x'))
        self.assertEqual(reply[:2], ['error', str(ACCESS_DENIED)])
        self.assertIn('belongs to another user', reply[2])
        self.assertIn('Share a copy in the home folder', reply[2])
        self.assertEqual(mode(vault), 0o700)
        self.assertEqual(self.calls, [])

    def test_net_fails_leaves_no_entry(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        (self.bin / 'net_error').write_text('something new')
        self.assertEqual(self.answer(op='add', name='Pictures', path=str(pictures))[:2],
                         ['error', str(UNEXP_NET_ERR)])
        self.assertEqual(mode(self.home), 0o700)
        self.assertEqual(self.load(), {})

    def test_clear(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        subprocess.run([SHARE, '--clear'], env=self.env, check=True)
        self.assertEqual(mode(self.home), 0o700)
        self.assertEqual(self.load(), {})


    def test_a_folder_gone_does_not_stop_the_start(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        state = json.loads(self.state.read_text())
        state['folders'][str(self.root / 'gone')] = ['pictures']
        self.state.write_text(json.dumps(state))
        self.assertIn('Samba started: 1 shared', self.start())

    def test_passing(self):
        """--can-pass and --set-user: the entry that lets the visitors through, as the kernel reads it."""
        folder = self.root / 'closed'
        folder.mkdir()
        os.chmod(folder, 0o700)

        def passes(*who):
            return subprocess.run([SHARE, '--can-pass', str(folder), *map(str, who)]).returncode == 0

        self.assertTrue(passes(os.getuid()))
        self.assertFalse(passes(VISITOR, VISITOR))
        subprocess.run([SHARE, '--set-user', str(folder), str(VISITOR), '1'], check=True)
        self.assertEqual(posix_acl.read(str(folder)),
                         [(posix_acl.USER_OBJ, None, 7), (posix_acl.USER, VISITOR, 1), (posix_acl.GROUP_OBJ, None, 0),
                          (posix_acl.MASK, None, 1), (posix_acl.OTHER, None, 0)])
        self.assertTrue(passes(VISITOR, VISITOR))
        self.assertTrue(posix_acl.can_pass(str(folder), VISITOR, [VISITOR]))
        os.chmod(folder, 0o700)  # the mask goes: the entry is switched off
        self.assertFalse(passes(VISITOR, VISITOR))
        os.chmod(folder, 0o750)
        self.assertEqual(passes(VISITOR, os.stat(folder).st_gid), posix_acl.can_pass(str(folder), VISITOR,
                                                                                     [os.stat(folder).st_gid]))
        subprocess.run([SHARE, '--set-user', str(folder), str(VISITOR), '0'], check=True)
        self.assertEqual(mode(folder), 0o700)  # the group's own entry, which the mask had hidden
        with self.assertRaises(OSError):
            os.getxattr(folder, posix_acl.ACCESS)
        os.chmod(folder, 0o701)
        self.assertTrue(passes(VISITOR, VISITOR))


if __name__ == '__main__':
    if not os.access(SHARE, os.X_OK):
        sys.exit(f'{SHARE} is not built (bridge-wm/build.sh)')
    unittest.main()
