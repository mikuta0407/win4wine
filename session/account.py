#!/usr/bin/env python3
"""Change the EeePC's accounts for XP's User Accounts, through the root helper.

  account.py REQUEST

LunaticOS's account provider (xp-explorer/helpers/lunaticaccounts.c) runs it
as C:\\xp\\bin\\account.py. REQUEST is a file of "key=value" lines, as
smb_connect.py's, with result=FILE; it is deleted as soon as it is read, since
it may hold a password, which never goes on a command line:

  op=add       name=, fullname=, password=
  op=delete    name=
  op=password  name=, password=
  op=fullname  name=, fullname=
  op=group     action=add|remove, group=sudo|users, name=

The change is made by /usr/local/libexec/win4wine-account (session/account_root.py,
installed by session/account_setup.py), through pkexec, which polkit lets the
session's user run while they are in sudo. The result is written in one piece:

  ok                        or    error
                                  a Windows error code
                                  what went wrong

A name is taken in lower case, as XP's names have no case and Linux's are
lower case: "Anna" typed into XP's wizard is the account anna. It and the full
name are then checked as the helper checks them, so that a bad one is refused
at once, with the same code.
"""
import os
import re
import subprocess
import sys
from pathlib import Path

# smb_connect.py is beside this file, also where "python3 -I" runs it.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import smb_connect  # noqa: E402
from smb_connect import Refused  # noqa: E402

HELPER = '/usr/local/libexec/win4wine-account'
TIMEOUT = 120

# Windows' error codes, as session/account_root.py has them.
ACCESS_DENIED = 5
INVALID_PARAMETER = 87
NOT_SUPPORTED = 50
UNEXP_NET_ERR = 59
BAD_USERNAME = 2202
MEMBER_IN_ALIAS = 1378
MEMBER_NOT_IN_ALIAS = 1377
PASSWORD_TOO_SHORT = 2245

NAME = re.compile(r'[a-z_][a-z0-9_-]{0,31}')
GROUPS = ('sudo', 'users')
# pkexec's own answers: not allowed (126, or 127 with its message on stderr).
PKEXEC_REFUSED, PKEXEC_NOT_FOUND = 126, 127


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
        raise Refused(UNEXP_NET_ERR, 'The account helper did not end') from None
    if result.returncode == PKEXEC_REFUSED:
        raise Refused(ACCESS_DENIED, 'polkit refused (session/account_setup.py)')
    if result.returncode == PKEXEC_NOT_FOUND:
        # pkexec says 127 for a refusal too (no agent, or not allowed), and for a program it cannot find.
        if not os.path.exists(HELPER):
            raise Refused(NOT_SUPPORTED, 'The account helper is not installed (session/account_setup.py)')
        raise Refused(ACCESS_DENIED, 'polkit refused (session/account_setup.py)')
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


def main(path):
    # The log names the account only, never the password.
    smb_connect.serve(path, answer, lambda request: repr(request.get('name')))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
