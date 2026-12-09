#!/usr/bin/python3 -I
"""Change this computer's accounts for XP's User Accounts. Runs as root, through pkexec.

  win4wine-account add NAME FULLNAME       the password on stdin, one line
  win4wine-account delete NAME
  win4wine-account password NAME           the password on stdin, one line
  win4wine-account fullname NAME FULLNAME
  win4wine-account group add|remove sudo|users NAME

Installed as /usr/local/libexec/win4wine-account, a root-owned copy of this file
(session/account_setup.py makes it). It runs only from there, as pkexec's
caller: it refuses to run otherwise, so that no file the user can write ever
runs as root. The caller (PKEXEC_UID) must be in the group sudo.

An account is a Linux user with a uid from 1000 to 59999 and a login shell, or
nologin's. A new one gets nologin's: it is for sharing only. It opens the
shared folders with its password, but cannot log on, at the logon screen (which
leaves it out) or elsewhere: an account of its own has no XP desktop yet.
Every command is run with a list of arguments, never through a shell, and no
password goes on a command line or into a message.

The result is on stdout: "ok", or "error", a Windows error code and what went
wrong, one line each. The exit code is 0 either way (as session/smb-share.c's).
"""
from dataclasses import dataclass
import grp
import os
import pwd
import re
import subprocess
import sys

INSTALLED = '/usr/local/libexec/win4wine-account'
ADMIN_GROUP = 'sudo'
# The groups XP's accounts may be in: Power Users and Users are both "users".
GROUPS = ('sudo', 'users')
FIRST_UID, LAST_UID = 1000, 59999
# The shell of an account for sharing only. LightDM hides it from the logon
# screen (hidden-shells in /etc/lightdm/users.conf).
SHARING_SHELL = '/usr/sbin/nologin'
NAME = re.compile(r'[a-z_][a-z0-9_-]{0,31}')
# The commands, by their absolute paths: pkexec does not give a search path.
USERADD, USERDEL, USERMOD = '/usr/sbin/useradd', '/usr/sbin/userdel', '/usr/sbin/usermod'
CHPASSWD, GPASSWD, SMBPASSWD = '/usr/sbin/chpasswd', '/usr/bin/gpasswd', '/usr/bin/smbpasswd'
# Samba's entry is renamed and removed with pdbedit: smbpasswd cannot rename, and
# its -x refuses once the Linux user is gone.
PDBEDIT = '/usr/bin/pdbedit'
TIMEOUT = 30

# Windows' error codes, and netapi32's (lmerr.h).
ACCESS_DENIED = 5
INVALID_PARAMETER = 87
BUSY = 170
MEMBER_NOT_IN_ALIAS = 1377
MEMBER_IN_ALIAS = 1378
NOT_SUPPORTED = 50
UNEXP_NET_ERR = 59
BAD_USERNAME = 2202
USER_NOT_FOUND = 2221
USER_EXISTS = 2224
PASSWORD_TOO_SHORT = 2245
LAST_ADMIN = 2452


