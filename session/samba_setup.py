#!/usr/bin/env python3
"""Set Samba up for XP's folder sharing. Run as root.

  sudo samba_setup.py --user USER           apply it (scripts/setup.sh runs it)
  sudo samba_setup.py --user USER --check   exit 1 when it needs applying
  sudo samba_setup.py --undo                take it back

USER is who logs on to the XP shell. It changes:

- /etc/samba/smb.conf: Debian's [homes], [printers] and [print$] are switched
  off, their lines commented and marked, and a marked block at the end of
  [global] lets guests in and has every visitor, a guest or one who logs on with
  a password, act as the account lunatic-net ("force user"), as XP's Simple File
  Sharing treats every visitor alike. Visitors act as their own account, not as
  USER, so that "private" holds on the network: a folder that is private to USER
  is closed to the visitors too (plans/acl-overhaul.md, decision 1). Only folders
  shared from XP (usershares) are then reachable, read-only unless "Allow network
  users to change my files" was ticked, and only through the folders above them
  that session/smb_share.py lets lunatic-net pass. Files and folders whose names
  start with a dot are out of visitors' reach ("veto files"): keys, passwords and
  settings are in them. Visitors cannot set extended attributes ("ea support = no"),
  so none can store an access list for Wine (user.wine.dacl); DOS attributes still
  work. The guest account stays Debian's: were
  it lunatic-net, Samba would take its files for the guest's, and nobody could
  overwrite them. The file as it was before the first change is kept as
  smb.conf.lunaticos-orig.
- The account lunatic-net, when it does not exist: a system account with its own
  group, no home folder and no login shell. It has only its own group, and the
  script stops, changing nothing, when it has any other.
- /etc/polkit-1/rules.d/50-lunaticos-samba.rules: USER, in the active local
  session, may start and stop smbd and nmbd, and nothing else.
- smbd and nmbd no longer start at boot: the session runs them while something
  is shared (session/smb_share.py).

The user also has to be in the group sambashare, which setup.sh sees to.
"""
import argparse
import os
from pathlib import Path
import pwd
import re
import shutil
import subprocess
import sys
import tempfile

BEGIN = '# LunaticOS: begin (session/samba_setup.py)'
# The account visitors act as (session/smb_share.py uses it too).
VISITOR = 'lunatic-net'
END = '# LunaticOS: end'
OFF = '#lunaticos# '
SECTIONS_OFF = ('homes', 'printers', 'print$')
SERVICES = ('smbd.service', 'nmbd.service')


def settings(user):
    """The block for [global]."""
    return [BEGIN,
            f'    force user = {VISITOR}',
            # A file a visitor makes belongs to the owner of the folder it is in, so the user can change and delete it.
            '    inherit owner = unix only',
            '    create mask = 0666',
            '    directory mask = 0777',
            # Only what visitors can read is listed: what they cannot read stays hidden.
            '    hide unreadable = yes',
            '    wide links = no',
            # Visitors cannot store extended attributes, so none can store an access list for Wine (user.wine.dacl,
            # task 18 of plans/acl-overhaul.md). DOS attributes such as Hidden still work without them.
            '    ea support = no',
            '    map to guest = bad user',
            '    usershare allow guests = yes',
            '    usershare max shares = 100',
            '    veto files = /.*/',
            '    load printers = no',
            '    disable spoolss = yes',
            END]


def restore(text):
    """smb.conf's TEXT without the changes made here."""
    lines, inside = [], False
    for line in text.split('\n'):
        if line == BEGIN:
            inside = True
        elif inside:
            inside = line != END
        else:
            lines.append(line.removeprefix(OFF))
    return '\n'.join(lines)


def configure(text, user):
    """smb.conf's TEXT with the changes for USER, whatever it had of them."""
    out, section, placed = [], None, False
    for line in restore(text).split('\n'):
        header = re.match(r'\s*\[([^]]*)\]', line)
        if header:
            if section == 'global':
                out += settings(user)
                placed = True
            section = header[1].strip().lower()
        if section in SECTIONS_OFF and line.strip():
            line = OFF + line
        out.append(line)
    if not placed:
        # [global] ends with the file, or there is none: after what is there.
        end = len(out) - 1 if out and not out[-1] else len(out)
        out[end:end] = ([] if section == 'global' else ['[global]']) + settings(user)
    return '\n'.join(out)


def polkit_rule(user):
    units = ' || '.join(f'action.lookup("unit") == "{unit}"' for unit in SERVICES)
    return f'''// LunaticOS (session/samba_setup.py): XP's folder sharing starts Samba while
// something is shared, and stops it after.
polkit.addRule(function(action, subject) {{
    if (action.id == "org.freedesktop.systemd1.manage-units" &&
        ({units}) &&
        (action.lookup("verb") == "start" || action.lookup("verb") == "stop") &&
        subject.user == "{user}" && subject.local && subject.active) {{
        return polkit.Result.YES;
    }}
}});
'''


