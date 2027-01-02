#!/usr/bin/env python3
"""session/account.c (.local/bridge/account, bridge-wm/build.sh, or
$WIN4WINE_ACCOUNT) with a fake pkexec on a made-up PATH: no root, no polkit, no
accounts changed. The fake records its arguments and stdin, and answers as the
helper does, or as pkexec does when it refuses. The keeper, which lets a
wizard's changes share one permission, runs as real processes: the fake writes
down its parent, which is what polkit would give the permission to. The check
of another user's request needs root, and is skipped without it.

    tests/account.py
"""
import json
import os
from pathlib import Path
import signal
import socket
import stat
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
ACCOUNT = os.environ.get('WIN4WINE_ACCOUNT', str(ROOT / '.local/bridge/account'))
HELPER = '/usr/local/libexec/win4wine-account'
SOCKET = 'win4wine-account.sock'
# Windows' error codes.
ACCESS_DENIED, NOT_SUPPORTED, UNEXP_NET_ERR, INVALID_PARAMETER = 5, 50, 59, 87
BAD_USERNAME, PASSWORD_TOO_SHORT = 2202, 2245

FAKE = '''#!/bin/sh
# A stand-in for pkexec: records its arguments and stdin, then answers as told.
printf '%s\\n' "$@" > "$RECORD.argv"
cat > "$RECORD.stdin"
case "$FAKE_MODE" in
    cancel) exit 126 ;;
    refuse) exit 127 ;;
    missing) exit 127 ;;
    garbage) echo "something else"; exit 0 ;;
    error) printf 'error\\n2221\\nThere is no account nobody\\n'; exit 0 ;;
    *) echo ok; exit 0 ;;
esac
'''


