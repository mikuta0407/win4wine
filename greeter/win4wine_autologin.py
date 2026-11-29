"""The LightDM autologin snippet win4wine manages (H52/H66).

The genuine Users and Passwords applet switches automatic logon by
writing AutoAdminLogon in the prefix; LightDM is the component that
can honour it, through a seat snippet this module owns:

    /etc/lightdm/lightdm.conf.d/96-win4wine-autologin.conf

Ownership is by the marker on the first line. A file at that path
without the marker belongs to the administrator: both writers (the
settings helper and the boot-time reconcile) refuse to overwrite or
remove it. The snippet is also the administrator's authorization.
Its first line records the Linux account and the bound Wine prefix.
"""
from contextlib import contextmanager
import fcntl
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile

SNIPPET = Path('/etc/lightdm/lightdm.conf.d/'
               '96-win4wine-autologin.conf')
MARKER = '# win4wine managed autologin'
SESSION = 'win2k-shell'
SECTION = r'[Software\\Wow6432Node\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon]'
MAX_REGISTRY_BYTES = 64 * 1024 * 1024


class AutologinError(Exception):
    pass


def snippet_path():
    return Path(os.environ.get('WIN4WINE_AUTOLOGIN_SNIPPET', SNIPPET))


@contextmanager
def locked():
    path = snippet_path()
    fd = os.open(path.with_suffix('.lock'), os.O_CREAT | os.O_NOFOLLOW | os.O_RDWR, 0o600)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX)
        yield
    finally:
        os.close(fd)


def render(user, uid, prefix):
    if any(ord(c) < 32 or ord(c) == 127 for c in str(prefix) + user) or any(c.isspace() for c in user):
        raise AutologinError('invalid autologin account or prefix')
    return (f'{MARKER}: account={user} uid={uid} prefix={prefix}\n'
            '[Seat:*]\n'
            f'autologin-user={user}\n'
            f'autologin-session={SESSION}\n'
            'autologin-user-timeout=0\n')


def is_managed(text):
    return text.startswith(MARKER + ': ')


def authorization(text):
    """Read the account and path from a complete, managed snippet."""
    header = text.partition('\n')[0]
    match = re.fullmatch(re.escape(MARKER) + r': account=(\S+) uid=([0-9]+) prefix=(.+)', header)
    if not match:
        return None
    user, uid, prefix = match.groups()
    uid = int(uid)
    return (user, uid, prefix) if text == render(user, uid, prefix) else None


def autologon_in_system_reg(text):
    in_section = False
    for line in text.splitlines():
        if line.startswith('['):
            in_section = line.startswith(SECTION)
        elif in_section and re.fullmatch(r'"AutoAdminLogon"="1"\s*', line):
            return True
    return False


def check_prefix(home, prefix, *, registry=False):
    """Run only with the bound account's privileges."""
    try:
        home, prefix = Path(home).resolve(strict=True), Path(prefix).resolve(strict=True)
        if home not in prefix.parents or not (prefix / 'win2k-shell.json').is_file():
            return False
        if not registry:
            return True
        fd = os.open(prefix / 'system.reg', os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW)
        with os.fdopen(fd, 'rb') as stream:
            info = os.fstat(stream.fileno())
            if not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid() or info.st_size > MAX_REGISTRY_BYTES:
                return False
            data = stream.read(MAX_REGISTRY_BYTES + 1)
        return len(data) <= MAX_REGISTRY_BYTES and autologon_in_system_reg(data.decode(errors='replace'))
    except (OSError, RuntimeError, ValueError):
        return False


def check_account_prefix(account, prefix, *, registry=False):
    path = Path(prefix)
    # Reject traversal and line breaks before constructing either a command or a snippet.
    if not path.is_absolute() or '..' in path.parts or Path(account.pw_dir) not in path.parents:
        return False
    if os.geteuid() != 0:
        return check_prefix(account.pw_dir, prefix, registry=registry)
    action = 'registry' if registry else 'prefix'
    try:
        result = subprocess.run([sys.executable, '-I', str(Path(__file__).resolve()),
                                 action, account.pw_dir, prefix],
                                user=account.pw_uid, group=account.pw_gid, extra_groups=(),
                                cwd='/', env={}, stdin=subprocess.DEVNULL,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=3)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return result.returncode == 0


def current():
    """The snippet's text, or None when absent."""
    path = snippet_path()
    if path.is_symlink():
        raise AutologinError(f'{path} is a symbolic link')
    try:
        return path.read_text(errors='replace')
    except FileNotFoundError:
        return None


def apply(content):
    """Make the snippet exactly `content` (a string), or remove it
    (None). Refuses to touch a file that is not ours. Idempotent."""
    path = snippet_path()
    existing = current()
    if existing is not None and not is_managed(existing):
        raise AutologinError(
            f'{path} exists and is not win4wine-managed; '
            'leaving it alone')
    if content is None:
        if existing is not None:
            path.unlink()
        return
    if existing == content:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=path.parent,
                               prefix=path.name + '.')
    try:
        with os.fdopen(fd, 'w') as f:
            f.write(content)
        os.chmod(tmp, 0o644)
        os.replace(tmp, path)
    except BaseException:
        try:
            os.unlink(tmp)
        except OSError:
            pass
        raise


if __name__ == '__main__':
    action, home, prefix = sys.argv[1:]
    sys.exit(not check_prefix(home, prefix, registry=action == 'registry'))
