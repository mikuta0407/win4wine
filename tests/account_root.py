#!/usr/bin/env python3
"""session/account-root.c (.local/bridge/win4wine-account, bridge-wm/build.sh,
or $WIN4WINE_ACCOUNT_ROOT) with a made-up machine and fake commands
(WIN4WINE_ACCOUNT_TEST, which it takes only from a user who is not root): no
root, no real accounts.

    tests/account_root.py
"""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HELPER = os.environ.get('WIN4WINE_ACCOUNT_ROOT', str(ROOT / '.local/bridge/win4wine-account'))

# Windows' error codes, and netapi32's.
ACCESS_DENIED, NOT_SUPPORTED, UNEXP_NET_ERR, INVALID_PARAMETER, BUSY = 5, 50, 59, 87, 170
MEMBER_NOT_IN_ALIAS, MEMBER_IN_ALIAS, BAD_USERNAME, USER_NOT_FOUND = 1377, 1378, 2202, 2221
USER_EXISTS, PASSWORD_TOO_SHORT, LAST_ADMIN = 2224, 2245, 2452

# A machine: the passwd and group entries, and what each command does to them.
PASSWD = [
    ('root', 0, 0, 'root', '/bin/bash'),
    ('tester', 1000, 1000, 'XP Tester,,,', '/bin/bash'),
    ('daemon', 1, 1, 'daemon', '/usr/sbin/nologin'),
    ('visitor', 1001, 1001, 'Visitor', '/bin/sh'),
    ('locked', 1002, 1002, '', '/bin/false'),
    ('sharer', 1004, 1004, 'Sharer', '/usr/sbin/nologin'),
]
GROUPS = {'sudo': (27, ['tester']), 'users': (100, ['visitor']), 'audio': (29, [])}
COMMANDS = ('usr/sbin/useradd', 'usr/sbin/userdel', 'usr/sbin/usermod', 'usr/sbin/chpasswd', 'usr/bin/gpasswd',
            'usr/bin/smbpasswd', 'usr/bin/pdbedit', 'usr/bin/passwd')

# Every command of the machine: it notes its call in "calls" and changes the
# machine's "passwd", "group" and "smb.json", or fails as "fail.json" says.
COMMAND = r"""import json, os, shutil, sys
from pathlib import Path
here = Path(sys.argv[0]).resolve().parents[2]
name, args = os.path.basename(sys.argv[0]), sys.argv[1:]
assert dict(os.environ) == {'LC_ALL': 'C.UTF-8', 'PATH': '/usr/sbin:/usr/bin:/sbin:/bin'}, os.environ
given = sys.stdin.read()
with open(here / 'calls', 'a') as log:
    log.write(json.dumps([sys.argv[0].removeprefix(str(here)), *args, given]) + '\n')
fail = json.loads((here / 'fail.json').read_text())
if name in fail:
    print(fail[name][1], file=sys.stderr)
    sys.exit(fail[name][0])
passwd = [line.split(':') for line in (here / 'passwd').read_text().splitlines()]
groups = [line.split(':') for line in (here / 'group').read_text().splitlines()]
smb = json.loads((here / 'smb.json').read_text())


def members(group):
    row = next(row for row in groups if row[0] == group)
    return row, [member for member in row[3].split(',') if member]


def shadow(user, password):
    path = here / 'etc/shadow'
    rows = [row.split(':', 2) for row in path.read_text().splitlines()]
    rows = [row for row in rows if row[0] != user]
    if password is not None:
        rows.append([user, password, '19000:0:99999:7:::'])
    path.write_text(''.join(':'.join(row) + '\n' for row in rows))


if name == 'useradd':
    home = args[args.index('-d') + 1]
    passwd.append([args[-1], 'x', '1003', '1003', args[args.index('-c') + 1], home, args[args.index('-s') + 1]])
    (here / home[1:]).mkdir(parents=True)
    (here / home[1:] / 'made').write_text(args[-1])
    shadow(args[-1], '!')
    row, names = members('users')
    row[3] = ','.join(names + [args[-1]])
elif name == 'chpasswd':
    shadow(given.split(':')[0], '$y$made-up')
elif name == 'passwd':
    shadow(args[-1], '')
elif name == 'userdel':
    if args[0] == '-r':
        shutil.rmtree(here / next(row for row in passwd if row[0] == args[-1])[5][1:], ignore_errors=True)
    shadow(args[-1], None)
    passwd = [row for row in passwd if row[0] != args[-1]]
    for row in groups:
        row[3] = ','.join(member for member in row[3].split(',') if member and member != args[-1])
elif name == 'usermod':
    for row in passwd:
        if row[0] == args[-1]:
            row[4] = args[1]
elif name == 'gpasswd':
    option, user, group = args
    row, names = members(group)
    if option == '-a':
        names.append(user)
    else:
        names.remove(user)
    row[3] = ','.join(names)
elif name == 'smbpasswd':
    smb['accounts'] = sorted(set(smb['accounts']) | {args[-1]})
elif name == 'pdbedit':
    if args[0] == '-r':
        smb['names'][args[2]] = args[3].removeprefix('--fullname=')
    else:
        smb['accounts'] = [account for account in smb['accounts'] if account != args[-1]]
(here / 'passwd').write_text(''.join(':'.join(row) + '\n' for row in passwd))
(here / 'group').write_text(''.join(':'.join(row) + '\n' for row in groups))
(here / 'smb.json').write_text(json.dumps(smb))
"""


