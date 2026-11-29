#!/usr/bin/env python3
"""Share folders with Samba's usershares, for XP's Sharing tab.

  smb_share.py REQUEST    as LunaticOS's share provider runs it
                          (xp-explorer/helpers/lunaticshare.c)
  smb_share.py --start    start Samba if something is shared (the session,
                          at logon)

REQUEST is a file of "key=value" lines, as smb_connect.py's, with result=FILE:

  op=add       name=, path= (the Linux folder), comment=, writable=1: visitors
               may change files. A share of that name is made anew. The
               user's home folder, and a folder it is in, are refused: they
               hold keys and passwords.
  op=delete    name=

The result is "ok" (an add's with the folder's real path on the next line), or
"error", a Windows error code and what went wrong.

Samba runs only while something is shared: it is started with a share and
stopped with the last one. session/samba_setup.py sets it up and lets the
session's user do both; the user must be in the group sambashare.
"""
import contextlib
import fcntl
import os
from pathlib import Path
import pwd
import subprocess
import sys
import tempfile

# smb_connect.py is beside this file, also where "python3 -I" runs it.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import smb_connect  # noqa: E402
from smb_connect import Refused  # noqa: E402

USERSHARES = '/var/lib/samba/usershares'

# Windows' error codes, netapi32's among them.
ACCESS_DENIED = 5
UNEXP_NET_ERR = 59
INVALID_PARAMETER = 87
INVALID_NAME = 123
SERVER_NOT_STARTED = 2114
UNKNOWN_DIRECTORY = 2116
NAME_NOT_FOUND = 2310

# What a usershare's name cannot hold.
INVALID_CHARS = '%<>*?|/\\+=;:",'
# What "net usershare" says, in the C locale.
NET_ERRORS = (('already a valid system user name', INVALID_NAME), ('contains invalid characters', INVALID_NAME),
              ('only sharing directories we own', ACCESS_DENIED), ('Permission denied', ACCESS_DENIED),
              ('is not a directory', UNKNOWN_DIRECTORY), ('cannot stat path', UNKNOWN_DIRECTORY),
              ('unable to remove usershare', NAME_NOT_FOUND),
              ('usershares are currently disabled', SERVER_NOT_STARTED))
# Everyone's SID: by its name "net" would ask a running smbd.
EVERYONE = 'S-1-1-0'


def check_name(name):
    if not name or len(name) > 80 or name[0] in '-.:' or \
            any(c in INVALID_CHARS or ord(c) < 32 for c in name):
        raise Refused(INVALID_NAME, f'Not a name for a share: {name!r}')
    return name


def run(command):
    return subprocess.run(command, capture_output=True, text=True, errors='replace', timeout=30,
                          env=dict(os.environ, LC_ALL='C.UTF-8'))


class Samba:
    def __init__(self, directory=USERSHARES, run=run, home=None):
        self.directory, self.run = directory, run
        self.home = os.path.realpath(home or pwd.getpwuid(os.getuid()).pw_dir)

    def holds_home(self, path):
        """Whether PATH is the home folder or one it is in, by any name."""
        for folder in (self.home, *Path(self.home).parents):
            with contextlib.suppress(OSError):
                if os.path.samefile(path, folder):
                    return True
        return False

    def shares(self):
        """The names of the shares there are, in lower case."""
        try:
            with os.scandir(self.directory) as entries:
                # "net" writes a share into a file of its own, ":tmp...", first.
                return [entry.name.casefold() for entry in entries
                        if entry.name[0] not in ':.' and entry.is_file()]
        except OSError:
            return []

    def home_shares(self):
        """The shares that are of the home folder or one it is in."""
        found = []
        for name in self.shares():
            with contextlib.suppress(OSError):
                text = (Path(self.directory) / name).read_text(errors='surrogateescape')
                paths = [line[5:] for line in text.split('\n') if line.startswith('path=')]
                if any(self.holds_home(path) for path in paths):
                    found.append(name)
        return found

    def net(self, *arguments):
        """"net usershare" with ARGUMENTS."""
        try:
            result = self.run(['net', 'usershare', *arguments])
        except FileNotFoundError:
            raise Refused(SERVER_NOT_STARTED, 'Samba is not installed.') from None
        except subprocess.TimeoutExpired:
            raise Refused(UNEXP_NET_ERR, '"net usershare" did not end.') from None
        if result.returncode:
            message = ' '.join((result.stderr or result.stdout).split())
            code = next((code for text, code in NET_ERRORS if text in message), UNEXP_NET_ERR)
            raise Refused(code, message)

    def services(self, verb, *units, block=True):
        command = ['systemctl', '--no-ask-password', *([] if block else ['--no-block']), verb, *units]
        try:
            result = self.run(command)
        except (OSError, subprocess.TimeoutExpired) as error:
            return str(error)
        return ' '.join(result.stderr.split()) or 'systemctl failed' if result.returncode else ''

    def start(self):
        failure = self.services('start', 'smbd.service')
        if failure:
            raise Refused(SERVER_NOT_STARTED, f'Samba does not start (session/samba_setup.py): {failure}')
        # Windows computers find this one by name through nmbd, which waits for
        # a network before it counts as started.
        failure = self.services('start', 'nmbd.service', block=False)
        if failure:
            print(f'nmbd: {failure}', file=sys.stderr)

    def stop(self):
        failure = self.services('stop', 'smbd.service', 'nmbd.service')
        if failure:
            print(f'Samba stays on: {failure}', file=sys.stderr)


