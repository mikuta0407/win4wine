#!/usr/bin/env python3
"""Change this computer's accounts for XP's User Accounts, through the root helper.

  account.py REQUEST

win4wine's account provider (xp-explorer/helpers/linuxaccounts.c) runs it
as C:\\xp\\bin\\account.py. REQUEST is a file of "key=value" lines, as
session/smb-connect.c's, with result=FILE; it is deleted as soon as it is read, since
it may hold a password, which never goes on a command line:

  op=add       name=, fullname=, password=
  op=delete    name=
  op=password  name=, password=
  op=fullname  name=, fullname=
  op=group     action=add|remove, group=sudo|users, name=

The change is made by /usr/local/libexec/win4wine-account (session/account_root.py,
installed by session/account_setup.py), through pkexec: polkit asks for an
administrator's password first, in the session's permission prompt. The result
is written in one piece:

  ok                        or    error
                                  a Windows error code
                                  what went wrong

A name is taken in lower case, as XP's names have no case and Linux's are
lower case: "Anna" typed into XP's wizard is the account anna. It and the full
name are then checked as the helper checks them, so that a bad one is refused
at once, with the same code.

One permission for a whole wizard. The end of XP's "Add" wizard makes four
changes, each with an account.py of its own, and polkit asks again for each
parent that runs pkexec. So the first one leaves a keeper behind (a fork of
itself), which runs pkexec for itself and for the account.py processes that
follow, one at a time; polkit lets one parent through for a while after one
password (auth_admin_keep). The keeper listens on a socket in the user's
runtime directory (mode 0600, made under a lock file), takes requests from the
user alone and checks them as its own, and writes the results itself. It ends
10 s after its last request, at most 60 s after its first (the time of that
one, with its prompt, not counted), and at once after a refusal, a cancelled
prompt or an error; the two answers XP counts as success ("in the group
already", "not in the group") are none. While it runs, any program of the user
can make account changes through it without another prompt, for at most those
60 s: that is the price of one prompt for a wizard.

The permission prompt names the program that asks: the process that runs
pkexec calls itself "User Accounts".

A request is run at most once. The keeper says "taken" before it runs one, and
"done" after it has written the result. An account.py whose connection ends
before "taken" knows that its request was not started, and sends it again (to a
new keeper, which it starts). After "taken" it never does: if the keeper is
gone then, or does not finish in time, the answer is an error that says that
the change may have been made or may still happen.
"""
import ctypes
import fcntl
import json
import os
import re
import select
import socket
import stat
import struct
import subprocess
import sys
import time
from pathlib import Path



