#!/usr/bin/env python3
"""Let XP's User Accounts change the EeePC's accounts. Run as root.

  sudo account_setup.py --user USER           apply it (scripts/setup.sh runs it)
  sudo account_setup.py --user USER --check   exit 1 when it needs applying
  sudo account_setup.py --undo                take it back

USER is who logs on to the XP shell. It changes three files:

- /usr/local/libexec/win4wine-account: a copy of session/account_root.py, owned
  by root, mode 0755. It is the only program polkit runs as root for accounts,
  and it runs only from there.
- /usr/share/polkit-1/actions/org.lunaticos.account.policy: the action, which
  pkexec may run only as that copy (`exec.path`), and only after an
  administrator's password when the user is not one already; that password
  then holds for a few minutes for the same parent process (auth_admin_keep,
  session/account.py's keeper).
- /etc/polkit-1/rules.d/50-lunaticos-accounts.rules: USER, in the active local
  session and in the group sudo, may run it without asking again.

Nothing else changes. Accounts are then changed through
session/account.py, which the XP shell's netplwiz calls.
"""
import argparse
import os
from pathlib import Path
import pwd
import re
import sys

HELPER = 'usr/local/libexec/win4wine-account'
ACTION = 'usr/share/polkit-1/actions/org.lunaticos.account.policy'
RULE = 'etc/polkit-1/rules.d/50-lunaticos-accounts.rules'
SOURCE = Path(__file__).resolve().with_name('account_root.py')

ACTION_TEXT = '''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE policyconfig PUBLIC "-//freedesktop//DTD PolicyKit Policy Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/PolicyKit/1/policyconfig.dtd">
<policyconfig>
  <action id="org.lunaticos.account">
    <description>Change user accounts from XP's User Accounts</description>
    <message>Authentication is required to change user accounts</message>
    <defaults>
      <allow_any>no</allow_any>
      <allow_inactive>no</allow_inactive>
      <allow_active>auth_admin_keep</allow_active>
    </defaults>
    <annotate key="org.freedesktop.policykit.exec.path">/usr/local/libexec/win4wine-account</annotate>
  </action>
</policyconfig>
'''


def rule(user):
    return f'''// LunaticOS (session/account_setup.py): XP's User Accounts changes accounts
// through win4wine-account, for the user who logs on to the XP shell, while
// that user is in sudo.
polkit.addRule(function(action, subject) {{
    if (action.id == "org.lunaticos.account" &&
        subject.user == "{user}" && subject.local && subject.active &&
        subject.isInGroup("sudo")) {{
        return polkit.Result.YES;
    }}
}});
'''


def check_user(name):
    """NAME, the user who logs on: one that exists and is not root."""
    if not re.fullmatch(r'[a-z_][a-z0-9_-]*', name):
        raise SystemExit(f'Not a user name: {name!r}')
    try:
        if pwd.getpwnam(name).pw_uid == 0:
            raise SystemExit('The XP shell user must not be root')
    except KeyError:
        raise SystemExit(f'No user {name}') from None
    return name


class Files:
    def __init__(self, root='/', source=SOURCE):
        self.root = Path(root)
        self.source = source

    def path(self, name):
        return self.root / name


def write(path, text, mode=0o644):
    """TEXT into PATH in one piece, with MODE."""
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f'.{path.name}.new')
    temporary.write_text(text)
    temporary.chmod(mode)
    temporary.replace(path)


def wanted(files, user):
    """Each file's path and the text it must hold."""
    return [(files.path(HELPER), files.source.read_text(), 0o755),
            (files.path(ACTION), ACTION_TEXT, 0o644),
            (files.path(RULE), rule(user), 0o644)]


def needed(files, user):
    for path, text, _ in wanted(files, user):
        try:
            if path.read_text() != text:
                return True
        except OSError:
            return True
    return False


def apply(files, user):
    """Write the files that differ; whether any did."""
    changed = False
    for path, text, mode in wanted(files, user):
        try:
            if path.read_text() == text:
                continue
        except OSError:
            pass
        write(path, text, mode)
        changed = True
    return changed


def undo(files):
    for name in (HELPER, ACTION, RULE):
        files.path(name).unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    action = parser.add_mutually_exclusive_group()
    action.add_argument('--check', action='store_true')
    action.add_argument('--undo', action='store_true')
    parser.add_argument('--user', help='who logs on to the XP shell')
    parser.add_argument('--root', default='/', help=argparse.SUPPRESS)
    args = parser.parse_args()
    files = Files(args.root)
    if args.undo:
        undo(files)
        print('Accounts: win4wine-account, its polkit action and rule removed')
        return
    if not args.user:
        parser.error('--user is needed')
    user = check_user(args.user)
    if args.check:
        sys.exit(1 if needed(files, user) else 0)
    if args.root == '/' and os.geteuid():
        raise SystemExit('Run this as root')
    if not apply(files, user):
        print('Accounts: set up already')
        return
    # polkit reads its rules and actions again on its own: nothing to restart.
    print(f"Accounts: XP's User Accounts changes accounts for {user}, while in sudo")


if __name__ == '__main__':
    main()
