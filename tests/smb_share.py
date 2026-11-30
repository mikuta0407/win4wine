#!/usr/bin/env python3
"""session/smb_share.py with stand-ins for "net" and systemctl and a made-up
usershare folder. Real folders and their POSIX ACLs under a temporary folder,
so run it in the bench container, not on the computer that works on the
change: it changes the rights of folders there.

    tests/smb_share.py
"""
import importlib.util
import io
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'session'))
spec = importlib.util.spec_from_file_location('smb_share_helper', ROOT / 'session/smb_share.py')
helper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(helper)
import posix_acl  # noqa: E402
import wine_dacl  # noqa: E402

# A made-up account for the visitors: its own uid and group.
VISITOR = 65534
VISITORS = (VISITOR, [VISITOR])
USER_SID = 'S-1-5-21-0-0-0-1000'
ADMINS = 'S-1-5-32-544'
SYSTEM = 'S-1-5-18'


class Computer:
    """"net usershare" and systemctl over a usershare folder."""

    def __init__(self, directory):
        self.directory, self.calls, self.active = directory, [], set()
        self.net_error, self.systemctl_error = '', ''

    def __call__(self, command):
        self.calls.append(command)
        error = ''
        if command[:2] == ['net', 'usershare']:
            verb, dash, name, *rest = command[2:]
            assert dash == '--'
            file = self.directory / name.lower()
            if self.net_error:
                error = self.net_error
            elif verb == 'add':
                file.write_text(f'path={rest[0]}\ncomment={rest[1]}\nusershare_acl={rest[2]}\n{rest[3]}\n')
            elif file.exists():
                file.unlink()
            else:
                error = f'net usershare delete: unable to remove usershare {file}. Error was No such file'
        else:
            assert command[:2] == ['systemctl', '--no-ask-password']
            verb, *units = [word for word in command[2:] if not word.startswith('-')]
            if self.systemctl_error:
                error = self.systemctl_error
            elif verb == 'start':
                self.active.update(units)
            else:
                self.active.difference_update(units)
        return subprocess.CompletedProcess(command, bool(error), '', error)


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
        self.computer = Computer(self.usershares)
        self.home = self.root / 'home' / 'cr'
        self.home.mkdir(parents=True)
        os.chmod(self.home, 0o700)
        self.state = self.root / 'state' / 'share-entries.json'
        self.samba = self.make_samba()
        old = os.environ.get('XDG_RUNTIME_DIR')
        os.environ['XDG_RUNTIME_DIR'] = str(self.root)
        self.addCleanup(os.environ.__setitem__ if old is not None else lambda name, _: os.environ.pop(name),
                        'XDG_RUNTIME_DIR', old)

    def make_samba(self, uid=None):
        return helper.Samba(self.usershares, self.computer, self.home, uid=uid, visitor=VISITORS,
                            state=self.state)

    def answer(self, **request):
        return helper.answer(request, self.samba).split('\n')

    def share(self, name='Photos', **more):
        return self.answer(op='add', name=name, path=str(self.folder), **more)

    def start(self):
        log = io.StringIO()
        with redirect_stdout(log):
            helper.start(self.samba)
        return log.getvalue()

    def test_add(self):
        link = self.root / 'link'
        link.symlink_to(self.folder)
        reply = self.answer(op='add', name='Photos', path=str(link), comment='-my\n  photos')
        # The folder's real path, for the share and for the answer.
        self.assertEqual(reply[:2], ['ok', str(self.folder)])
        self.assertEqual(self.computer.calls[0], ['net', 'usershare', 'add', '--', 'Photos', str(self.folder),
                                                  '-my photos', 'S-1-1-0:R', 'guest_ok=y'])
        self.assertEqual(self.computer.active, {'smbd.service', 'nmbd.service'})
        self.share(writable='1')
        self.assertIn('S-1-1-0:F', (self.usershares / 'photos').read_text())

    def test_names(self):
        for name in ('', 'a/b', 'a%b', 'a=b', '-x', '.x', ':x', 'x' * 81, 'a\nb'):
            self.assertEqual(self.share(name)[1], str(helper.INVALID_NAME), repr(name))
        self.assertEqual(self.computer.calls, [])

    def test_folders(self):
        self.assertEqual(self.answer(op='add', name='x', path='relative')[1], str(helper.INVALID_PARAMETER))
        self.assertEqual(self.answer(op='add', name='x', path=str(self.root / 'none'))[1],
                         str(helper.UNKNOWN_DIRECTORY))

    def test_home(self):
        link = self.root / 'link'
        link.symlink_to(self.home)
        for path in (self.home, f'{self.home}/', link, self.home.parent, self.root, '/'):
            for more in ({}, {'writable': '1'}):
                self.assertEqual(self.answer(op='add', name='x', path=str(path), **more)[:2],
                                 ['error', str(helper.ACCESS_DENIED)], str(path))
        self.assertEqual(self.computer.calls, [])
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
                ('net usershare add: share name cr is already a valid system user name', helper.INVALID_NAME),
                ('net usershare add: cannot share path /usr as we are restricted to only sharing directories we own.',
                 helper.ACCESS_DENIED),
                ('net usershare add: cannot open x. Error was Permission denied', helper.ACCESS_DENIED),
                ('something new', helper.UNEXP_NET_ERR)):
            self.computer.net_error = message
            reply = self.share()
            self.assertEqual(reply[:2], ['error', str(code)], message)
        self.assertEqual(self.computer.active, set())

    def test_no_samba(self):
        def missing(command):
            raise FileNotFoundError(command[0])
        self.samba.run = missing
        self.assertEqual(self.share()[1], str(helper.SERVER_NOT_STARTED))

    def test_samba_does_not_start(self):
        self.computer.systemctl_error = 'Interactive authentication required.'
        reply = self.share()
        self.assertEqual(reply[:2], ['error', str(helper.SERVER_NOT_STARTED)])
        self.assertEqual(os.listdir(self.usershares), [])  # nobody could reach it
        # A share there already was stays as it was changed.
        (self.usershares / 'photos').write_text('old\n')
        self.share()
        self.assertEqual(os.listdir(self.usershares), ['photos'])

    def test_delete(self):
        self.share('Photos')
        self.share('Music')
        self.assertEqual(self.answer(op='delete', name='photos')[0], 'ok')
        self.assertIn('smbd.service', self.computer.active)
        self.assertEqual(self.answer(op='delete', name='Music')[0], 'ok')
        self.assertEqual(self.computer.active, set())
        self.assertEqual(self.answer(op='delete', name='Music')[1], str(helper.NAME_NOT_FOUND))
        self.assertEqual(self.answer(op='rename', name='Music')[1], str(helper.INVALID_PARAMETER))

    def test_start(self):
        # Files "net" is writing and folders are no shares.
        (self.usershares / ':tmpAbc').write_text('')
        (self.usershares / 'folder').mkdir()
        self.start()
        self.assertEqual(self.computer.calls, [])
        (self.usershares / 'photos').write_text('')
        self.start()
        self.assertEqual(self.computer.active, {'smbd.service', 'nmbd.service'})

    def test_request_file(self):
        request, result = self.root / 'request', self.root / 'result'
        request.write_text(f'op=nothing\nname=Photos\nresult={result}\n')
        log = io.StringIO()
        with redirect_stderr(log):
            helper.main(str(request))
        self.assertFalse(request.exists())
        self.assertEqual(result.read_text().split('\n')[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertIn("'Photos'", log.getvalue())

    # Entries on the folders above a share (plans/acl-overhaul.md, task 9).

    def test_home_entry(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.assertEqual(self.answer(op='add', name='Pictures', path=str(pictures))[0], 'ok')
        self.assertEqual(mode(self.home), 0o710)
        self.assertIn((posix_acl.USER, VISITOR, 1), posix_acl.read(str(self.home)))
        self.assertTrue(self.state.exists())
        self.assertEqual(self.answer(op='delete', name='Pictures')[0], 'ok')
        self.assertEqual(mode(self.home), 0o700)
        self.assertFalse(any(tag == posix_acl.USER for tag, _, _ in posix_acl.read(str(self.home))))

    def test_two_shares_below_a_folder(self):
        pictures, music = self.home / 'Pictures', self.home / 'Music'
        pictures.mkdir()
        music.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        self.answer(op='add', name='Music', path=str(music))
        self.assertEqual({folder: set(names) for folder, names in self.samba.load().items()},
                         {str(self.home): {'music', 'pictures'}})
        self.assertEqual(self.answer(op='delete', name='music')[0], 'ok')
        self.assertEqual(mode(self.home), 0o710)  # still needed for Pictures
        self.assertEqual(self.answer(op='delete', name='Pictures')[0], 'ok')
        self.assertEqual(mode(self.home), 0o700)
        self.assertEqual(self.samba.load(), {})

    def test_nested_share_and_symlink(self):
        pictures = self.home / 'Pictures'
        inner = pictures / 'Old'
        inner.mkdir(parents=True)
        link = self.root / 'to-pictures'
        link.symlink_to(pictures)
        self.assertEqual(self.answer(op='add', name='Old', path=str(inner))[0], 'ok')
        self.assertEqual(self.answer(op='add', name='Via', path=str(link / 'Old'))[0], 'ok')
        self.assertEqual(mode(self.home), 0o710)
        self.assertEqual(set(self.samba.load()[str(self.home)]), {'old', 'via'})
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
        self.assertEqual(reply[:2], ['error', str(helper.ACCESS_DENIED)])
        self.assertIn('is private', reply[2])
        self.assertEqual(mode(safe), 0o700)
        self.assertEqual(self.computer.calls, [])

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
        self.assertEqual(reply[:2], ['error', str(helper.ACCESS_DENIED)])
        self.assertEqual(self.computer.calls, [])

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
        self.assertEqual(self.samba.load(), {})
        self.assertEqual(mode(self.home), 0o700)
        self.assertTrue((self.usershares / 'pictures').exists())  # the share is still there

    def test_share_removed_outside(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        (self.usershares / 'pictures').unlink()  # "net usershare delete" from outside
        self.start()
        self.assertEqual(self.samba.load(), {})
        self.assertEqual(mode(self.home), 0o700)

    def test_chmod_of_the_home_folder_is_put_back(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        os.chmod(self.home, 0o700)  # what "chmod 700 ~" does to the entry
        self.start()
        self.assertEqual(mode(self.home), 0o710)
        self.assertEqual(self.samba.load(), {str(self.home): ['pictures']})

    def test_folder_of_another_user_refused(self):
        vault = self.root / 'theirs'
        vault.mkdir()
        os.chmod(vault, 0o700)
        (vault / 'x').mkdir()
        samba = self.make_samba(uid=os.getuid() + 1)  # the folder is not this account's
        reply = helper.answer({'op': 'add', 'name': 'x', 'path': str(vault / 'x')}, samba).split('\n')
        self.assertEqual(reply[:2], ['error', str(helper.ACCESS_DENIED)])
        self.assertIn('belongs to another user', reply[2])
        self.assertIn('Share a copy in the home folder', reply[2])
        self.assertEqual(mode(vault), 0o700)
        self.assertEqual(self.computer.calls, [])

    def test_net_fails_leaves_no_entry(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.computer.net_error = 'something new'
        self.assertEqual(self.answer(op='add', name='Pictures', path=str(pictures))[:2],
                         ['error', str(helper.UNEXP_NET_ERR)])
        self.assertEqual(mode(self.home), 0o700)
        self.assertEqual(self.samba.load(), {})

    def test_clear(self):
        pictures = self.home / 'Pictures'
        pictures.mkdir()
        self.answer(op='add', name='Pictures', path=str(pictures))
        helper.clear(self.samba)
        self.assertEqual(mode(self.home), 0o700)
        self.assertEqual(self.samba.load(), {})


if __name__ == '__main__':
    unittest.main()
