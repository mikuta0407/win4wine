#!/usr/bin/env python3
"""Mount and unmount SMB shares with gvfs, for XP's network drives.

  smb_connect.py REQUEST

LunaticOS's network provider (xp-explorer/helpers/lunaticnp.c) runs it as
C:\\xp\\bin\\smb_connect.py. REQUEST is a file it wrote into the user's runtime
directory, of UTF-8 lines "key=value"; it is deleted as soon as it is read,
since it may hold a password, which so never is on a command line:

  op=mount or op=unmount
  result=FILE            where the answer goes
  server=, share=        of \\\\server\\share
  user=, domain=         to connect as; without them, as a guest
  password=              without it, only the keyring's passwords are tried
  save=1                 keep the password in the keyring ("Reconnect at logon")
  force=1                unmount although files are open

Unmounting is refused while a program has a file open on the share, unless
forced: gvfs unmounts all the same, and XP asks first.

A mounted share is linked as $WINEPREFIX/dosdevices/unc/SERVER/SHARE, where
Wine resolves \\\\SERVER\\SHARE. The result is written in one piece, either

  ok                        or    error
  unc/SERVER/SHARE (mount)        a Windows error code
                                  what went wrong
"""
import contextlib
import errno
import fcntl
import os
from pathlib import Path
import re
import socket
import stat
import sys
import tempfile
import time
import urllib.parse

# Only the mounts themselves are of interest: without this the first call
# starts gvfs's monitors for phones, cameras and online accounts (50 MB).
os.environ.setdefault('GIO_USE_VOLUME_MONITOR', 'unix')

# Windows' error codes.
ACCESS_DENIED = 5
BAD_NETPATH = 53
UNEXP_NET_ERR = 59
BAD_NET_NAME = 67
INVALID_PARAMETER = 87
NO_NETWORK = 1222
SESSION_CREDENTIAL_CONFLICT = 1219
LOGON_FAILURE = 1326
NOT_CONNECTED = 2250
OPEN_FILES = 2401

# Within the minute and a half lunaticnp.dll waits.
MOUNT_SECONDS = 60
UNMOUNT_SECONDS = 30
LIST_SECONDS = 30
# What lunaticnp.dll reads of a list of shares.
MAX_SHARES = 200
COMMENT_CHARS = 80
# Who asks for a server's shares without a user name. Browsing has no anonymous
# logon in gvfs, and takes no empty password: a server that lets guests in
# (Samba's "map to guest = Bad User", Windows' Guest account) takes a name it
# does not know for a guest.
GUEST = 'lunaticos-guest'
# How long a share just mounted may take to answer: gvfsd-fuse gives I/O errors
# for some 2 s after the same share was unmounted.
SETTLE_SECONDS = 5

# What the server says of a name that is not on the share, or not to be seen:
# an answer all the same.
ANSWERS = (errno.ENOENT, errno.EACCES, errno.EPERM)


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


def check_name(name):
    """NAME, a server or a share: one component of a path."""
    if not name or name in ('.', '..') or re.search(r'[\x00-\x1f\\/:*?"<>|]', name):
        raise Refused(BAD_NET_NAME, f'Not a name of a server or share: {name!r}')
    return name


def existing(folder, name):
    """The entry of FOLDER that is NAME in any case, as Windows reads names, or NAME."""
    try:
        entries = os.listdir(folder)
    except FileNotFoundError:
        return name
    if name in entries:
        return name
    return next((entry for entry in sorted(entries) if entry.casefold() == name.casefold()), name)


def unc_names(prefix, server, share):
    """(link path, "unc/SERVER/SHARE") of \\\\server\\share in PREFIX, in the
    spelling of what is there already."""
    unc = Path(prefix) / 'dosdevices/unc'
    server = existing(unc, server)
    share = existing(unc / server, share)
    return unc / server / share, f'unc/{server}/{share}'


def link_login(target, key='user'):
    """The "user" or "domain" a gvfs mount's folder name holds ('' without one,
    as for a guest)."""
    found = re.search(rf'smb-share:(?:[^/]*,)?{key}=([^,/]*)', target)
    return urllib.parse.unquote(found[1]) if found else ''


def open_files(path, proc='/proc'):
    """Whether a process of the user's has a file below PATH open. Folders do
    not count: Explorer holds the ones its windows show."""
    prefix = path.rstrip('/') + '/'
    for process in os.listdir(proc):
        if not process.isdigit():
            continue
        folder = f'{proc}/{process}/fd'
        try:
            descriptors = os.listdir(folder)
        except OSError:
            continue  # another user's, or gone
        for fd in descriptors:
            try:
                if os.readlink(f'{folder}/{fd}').startswith(prefix) and \
                        stat.S_ISREG(os.stat(f'{folder}/{fd}').st_mode):
                    return True
            except OSError:
                continue  # closed meanwhile
    return False