class FailTable(dict):
    """The commands that fail: the command's name -> (exit code, message)."""

    def __init__(self, directory):
        super().__init__()
        self.file = directory / 'fail.json'
        self.file.write_text('{}')

    def __setitem__(self, key, value):
        super().__setitem__(key, value)
        self.file.write_text(json.dumps(self))


class Machine:
    """The passwd and group files in a folder, and the commands that change them."""

    def __init__(self, directory):
        self.dir = directory
        (self.dir / 'passwd').write_text(''.join(f'{name}:x:{uid}:{gid}:{gecos}:/home/{name}:{shell}\n'
                                                 for name, uid, gid, gecos, shell in PASSWD))
        (self.dir / 'group').write_text(''.join(f'{name}:x:{gid}:{",".join(members)}\n'
                                                for name, (gid, members) in GROUPS.items()))
        (self.dir / 'smb.json').write_text('{"accounts": [], "names": {}}')
        (self.dir / 'etc/win4wine').mkdir(parents=True)
        (self.dir / 'etc/shadow').write_text(''.join(f'{row[0]}:$y$made-up:19000:0:99999:7:::\n' for row in PASSWD))
        self.fail = FailTable(self.dir)
        for command in COMMANDS:
            path = self.dir / command
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(f'#!{sys.executable}\n' + COMMAND)
            path.chmod(0o755)

    def retain_xp_insecure_behaviors(self):
        """As scripts/setup.sh --retain-xp-insecure-behaviors."""
        (self.dir / 'etc/win4wine/retain-xp-insecure-behaviors').write_text('')

    def locked(self):
        """The accounts the logon screens are told have no password yet."""
        return (self.dir / 'etc/win4wine/no-password-yet').read_text().split()

    def password(self, name):
        return next(line.split(':')[1] for line in (self.dir / 'etc/shadow').read_text().splitlines()
                    if line.startswith(name + ':'))

    @property
    def calls(self):
        """[(argv, stdin)]"""
        path = self.dir / 'calls'
        rows = [json.loads(line) for line in path.read_text().splitlines()] if path.exists() else []
        return [(row[:-1], row[-1]) for row in rows]

    @property
    def smb(self):
        return set(json.loads((self.dir / 'smb.json').read_text())['accounts'])

    @property
    def smb_names(self):
        return json.loads((self.dir / 'smb.json').read_text())['names']

    def passwd(self):
        return [line.split(':') for line in (self.dir / 'passwd').read_text().splitlines()]

    def members(self, group):
        row = next(line.split(':') for line in (self.dir / 'group').read_text().splitlines()
                   if line.startswith(group + ':'))
        return [member for member in row[3].split(',') if member]

    def join(self, group, user):
        lines = (self.dir / 'group').read_text().splitlines()
        lines = [line + (',' if not line.endswith(':') else '') + user if line.startswith(group + ':') else line
                 for line in lines]
        (self.dir / 'group').write_text('\n'.join(lines) + '\n')


