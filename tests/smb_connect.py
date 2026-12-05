#!/usr/bin/env python3
"""session/smb_connect.py with a stand-in for gvfs and a made-up prefix and
/proc. No Wine, no gvfs, no server.

    tests/smb_connect.py
"""
import errno
import importlib.util
import io
import os
from pathlib import Path
import tempfile
import unittest
from contextlib import redirect_stderr

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('smb_connect_helper', ROOT / 'session/smb_connect.py')
helper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(helper)


class Pure(unittest.TestCase):
    def test_request(self):
        request = helper.parse_request('op=mount\nserver=laptop\npassword=a=b c\n\nshare=My Files\n')
        self.assertEqual(request, {'op': 'mount', 'server': 'laptop', 'password': 'a=b c', 'share': 'My Files'})

    def test_names(self):
        for name in ('laptop', 'My Files', 'share$', '10.0.0.2', 'Ünïcode'):
            self.assertEqual(helper.check_name(name), name)
        for name in ('', '.', '..', 'a/b', 'a\\b', 'a:b', 'a\nb', 'what?'):
            with self.assertRaises(helper.Refused, msg=name) as refused:
                helper.check_name(name)
            self.assertEqual(refused.exception.code, helper.BAD_NET_NAME)

    def test_uri(self):
        self.assertEqual(helper.smb_uri('laptop', 'Public'), 'smb://laptop/Public')
        self.assertEqual(helper.smb_uri('laptop', 'My Files #1', 'bob@home', 'WORK GROUP'),
                         'smb://WORK%20GROUP;bob%40home@laptop/My%20Files%20%231')

    def test_resolve(self):
        def only(*known):
            def lookup(name, port, type=0):
                if name not in known:
                    raise OSError('unknown')
            return lookup
        self.assertEqual(helper.resolve('laptop', only('laptop', 'laptop.local')), 'laptop')
        self.assertEqual(helper.resolve('laptop', only('laptop.local')), 'laptop.local')
        # NetBIOS names are Samba's to find.
        self.assertEqual(helper.resolve('laptop', only()), 'laptop')
        self.assertEqual(helper.resolve('a.example', only('a.example.local')), 'a.example')

    def test_errors(self):
        self.assertEqual(helper.error_code('failed-handled', 'Password dialog cancelled', True), helper.LOGON_FAILURE)
        self.assertEqual(helper.error_code('permission-denied', '', True), helper.ACCESS_DENIED)
        self.assertEqual(helper.error_code('failed', 'Failed to mount: No such file or directory', True),
                         helper.BAD_NET_NAME)
        # gvfsd-smb's answer for a computer that is not there, after asking.
        self.assertEqual(helper.error_code('failed', 'Failed to mount Windows share: Invalid argument', True),
                         helper.BAD_NETPATH)
        self.assertEqual(helper.error_code('failed', 'Connection refused', False), helper.BAD_NETPATH)
        self.assertEqual(helper.error_code('not-supported', 'volume doesn’t implement mount', False),
                         helper.NO_NETWORK)
        self.assertEqual(helper.error_code('failed', 'something new', True), helper.LOGON_FAILURE)
        self.assertEqual(helper.error_code('failed', 'something new', False), helper.BAD_NETPATH)

    def test_link_login(self):
        gvfs = '/run/user/1000/gvfs/smb-share:'
        self.assertEqual(helper.link_login(gvfs + 'server=laptop,share=public'), '')
        visitor = gvfs + 'domain=laptop,server=laptop,share=visitor,user=visitor'
        self.assertEqual(helper.link_login(visitor), 'visitor')
        self.assertEqual(helper.link_login(visitor, 'domain'), 'laptop')
        self.assertEqual(helper.link_login(gvfs + 'server=a,share=b,user=bob%40home'), 'bob@home')


class Answering(unittest.TestCase):
    def ask(self, *outcomes, seconds=0.25):
        """wait_for_answer with a share that gives OUTCOMES to each stat in
        turn (the last for ever), each taking SECONDS; the number of stats."""
        now, asked = [0.0], []

        def stat(path):
            outcome = outcomes[min(len(asked), len(outcomes) - 1)]
            asked.append(path)
            now[0] += seconds
            if outcome:
                raise OSError(outcome, os.strerror(outcome))

        helper.wait_for_answer('/share', stat=stat, clock=lambda: now[0], sleep=lambda s: now.__setitem__(0, now[0] + s))
        return len(asked)

    def test_at_once(self):
        # A file that is not there, and the folder.
        self.assertEqual(self.ask(errno.ENOENT, 0), 2)
        self.assertEqual(self.ask(errno.EACCES, 0), 2)

    def test_settling(self):
        # Just unmounted and mounted again: files do not answer yet.
        self.assertEqual(self.ask(errno.EIO, errno.EIO, errno.ENOENT, 0), 4)

    def test_gone(self):
        # The mount's folder gone, although a file in it is merely "not found".
        for outcomes, seconds in (((errno.EIO,), 0.01), ((errno.EINVAL,), 20), ((errno.ENOENT,), 20)):
            with self.assertRaises(helper.Refused) as refused:
                self.ask(*outcomes, seconds=seconds)
            self.assertEqual(refused.exception.code, helper.BAD_NETPATH)

    def test_one_timeout(self):
        asked = []

        def stat(path):
            asked.append(path)
            raise OSError(errno.EIO, 'I/O error')

        times = iter((0.0, 20.0))
        with self.assertRaises(helper.Refused):
            helper.wait_for_answer('/share', stat=stat, clock=lambda: next(times), sleep=self.fail)
        self.assertEqual(len(asked), 1)