def resolve(server, lookup=socket.getaddrinfo):
    """The name to connect to SERVER by: itself, or its mDNS name (SERVER.local,
    as Linux and macOS computers answer to) where only that is known. Names
    that neither finds are left to Samba, which also asks by NetBIOS."""
    names = [server] if '.' in server else [server, f'{server}.local']
    for name in names:
        try:
            lookup(name, 445, type=socket.SOCK_STREAM)
        except (OSError, UnicodeError):
            continue
        return name
    return server


def smb_uri(host, share, user='', domain=''):
    quote = lambda text: urllib.parse.quote(text, safe='')
    login = ''
    if user:
        login = (quote(domain) + ';' if domain else '') + quote(user) + '@'
    return f'smb://{login}{quote(host)}/{quote(share)}'


# GIO's error codes by name (Gio.IOErrorEnum), so that the tests need no GIO.
GIO_ERRORS = {
    'permission-denied': ACCESS_DENIED,
    'host-not-found': BAD_NETPATH,
    'host-unreachable': BAD_NETPATH,
    'network-unreachable': BAD_NETPATH,
    'connection-refused': BAD_NETPATH,
    'timed-out': BAD_NETPATH,
    'cancelled': BAD_NETPATH,
    'not-connected': BAD_NETPATH,
    'not-found': BAD_NET_NAME,
    'busy': OPEN_FILES,
    # GIO without gvfs: no session bus, or gvfs-backends is not installed.
    'not-supported': NO_NETWORK,
}


def error_code(name, message, asked):
    """The Windows error of a failed mount: GIO's error NAME and MESSAGE, and
    whether the server had ASKED for a password."""
    if name == 'failed-handled' and asked:
        return LOGON_FAILURE
    if name in GIO_ERRORS:
        return GIO_ERRORS[name]
    # What gvfsd-smb only says in words: errno's texts, in the session's
    # language. In another than English they fall through to the last line.
    for text, code in (('Connection refused', BAD_NETPATH), ('No route to host', BAD_NETPATH),
                       # A name nothing resolves.
                       ('Invalid argument', BAD_NETPATH),
                       ('timed out', BAD_NETPATH), ('Network is unreachable', BAD_NETPATH),
                       ('Host is down', BAD_NETPATH), ('No such file or directory', BAD_NET_NAME),
                       ('Permission denied', ACCESS_DENIED)):
        if text in message:
            return code
    return LOGON_FAILURE if asked else BAD_NETPATH


def wait_for_answer(path, stat=os.stat, clock=time.monotonic, sleep=time.sleep):
    """Wait until the share mounted at PATH answers. One whose server has gone
    stays mounted ("already mounted"), and is not one to link."""
    start = clock()
    while True:
        try:
            # The folder itself may be answered without the server: ask for a
            # file, first, so that a dead share costs one timeout.
            try:
                stat(os.path.join(path, '.lunaticos-probe'))
            except OSError as error:
                if error.errno not in ANSWERS:
                    raise
            stat(path)
            return
        except OSError as error:
            if clock() - start >= SETTLE_SECONDS:
                raise Refused(BAD_NETPATH, f'The share does not answer: {error.strerror}') from None
        sleep(0.25)


