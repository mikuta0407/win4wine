#!/usr/bin/env python3
"""Share folders with Samba's usershares, for XP's Sharing tab.

  smb_share.py REQUEST    as LunaticOS's share provider runs it
                          (xp-explorer/helpers/lunaticshare.c)
  smb_share.py --start    start Samba if something is shared (the session,
                          at logon); puts back what the folders above need
  smb_share.py --clear    take back every entry this made (for samba_setup.py
                          --undo)

REQUEST is a file of "key=value" lines, as smb_connect.py's, with result=FILE:

  op=add       name=, path= (the Linux folder), comment=, writable=1: visitors
               may change files. A share of that name is made anew. The
               user's home folder, and a folder it is in, are refused: they
               hold keys and passwords. A private folder is refused too, and
               so is one above it that visitors cannot pass through.
  op=delete    name=

The result is "ok" (an add's with the folder's real path on the next line), or
"error", a Windows error code and what went wrong.

Samba runs only while something is shared: it is started with a share and
stopped with the last one. session/samba_setup.py sets it up and lets the
session's user do both; the user must be in the group sambashare.

Visitors act as the account lunatic-net (samba_setup.py makes it). To reach a
share they must pass through the folders above it, so each of those gets an
entry for that account that lets it pass (execute, nothing else), unless it
can pass already. Entries are kept in ~/.local/state/win4wine/share-entries.json
with the shares that need them, and only those are ever removed. A folder that
is private (is_private) gets no entry, and loses its entry at logon.
"""
import contextlib
import fcntl
import json
import os
from pathlib import Path
import pwd
import stat
import subprocess
import sys
import tempfile

# smb_connect.py and the POSIX ACL helpers are beside this file, also where "python3 -I" runs it.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import posix_acl  # noqa: E402
import smb_connect  # noqa: E402
import wine_dacl  # noqa: E402
from smb_connect import Refused  # noqa: E402

USERSHARES = '/var/lib/samba/usershares'
# The account visitors act as (session/samba_setup.py makes it).
ACCOUNT = 'lunatic-net'
# What a visitor's entry on a folder above a share gives: passing through, nothing else.
EXECUTE = 1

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
# The SIDs that a list may give rights to, for the folder to count as not private: Everyone, Administrators,
# Power Users and Users (the ones the tab asks about besides the user).
OPEN_SIDS = {'S-1-1-0', 'S-1-5-32-544', 'S-1-5-32-547', 'S-1-5-32-545'}


def check_name(name):
    if not name or len(name) > 80 or name[0] in '-.:' or \
            any(c in INVALID_CHARS or ord(c) < 32 for c in name):
        raise Refused(INVALID_NAME, f'Not a name for a share: {name!r}')
    return name


def run(command):
    return subprocess.run(command, capture_output=True, text=True, errors='replace', timeout=30,
                          env=dict(os.environ, LC_ALL='C.UTF-8'))


def above(path):
    """The folders above PATH (an absolute path, without a trailing slash), nearest first, up to /."""
    folders, parent = [], os.path.dirname(path)
    while True:
        folders.append(parent)
        if parent == '/':
            return folders
        parent = os.path.dirname(parent)


def is_private(path):
    """Whether PATH is a private folder. Never by the mode alone: its mode gives the group and others nothing, and
    its stored list exists and gives none of OPEN_SIDS a right that children would not inherit (plans/acl-overhaul.md,
    "How smb_share.py tells a private folder"). A list that cannot be read counts as private, the safe side."""
    if os.stat(path).st_mode & 0o077:
        return False
    try:
        listed = wine_dacl.read(path)
    except wine_dacl.Malformed as error:
        print(f'"{path}": its list cannot be read ({error}); it counts as private', file=sys.stderr, flush=True)
        return True
    if listed is None:
        return False
    _control, entries = listed
    return not any(ace_type == wine_dacl.ALLOW and not flags & wine_dacl.INHERIT_ONLY and mask and sid in OPEN_SIDS
                   for ace_type, flags, mask, sid in entries)


def state_file():
    base = os.environ.get('XDG_STATE_HOME') or os.path.join(os.path.expanduser('~'), '.local', 'state')
    return Path(base) / 'win4wine' / 'share-entries.json'