def add(request, samba):
    """Make the request's share and see that Samba runs; the folder's real path."""
    name = check_name(request.get('name', ''))
    path = request.get('path', '')
    if not path.startswith('/'):
        raise Refused(INVALID_PARAMETER, f'Not a Linux path: {path!r}')
    path = os.path.realpath(path)
    if not os.path.isdir(path):
        raise Refused(UNKNOWN_DIRECTORY, f'Not a folder: {path}')
    if samba.holds_home(path):
        raise Refused(ACCESS_DENIED, f'The home folder is not shared, nor a folder it is in: {path}')
    comment = ' '.join(request.get('comment', '').split())
    access = f'{EVERYONE}:{"F" if request.get("writable") == "1" else "R"}'
    existed = name.casefold() in samba.shares()
    # "--": a comment that starts with a dash is no option.
    samba.net('add', '--', name, path, comment, access, 'guest_ok=y')
    try:
        samba.start()
    except Refused:
        if not existed:
            samba.net('delete', '--', name)  # nobody could reach it
        raise
    return path


def delete(request, samba):
    """Remove the request's share, and stop Samba with the last one."""
    samba.net('delete', '--', check_name(request.get('name', '')))
    if not samba.shares():
        samba.stop()


@contextlib.contextmanager
def lock():
    """One at a time: a share made while the last is removed must not find Samba
    stopped after it."""
    runtime = os.environ.get('XDG_RUNTIME_DIR') or tempfile.gettempdir()
    with open(os.path.join(runtime, f'win4wine-share-{os.getuid()}.lock'), 'w') as file:
        fcntl.flock(file, fcntl.LOCK_EX)
        yield


def answer(request, samba=None):
    """The text of the result file."""
    try:
        operation = {'add': add, 'delete': delete}.get(request.get('op'))
        if not operation:
            raise Refused(INVALID_PARAMETER, f'Unknown request: {request.get("op")!r}')
        with lock():
            reply = operation(request, samba or Samba())
        return f'ok\n{reply or ""}\n'
    except Refused as error:
        return f'error\n{error.code}\n{error}\n'
    except Exception as error:  # The caller waits for a result whatever happens.
        return f'error\n{UNEXP_NET_ERR}\n{type(error).__name__}: {error}\n'


def start(samba=None):
    """At logon: Samba runs if something is shared."""
    samba = samba or Samba()
    with lock():
        if not samba.shares():
            return
        for name in samba.home_shares():
            print(f'"{name}" shares the home folder, or a folder it is in: stop sharing it', flush=True)
        try:
            samba.start()
        except Refused as error:
            sys.exit(str(error))
    print(f'Samba started: {len(samba.shares())} shared', flush=True)


def main(argument):
    if argument == '--start':
        start()
    else:
        smb_connect.serve(argument, answer, lambda request: repr(request.get('name')))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