class FakeGvfs:
    """Mounts folders under ROOT; ERRORS makes the next call refuse."""

    def __init__(self, root):
        self.root, self.calls, self.errors = root, [], []

    def __call__(self):
        return self

    def mount(self, uri, user, domain, password, save):
        self.calls.append(('mount', uri, user, domain, password, save))
        if self.errors:
            raise self.errors.pop(0)
        share = uri.rsplit('/', 1)[1].lower()
        path = self.root / (f'smb-share:server=laptop,share={share}' + (f',user={user}' if user else ''))
        path.mkdir(parents=True, exist_ok=True)
        return str(path)

    def list(self, uri, user, domain, password, save):
        self.calls.append(('list', uri, user, domain, password, save))
        if self.errors:
            raise self.errors.pop(0)
        return [('visitor', 'Needs\ta\npassword'), ('Public', ''), ('C$', 'Default share'), ('a/b', 'no name')]

    def unmount(self, path, force):
        self.calls.append(('unmount', path, force))
        if self.errors:
            raise self.errors.pop(0)


class Connections(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.prefix = self.root / 'prefix'
        (self.prefix / 'dosdevices').mkdir(parents=True)
        self.gvfs = FakeGvfs(self.root / 'gvfs')
        old = os.environ.get('XDG_RUNTIME_DIR')
        os.environ['XDG_RUNTIME_DIR'] = str(self.root)
        self.addCleanup(os.environ.__setitem__ if old is not None else lambda name, _: os.environ.pop(name),
                        'XDG_RUNTIME_DIR', old)
        real_resolve, real_open = helper.resolve, helper.open_files
        self.addCleanup(setattr, helper, 'resolve', real_resolve)
        self.addCleanup(setattr, helper, 'open_files', real_open)
        helper.resolve = lambda server: server
        self.busy = False
        helper.open_files = lambda path: self.busy

    def answer(self, **request):
        return helper.answer(request, str(self.prefix), self.gvfs).split('\n')

    def link(self, server, share):
        return self.prefix / 'dosdevices/unc' / server / share

    def test_mount(self):
        reply = self.answer(op='mount', server='Laptop', share='Public')
        self.assertEqual(reply[:2], ['ok', 'unc/Laptop/Public'])
        self.assertTrue(self.link('Laptop', 'Public').is_dir())
        self.assertEqual(self.gvfs.calls, [('mount', 'smb://Laptop/Public', '', '', None, False)])
        # Again in another case: the same link, in its first spelling.
        reply = self.answer(op='mount', server='LAPTOP', share='public', save='1')
        self.assertEqual(reply[:2], ['ok', 'unc/Laptop/Public'])
        self.assertEqual(os.listdir(self.prefix / 'dosdevices/unc'), ['Laptop'])
        self.assertTrue(self.gvfs.calls[-1][-1])

    def test_password(self):
        self.answer(op='mount', server='laptop', share='Visitor', user='visitor', domain='laptop', password='p w')
        self.assertEqual(self.gvfs.calls[0][1:5], ('smb://laptop;visitor@laptop/Visitor', 'visitor', 'laptop', 'p w'))
        # Another user for a share that is connected: Windows' error 1219.
        reply = self.answer(op='mount', server='laptop', share='visitor', user='somebody', password='x')
        self.assertEqual(reply[:2], ['error', str(helper.SESSION_CREDENTIAL_CONFLICT)])
        self.assertEqual(len(self.gvfs.calls), 1)
        reply = self.answer(op='mount', server='laptop', share='visitor', user='VISITOR', password='p w')
        self.assertEqual(reply[0], 'ok')

    def test_refused(self):
        self.gvfs.errors.append(helper.Refused(helper.LOGON_FAILURE, 'Password dialog cancelled'))
        reply = self.answer(op='mount', server='laptop', share='Visitor')
        self.assertEqual(reply[:3], ['error', str(helper.LOGON_FAILURE), 'Password dialog cancelled'])
        self.assertFalse(self.link('laptop', 'Visitor').is_symlink())
        self.assertEqual(self.answer(op='mount', server='..', share='x')[1], str(helper.BAD_NET_NAME))
        self.assertEqual(self.answer(op='format', server='a', share='b')[1], str(helper.INVALID_PARAMETER))
        self.gvfs.errors.append(RuntimeError('surprise'))
        self.assertEqual(self.answer(op='mount', server='a', share='b')[1], str(helper.UNEXP_NET_ERR))

    def test_unmount(self):
        self.answer(op='mount', server='laptop', share='Public')
        self.busy = True
        self.assertEqual(self.answer(op='unmount', server='laptop', share='public')[1], str(helper.OPEN_FILES))
        self.assertTrue(self.link('laptop', 'Public').is_symlink())
        self.assertEqual(len(self.gvfs.calls), 1)
        self.assertEqual(self.answer(op='unmount', server='laptop', share='public', force='1')[0], 'ok')
        self.assertFalse((self.prefix / 'dosdevices/unc/laptop').exists())
        self.assertTrue(self.gvfs.calls[-1][-1])
        self.assertEqual(self.answer(op='unmount', server='laptop', share='public')[1], str(helper.NOT_CONNECTED))

    def test_unmount_fails(self):
        self.answer(op='mount', server='laptop', share='Public')
        self.answer(op='mount', server='laptop', share='Other')
        self.gvfs.errors.append(helper.Refused(helper.OPEN_FILES, 'busy'))
        self.assertEqual(self.answer(op='unmount', server='laptop', share='Public')[1], str(helper.OPEN_FILES))
        self.assertTrue(self.link('laptop', 'Public').is_symlink())
        # Forced, the link goes whatever gvfs says; the server keeps its other share.
        self.gvfs.errors.append(helper.Refused(helper.UNEXP_NET_ERR, 'gone'))
        self.assertEqual(self.answer(op='unmount', server='laptop', share='Public', force='1')[0], 'ok')
        self.assertEqual(os.listdir(self.prefix / 'dosdevices/unc/laptop'), ['Other'])

    def test_list(self):
        reply = self.answer(op='list', server='laptop')
        # Sorted, without hidden shares and what cannot be a name; one line each.
        self.assertEqual(reply, ['ok', 'Public\t', 'visitor\tNeeds a password', ''])
        self.assertEqual(self.gvfs.calls, [('list', 'smb://laptop/', '', '', None, False)])
        # The user is not in the address: the next listing finds the same mount.
        self.answer(op='list', server='laptop', user='visitor', domain='laptop', password='p w', save='1')
        self.assertEqual(self.gvfs.calls[-1], ('list', 'smb://laptop/', 'visitor', 'laptop', 'p w', True))
        self.assertFalse((self.prefix / 'dosdevices/unc').exists())
        self.gvfs.errors.append(helper.Refused(helper.LOGON_FAILURE, 'Password dialog cancelled'))
        self.assertEqual(self.answer(op='list', server='laptop')[1], str(helper.LOGON_FAILURE))
        self.assertEqual(self.answer(op='list', server='a/b')[1], str(helper.BAD_NET_NAME))

    def test_list_waits_for_no_connection(self):
        with helper.lock():  # a mount that takes long, or the drive watch
            self.assertEqual(self.answer(op='list', server='laptop')[0], 'ok')

    def test_many_shares(self):
        shares = [(f'share {n:03}', 'x' * 500) for n in range(helper.MAX_SHARES + 1)]
        lines = helper.share_lines(shares).split('\n')
        self.assertEqual(len(lines), helper.MAX_SHARES)
        self.assertEqual(lines[0], 'share 000\t' + 'x' * helper.COMMENT_CHARS)

    def test_main(self):
        request, result = self.root / 'request', self.root / 'result'
        request.write_text(f'op=nothing\nserver=laptop\npassword=do-not-log\nresult={result}\n')
        old = os.environ.get('WINEPREFIX')
        os.environ['WINEPREFIX'] = str(self.prefix)
        self.addCleanup(os.environ.__setitem__ if old is not None else lambda name, _: os.environ.pop(name),
                        'WINEPREFIX', old)
        log = io.StringIO()
        with redirect_stderr(log):
            helper.main(str(request))
        self.assertFalse(request.exists())
        self.assertEqual(result.read_text().split('\n')[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertNotIn('do-not-log', log.getvalue())


class OpenFiles(unittest.TestCase):
    def test_this_process(self):
        with tempfile.TemporaryDirectory() as temporary:
            share = Path(temporary).resolve() / 'share'
            (share / 'folder').mkdir(parents=True)
            self.assertFalse(helper.open_files(str(share)))
            # A folder that is open, as Explorer's window holds it, does not count.
            folder = os.open(share / 'folder', os.O_RDONLY)
            try:
                self.assertFalse(helper.open_files(str(share)))
            finally:
                os.close(folder)
            with open(share / 'folder/file', 'w'):
                self.assertTrue(helper.open_files(str(share)))
                self.assertFalse(helper.open_files(str(share) + '-other'))


if __name__ == '__main__':
    unittest.main()