class Refused(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def parse_request(text):
    """{key: value} of a request's lines."""
    request = {}
    for line in text.split('\n'):
        key, separator, value = line.partition('=')
        if separator:
            request[key] = value
    return request


HELPER = '/usr/local/libexec/win4wine-account'
# Seconds a change may take, and account.py waits for it: up to 120 s in the
# permission prompt's queue, 120 s for the prompt without input, and the time
# for typing and three attempts. The provider (linuxaccounts.c) waits longer.
TIMEOUT = 400
# The keeper: seconds without a request, and at most after the first one.
KEEP_IDLE, KEEP_MOST = 10, 60
ATTEMPTS = 20   # keepers that may go without taking a request, before it is given up
SOCKET, LOCK = 'win4wine-account.sock', 'win4wine-account.lock'
# The name of the process that runs pkexec, which the permission prompt shows as
# the program (Linux keeps 15 characters).
PROGRAM_NAME = b'User Accounts'
PR_SET_NAME = 15
MAY_HAPPEN = 'The change may have been made, or may still be made: look before trying again'

# Windows' error codes, as session/account_root.py has them.
ACCESS_DENIED = 5
CANCELLED = 1223
INVALID_PARAMETER = 87
NOT_SUPPORTED = 50
UNEXP_NET_ERR = 59
BAD_USERNAME = 2202
MEMBER_IN_ALIAS = 1378
MEMBER_NOT_IN_ALIAS = 1377
PASSWORD_TOO_SHORT = 2245

NAME = re.compile(r'[a-z_][a-z0-9_-]{0,31}')
GROUPS = ('sudo', 'users')
# pkexec's own answers: the prompt was cancelled (126), or not allowed (127,
# which it says for a program it cannot find too).
PKEXEC_CANCELLED, PKEXEC_REFUSED = 126, 127


def check_name(name):
    if not NAME.fullmatch(name or ''):
        raise Refused(BAD_USERNAME, 'The user name is not valid')
    return name


def check_fullname(fullname):
    if len(fullname) > 256 or any(c in fullname for c in ':,\n\r'):
        raise Refused(INVALID_PARAMETER, 'The full name has a character that is not allowed')
    return fullname


def check_password(password):
    if '\n' in password or '\r' in password:
        raise Refused(INVALID_PARAMETER, 'The password has a line break')
    if not password:
        raise Refused(PASSWORD_TOO_SHORT, 'The password is empty')
    return password


def arguments(request):
    """(the helper's arguments, the password on stdin or None) for a request."""
    op = request.get('op')
    name = check_name(request.get('name', '').lower())
    if op == 'add':
        fullname = check_fullname(request.get('fullname', ''))
        return ['add', name, fullname], check_password(request.get('password', ''))
    if op == 'delete':
        return ['delete', name], None
    if op == 'password':
        return ['password', name], check_password(request.get('password', ''))
    if op == 'fullname':
        return ['fullname', name, check_fullname(request.get('fullname', ''))], None
    if op == 'group':
        action, group = request.get('action', ''), request.get('group', '')
        if action not in ('add', 'remove') or group not in GROUPS:
            raise Refused(INVALID_PARAMETER, f'Not a group change: {action!r} {group!r}')
        return ['group', action, group, name], None
    raise Refused(INVALID_PARAMETER, f'Unknown request: {op!r}')


def run_pkexec(argv, stdin):
    """The helper's answer, through pkexec: its stdout, with pkexec's own failures as Refused."""
    try:
        result = subprocess.run(['pkexec', '--disable-internal-agent', HELPER, *argv], input=stdin or '',
                                capture_output=True, text=True, errors='replace', timeout=TIMEOUT)
    except FileNotFoundError:
        raise Refused(NOT_SUPPORTED, 'pkexec is not installed (scripts/setup.sh installs it)') from None
    except subprocess.TimeoutExpired:
        raise Refused(UNEXP_NET_ERR, f'The account helper did not end. {MAY_HAPPEN}') from None
    if result.returncode == PKEXEC_CANCELLED:
        raise Refused(CANCELLED, 'The permission prompt was cancelled')
    if result.returncode == PKEXEC_REFUSED:
        # pkexec says 127 for a refusal (no agent, or not allowed), and for a program it cannot find.
        if not os.path.exists(HELPER):
            raise Refused(NOT_SUPPORTED, 'The account helper is not installed (session/account_setup.py)')
        raise Refused(ACCESS_DENIED, 'Not authorised: polkit refused')
    return result.stdout


def reply(text):
    """The helper's answer, as the result file says it."""
    lines = text.split('\n')
    if lines[0] == 'ok':
        return 'ok\n'
    if lines[0] == 'error' and len(lines) >= 2 and lines[1].isdigit():
        return f'error\n{lines[1]}\n{lines[2] if len(lines) > 2 else ""}\n'
    raise Refused(UNEXP_NET_ERR, 'The account helper answered something else')


def answer(request, run=run_pkexec):
    """The text of the result file."""
    try:
        argv, stdin = arguments(request)
        return reply(run(argv, stdin))
    except Refused as error:
        return f'error\n{error.code}\n{error}\n'
    except Exception as error:  # The caller waits for a result whatever happens.
        return f'error\n{UNEXP_NET_ERR}\n{type(error).__name__}: {error}\n'


# The keeper ---------------------------------------------------------

def write_result(path, text, suffix='.new'):
    """TEXT into the result file PATH, in one piece."""
    if not path:
        return
    temporary = path + suffix
    with open(temporary, 'wb') as f:
        f.write(text.encode('utf-8', 'surrogateescape'))
    os.replace(temporary, path)


def finish(request, text):
    """Say what became of REQUEST. The log names the account, never the password."""
    print('{} {!r}: {}'.format(request.get('op'), request.get('name'), ' '.join(text.split())[:200]),
          file=sys.stderr, flush=True)
    write_result(request.get('result'), text)


def goes_on(text):
    """Whether the keeper may go on after this answer."""
    lines = text.split('\n')
    return lines[0] == 'ok' or lines[1] in (str(MEMBER_IN_ALIAS), str(MEMBER_NOT_IN_ALIAS))


def runtime_directory():
    """The user's own runtime directory, which nobody else can enter, or None."""
    path = Path(os.environ.get('XDG_RUNTIME_DIR') or f'/run/user/{os.getuid()}')
    try:
        status = path.stat()
    except OSError:
        return None
    if not stat.S_ISDIR(status.st_mode) or status.st_uid != os.getuid() or status.st_mode & 0o077:
        return None
    return path


class Locked:
    """Held while a keeper is looked for, started or ended."""

    def __init__(self, directory):
        self.path = directory / LOCK

    def __enter__(self):
        self.fd = os.open(self.path, os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW | os.O_CLOEXEC, 0o600)
        fcntl.flock(self.fd, fcntl.LOCK_EX)
        return self

    def __exit__(self, *_):
        os.close(self.fd)


def connect(directory):
    """A connection to the keeper, which is started if none listens."""
    path = str(directory / SOCKET)
    with Locked(directory) as lock:
        connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            connection.connect(path)
            return connection
        except (FileNotFoundError, ConnectionRefusedError):
            pass
        Path(path).unlink(missing_ok=True)  # one that was killed left it
        server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        mask = os.umask(0o177)
        try:
            server.bind(path)
        finally:
            os.umask(mask)
        server.listen(16)
        sys.stderr.flush()
        if os.fork() == 0:
            try:
                os.close(lock.fd)   # the lock stays with the parent
                detach(server.fileno())
                keep(server, directory)
            finally:
                os._exit(0)
        server.close()
        connection.connect(path)
        return connection


def detach(keep_open):
    """Leave the caller: its own session, and none of its files but stderr."""
    os.setsid()
    null = os.open(os.devnull, os.O_RDWR)
    os.dup2(null, 0)
    os.dup2(null, 1)
    os.closerange(3, keep_open)
    os.closerange(keep_open + 1, 65536)


def receive(connection):
    """The request a connection of the user's own brings, or None."""
    uid = struct.unpack('3i', connection.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED,
                                                    struct.calcsize('3i')))[1]
    if uid != os.getuid():
        print(f'refused a request of uid {uid}', file=sys.stderr, flush=True)
        return None
    connection.settimeout(5)
    data = b''
    while not data.endswith(b'\n') and len(data) < 65536:
        more = connection.recv(65536)
        if not more:
            return None
        data += more
    request = json.loads(data)
    if not isinstance(request, dict) or not all(isinstance(v, str) for v in request.values()):
        return None
    return request