class Gvfs:
    """gvfs through GIO, one operation at a time in a main loop of its own."""

    def __init__(self):
        try:
            import gi
            gi.require_version('Gio', '2.0')
            from gi.repository import Gio, GLib
        except (ImportError, ValueError):
            raise Refused(NO_NETWORK, 'GIO for Python is not installed (python3-gi).') from None
        self.Gio, self.GLib = Gio, GLib

    def run(self, start, finish, seconds):
        """Start an asynchronous operation with START(cancellable, callback) and
        wait for it, then FINISH it."""
        loop = self.GLib.MainLoop()
        cancellable = self.Gio.Cancellable()
        outcome = []

        def done(source, result, *_):
            try:
                outcome.append((finish(source, result), None))
            except self.GLib.Error as error:
                outcome.append((None, error))
            loop.quit()

        def expire():
            cancellable.cancel()
            return False

        timer = self.GLib.timeout_add_seconds(seconds, expire)
        start(cancellable, done)
        loop.run()
        if not cancellable.is_cancelled():
            self.GLib.source_remove(timer)
        value, error = outcome[0]
        if error:
            raise error
        return value

    def name(self, error):
        """'connection-refused' and the like, of a GLib.Error."""
        if not error.matches(self.Gio.io_error_quark(), error.code):
            return ''
        return self.Gio.IOErrorEnum(error.code).value_nick

    def attach(self, uri, user, domain, password, save, guest=False):
        """Mount what URI is on, unless it is mounted already; its Gio.File.
        SAVE is how long to keep a password: 'never', 'session' or 'ever'.
        With GUEST, a server that asks who is there, and takes no anonymous
        logon, is told GUEST."""
        Gio = self.Gio
        asked = []
        operation = Gio.MountOperation()

        def ask(operation, message, default_user, default_domain, flags):
            asked.append(message)
            reply = Gio.MountOperationResult.ABORTED
            # Asked again, what was given is wrong.
            if len(asked) == 1:
                if user and password is not None:
                    operation.set_username(user)
                    operation.set_domain(domain or default_domain)
                    operation.set_password(password)
                    operation.set_password_save({'never': Gio.PasswordSave.NEVER,
                                                 'session': Gio.PasswordSave.FOR_SESSION,
                                                 'ever': Gio.PasswordSave.PERMANENTLY}[save])
                    reply = Gio.MountOperationResult.HANDLED
                elif not user and password is None and flags & Gio.AskPasswordFlags.ANONYMOUS_SUPPORTED:
                    operation.set_anonymous(True)
                    reply = Gio.MountOperationResult.HANDLED
                elif not user and password is None and guest:
                    operation.set_username(GUEST)
                    operation.set_domain(default_domain)
                    operation.set_password(GUEST)
                    operation.set_password_save(Gio.PasswordSave.NEVER)
                    reply = Gio.MountOperationResult.HANDLED
            operation.reply(reply)

        operation.connect('ask-password', ask)
        file = Gio.File.new_for_uri(uri)
        try:
            self.run(lambda cancel, done: file.mount_enclosing_volume(Gio.MountMountFlags.NONE, operation, cancel, done),
                     lambda source, result: source.mount_enclosing_volume_finish(result), MOUNT_SECONDS)
        except self.GLib.Error as error:
            if self.name(error) != 'already-mounted':
                raise Refused(error_code(self.name(error), error.message, bool(asked)), error.message) from None
        return file

    def mount(self, uri, user, domain, password, save):
        """The local path of the share at URI, mounted now or already."""
        file = self.attach(uri, user, domain, password, 'ever' if save else 'never')
        try:
            path = file.find_enclosing_mount(None).get_root().get_path()
        except self.GLib.Error as error:
            raise Refused(UNEXP_NET_ERR, error.message) from None
        if not path:
            raise Refused(NO_NETWORK, 'The share has no local path: is gvfs-fuse installed?')
        wait_for_answer(path)
        return path

    def list(self, uri, user, domain, password, save):
        """[(name, comment)] of the shares of the server at URI. A password
        given is kept for the session, so that opening a share asks for none."""
        file = self.attach(uri, user, domain, password, 'ever' if save else 'session', guest=True)
        flags = self.Gio.FileQueryInfoFlags.NONE
        found = []
        try:
            children = self.run(
                lambda cancel, done: file.enumerate_children_async('standard::display-name,smb::comment', flags,
                                                                   self.GLib.PRIORITY_DEFAULT, cancel, done),
                lambda source, result: source.enumerate_children_finish(result), LIST_SECONDS)
            while True:
                some = self.run(
                    lambda cancel, done: children.next_files_async(100, self.GLib.PRIORITY_DEFAULT, cancel, done),
                    lambda source, result: source.next_files_finish(result), LIST_SECONDS)
                if not some:
                    return found
                found += [(info.get_display_name(), info.get_attribute_string('smb::comment') or '') for info in some]
        except self.GLib.Error as error:
            raise Refused(error_code(self.name(error), error.message, False), error.message) from None

    def unmount(self, path, force):
        """Unmount the gvfs mount of the local PATH, if there still is one."""
        Gio = self.Gio
        try:
            mount = Gio.File.new_for_path(path).find_enclosing_mount(None)
        except self.GLib.Error:
            return
        operation = Gio.MountOperation()
        # gvfs asks about the programs that keep it busy: leave it mounted.
        operation.connect('show-processes', lambda o, *_: o.reply(Gio.MountOperationResult.ABORTED))
        flags = Gio.MountUnmountFlags.FORCE if force else Gio.MountUnmountFlags.NONE
        try:
            self.run(lambda cancel, done: mount.unmount_with_operation(flags, operation, cancel, done),
                     lambda source, result: source.unmount_with_operation_finish(result), UNMOUNT_SECONDS)
        except self.GLib.Error as error:
            name = self.name(error)
            if name == 'not-mounted':
                return
            code = OPEN_FILES if name in ('busy', 'failed-handled') else UNEXP_NET_ERR
            raise Refused(code, error.message) from None


def replace_link(link, target):
    link.parent.mkdir(parents=True, exist_ok=True)
    temporary = link.with_name(f'.{link.name}.new')
    temporary.unlink(missing_ok=True)
    temporary.symlink_to(target)
    temporary.replace(link)


