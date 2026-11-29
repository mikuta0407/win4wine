#!/usr/bin/env python3
"""session/smb_share.py with stand-ins for "net" and systemctl and a made-up
usershare folder. No Wine, no Samba.

    tests/smb_share.py
"""
import importlib.util
import io
import os
from pathlib import Path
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


class Sharing(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.usershares = self.root / 'usershares'
        self.folder = self.root / 'Holiday Photos'
        self.usershares.mkdir()
        self.folder.mkdir()
        self.computer = Computer(self.usershares)
        self.home = self.root / 'home' / 'cr'
        self.home.mkdir(parents=True)
        self.samba = helper.Samba(self.usershares, self.computer, self.home)
        old = os.environ.get('XDG_RUNTIME_DIR')
        os.environ['XDG_RUNTIME_DIR'] = str(self.root)
        self.addCleanup(os.environ.__setitem__ if old is not None else lambda name, _: os.environ.pop(name),
                        'XDG_RUNTIME_DIR', old)

    def answer(self, **request):
        return helper.answer(request, self.samba).split('\n')

    def share(self, name='Photos', **more):
        return self.answer(op='add', name=name, path=str(self.folder), **more)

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
        log = io.StringIO()
        with redirect_stdout(log):
            helper.start(self.samba)
        self.assertEqual([line for line in log.getvalue().split('\n') if 'home folder' in line],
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
        helper.start(self.samba)
        self.assertEqual(self.computer.calls, [])
        (self.usershares / 'photos').write_text('')
        with redirect_stdout(io.StringIO()):
            helper.start(self.samba)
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


if __name__ == '__main__':
    unittest.main()