def name_process():
    """Call this process PROGRAM_NAME, for the permission prompt."""
    try:
        ctypes.CDLL(None).prctl(PR_SET_NAME, PROGRAM_NAME, 0, 0, 0)
    except (OSError, AttributeError):
        pass    # the prompt then names Python


def keep(server, directory):
    """Run the requests that come to SERVER, until it is time to end."""
    name_process()
    limit = None    # KEEP_MOST after the first request
    idle = time.monotonic() + KEEP_IDLE
    path = directory / SOCKET
    inode = path.stat().st_ino
    while True:
        now = time.monotonic()
        end = min(idle, limit or idle)
        if not select.select([server], [], [], max(0, end - now))[0] or limit and time.monotonic() >= limit:
            with Locked(directory):
                # One that came just now is served, if there is still time for it.
                if select.select([server], [], [], 0)[0] and not (limit and time.monotonic() >= limit):
                    idle = time.monotonic() + KEEP_IDLE
                    continue
                break
        connection, _ = server.accept()
        with connection:
            try:
                request = receive(connection)
                if request is None:
                    continue
                connection.sendall(b'taken\n')     # not run if its sender has gone
            except (OSError, ValueError):
                continue
            text = answer(request, run_pkexec)
            try:
                finish(request, text)
                connection.sendall(b'done\n')
            except OSError as e:
                print(f'cannot answer: {e}', file=sys.stderr, flush=True)
        idle = time.monotonic() + KEEP_IDLE
        limit = limit or time.monotonic() + KEEP_MOST
        if not goes_on(text):
            break
    # Under the lock nobody connects meanwhile; those who wait see the connection
    # end before "taken", and start another keeper.
    with Locked(directory):
        try:
            if path.stat().st_ino == inode:
                path.unlink()
        except OSError:
            pass
        server.close()