class Pkexec(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        fake = self.dir / 'bin/pkexec'
        fake.parent.mkdir()
        fake.write_text(FAKE)
        fake.chmod(fake.stat().st_mode | stat.S_IXUSR)
        self.record = self.dir / 'record'
        # A runtime directory that others may enter: no keeper, each change asks for itself.
        (self.dir / 'run').mkdir()
        (self.dir / 'run').chmod(0o755)
        self.env = dict(os.environ, PATH=f'{fake.parent}:{os.environ.get("PATH", "")}', RECORD=str(self.record),
                        XDG_RUNTIME_DIR=str(self.dir / 'run'), WIN4WINE_ACCOUNT_ALLOW=str(self.dir / 'allow'))
        self.log = ''

    def run_request(self, request, mode=''):
        file, result = self.dir / 'request', self.dir / 'result'
        file.write_text(''.join(f'{key}={value}\n' for key, value in request.items()) + f'result={result}\n')
        done = subprocess.run([ACCOUNT, str(file)], env=dict(self.env, FAKE_MODE=mode), capture_output=True,
                              text=True, stdin=subprocess.DEVNULL)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertFalse(file.exists())
        self.log = done.stderr
        return result.read_text().split('\n')

    def argv(self):
        return self.record.with_name('record.argv').read_text().split('\n')[:-1]

    def stdin(self):
        return self.record.with_name('record.stdin').read_text()

    def test_each_operation(self):
        self.assertEqual(self.run_request({'op': 'add', 'name': 'anna', 'fullname': 'Anna Lee',
                                           'password': 'pw one'}), ['ok', ''])
        self.assertEqual(self.argv(), ['--disable-internal-agent', HELPER, 'add', 'anna', 'Anna Lee'])
        self.assertEqual(self.stdin(), 'pw one')
        self.run_request({'op': 'delete', 'name': 'anna'})
        self.assertEqual(self.argv(), ['--disable-internal-agent', HELPER, 'delete', 'anna'])
        self.assertEqual(self.stdin(), '')
        self.run_request({'op': 'delete', 'name': 'anna', 'files': 'delete'})
        self.assertEqual(self.argv()[-3:], ['delete', 'anna', 'files'])
        (self.dir / 'allow').write_text('')
        self.run_request({'op': 'nopassword', 'name': 'Anna'})
        self.assertEqual(self.argv()[-2:], ['nopassword', 'anna'])
        self.assertEqual(self.stdin(), '')
        self.run_request({'op': 'password', 'name': 'anna', 'password': 'x y'})
        self.assertEqual(self.argv()[-2:], ['password', 'anna'])
        self.assertEqual(self.stdin(), 'x y')
        self.run_request({'op': 'fullname', 'name': 'anna', 'fullname': 'Anna'})
        self.assertEqual(self.argv()[-3:], ['fullname', 'anna', 'Anna'])
        self.run_request({'op': 'group', 'action': 'remove', 'group': 'sudo', 'name': 'anna'})
        self.assertEqual(self.argv()[-4:], ['group', 'remove', 'sudo', 'anna'])
        self.run_request({'op': 'picture', 'name': 'anna', 'file': '/home/x/a b.bmp'})
        self.assertEqual(self.argv()[-3:], ['picture', 'anna', '/home/x/a b.bmp'])
        self.run_request({'op': 'cad', 'wanted': 'on'})
        self.assertEqual(self.argv()[-2:], ['cad', 'on'])

    def test_no_password_refused_before_the_prompt(self):
        self.assertEqual(self.run_request({'op': 'nopassword', 'name': 'anna'})[:2], ['error', '2245'])
        self.assertFalse(self.record.with_name('record.argv').exists())

    def test_names_in_lower_case(self):
        # XP's names have no case: "Anna" in the wizard is the Linux user anna.
        for request, argv in (({'op': 'add', 'name': 'Anna', 'fullname': 'Anna Lee', 'password': 'Pw'},
                               ['add', 'anna', 'Anna Lee']),
                              ({'op': 'delete', 'name': 'ANNA'}, ['delete', 'anna']),
                              ({'op': 'password', 'name': 'Anna', 'password': 'Pw'}, ['password', 'anna']),
                              ({'op': 'fullname', 'name': 'Anna', 'fullname': 'ANNA'}, ['fullname', 'anna', 'ANNA']),
                              ({'op': 'group', 'action': 'add', 'group': 'sudo', 'name': 'Anna'},
                               ['group', 'add', 'sudo', 'anna'])):
            self.assertEqual(self.run_request(request), ['ok', ''], request)
            self.assertEqual(self.argv()[2:], argv, request)
            # The password and the full name keep their capitals.
            self.assertEqual(self.stdin(), request.get('password', ''), request)

    def test_no_password_on_a_command_line(self):
        self.run_request({'op': 'add', 'name': 'anna', 'fullname': 'A', 'password': 'Secret 1 !'})
        self.assertNotIn('Secret 1 !', self.argv())
        self.assertEqual(self.stdin(), 'Secret 1 !')

    def test_verify_other_user(self):
        # LogonUser's check (op=verify) runs no pkexec; another user's password is never right.
        reply = self.run_request({'op': 'verify', 'name': 'someone-else', 'password': 'x'})
        self.assertEqual(reply[:2], ['error', '1326'])
        self.assertFalse(self.record.with_name('record.argv').exists())

    def test_names_refused_before_pkexec(self):
        for request in ({'op': 'add', 'name': 'Bad Name', 'fullname': 'x', 'password': 'p'},
                        {'op': 'delete', 'name': ''},
                        {'op': 'fullname', 'name': 'anna', 'fullname': 'a:b'},
                        {'op': 'add', 'name': 'anna', 'fullname': 'a,b', 'password': 'p'},
                        {'op': 'password', 'name': 'anna', 'password': ''},
                        {'op': 'password', 'name': 'anna', 'password': 'a\rb'},
                        {'op': 'group', 'action': 'add', 'group': 'root', 'name': 'anna'},
                        {'op': 'group', 'action': 'upgrade', 'group': 'sudo', 'name': 'anna'},
                        {'op': 'picture', 'name': 'anna', 'file': 'a.bmp'},
                        {'op': 'picture', 'name': '../anna', 'file': '/a.bmp'},
                        {'op': 'cad', 'wanted': 'yes'},
                        {'op': 'rename', 'name': 'anna'}):
            reply = self.run_request(request)
            self.assertEqual(reply[0], 'error', request)
            self.assertIn(reply[1], {str(BAD_USERNAME), str(INVALID_PARAMETER), str(PASSWORD_TOO_SHORT)}, request)
        self.assertFalse(self.record.with_name('record.argv').exists())

    def test_prompt_cancelled(self):
        # So that XP does not say "Access is denied" after Cancel.
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'}, 'cancel')[:2], ['error', '1223'])

    def test_helper_missing(self):
        # pkexec says 127 for a missing helper, and for a refusal: the helper's file tells them apart.
        self.env['WIN4WINE_ACCOUNT_HELPER'] = str(self.dir / 'no-such-helper')
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'}, 'missing')[:2],
                         ['error', str(NOT_SUPPORTED)])

    def test_refused_as_127(self):
        self.env['WIN4WINE_ACCOUNT_HELPER'] = str(self.dir / 'helper')
        (self.dir / 'helper').write_text('')
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'}, 'missing')[:2],
                         ['error', str(ACCESS_DENIED)])

    def test_no_pkexec(self):
        self.env['PATH'] = str(self.dir / 'nothing')
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'})[:2], ['error', str(NOT_SUPPORTED)])

    def test_helper_refusal_passes_on(self):
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'nobody'}, 'error'),
                         ['error', '2221', 'There is no account nobody', ''])

    def test_the_log_names_the_account(self):
        self.run_request({'op': 'add', 'name': 'Anna', 'fullname': 'A', 'password': 'Secret 1 !'})
        self.assertEqual(self.log, "add 'Anna': ok\n")

    def test_garbage_answer(self):
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'}, 'garbage')[:2],
                         ['error', str(UNEXP_NET_ERR)])