class Accounts(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.machine = Machine(Path(temporary.name).resolve())

    def run_helper(self, argv, stdin='', uid=1000):
        return subprocess.run([HELPER, *argv], input=stdin, capture_output=True, text=True,
                              env={'WIN4WINE_ACCOUNT_TEST': str(self.machine.dir), 'PKEXEC_UID': str(uid)})

    def answer(self, argv, stdin='', uid=1000):
        done = self.run_helper(argv, stdin, uid)
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        return done.stdout.split('\n')

    def names(self):
        return [row[0] for row in self.machine.passwd()]

    def test_add(self):
        self.assertEqual(self.answer(['add', 'anna', 'Anna Lee'], 'pw1\n'), ['ok', ''])
        self.assertIn('anna', self.names())
        self.assertIn(('/usr/sbin/useradd', '-m', '-d', '/home/anna', '-s', '/bin/bash', '-G', 'users', '-c', 'Anna Lee', 'anna'),
                      [tuple(argv) for argv, _ in self.machine.calls])
        self.assertIn('anna', self.machine.smb)
        # It can log on to Linux.
        self.assertEqual(next(row for row in self.machine.passwd() if row[0] == 'anna')[6], '/bin/bash')
        self.assertEqual(self.answer(['fullname', 'anna', 'Anna']), ['ok', ''])

    def test_add_without_password(self):
        # As useradd leaves it: locked, until it gets a password.
        self.assertEqual(self.answer(['add', 'anna', 'Anna'], '\n'), ['ok', ''])
        self.assertIn('anna', self.names())
        self.assertEqual(self.machine.password('anna'), '!')
        self.assertEqual([argv[0] for argv, _ in self.machine.calls], ['/usr/sbin/useradd'])
        self.assertNotIn('anna', self.machine.smb)
        self.assertEqual(self.machine.locked(), ['anna'])
        self.assertEqual(self.answer(['password', 'anna'], 'pw\n'), ['ok', ''])
        self.assertEqual(self.machine.password('anna'), '$y$made-up')
        self.assertIn('anna', self.machine.smb)
        self.assertEqual(self.machine.locked(), [])

    def test_add_without_password_where_allowed(self):
        # --retain-xp-insecure-behaviors: as on XP, it logs on without one.
        self.machine.retain_xp_insecure_behaviors()
        self.assertEqual(self.answer(['add', 'anna', 'Anna'], '\n'), ['ok', ''])
        self.assertEqual([argv for argv, _ in self.machine.calls][1:],
                         [['/usr/bin/passwd', '-d', 'anna'], ['/usr/bin/pdbedit', '-x', '-u', 'anna']])
        self.assertEqual(self.machine.password('anna'), '')
        self.assertNotIn('anna', self.machine.smb)
        self.assertEqual(self.machine.locked(), [])

    def test_half_made_add_without_password_is_undone(self):
        self.machine.retain_xp_insecure_behaviors()
        self.machine.fail['passwd'] = (1, 'passwd: broken')
        self.assertEqual(self.answer(['add', 'anna', 'Anna'], '\n')[:2], ['error', str(UNEXP_NET_ERR)])
        self.assertNotIn('anna', self.names())

    def test_list_of_locked_accounts(self):
        # Not the system's, nor one whose password an administrator locked, nor one for sharing only.
        shadow = self.machine.dir / 'etc/shadow'
        rows = {'daemon': '!', 'visitor': '!$y$made-up', 'sharer': '!', 'tester': '*'}
        shadow.write_text(''.join(f'{name}:{password}:1::::::\n' for name, password in rows.items()))
        self.answer(['add', 'anna', 'Anna'], '\n')
        self.assertEqual(self.machine.locked(), ['anna'])
        listed = self.machine.dir / 'etc/win4wine/no-password-yet'
        self.assertEqual(listed.stat().st_mode & 0o777, 0o644)
        self.assertGreaterEqual(listed.stat().st_mtime_ns, shadow.stat().st_mtime_ns)
        shadow.write_text(shadow.read_text().replace('anna:!:', 'anna:!!:'))   # Fedora's
        self.answer(['fullname', 'anna', 'Anna Lee'])
        self.assertEqual(self.machine.locked(), ['anna'])

    def test_list_after_half_a_password(self):
        self.answer(['add', 'anna', 'Anna'], '\n')
        self.machine.fail['smbpasswd'] = (1, 'smbpasswd: broken')
        self.assertEqual(self.answer(['password', 'anna'], 'pw\n')[0], 'error')
        self.assertEqual(self.machine.locked(), [])

    def test_no_password_refused(self):
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        calls = len(self.machine.calls)
        self.assertEqual(self.answer(['nopassword', 'anna'])[:2], ['error', str(PASSWORD_TOO_SHORT)])
        self.assertEqual(self.machine.password('anna'), '$y$made-up')
        self.assertIn('anna', self.machine.smb)
        self.assertEqual(len(self.machine.calls), calls)
        # Only a file allows it, not a link that someone made.
        (self.machine.dir / 'etc/win4wine/retain-xp-insecure-behaviors').symlink_to('/dev/null')
        self.assertEqual(self.answer(['nopassword', 'anna'])[:2], ['error', str(PASSWORD_TOO_SHORT)])

    def test_no_password_where_allowed(self):
        self.machine.retain_xp_insecure_behaviors()
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        self.assertIn('anna', self.machine.smb)
        self.assertEqual(self.answer(['nopassword', 'anna']), ['ok', ''])
        self.assertIn(['/usr/bin/passwd', '-d', 'anna'], [argv for argv, _ in self.machine.calls])
        # The old password opens no shared folder any longer.
        self.assertNotIn('anna', self.machine.smb)
        for name in ('root', 'daemon', 'locked', 'nobody'):
            self.assertEqual(self.answer(['nopassword', name])[:2], ['error', str(USER_NOT_FOUND)], name)
        self.assertEqual(self.answer(['nopassword', 'anna'], uid=1001)[:2], ['error', str(ACCESS_DENIED)])

    def test_kept_folder(self):
        # "Keep Files": the folder is closed to the next account, which may get the same uid.
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        kept = self.machine.dir / 'home/anna'
        kept.chmod(0o755)
        self.assertEqual(self.answer(['delete', 'anna']), ['ok', ''])
        self.assertEqual(kept.stat().st_mode & 0o777, 0o700)
        # Another anna gets a folder of her own, and a failure deletes only that.
        self.machine.fail['smbpasswd'] = (1, 'smbpasswd: broken')
        self.assertEqual(self.answer(['add', 'anna', 'Anna'], 'pw\n')[0], 'error')
        self.assertEqual((kept / 'made').read_text(), 'anna')
        self.assertFalse((self.machine.dir / 'home/anna.000').exists())
        self.assertEqual(self.answer(['add', 'anna', 'Anna'], '\n'), ['ok', ''])
        self.assertEqual(next(row for row in self.machine.passwd() if row[0] == 'anna')[5], '/home/anna.000')
        self.assertTrue((kept / 'made').exists())

    def test_home_below_useradds_own(self):
        (self.machine.dir / 'etc/default').mkdir()
        (self.machine.dir / 'etc/default/useradd').write_text('# HOME=/no\nHOME=/srv/people\nSHELL=/bin/sh\n')
        self.assertEqual(self.answer(['add', 'anna', 'Anna'], 'pw\n'), ['ok', ''])
        self.assertEqual(next(row for row in self.machine.passwd() if row[0] == 'anna')[5], '/srv/people/anna')

    def test_a_folder_that_is_not_a_home_stays_open(self):
        # A link in the home folder's place is not followed.
        other = self.machine.dir / 'other'
        other.mkdir(mode=0o755)
        (self.machine.dir / 'home').mkdir()
        (self.machine.dir / 'home/visitor').symlink_to(other)
        self.assertEqual(self.answer(['delete', 'visitor']), ['ok', ''])
        self.assertEqual(other.stat().st_mode & 0o777, 0o755)

    def test_add_refusals(self):
        self.assertEqual(self.answer(['add', 'Bad Name', 'x'], 'pw\n')[:2], ['error', str(BAD_USERNAME)])
        self.assertEqual(self.answer(['add', 'anna', 'a:b'], 'pw\n')[:2], ['error', str(INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'anna', 'a,b'], 'pw\n')[:2], ['error', str(INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'anna', 'x' * 257], 'pw\n')[:2], ['error', str(INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'anna', 'x'], 'a\rb\n')[:2], ['error', str(INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'anna', 'x'], 'pw\nmore\n')[:2], ['error', str(INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'tester', 'x'], 'pw\n')[:2], ['error', str(USER_EXISTS)])
        self.assertEqual(self.answer(['add', 'daemon', 'x'], 'pw\n')[:2], ['error', str(USER_EXISTS)])
        self.assertEqual(self.machine.calls, [])

    def test_half_made_add_is_undone(self):
        self.machine.fail['smbpasswd'] = (1, 'smbpasswd: broken')
        reply = self.answer(['add', 'anna', 'Anna'], 'pw1\n')
        self.assertEqual(reply[:2], ['error', str(UNEXP_NET_ERR)])
        self.assertNotIn('anna', self.names())
        self.assertEqual(self.machine.calls[-1][0], ['/usr/sbin/userdel', '-r', 'anna'])

    def test_no_password_on_a_command_line(self):
        self.answer(['add', 'anna', 'Anna'], 'Secret pw 1\n')
        self.answer(['password', 'anna'], 'Other one\n')
        for argv, stdin in self.machine.calls:
            self.assertFalse(any('Secret pw 1' in word or 'Other one' in word for word in argv), argv)
        self.assertEqual([stdin for argv, stdin in self.machine.calls if argv[0].endswith('chpasswd')],
                         ['anna:Secret pw 1\n', 'anna:Other one\n'])
        sent = [stdin for _, stdin in self.machine.calls if stdin]
        self.assertTrue(any('Secret pw 1' in stdin for stdin in sent))
        self.assertTrue(any('Other one' in stdin for stdin in sent))

    def test_caller_must_be_in_sudo(self):
        self.assertEqual(self.answer(['add', 'anna', 'x'], 'pw\n', uid=1001)[:2], ['error', str(ACCESS_DENIED)])
        self.assertEqual(self.answer(['add', 'anna', 'x'], 'pw\n', uid=0)[:2], ['error', str(ACCESS_DENIED)])
        self.assertEqual(self.machine.calls, [])

    def test_delete(self):
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        # Her picture on the Welcome screen goes too.
        picture = self.machine.dir / 'var/lib/win4wine/pictures/anna'
        picture.parent.mkdir(parents=True)
        picture.write_text('picture')
        self.assertEqual(self.answer(['delete', 'anna']), ['ok', ''])
        self.assertFalse(picture.exists())
        self.assertNotIn('anna', self.names())
        self.assertNotIn('anna', self.machine.smb)
        self.assertEqual(self.answer(['delete', 'anna'])[:2], ['error', str(USER_NOT_FOUND)])
        self.assertEqual(self.answer(['delete', 'daemon'])[:2], ['error', str(USER_NOT_FOUND)])

    def test_delete_files(self):
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        self.answer(['add', 'ben', 'Ben'], 'pw\n')
        self.assertEqual(self.answer(['delete', 'anna']), ['ok', ''])
        self.assertEqual(self.answer(['delete', 'ben', 'files']), ['ok', ''])
        self.assertEqual([argv for argv, _ in self.machine.calls if argv[0].endswith('userdel')],
                         [['/usr/sbin/userdel', 'anna'], ['/usr/sbin/userdel', '-r', 'ben']])
        self.assertEqual(self.answer(['delete', 'tester', 'files'])[:2], ['error', str(ACCESS_DENIED)])
        self.assertEqual(self.answer(['delete', 'visitor', 'file'])[:2], ['error', str(INVALID_PARAMETER)])
        self.assertIn('visitor', self.names())

    def test_delete_refusals(self):
        # The account in use is never deleted, even by its own administrator.
        self.assertEqual(self.answer(['delete', 'tester'])[:2], ['error', str(ACCESS_DENIED)])
        self.machine.join('sudo', 'visitor')
        self.assertEqual(self.answer(['delete', 'tester'], uid=1001), ['ok', ''])
        self.assertNotIn('tester', self.names())

    def test_delete_busy(self):
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        self.machine.fail['userdel'] = (8, 'userdel: user anna is currently used by process 42')
        self.assertEqual(self.answer(['delete', 'anna'])[:2], ['error', str(BUSY)])
        self.assertIn('anna', self.machine.smb, 'the Samba entry stays with a busy account')

    def test_password(self):
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        self.assertEqual(self.answer(['password', 'anna'], 'new pw\n'), ['ok', ''])
        self.assertEqual(self.answer(['password', 'nobody'], 'x\n')[:2], ['error', str(USER_NOT_FOUND)])
        self.assertEqual(self.answer(['password', 'anna'], '\n')[:2], ['error', str(PASSWORD_TOO_SHORT)])

    def test_fullname(self):
        self.assertEqual(self.answer(['fullname', 'visitor', 'Visitor Two']), ['ok', ''])
        entry = next(row for row in self.machine.passwd() if row[0] == 'visitor')
        self.assertEqual(entry[4], 'Visitor Two')
        # Samba's copy follows.
        self.assertEqual(self.machine.smb_names, {'visitor': 'Visitor Two'})
        # An account Samba does not know is renamed all the same.
        self.machine.fail['pdbedit'] = (255, 'Username not found!')
        self.assertEqual(self.answer(['fullname', 'visitor', '-x']), ['ok', ''])
        self.assertEqual(self.answer(['fullname', 'visitor', 'a:b'])[:2], ['error', str(INVALID_PARAMETER)])

    def test_group_add_and_remove(self):
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'visitor']), ['ok', ''])
        self.assertIn('visitor', self.machine.members('sudo'))
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'visitor'])[:2], ['error', str(MEMBER_IN_ALIAS)])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'visitor']), ['ok', ''])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'visitor'])[:2],
                         ['error', str(MEMBER_NOT_IN_ALIAS)])

    def test_wheel_where_no_sudo(self):
        # Arch and Fedora: the administrators are wheel's, and "sudo" names it.
        group = self.machine.dir / 'group'
        group.write_text(group.read_text().replace('sudo:', 'wheel:'))
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'visitor']), ['ok', ''])
        self.assertIn('visitor', self.machine.members('wheel'))
        self.assertEqual(self.answer(['fullname', 'visitor', 'Visitor Two'], uid=1001), ['ok', ''])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'visitor']), ['ok', ''])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'tester'], uid=1000)[:2],
                         ['error', str(LAST_ADMIN)])
        self.assertEqual(self.answer(['fullname', 'tester', 'x'], uid=1001)[:2], ['error', str(ACCESS_DENIED)])

    def test_last_admin(self):
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'tester'], uid=1000)[:2],
                         ['error', str(LAST_ADMIN)])
        # audio is not a group win4wine manages.
        self.assertEqual(self.answer(['group', 'remove', 'audio', 'tester'])[:2],
                         ['error', str(INVALID_PARAMETER)])

    def test_last_admin_who_can_log_on(self):
        # An administrator for sharing only cannot log on, so does not count.
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'sharer']), ['ok', ''])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'tester'])[:2],
                         ['error', str(LAST_ADMIN)])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'sharer']), ['ok', ''])
        self.answer(['group', 'add', 'sudo', 'sharer'])
        self.assertEqual(self.answer(['delete', 'sharer']), ['ok', ''])

    def test_group_names(self):
        self.assertEqual(self.answer(['group', 'add', 'root', 'visitor'])[:2], ['error', str(INVALID_PARAMETER)])
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'nobody'])[:2], ['error', str(USER_NOT_FOUND)])

    def test_arguments(self):
        self.assertEqual(self.answer(['add'])[:2], ['error', str(INVALID_PARAMETER)])
        self.assertEqual(self.answer(['nothing', 'x'])[:2], ['error', str(INVALID_PARAMETER)])
        self.assertEqual(self.answer([])[:2], ['error', str(INVALID_PARAMETER)])

    def test_missing_command(self):
        (self.machine.dir / 'usr/sbin/userdel').unlink()
        reply = self.answer(['delete', 'visitor'])
        self.assertEqual(reply[:3], ['error', str(NOT_SUPPORTED), '/usr/sbin/userdel is not installed'])

    def test_without_samba(self):
        # No pdbedit: the account goes all the same, and its name changes.
        (self.machine.dir / 'usr/bin/pdbedit').unlink()
        self.assertEqual(self.answer(['fullname', 'visitor', 'V']), ['ok', ''])
        self.assertEqual(self.answer(['delete', 'visitor']), ['ok', ''])
        self.assertNotIn('visitor', self.names())

    def test_accounts(self):
        # Users with a login shell, and those for sharing only (nologin's) are
        # accounts; not the system's, and not those locked with /bin/false.
        for name, code in (('tester', None), ('visitor', None), ('sharer', None), ('daemon', USER_NOT_FOUND),
                           ('locked', USER_NOT_FOUND), ('root', USER_NOT_FOUND)):
            reply = self.answer(['fullname', name, 'New Name'])
            self.assertEqual(reply[:2], ['ok', ''] if code is None else ['error', str(code)], name)

    def test_names(self):
        for name in ('Visitor', 'a b', '1abc', 'x' * 33, ''):
            self.assertEqual(self.answer(['delete', name])[:2], ['error', str(BAD_USERNAME)], name)

    def test_what_a_command_says(self):
        self.machine.fail['gpasswd'] = (3, 'gpasswd:  group   is\n locked')
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'visitor']),
                         ['error', str(UNEXP_NET_ERR), 'gpasswd: group is locked', ''])

    def test_runs_only_as_installed(self):
        # Without the test's folder: not root, so nothing at all.
        done = subprocess.run([HELPER, 'delete', 'visitor'], capture_output=True, text=True, env={'PKEXEC_UID': '1000'})
        self.assertEqual((done.returncode, done.stdout), (1, ''))
        self.assertIn('runs as root', done.stderr)
        # With it, but without a caller.
        done = subprocess.run([HELPER, 'delete', 'visitor'], capture_output=True, text=True,
                              env={'WIN4WINE_ACCOUNT_TEST': str(self.machine.dir)})
        self.assertEqual((done.returncode, done.stdout), (1, ''))
        self.assertEqual(self.machine.calls, [])