def hand_over(connection, request, deadline):
    """Give REQUEST to the keeper on CONNECTION and wait for it. 'done';
    'not taken', so that it was not started and may be sent again; 'lost', the
    keeper took it and is gone; or 'late', the time is up, with whether it was
    taken."""
    heard = b''
    with connection:
        try:
            connection.settimeout(max(0.01, deadline - time.monotonic()))
            connection.sendall(json.dumps(request).encode() + b'\n')
        except TimeoutError:
            return 'late', False
        except (BrokenPipeError, ConnectionResetError):
            return 'not taken', False
        while True:
            try:
                connection.settimeout(max(0.01, deadline - time.monotonic()))
                data = connection.recv(64)
            except TimeoutError:
                # From now on the keeper cannot say "taken", so it will not start
                # it; unless it has said so already.
                connection.shutdown(socket.SHUT_RD)
                connection.setblocking(False)
                try:
                    heard += connection.recv(64)
                except OSError:
                    pass
                return 'late', b'taken' in heard
            except ConnectionResetError:
                data = b''
            heard += data
            if b'done\n' in heard:
                return 'done', True
            if not data:
                return ('lost', True) if b'taken' in heard else ('not taken', False)


def deliver(request):
    """Have the keeper make the change REQUEST asks for."""
    directory = runtime_directory()
    if directory is None:   # no safe place for a socket: each change asks for itself
        name_process()
        finish(request, answer(request))
        return
    deadline = time.monotonic() + TIMEOUT
    problem = 'The account helper did not start'
    for _ in range(ATTEMPTS):
        try:
            connection = connect(directory)
        except OSError as e:
            problem = f'cannot reach the account keeper: {e}'
            break
        outcome, taken = hand_over(connection, request, deadline)
        if outcome == 'done':
            return
        if outcome != 'not taken':
            reason = 'The account helper ended in the middle' if outcome == 'lost' else \
                'The account helper did not end'
            problem = f'{reason}. {MAY_HAPPEN}' if taken else f'{reason}; nothing was changed'
            break
        time.sleep(0.05)
    result = request.get('result')
    # The keeper may have written the result just before it was gone.
    if not (result and os.path.exists(result)):
        text = f'error\n{UNEXP_NET_ERR}\n{problem}\n'
        print('{} {!r}: {}'.format(request.get('op'), request.get('name'), problem), file=sys.stderr, flush=True)
        write_result(result, text, '.late')


def main(path):
    """Read the request in the file PATH, which goes at once, and see to it."""
    with open(path, 'rb') as f:
        data = f.read()
    os.unlink(path)
    request = parse_request(data.decode('utf-8', 'replace'))
    try:
        arguments(request)  # a bad request is answered at once, without a keeper
    except Refused as error:
        finish(request, f'error\n{error.code}\n{error}\n')
        return
    deliver(request)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