def check_user(name):
    """NAME, a user who may be Samba's guest: one that exists and is not root."""
    if not re.fullmatch(r'[a-z_][a-z0-9_-]*', name):
        raise SystemExit(f'Not a user name: {name!r}')
    try:
        if pwd.getpwnam(name).pw_uid == 0:
            raise SystemExit('Guests must not act as root')
    except KeyError:
        raise SystemExit(f'No user {name}') from None
    return name


class SystemVisitor:
    """The account visitors act as, on this computer."""

    def missing(self):
        try:
            pwd.getpwnam(VISITOR)
        except KeyError:
            return True
        return False

    def create(self):
        subprocess.run(['useradd', '--system', '--user-group', '--no-create-home', '--home-dir', '/nonexistent',
                        '--shell', '/usr/sbin/nologin', '--comment', 'LunaticOS network visitors', VISITOR],
                       check=True)

    def check(self):
        """The account has its own group and no other: stop, changing nothing, when it has more."""
        entry = pwd.getpwnam(VISITOR)
        groups = set(os.getgrouplist(VISITOR, entry.pw_gid))
        if groups != {entry.pw_gid}:
            raise SystemExit(f'{VISITOR} is in other groups ({sorted(groups)}): it is not changed; '
                             'make it an account of its own, or give it no visitors')


class Files:
    def __init__(self, root='/', visitor=None):
        self.conf = Path(root) / 'etc/samba/smb.conf'
        self.original = self.conf.with_name('smb.conf.lunaticos-orig')
        self.rule = Path(root) / 'etc/polkit-1/rules.d/50-lunaticos-samba.rules'
        # The account is made on this computer only (root '/'), or where a test gives one.
        self.visitor = visitor if visitor is not None else (SystemVisitor() if root == '/' else None)


def write(path, text, check=None):
    """TEXT into PATH in one piece, if CHECK passes the new file."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile('w', dir=path.parent, prefix=f'.{path.name}.', delete=False) as file:
        file.write(text)
    temporary = Path(file.name)
    try:
        temporary.chmod(0o644)
        if check:
            check(temporary)
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def testparm(path):
    if shutil.which('testparm'):
        result = subprocess.run(['testparm', '-s', str(path)], capture_output=True, text=True)
        if result.returncode:
            raise SystemExit(f'testparm refuses the new smb.conf:\n{result.stderr[-2000:]}')


def current(files):
    try:
        return files.conf.read_text()
    except OSError as error:
        raise SystemExit(f'{files.conf}: {error.strerror} (is samba installed?)') from None


def needed(files, user):
    text = current(files)
    try:
        rule = files.rule.read_text()
    except OSError:
        rule = None
    missing = files.visitor is not None and files.visitor.missing()
    return configure(text, user) != text or rule != polkit_rule(user) or missing


def apply(files, user, check=testparm):
    """Write the changes; whether any file changed."""
    if files.visitor is not None and files.visitor.missing():
        files.visitor.create()
    if files.visitor is not None:
        files.visitor.check()
    if not needed(files, user):
        return False
    text = current(files)
    if not files.original.exists() and restore(text) == text:
        write(files.original, text)
    write(files.conf, configure(text, user), check)
    write(files.rule, polkit_rule(user))
    return True


def undo(files):
    write(files.conf, restore(current(files)))
    files.rule.unlink(missing_ok=True)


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
        print('Samba: smb.conf restored and the polkit rule removed. The account '
              f'{VISITOR} stays: "session/smb_share.py --clear", then "userdel {VISITOR}", remove it')
    else:
        if not args.user:
            parser.error('--user is needed')
        user = check_user(args.user)
        if args.check:
            sys.exit(1 if needed(files, user) else 0)
        if os.geteuid() and args.root == '/':
            raise SystemExit('Run this as root')
        if not apply(files, user):
            print('Samba: set up already')
            return
        print(f'Samba: only folders shared from XP, every visitor acts as {VISITOR}')
    if args.root == '/' and shutil.which('systemctl'):
        # Not at boot; a running one takes the new settings.
        subprocess.run(['systemctl', 'disable', *SERVICES], check=False)
        subprocess.run(['systemctl', 'try-restart', *SERVICES], check=False)
    if args.root == '/' and shutil.which('net'):
        # Samba remembers which Windows identity each Linux user has, the guest
        # account's being the guest's: forget it, or files keep that owner.
        subprocess.run(['net', 'cache', 'flush'], check=False)


if __name__ == '__main__':
    main()