# A stand-in for pkexec under the keeper: it notes its parent and its arguments
# and does what the account's name asks for.
KEPT = '''#!/bin/sh
cat > /dev/null
shift 2
echo "$PPID $*" >> "$RECORD"
cat /proc/$PPID/comm >> "$RECORD.names"
for name; do :; done
case "$name" in
    slow*) sleep 1.5; echo ok ;;
    hang*) sleep 30; echo ok ;;
    cancel*) sleep 1; exit 126 ;;
    refused*) exit 127 ;;
    gone*) printf 'error\\n2221\\nThere is no account %s\\n' "$name" ;;
    member*) printf 'error\\n1377\\n%s is not in it\\n' "$name" ;;
    broken*) echo nonsense ;;
    *) echo ok ;;
esac
'''

class Keeper(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        self.addCleanup(self.end_keepers)
        (self.dir / 'bin').mkdir()
        (self.dir / 'bin/pkexec').write_text(KEPT)
        (self.dir / 'bin/pkexec').chmod(0o755)
        (self.dir / 'helper').write_text('')
        self.runtime = self.dir / 'run'
        self.runtime.mkdir(mode=0o700)
        self.environment = dict(os.environ, PATH=f'{self.dir / "bin"}:{os.environ["PATH"]}',
                                XDG_RUNTIME_DIR=str(self.runtime), RECORD=str(self.dir / 'record'),
                                WIN4WINE_ACCOUNT_HELPER=str(self.dir / 'helper'), WIN4WINE_ACCOUNT_KEEP_IDLE='2')
        self.requests = 0

    def end_keepers(self):
        for path in Path('/proc').glob('[0-9]*/cmdline'):
            try:
                if ACCOUNT.encode() + b'\0' + str(self.dir).encode() in path.read_bytes():
                    os.kill(int(path.parent.name), signal.SIGKILL)
            except OSError:
                pass

    def start(self, name, op='delete', **options):
        """The program for a request, running; options become the request's lines
        (capitals: the test's times)."""
        self.requests += 1
        request = self.dir / f'request{self.requests}'
        result = self.dir / f'result{self.requests}'
        lines = {'op': op, 'name': name, **{k: v for k, v in options.items() if k.islower()}}
        if op == 'group':
            lines.update(action='remove', group='users')
        request.write_text(''.join(f'{k}={v}\n' for k, v in lines.items()) + f'result={result}\n')
        environment = dict(self.environment,
                           **{f'WIN4WINE_ACCOUNT_{k}': str(v) for k, v in options.items() if k.isupper()})
        with open(self.dir / 'log', 'ab') as log:
            process = subprocess.Popen([ACCOUNT, str(request)], env=environment, stdin=subprocess.DEVNULL,
                                       stdout=subprocess.DEVNULL, stderr=log)
        process.request, process.result = request, result
        return process

    def end(self, process, timeout=20):
        """The lines of the answer."""
        self.assertEqual(process.wait(timeout=timeout), 0, self.log())
        self.assertFalse(process.request.exists())
        return process.result.read_text().split('\n')

    def ask(self, name, op='delete', **options):
        return self.end(self.start(name, op, **options))

    def runs(self):
        """[(parent, the account)] of what pkexec was asked to do."""
        try:
            lines = (self.dir / 'record').read_text().splitlines()
        except FileNotFoundError:
            return []
        return [(int(line.split()[0]), line.split()[-1]) for line in lines]

    def parents(self):
        return [parent for parent, _ in self.runs()]

    def log(self):
        try:
            return (self.dir / 'log').read_text()
        except FileNotFoundError:
            return ''

    def wait_for(self, condition):
        end = time.monotonic() + 20
        while not condition():
            self.assertLess(time.monotonic(), end, self.log())
            time.sleep(0.02)

    def wizard(self):
        return [('anna', 'add', {'fullname': 'Anna', 'password': 'Find me 42'}), ('member1', 'group', {}),
                ('bob', 'group', {}), ('member2', 'group', {})]

    def check_answers(self, answers):
        self.assertEqual(answers[0], ['ok', ''])
        self.assertEqual(answers[1][:3], ['error', '1377', 'member1 is not in it'])
        self.assertEqual(answers[2], ['ok', ''])
        self.assertEqual(answers[3][:3], ['error', '1377', 'member2 is not in it'])

    def test_one_parent_for_a_wizard(self):
        """XP's Add wizard: four changes, two of which answer "not in the group"."""
        self.check_answers([self.ask(name, op, **more) for name, op, more in self.wizard()])
        self.assertEqual(len(set(self.parents())), 1, self.runs())
        # An "add" ends in the full name for the helper, a group change in the account.
        self.assertEqual([name for _, name in self.runs()], ['Anna', 'member1', 'bob', 'member2'])

    def names(self):
        """What pkexec's parent was called each time, as the prompt shows it."""
        return (self.dir / 'record.names').read_text().splitlines()

    def test_the_prompt_names_user_accounts(self):
        self.ask('anna')
        self.ask('ben')
        self.assertEqual(self.names(), ['User Accounts'] * 2)

    def test_four_at_once(self):
        processes = [self.start(name, op, **more) for name, op, more in self.wizard()]
        self.check_answers([self.end(p) for p in processes])
        self.assertEqual(len(set(self.parents())), 1, self.runs())
        self.assertEqual(len(self.runs()), 4)

    def test_ends_without_requests(self):
        self.ask('anna', KEEP_IDLE=0.6)
        self.ask('ben')
        time.sleep(1.2)
        self.assertFalse((self.runtime / SOCKET).exists())
        self.ask('cleo')
        first, second, third = self.parents()
        self.assertEqual(first, second)
        self.assertNotEqual(second, third)

    def test_ends_after_its_longest_time(self):
        """Counted from the end of the first request, however long that took."""
        self.ask('slow', KEEP_IDLE=30, KEEP_MOST=1)
        self.ask('ben')
        time.sleep(0.5)
        self.ask('cleo')
        time.sleep(0.8)
        self.ask('dora')
        first, second, third, fourth = self.parents()
        self.assertEqual({first, second, third}, {first})
        self.assertNotEqual(fourth, first)

    def test_ends_at_once_after_a_failure(self):
        for name, code in (('refused', '5'), ('cancel', '1223'), ('gone', '2221'), ('broken', '59')):
            with self.subTest(name=name):
                (self.dir / 'record').unlink(missing_ok=True)
                self.assertEqual(self.ask(name, KEEP_IDLE=30)[:2], ['error', code])
                self.assertEqual(self.ask('after'), ['ok', ''])
                self.assertNotEqual(*self.parents())
                self.end_keepers()

    def test_waiting_behind_a_cancelled_prompt(self):
        first = self.start('cancel')
        self.wait_for(self.runs)
        second = self.start('ben')
        self.assertEqual(self.end(first)[:2], ['error', '1223'])
        self.assertEqual(self.end(second), ['ok', ''])
        self.assertEqual([name for _, name in self.runs()], ['cancel', 'ben'], 'each once')
        self.assertNotEqual(*self.parents())

    def test_keeper_killed_in_a_request(self):
        first = self.start('hang')
        self.wait_for(self.runs)
        second = self.start('ben')
        time.sleep(0.5)
        os.kill(self.parents()[0], signal.SIGKILL)
        answer = self.end(first, 5)
        self.assertEqual(answer[:2], ['error', '59'])
        self.assertIn('may have been made', answer[2])
        self.assertEqual(self.end(second), ['ok', ''], 'one that waited is sent again')
        self.assertEqual([name for _, name in self.runs()], ['hang', 'ben'], 'each once')
        self.assertNotEqual(*self.parents())
        self.assertEqual(self.ask('cleo'), ['ok', ''])

    def test_taken_but_too_slow(self):
        answer = self.ask('slow', TIMEOUT=0.7)
        self.assertIn('may have been made', answer[2])
        time.sleep(1.5)
        self.assertEqual(len(self.runs()), 1)

    def test_not_taken_in_time_is_never_run(self):
        first = self.start('slow')
        self.wait_for(self.runs)
        answer = self.ask('ben', TIMEOUT=0.5)
        self.assertEqual(answer[:2], ['error', '59'])
        self.assertIn('nothing was changed', answer[2])
        self.assertEqual(self.end(first), ['ok', ''])
        time.sleep(0.5)
        self.assertEqual([name for _, name in self.runs()], ['slow'])
        self.assertEqual(self.ask('cleo'), ['ok', ''], 'the keeper goes on')

    def send(self, request):
        """A request put on the keeper's socket, as any program of the user could."""
        connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        connection.connect(str(self.runtime / SOCKET))
        connection.sendall(json.dumps(request).encode() + b'\n')
        return connection

    def test_checks_what_comes_over_the_socket(self):
        def heard(request):
            with self.send(request) as connection:
                connection.settimeout(5)
                data = b''
                try:
                    while more := connection.recv(64):
                        data += more
                except ConnectionResetError:
                    pass
                return data
        self.ask('anna', KEEP_IDLE=30)
        for request in (['not a request'], {'op': 'delete', 'name': 5}):
            self.assertEqual(heard(request), b'', request)
        # Checked as its own: refused without pkexec, and the keeper ends.
        result = self.dir / 'bad-result'
        self.assertEqual(heard({'op': 'group', 'action': 'add', 'group': 'root', 'name': 'anna',
                                'result': str(result)}), b'taken\ndone\n')
        self.assertEqual(result.read_text().split('\n')[:2], ['error', '87'])
        self.wait_for(lambda: not (self.runtime / SOCKET).exists())
        self.assertEqual([name for _, name in self.runs()], ['anna'])

    @unittest.skipUnless(os.geteuid() == 0, "another user's request: needs root")
    def test_refuses_another_user(self):
        self.ask('anna')
        for path, mode in ((self.dir, 0o755), (self.runtime, 0o755), (self.runtime / SOCKET, 0o666)):
            path.chmod(mode)
        code = ('import socket, sys; s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); s.connect(sys.argv[1]); '
                's.sendall(b\'{"op": "delete", "name": "ben"}\\n\'); s.settimeout(5); print(s.recv(64))')
        other = subprocess.run([sys.executable, '-I', '-c', code, str(self.runtime / SOCKET)],
                               user=65534, group=65534, extra_groups=[], capture_output=True, text=True, timeout=20)
        self.assertNotIn('taken', other.stdout, other.stderr)
        self.assertIn('refused a request of uid 65534', self.log())
        self.assertEqual([name for _, name in self.runs()], ['anna'])

    def test_socket_and_secrets(self):
        process = self.start('slow', 'add', fullname='A', password='Find me 42')
        self.wait_for(self.runs)
        status = (self.runtime / SOCKET).stat()
        self.assertEqual(stat.S_IMODE(status.st_mode), 0o600)
        self.assertEqual(self.end(process), ['ok', ''])
        self.assertIn("add 'slow': ok", self.log())
        for path in self.dir.rglob('*'):
            if path.is_file():
                self.assertNotIn(b'Find me 42', path.read_bytes(), path)

    def test_bad_request_starts_no_keeper(self):
        self.assertEqual(self.ask('Bad Name')[:2], ['error', '2202'])
        self.assertEqual((self.runs(), list(self.runtime.iterdir())), ([], []))

    def test_without_a_safe_directory(self):
        self.runtime.chmod(0o755)
        process = self.start('anna')
        self.assertEqual(self.end(process), ['ok', ''])
        self.assertEqual(self.parents(), [process.pid], 'it asks by itself')
        self.assertEqual(self.names(), ['User Accounts'])
        self.assertEqual(list(self.runtime.iterdir()), [])


if __name__ == '__main__':
    if not os.access(ACCOUNT, os.X_OK):
        sys.exit(f'{ACCOUNT} is not built (bridge-wm/build.sh)')
    unittest.main()