class Samba:
    def __init__(self, directory=USERSHARES, run=run, home=None, uid=None, visitor=None, state=None):
        self.directory, self.run = directory, run
        self.home = os.path.realpath(home or pwd.getpwuid(os.getuid()).pw_dir)
        self.uid = os.getuid() if uid is None else uid
        self._visitor = visitor
        self.state = Path(state) if state else state_file()

    def holds_home(self, path):
        """Whether PATH is the home folder or one it is in, by any name."""
        for folder in (self.home, *Path(self.home).parents):
            with contextlib.suppress(OSError):
                if os.path.samefile(path, folder):
                    return True
        return False

    def visitor(self):
        """The uid and groups of the account visitors act as."""
        if self._visitor is None:
            try:
                entry = pwd.getpwnam(ACCOUNT)
            except KeyError:
                raise Refused(SERVER_NOT_STARTED,
                              f'There is no account {ACCOUNT}: session/samba_setup.py makes it.') from None
            self._visitor = (entry.pw_uid, os.getgrouplist(ACCOUNT, entry.pw_gid))
        return self._visitor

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

    # The entries on the folders above shares: {folder: [share names in lower case]}.

    def load(self):
        try:
            return {folder: list(names) for folder, names in json.loads(self.state.read_text())['folders'].items()}
        except (OSError, ValueError, KeyError, AttributeError, TypeError):
            return {}

    def save(self, folders):
        self.state.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile('w', dir=self.state.parent, prefix='.share-entries.',
                                         delete=False) as file:
            json.dump({'folders': {folder: names for folder, names in folders.items() if names}}, file, indent=1)
        Path(file.name).replace(self.state)

    def grant(self, folder):
        posix_acl.set_user(folder, self.visitor()[0], EXECUTE)

    def revoke(self, folder):
        with contextlib.suppress(OSError):
            posix_acl.set_user(folder, self.visitor()[0], 0)

    def undo(self, before, granted):
        """Puts back what the entries were before a share that failed: the folders GRANTED here lose theirs."""
        for folder in granted:
            if folder not in before:
                self.revoke(folder)
        self.save(before)

    def tidy(self):
        """At logon: entries of shares that are gone go, and so do those of folders that are private now. The rest
        are put back where they are not there."""
        folders = self.load()
        if not folders:
            return
        try:
            uid, groups = self.visitor()
        except Refused as error:
            print(error, file=sys.stderr, flush=True)
            return
        for folder, names in list(folders.items()):
            names = [name for name in names if (Path(self.directory) / name).exists()]
            if not names:
                self.revoke(folder)
                del folders[folder]
            elif is_private(folder):
                print(f'"{folder}" is private: {", ".join(names)} cannot be reached', flush=True)
                self.revoke(folder)
                del folders[folder]
            else:
                folders[folder] = names
                if not posix_acl.can_pass(folder, uid, groups):
                    self.grant(folder)
        self.save(folders)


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
    uid, groups = samba.visitor()
    if is_private(path):
        raise Refused(ACCESS_DENIED, f'{path} is private, so it cannot be shared')
    key = name.casefold()
    # The folders above the share that visitors cannot pass through yet, and the entries that are there already.
    granted = []
    before = samba.load()
    folders = {folder: list(names) for folder, names in before.items()}
    for folder in above(path):
        if posix_acl.can_pass(folder, uid, groups):
            if folder in folders and key not in folders[folder]:
                folders[folder].append(key)  # an entry another share made: this share needs it too
            continue
        if is_private(folder):
            raise Refused(ACCESS_DENIED, f'{folder} is private: visitors cannot pass through it to {path}')
        if os.stat(folder).st_uid != samba.uid:
            raise Refused(ACCESS_DENIED, f'{folder} belongs to another user: visitors cannot pass through it to {path}. '
                                         f'Share a copy in the home folder instead')
        granted.append(folder)
    comment = ' '.join(request.get('comment', '').split())
    access = f'{EVERYONE}:{"F" if request.get("writable") == "1" else "R"}'
    existed = key in samba.shares()
    try:
        for folder in granted:
            samba.grant(folder)
            folders.setdefault(folder, [])
            if key not in folders[folder]:
                folders[folder].append(key)
        if samba.home in granted and stat.S_IMODE(os.stat(samba.home).st_mode) != 0o710:
            raise Refused(ACCESS_DENIED, f'The home folder is {stat.S_IMODE(os.stat(samba.home).st_mode):04o}, '
                                         f'not 0710, so visitors cannot be let through it')
        samba.save(folders)
        # "--": a comment that starts with a dash is no option.
        samba.net('add', '--', name, path, comment, access, 'guest_ok=y')
        try:
            samba.start()
        except Refused:
            if not existed:
                samba.net('delete', '--', name)  # nobody could reach it
            raise
    except BaseException:
        samba.undo(before, granted)
        raise
    return path


def delete(request, samba):
    """Remove the request's share, its entries that nothing else needs, and stop Samba with the last one."""
    name = check_name(request.get('name', ''))
    samba.net('delete', '--', name)
    folders = samba.load()
    for folder, names in list(folders.items()):
        if name.casefold() in names:
            names = [other for other in names if other != name.casefold()]
            if not names:
                samba.revoke(folder)
                del folders[folder]
            else:
                folders[folder] = names
    samba.save(folders)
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
        samba.tidy()
        if not samba.shares():
            return
        for name in samba.home_shares():
            print(f'"{name}" shares the home folder, or a folder it is in: stop sharing it', flush=True)
        try:
            samba.start()
        except Refused as error:
            sys.exit(str(error))
    print(f'Samba started: {len(samba.shares())} shared', flush=True)


def clear(samba=None):
    """Takes back every entry this made (for samba_setup.py --undo)."""
    samba = samba or Samba()
    with lock():
        for folder in samba.load():
            samba.revoke(folder)
        samba.save({})


def main(argument):
    if argument == '--start':
        start()
    elif argument == '--clear':
        clear()
    else:
        smb_connect.serve(argument, answer, lambda request: repr(request.get('name')))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