def mount(request, prefix, gvfs):
    """Mount the request's share and link it; "unc/SERVER/SHARE"."""
    server, share = check_name(request.get('server', '')), check_name(request.get('share', ''))
    user = request.get('user', '')
    link, relative = unc_names(prefix, server, share)
    # One user per share: the link is the same for all of them.
    if link.is_symlink() and link.exists() and user and \
            link_login(os.readlink(link)).casefold() != user.casefold():
        raise Refused(SESSION_CREDENTIAL_CONFLICT,
                      f'\\\\{server}\\{share} is connected with another user name.')
    uri = smb_uri(resolve(server), share, user, request.get('domain', ''))
    path = gvfs().mount(uri, user, request.get('domain', ''), request.get('password'), request.get('save') == '1')
    replace_link(link, path)
    return relative


def share_lines(shares):
    """The result's lines "name<TAB>comment" of [(name, comment)], without what
    cannot be a share's name or is hidden ("$" at the end)."""
    lines = []
    for name, comment in sorted(shares, key=lambda share: share[0].casefold()):
        try:
            check_name(name)
        except Refused:
            continue
        if name.endswith('$'):
            continue
        comment = ' '.join(''.join(c for c in comment if c.isprintable() or c.isspace()).split())
        lines.append(f'{name}\t{comment[:COMMENT_CHARS]}')
    return '\n'.join(lines[:MAX_SHARES])


def browse(request, prefix, gvfs):
    """The shares of the request's server, as share_lines gives them."""
    server = check_name(request.get('server', ''))
    # The user is not part of the address: the next listing, asked for without
    # one, then finds this mount of the server.
    uri = smb_uri(resolve(server), '')
    return share_lines(gvfs().list(uri, request.get('user', ''), request.get('domain', ''), request.get('password'),
                                   request.get('save') == '1'))


def unmount(request, prefix, gvfs):
    """Unmount the request's share and remove its link."""
    server, share = check_name(request.get('server', '')), check_name(request.get('share', ''))
    link, _ = unc_names(prefix, server, share)
    if not link.is_symlink():
        raise Refused(NOT_CONNECTED, f'\\\\{server}\\{share} is not connected.')
    force = request.get('force') == '1'
    target = os.readlink(link)
    if not force and open_files(target):
        raise Refused(OPEN_FILES, f'Files are open on \\\\{server}\\{share}.')
    try:
        gvfs().unmount(target, force)
    except Refused:
        if not force:
            raise
    link.unlink(missing_ok=True)
    try:
        link.parent.rmdir()
    except OSError:
        pass  # other shares of the server


@contextlib.contextmanager
def lock():
    """One at a time: two connections to one share, or one and the watch over
    them (netdrive_watch.py), must not race on its link."""
    runtime = os.environ.get('XDG_RUNTIME_DIR') or tempfile.gettempdir()
    with open(os.path.join(runtime, f'win4wine-smb-{os.getuid()}.lock'), 'w') as file:
        fcntl.flock(file, fcntl.LOCK_EX)
        yield


def answer(request, prefix, gvfs=Gvfs):
    """The text of the result file."""
    try:
        operation = {'mount': mount, 'unmount': unmount, 'list': browse}.get(request.get('op'))
        if not operation:
            raise Refused(INVALID_PARAMETER, f'Unknown request: {request.get("op")!r}')
        if not prefix:
            raise Refused(INVALID_PARAMETER, 'WINEPREFIX is not set.')
        # A listing touches no link: a server slow to answer holds up no drive.
        with contextlib.nullcontext() if operation is browse else lock():
            reply = operation(request, prefix, gvfs)
        return f'ok\n{reply or ""}\n'
    except Refused as error:
        return f'error\n{error.code}\n{error}\n'
    except Exception as error:  # The caller waits for a result whatever happens.
        return f'error\n{UNEXP_NET_ERR}\n{type(error).__name__}: {error}\n'


def serve(path, answer, subject):
    """Read the request in the file PATH, which goes at once, and write what
    ANSWER makes of it into the file it names (smb_share.py's too). SUBJECT is
    what the log line says it was about; never the password."""
    with open(path, 'rb') as f:
        data = f.read()
    os.unlink(path)
    request = parse_request(data.decode('utf-8', 'replace'))
    text = answer(request)
    print('{} {}: {}'.format(request.get('op'), subject(request), ' '.join(text.split())[:200]), file=sys.stderr)
    result = request.get('result')
    if result:
        temporary = result + '.new'
        with open(temporary, 'wb') as f:
            f.write(text.encode('utf-8', 'surrogateescape'))
        os.replace(temporary, result)


def main(path):
    serve(path, lambda request: answer(request, os.environ.get('WINEPREFIX')),
          lambda request: '\\\\{}{}'.format(request.get('server'),
                                           '\\' + request['share'] if 'share' in request else ''))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