class LogonOptions(unittest.TestCase):
    """XP's "Change the way users log on or off": greeter.json."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.machine = Machine(Path(temporary.name).resolve())
        self.config = self.machine.dir / 'etc/win4wine/greeter.json'
        self.config.write_text('{"assets": "/a", "fallback": "x"}\n')
        self.greeter = self.machine.dir / 'usr/local/libexec/win4wine-xp-classic-greeter'
        self.greeter.parent.mkdir(parents=True)
        self.greeter.write_text('')
        self.greeter.chmod(0o755)

    answer, run_helper = Accounts.answer, Accounts.run_helper

    def options(self):
        data = json.loads(self.config.read_text())
        self.assertEqual((data['assets'], data['fallback']), ('/a', 'x'))
        return data['classic_logon'], data['fast_user_switching']

    def test_written(self):
        for welcome, switching, expected in (('on', 'on', (False, True)), ('on', 'off', (False, False)),
                                             ('off', 'on', (True, False)), ('on', 'on', (False, True))):
            self.assertEqual(self.answer(['logon', welcome, switching])[0], 'ok')
            self.assertEqual(self.options(), expected)

    def test_ctrl_alt_delete(self):
        for wanted in ('on', 'off', 'on'):
            self.assertEqual(self.answer(['cad', wanted])[0], 'ok')
            data = json.loads(self.config.read_text())
            self.assertEqual(data, {'assets': '/a', 'fallback': 'x', 'ctrl_alt_del': wanted == 'on'})
        # Windows 2000's logon screen, where it is installed, follows.
        win2k = self.config.with_name('win2k-greeter.json')
        win2k.write_text('{"assets": "/b", "lang": "en", "ctrl_alt_del": true}')
        for wanted in ('off', 'on'):
            self.assertEqual(self.answer(['cad', wanted])[0], 'ok')
            self.assertEqual(json.loads(win2k.read_text()),
                             {'assets': '/b', 'lang': 'en', 'ctrl_alt_del': wanted == 'on'})
        before = self.config.read_text()
        self.assertEqual(self.answer(['cad', 'yes'])[:2], ['error', '87'])
        self.assertEqual(self.config.read_text(), before)
        self.config.unlink()
        self.assertEqual(self.answer(['cad', 'on'])[:2], ['error', '50'])

    def test_picture(self):
        side = 48
        size = 54 + side * side * 3
        good = (b'BM' + struct.pack('<IHHI', size, 0, 0, 54) +
                struct.pack('<IiiHHIIiiII', 40, side, side, 1, 24, 0, 0, 0, 0, 0, 0) + b'\x7f' * (size - 54))
        source = self.machine.dir / 'a b.bmp'
        source.write_bytes(good)
        self.assertEqual(self.answer(['picture', 'visitor', str(source)])[:2], ['error', '50'])
        folder = self.machine.dir / 'var/lib/win4wine/pictures'
        folder.mkdir(parents=True)
        shown = folder / 'visitor'
        outside = self.machine.dir / 'outside'
        outside.write_text('stays')
        shown.symlink_to(outside)
        self.assertEqual(self.answer(['picture', 'visitor', str(source)])[0], 'ok')
        self.assertFalse(shown.is_symlink())
        self.assertEqual((shown.read_bytes(), outside.read_text()), (good, 'stays'))
        self.assertEqual(shown.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.answer(['picture', 'nobody', str(source)])[:2], ['error', '2221'])
        link = self.machine.dir / 'link.bmp'
        link.symlink_to(source)
        for data in (good + b'x', good[:-1], b'XX' + good[2:], good[:28] + b'\x20' + good[29:], b''):
            source.write_bytes(data)
            self.assertEqual(self.answer(['picture', 'visitor', str(source)])[:2], ['error', '87'])
        source.write_bytes(good)
        for path in (link, self.machine.dir, self.machine.dir / 'none', 'a b.bmp'):
            self.assertEqual(self.answer(['picture', 'visitor', str(path)])[:2], ['error', '87'])
        self.assertEqual([entry.name for entry in folder.iterdir()], ['visitor'])

    def test_refused(self):
        before = self.config.read_text()
        self.assertEqual(self.answer(['logon', 'yes', 'on'])[:2], ['error', '87'])
        self.greeter.unlink()
        self.assertEqual(self.answer(['logon', 'off', 'off'])[:2], ['error', '50'])
        self.assertEqual(self.config.read_text(), before)

if __name__ == '__main__':
    if not os.access(HELPER, os.X_OK):
        sys.exit(f'{HELPER} is not built (bridge-wm/build.sh)')
    unittest.main()
