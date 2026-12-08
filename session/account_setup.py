#!/usr/bin/env python3
"""Let XP's User Accounts change this computer's accounts, and XP's Network
Connections' Repair clear an interface's neighbour cache. Run as root.

  sudo account_setup.py --user USER           apply it (scripts/setup.sh runs it)
  sudo account_setup.py --user USER --check   exit 1 when it needs applying
  sudo account_setup.py --undo                take it back

USER is who logs on to the XP shell. It installs two files:

- /usr/local/libexec/win4wine-account: a copy of session/account_root.py, owned
  by root, mode 0755. It is the only program polkit runs as root for accounts,
  and it runs only from there.
- /usr/share/polkit-1/actions/org.win4wine.account.policy: the action, which
  pkexec may run only as that copy (`exec.path`), only in the active local
  session, and only after an administrator's password, which the session's
  permission prompt asks for (session/polkit-agent.c). That password then
  holds for a few minutes for the same parent process (auth_admin_keep,
  session/account.py's keeper).

And the same for the Repair (session/network_root.py, session/settings.py
neigh-flush): /usr/local/libexec/win4wine-network and
/usr/share/polkit-1/actions/org.win4wine.network.policy.

An earlier version also wrote
/etc/polkit-1/rules.d/50-win4wine-accounts.rules, which let USER change
accounts without a password: applying removes it, and so does --undo. USER is
still taken, as scripts/setup.sh gives it, and changes nothing.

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
ACTION = 'usr/share/polkit-1/actions/org.win4wine.account.policy'
# An earlier version's rule, which let the changes through without a password.
OLD_RULE = 'etc/polkit-1/rules.d/50-win4wine-accounts.rules'
SOURCE = Path(__file__).resolve().with_name('account_root.py')
NETWORK_HELPER = 'usr/local/libexec/win4wine-network'
NETWORK_ACTION = 'usr/share/polkit-1/actions/org.win4wine.network.policy'
NETWORK_SOURCE = Path(__file__).resolve().with_name('network_root.py')

ACTION_TEXT = '''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE policyconfig PUBLIC "-//freedesktop//DTD PolicyKit Policy Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/PolicyKit/1/policyconfig.dtd">
<policyconfig>
  <action id="org.win4wine.account">
    <description>Change user accounts from XP's User Accounts</description>
    <description xml:lang="ja">XP の [ユーザー アカウント] からユーザー アカウントを変更します</description>
    <message>Authentication is required to change user accounts</message>
    <message xml:lang="ja">ユーザー アカウントを変更するには認証が必要です</message>
    <defaults>
      <allow_any>no</allow_any>
      <allow_inactive>no</allow_inactive>
      <allow_active>auth_admin_keep</allow_active>
    </defaults>
    <annotate key="org.freedesktop.policykit.exec.path">/usr/local/libexec/win4wine-account</annotate>
  </action>
</policyconfig>
'''

NETWORK_ACTION_TEXT = '''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE policyconfig PUBLIC "-//freedesktop//DTD PolicyKit Policy Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/PolicyKit/1/policyconfig.dtd">
<policyconfig>
  <action id="org.win4wine.network">
    <description>Repair a network connection from XP's Network Connections</description>
    <description xml:lang="ja">XP の [ネットワーク接続] からネットワーク接続を修復します</description>
    <message>Authentication is required to repair a network connection</message>
    <message xml:lang="ja">ネットワーク接続を修復するには認証が必要です</message>
    <defaults>
      <allow_any>no</allow_any>
      <allow_inactive>no</allow_inactive>
      <allow_active>auth_admin_keep</allow_active>
    </defaults>
    <annotate key="org.freedesktop.policykit.exec.path">/usr/local/libexec/win4wine-network</annotate>
  </action>
</policyconfig>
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
    def __init__(self, root='/', source=SOURCE, network_source=NETWORK_SOURCE):
        self.root = Path(root)
        self.source = source
        self.network_source = network_source

    def path(self, name):
        return self.root / name


def write(path, text, mode=0o644):
    """TEXT into PATH in one piece, with MODE."""
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f'.{path.name}.new')
    temporary.write_text(text, encoding='utf-8')
    temporary.chmod(mode)
    temporary.replace(path)


def wanted(files):
    """Each file's path and the text it must hold."""
    return [(files.path(HELPER), files.source.read_text(), 0o755),
            (files.path(ACTION), ACTION_TEXT, 0o644),
            (files.path(NETWORK_HELPER), files.network_source.read_text(), 0o755),
            (files.path(NETWORK_ACTION), NETWORK_ACTION_TEXT, 0o644)]


def old_rule(files):
    """Whether the earlier version's rule is there, or may be: only root can look."""
    try:
        files.path(OLD_RULE).lstat()
    except FileNotFoundError:
        return False
    except OSError:
        return True
    return True


def needed(files):
    if old_rule(files):
        return True
    for path, text, _ in wanted(files):
        try:
            if path.read_text(encoding='utf-8') != text:
                return True
        except OSError:
            return True
    return False


def apply(files):
    """Remove the old rule and write the files that differ; whether it changed
    anything."""
    changed = old_rule(files)
    files.path(OLD_RULE).unlink(missing_ok=True)
    for path, text, mode in wanted(files):
        try:
            if path.read_text(encoding='utf-8') == text:
                continue
        except OSError:
            pass
        write(path, text, mode)
        changed = True
    return changed


def undo(files):
    for name in (HELPER, ACTION, NETWORK_HELPER, NETWORK_ACTION, OLD_RULE):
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
        print('Accounts: win4wine-account, win4wine-network and their polkit actions removed')
        return
    if not args.user:
        parser.error('--user is needed')
    check_user(args.user)
    if args.check:
        sys.exit(1 if needed(files) else 0)
    if args.root == '/' and os.geteuid():
        raise SystemExit('Run this as root')
    if not apply(files):
        print('Accounts: set up already')
        return
    # polkit reads its rules and actions again on its own: nothing to restart.
    print("Accounts: XP's User Accounts changes accounts, and Network Connections repairs a connection, "
          "after an administrator's password")


if __name__ == '__main__':
    main()