class Refused(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


@dataclass(frozen=True)
class Account:
    name: str
    uid: int
    gid: int
    gecos: str
    shell: str

    @property
    def logs_on(self):
        return self.shell != SHARING_SHELL


class System:
    """The machine: its accounts, and the commands that change them."""

    def __init__(self, run=None, passwd=None, groups=None):
        self.run = run or run_command
        self.passwd_entries = passwd or pwd.getpwall
        self.group_entries = groups or grp.getgrall

    def passwd(self, name):
        """The passwd entry of NAME, whatever its uid, or None."""
        return next((entry for entry in self.passwd_entries() if entry.pw_name == name), None)

    def accounts(self):
        """The Linux users that are accounts (decisions 5 and 12 of the plan)."""
        return [Account(entry.pw_name, entry.pw_uid, entry.pw_gid, entry.pw_gecos, entry.pw_shell)
                for entry in self.passwd_entries()
                if FIRST_UID <= entry.pw_uid <= LAST_UID and entry.pw_shell
                and (entry.pw_shell == SHARING_SHELL or not entry.pw_shell.endswith(('nologin', 'false')))]

    def account(self, name):
        return next((account for account in self.accounts() if account.name == name), None)

    def by_uid(self, uid):
        return next((account for account in self.accounts() if account.uid == uid), None)

    def in_group(self, account, group):
        """Whether ACCOUNT is in GROUP: listed as a member, or its primary group."""
        entry = next((g for g in self.group_entries() if g.gr_name == group), None)
        if entry is None:
            return False
        return account.name in entry.gr_mem or account.gid == entry.gr_gid

    def members(self, group):
        """The accounts in GROUP."""
        return [account for account in self.accounts() if self.in_group(account, group)]

    def is_last_admin(self, account):
        """Whether nobody else could administer the computer without ACCOUNT:
        an administrator who cannot log on does not count."""
        return [a for a in self.members(ADMIN_GROUP) if a.logs_on] == [account]


def run_command(argv, stdin=None):
    return subprocess.run(argv, input=stdin, capture_output=True, text=True, errors='replace', timeout=TIMEOUT,
                          env={'LC_ALL': 'C.UTF-8', 'PATH': '/usr/sbin:/usr/bin:/sbin:/bin'})


def command(system, argv, stdin=None, code=UNEXP_NET_ERR):
    """Run ARGV; its failure is a Refused with CODE and what the command said."""
    try:
        result = system.run(argv, stdin)
    except FileNotFoundError:
        raise Refused(NOT_SUPPORTED, f'{argv[0]} is not installed') from None
    except subprocess.TimeoutExpired:
        raise Refused(UNEXP_NET_ERR, f'{argv[0]} did not end') from None
    if result.returncode:
        message = ' '.join((result.stderr or result.stdout or '').split()) or f'{argv[0]} failed'
        if result.returncode == 8 and argv[0] == USERDEL:
            code = BUSY
        raise Refused(code, message)


def check_name(name):
    if not NAME.fullmatch(name or ''):
        raise Refused(BAD_USERNAME, 'The user name is not valid')
    return name


def check_fullname(fullname):
    if len(fullname) > 256 or any(c in fullname for c in ':,\n\r'):
        raise Refused(INVALID_PARAMETER, 'The full name has a character that is not allowed')
    return fullname


def check_password(password, required=True):
    if '\n' in password or '\r' in password:
        raise Refused(INVALID_PARAMETER, 'The password has a line break')
    if required and not password:
        raise Refused(PASSWORD_TOO_SHORT, 'The password is empty')
    return password


def caller_of(system, uid):
    """The account that asks: it must be in sudo."""
    caller = system.by_uid(uid)
    if caller is None or not system.in_group(caller, ADMIN_GROUP):
        raise Refused(ACCESS_DENIED, 'Only members of sudo may change accounts')
    return caller


def account_of(system, name):
    account = system.account(name)
    if account is None:
        raise Refused(USER_NOT_FOUND, f'There is no account {name}')
    return account


def set_password(system, name, password):
    command(system, [CHPASSWD], f'{name}:{password}\n')
    command(system, [SMBPASSWD, '-a', '-s', name], f'{password}\n{password}\n')


def add(system, name, fullname, password):
    check_name(name)
    check_fullname(fullname)
    check_password(password)
    if system.passwd(name) is not None:
        raise Refused(USER_EXISTS, f'The user {name} already exists')
    command(system, [USERADD, '-m', '-s', SHARING_SHELL, '-G', 'users', '-c', fullname, name])
    try:
        set_password(system, name, password)
    except Refused:
        # Nothing is left half made: the account goes with its folder again.
        system.run([USERDEL, '-r', name], None)
        raise


def delete(system, caller_uid, name):
    check_name(name)
    account = account_of(system, name)
    if account.uid == caller_uid:
        raise Refused(ACCESS_DENIED, 'The account in use cannot be deleted')
    if system.is_last_admin(account):
        raise Refused(LAST_ADMIN, 'The last administrator cannot be removed')
    # The home folder stays (decision 10). Samba's entry goes after the account,
    # so that a busy one keeps its password. Failing here is harmless: no entry.
    command(system, [USERDEL, name])
    system.run([PDBEDIT, '-x', '-u', name], None)


def password(system, name, new):
    check_name(name)
    account_of(system, name)
    check_password(new)
    set_password(system, name, new)


def fullname(system, name, new):
    check_name(name)
    check_fullname(new)
    account_of(system, name)
    command(system, [USERMOD, '-c', new, name])
    # Samba keeps the full name it found when it made the entry. Failing here is
    # harmless: an account without an entry has no copy to change.
    system.run([PDBEDIT, '-r', '-u', name, f'--fullname={new}'], None)


def group(system, action, group_name, name):
    check_name(name)
    if group_name not in GROUPS:
        raise Refused(INVALID_PARAMETER, f'Not a group win4wine manages: {group_name}')
    account = account_of(system, name)
    if action == 'add':
        if system.in_group(account, group_name):
            raise Refused(MEMBER_IN_ALIAS, f'{name} is in {group_name} already')
        command(system, [GPASSWD, '-a', name, group_name])
    elif action == 'remove':
        if not system.in_group(account, group_name):
            raise Refused(MEMBER_NOT_IN_ALIAS, f'{name} is not in {group_name}')
        if group_name == ADMIN_GROUP and system.is_last_admin(account):
            raise Refused(LAST_ADMIN, 'The last administrator cannot be removed')
        command(system, [GPASSWD, '-d', name, group_name])
    else:
        raise Refused(INVALID_PARAMETER, f'Unknown action: {action}')


def operate(system, caller_uid, argv, stdin_text=''):
    """Run the operation in ARGV (without the program's name). Raises Refused."""
    caller_of(system, caller_uid)
    op, args = (argv[0] if argv else ''), argv[1:]
    # A password is the one line on stdin, and nothing may follow it.
    lines = stdin_text.split('\n', 1)
    if len(lines) == 2 and lines[1]:
        raise Refused(INVALID_PARAMETER, 'Only the password goes on stdin')
    line = lines[0]
    if op == 'add' and len(args) == 2:
        return add(system, args[0], args[1], line)
    if op == 'delete' and len(args) == 1:
        return delete(system, caller_uid, args[0])
    if op == 'password' and len(args) == 1:
        return password(system, args[0], line)
    if op == 'fullname' and len(args) == 2:
        return fullname(system, args[0], args[1])
    if op == 'group' and len(args) == 3:
        return group(system, args[0], args[1], args[2])
    raise Refused(INVALID_PARAMETER, 'Not an operation of win4wine-account')


def answer(system, caller_uid, argv, stdin_text=''):
    """The lines the program prints."""
    try:
        operate(system, caller_uid, argv, stdin_text)
        return 'ok\n'
    except Refused as error:
        return f'error\n{error.code}\n{error}\n'
    except Exception as error:  # The caller waits for an answer whatever happens.
        return f'error\n{UNEXP_NET_ERR}\n{type(error).__name__}: {error}\n'


def check_setup():
    """Refuse to run unless this is the installed copy, as root, from pkexec."""
    if os.geteuid() != 0:
        raise SystemExit('win4wine-account runs as root (through pkexec)')
    if os.path.realpath(__file__) != INSTALLED:
        raise SystemExit(f'win4wine-account runs only from {INSTALLED}')
    if 'PKEXEC_UID' not in os.environ:
        raise SystemExit('win4wine-account runs only through pkexec')


def main(argv):
    check_setup()
    stdin_text = sys.stdin.read() if argv and argv[0] in ('add', 'password') else ''
    text = answer(System(), int(os.environ['PKEXEC_UID']), argv, stdin_text)
    sys.stdout.write(text)


if __name__ == '__main__':
    main(sys.argv[1:])
