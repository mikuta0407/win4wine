#!/usr/bin/env python3
"""session/smb-connect.c (.local/bridge/smb-connect, bridge-wm/build.sh, or
$WIN4WINE_SMB_CONNECT) with a stand-in for gvfs and a made-up prefix. No Wine,
no gvfs, no server: its functions through --check, and requests with
WIN4WINE_SMB_GVFS.

    tests/smb_connect.py
"""
import errno
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CONNECT = os.environ.get('WIN4WINE_SMB_CONNECT', str(ROOT / '.local/bridge/smb-connect'))

# Windows' error codes.
ACCESS_DENIED, BAD_NETPATH, UNEXP_NET_ERR, BAD_NET_NAME, INVALID_PARAMETER = 5, 53, 59, 67, 87
NO_NETWORK, SESSION_CREDENTIAL_CONFLICT, LOGON_FAILURE, NOT_CONNECTED, OPEN_FILES = 1222, 1219, 1326, 2250, 2401
MAX_SHARES, COMMENT_CHARS = 200, 80


class Helper:
    """smb-connect's functions, called through its --check."""
    process = None

    def call(self, f, *args):
        if not self.process:
            self.process = subprocess.Popen([CONNECT, '--check'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                            text=True)
        self.process.stdin.write(json.dumps({'f': f, 'a': list(args)}) + '\n')
        self.process.stdin.flush()
        return json.loads(self.process.stdout.readline())

    def __getattr__(self, name):
        return lambda *args: self.call(name, *args)


helper = Helper()


class Pure(unittest.TestCase):
    def test_request(self):
        request = helper.parse_request('op=mount\nserver=laptop\npassword=a=b c\n\nshare=My Files\n')
        self.assertEqual(request, {'op': 'mount', 'server': 'laptop', 'password': 'a=b c', 'share': 'My Files'})

    def test_names(self):
        for name in ('laptop', 'My Files', 'share$', '10.0.0.2', 'Ünïcode'):
            self.assertIsNone(helper.check_name(name), name)
        for name in ('', '.', '..', 'a/b', 'a\\b', 'a:b', 'a\nb', 'what?', 'a\x01b'):
            self.assertEqual(helper.check_name(name), BAD_NET_NAME, name)

    def test_uri(self):
        self.assertEqual(helper.smb_uri('laptop', 'Public'), 'smb://laptop/Public')
        self.assertEqual(helper.smb_uri('laptop', 'My Files #1', 'bob@home', 'WORK GROUP'),
                         'smb://WORK%20GROUP;bob%40home@laptop/My%20Files%20%231')

    def test_resolve(self):
        self.assertEqual(helper.resolve('laptop', ['laptop', 'laptop.local']), 'laptop')
        self.assertEqual(helper.resolve('laptop', ['laptop.local']), 'laptop.local')
        # NetBIOS names are Samba's to find.
        self.assertEqual(helper.resolve('laptop', []), 'laptop')
        self.assertEqual(helper.resolve('a.example', ['a.example.local']), 'a.example')

    def test_errors(self):
        self.assertEqual(helper.error_code('failed-handled', 'Password dialog cancelled', True), LOGON_FAILURE)
        self.assertEqual(helper.error_code('permission-denied', '', True), ACCESS_DENIED)
        self.assertEqual(helper.error_code('failed', 'Failed to mount: No such file or directory', True),
                         BAD_NET_NAME)
        # gvfsd-smb's answer for a computer that is not there, after asking.
        self.assertEqual(helper.error_code('failed', 'Failed to mount Windows share: Invalid argument', True),
                         BAD_NETPATH)
        self.assertEqual(helper.error_code('failed', 'Connection refused', False), BAD_NETPATH)
        self.assertEqual(helper.error_code('not-supported', 'volume doesn’t implement mount', False),
                         NO_NETWORK)
        self.assertEqual(helper.error_code('failed', 'something new', True), LOGON_FAILURE)
        self.assertEqual(helper.error_code('failed', 'something new', False), BAD_NETPATH)

    def test_link_login(self):
        gvfs = '/run/user/1000/gvfs/smb-share:'
        self.assertEqual(helper.link_login(gvfs + 'server=laptop,share=public', 'user'), '')
        visitor = gvfs + 'domain=laptop,server=laptop,share=visitor,user=visitor'
        self.assertEqual(helper.link_login(visitor, 'user'), 'visitor')
        self.assertEqual(helper.link_login(visitor, 'domain'), 'laptop')
        self.assertEqual(helper.link_login(gvfs + 'server=a,share=b,user=bob%40home', 'user'), 'bob@home')


class Answering(unittest.TestCase):
    def ask(self, *outcomes, seconds=0.25):
        """wait_for_answer with a share that gives OUTCOMES to each stat in
        turn (the last for ever), each taking SECONDS: the number of stats, and
        the error if it gave up."""
        result = helper.wait_for_answer(list(outcomes), seconds)
        return result['asked'], result['error']

    def test_at_once(self):
        # A file that is not there, and the folder.
        self.assertEqual(self.ask(errno.ENOENT, 0), (2, None))
        self.assertEqual(self.ask(errno.EACCES, 0), (2, None))

    def test_settling(self):
        # Just unmounted and mounted again: files do not answer yet.
        self.assertEqual(self.ask(errno.EIO, errno.EIO, errno.ENOENT, 0), (4, None))

    def test_gone(self):
        # The mount's folder gone, although a file in it is merely "not found".
        for outcomes, seconds in (((errno.EIO,), 0.01), ((errno.EINVAL,), 20), ((errno.ENOENT,), 20)):
            self.assertEqual(self.ask(*outcomes, seconds=seconds)[1], BAD_NETPATH)

    def test_one_timeout(self):
        # A dead share costs one stat, not one for the file and one for the folder.
        self.assertEqual(self.ask(errno.EIO, seconds=20), (1, BAD_NETPATH))


# gvfs' stand-in (WIN4WINE_SMB_GVFS): mounts folders under its "gvfs", notes its
# calls in "calls", and refuses with the first line of "errors", if there is one.
GVFS = r"""#!/usr/bin/env python3
import json, os, sys
from pathlib import Path
here = Path(sys.argv[0]).resolve().parent
call = json.loads(sys.argv[1])
with open(here / 'calls', 'a') as log:
    log.write(json.dumps(call) + '\n')
errors = (here / 'errors').read_text().splitlines() if (here / 'errors').exists() else []
if errors:
    (here / 'errors').write_text('\n'.join(errors[1:]))
    print(errors[0])
elif call[0] == 'mount':
    uri, user = call[1], call[2]
    share = uri.rsplit('/', 1)[1].lower()
    path = here / 'gvfs' / (f'smb-share:server=laptop,share={share}' + (f',user={user}' if user else ''))
    path.mkdir(parents=True, exist_ok=True)
    print(json.dumps({'path': str(path)}))
elif call[0] == 'list':
    print(json.dumps({'shares': [['visitor', 'Needs\ta\npassword'], ['Public', ''], ['C$', 'Default share'],
                                 ['a/b', 'no name']]}))
else:
    print('{}')
"""


class Connections(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.prefix = self.root / 'prefix'
        (self.prefix / 'dosdevices').mkdir(parents=True)
        self.gvfs = self.root / 'gvfs.py'
        self.gvfs.write_text(GVFS)
        self.gvfs.chmod(0o755)
        self.env = dict(os.environ, XDG_RUNTIME_DIR=str(self.root), WINEPREFIX=str(self.prefix),
                        WIN4WINE_SMB_GVFS=str(self.gvfs))
        self.number = 0
        self.log = ''

    def answer(self, **request):
        """The lines of the answer to REQUEST, as linuxnp.dll asks."""
        self.number += 1
        file, result = self.root / f'request{self.number}', self.root / f'result{self.number}'
        file.write_text(''.join(f'{key}={value}\n' for key, value in request.items()) + f'result={result}\n')
        done = subprocess.run([CONNECT, str(file)], env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertFalse(file.exists())
        self.log = done.stderr
        return result.read_text().split('\n')

    @property
    def calls(self):
        path = self.root / 'calls'
        return [json.loads(line) for line in path.read_text().splitlines()] if path.exists() else []

    def refuse(self, code, message):
        with open(self.root / 'errors', 'a') as errors:
            errors.write(json.dumps({'error': [code, message]}) + '\n')

    def link(self, server, share):
        return self.prefix / 'dosdevices/unc' / server / share

    def test_mount(self):
        reply = self.answer(op='mount', server='Laptop', share='Public')
        self.assertEqual(reply[:2], ['ok', 'unc/Laptop/Public'])
        self.assertTrue(self.link('Laptop', 'Public').is_dir())
        self.assertEqual(self.calls, [['mount', 'smb://Laptop/Public', '', '', None, False]])
        # Again in another case: the same link, in its first spelling.
        reply = self.answer(op='mount', server='LAPTOP', share='public', save='1')
        self.assertEqual(reply[:2], ['ok', 'unc/Laptop/Public'])
        self.assertEqual(os.listdir(self.prefix / 'dosdevices/unc'), ['Laptop'])
        self.assertTrue(self.calls[-1][-1])

    def test_password(self):
        self.answer(op='mount', server='laptop', share='Visitor', user='visitor', domain='laptop', password='p w')
        self.assertEqual(self.calls[0][1:5], ['smb://laptop;visitor@laptop/Visitor', 'visitor', 'laptop', 'p w'])
        # Another user for a share that is connected: Windows' error 1219.
        reply = self.answer(op='mount', server='laptop', share='visitor', user='somebody', password='x')
        self.assertEqual(reply[:2], ['error', str(SESSION_CREDENTIAL_CONFLICT)])
        self.assertEqual(len(self.calls), 1)
        reply = self.answer(op='mount', server='laptop', share='visitor', user='VISITOR', password='p w')
        self.assertEqual(reply[0], 'ok')

    def test_refused(self):
        self.refuse(LOGON_FAILURE, 'Password dialog cancelled')
        reply = self.answer(op='mount', server='laptop', share='Visitor')
        self.assertEqual(reply[:3], ['error', str(LOGON_FAILURE), 'Password dialog cancelled'])
        self.assertFalse(self.link('laptop', 'Visitor').is_symlink())
        self.assertEqual(self.answer(op='mount', server='..', share='x')[1], str(BAD_NET_NAME))
        self.assertEqual(self.answer(op='format', server='a', share='b')[1], str(INVALID_PARAMETER))
        with open(self.root / 'errors', 'a') as errors:
            errors.write('surprise\n')   # no answer of gvfs' stand-in
        self.assertEqual(self.answer(op='mount', server='a', share='b')[1], str(UNEXP_NET_ERR))
        # Without a prefix, and a password, which is in no log.
        del self.env['WINEPREFIX']
        self.assertEqual(self.answer(op='mount', server='a', share='b', password='do-not-log')[1],
                         str(INVALID_PARAMETER))
        self.assertNotIn('do-not-log', self.log)
        self.assertIn('mount \\\\a\\b: error 87', self.log)

    def test_unmount(self):
        self.answer(op='mount', server='laptop', share='Public')
        with open(self.link('laptop', 'Public') / 'file', 'w'):   # a file open on the share
            self.assertEqual(self.answer(op='unmount', server='laptop', share='public')[1], str(OPEN_FILES))
        self.assertTrue(self.link('laptop', 'Public').is_symlink())
        self.assertEqual(len(self.calls), 1)
        self.assertEqual(self.answer(op='unmount', server='laptop', share='public', force='1')[0], 'ok')
        self.assertFalse((self.prefix / 'dosdevices/unc/laptop').exists())
        self.assertTrue(self.calls[-1][-1])
        self.assertEqual(self.answer(op='unmount', server='laptop', share='public')[1], str(NOT_CONNECTED))

    def test_unmount_fails(self):
        self.answer(op='mount', server='laptop', share='Public')
        self.answer(op='mount', server='laptop', share='Other')
        self.refuse(OPEN_FILES, 'busy')
        self.assertEqual(self.answer(op='unmount', server='laptop', share='Public')[1], str(OPEN_FILES))
        self.assertTrue(self.link('laptop', 'Public').is_symlink())
        # Forced, the link goes whatever gvfs says; the server keeps its other share.
        self.refuse(UNEXP_NET_ERR, 'gone')
        self.assertEqual(self.answer(op='unmount', server='laptop', share='Public', force='1')[0], 'ok')
        self.assertEqual(os.listdir(self.prefix / 'dosdevices/unc/laptop'), ['Other'])

    def test_list(self):
        reply = self.answer(op='list', server='laptop')
        # Sorted, without hidden shares and what cannot be a name; one line each.
        self.assertEqual(reply, ['ok', 'Public\t', 'visitor\tNeeds a password', ''])
        self.assertEqual(self.calls, [['list', 'smb://laptop/', '', '', None, False]])
        # The user is not in the address: the next listing finds the same mount.
        self.answer(op='list', server='laptop', user='visitor', domain='laptop', password='p w', save='1')
        self.assertEqual(self.calls[-1], ['list', 'smb://laptop/', 'visitor', 'laptop', 'p w', True])
        self.assertFalse((self.prefix / 'dosdevices/unc').exists())
        self.refuse(LOGON_FAILURE, 'Password dialog cancelled')
        self.assertEqual(self.answer(op='list', server='laptop')[1], str(LOGON_FAILURE))
        self.assertEqual(self.answer(op='list', server='a/b')[1], str(BAD_NET_NAME))

    def test_list_waits_for_no_connection(self):
        import fcntl
        with open(self.root / f'win4wine-smb-{os.getuid()}.lock', 'w') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)  # a mount that takes long, or the drive watch
            self.assertEqual(self.answer(op='list', server='laptop')[0], 'ok')

    def test_many_shares(self):
        shares = [[f'share {n:03}', 'x' * 500] for n in range(MAX_SHARES + 1)]
        lines = helper.share_lines(shares).split('\n')
        self.assertEqual(len(lines), MAX_SHARES)
        self.assertEqual(lines[0], 'share 000\t' + 'x' * COMMENT_CHARS)

    def test_main(self):
        reply = self.answer(op='nothing', server='laptop', password='do-not-log')
        self.assertEqual(reply[:2], ['error', str(INVALID_PARAMETER)])
        self.assertNotIn('do-not-log', self.log)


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
    if not os.access(CONNECT, os.X_OK):
        sys.exit(f'{CONNECT} is not built (bridge-wm/build.sh)')
    unittest.main()
