#!/usr/bin/env python3
"""session/account_root.py with a made-up machine and fake commands: no root,
no real accounts.

    tests/account_root.py
"""
import importlib.util
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('account_root', ROOT / 'session/account_root.py')
helper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(helper)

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


class Entry:
    def __init__(self, name, uid, gid, gecos, shell):
        self.pw_name, self.pw_uid, self.pw_gid, self.pw_gecos, self.pw_shell = name, uid, gid, gecos, shell


class Group:
    def __init__(self, name, gid, members):
        self.gr_name, self.gr_gid, self.gr_mem = name, gid, members


class Machine:
    """The passwd and group files, and the commands that change them."""

    def __init__(self):
        self.passwd = [Entry(*row) for row in PASSWD]
        self.groups = {name: Group(name, gid, list(members)) for name, (gid, members) in GROUPS.items()}
        self.calls = []        # (argv, stdin)
        self.fail = {}         # argv[0] (its basename) -> (exit code, message)
        self.smb = set()       # Samba's accounts
        self.smb_names = {}    # their full names, as pdbedit was told them

    def passwd_entries(self):
        return list(self.passwd)

    def group_entries(self):
        return list(self.groups.values())

    def run(self, argv, stdin=None):
        self.calls.append((list(argv), stdin))
        name = argv[0].rsplit('/', 1)[-1]
        if name in self.fail:
            code, message = self.fail[name]
            return subprocess.CompletedProcess(argv, code, '', message)
        args = argv[1:]
        if name == 'useradd':
            user = args[-1]
            shell = args[args.index('-s') + 1]
            self.passwd.append(Entry(user, 1003, 1003, args[args.index('-c') + 1], shell))
            self.groups['users'].gr_mem.append(user)
        elif name == 'userdel':
            self.passwd = [entry for entry in self.passwd if entry.pw_name != args[-1]]
            for group in self.groups.values():
                group.gr_mem = [member for member in group.gr_mem if member != args[-1]]
        elif name == 'usermod':
            for entry in self.passwd:
                if entry.pw_name == args[-1]:
                    entry.pw_gecos = args[1]
        elif name == 'gpasswd':
            option, user, group = args
            members = self.groups[group].gr_mem
            if option == '-a':
                members.append(user)
            else:
                members.remove(user)
        elif name == 'smbpasswd':
            self.smb.add(argv[-1])
        elif name == 'pdbedit':
            if args[0] == '-r':
                self.smb_names[args[2]] = args[3].removeprefix('--fullname=')
            else:
                self.smb.discard(argv[-1])
        return subprocess.CompletedProcess(argv, 0, '', '')

    def sudo_members(self):
        return list(self.groups['sudo'].gr_mem)


class Accounts(unittest.TestCase):
    def setUp(self):
        self.machine = Machine()
        self.system = helper.System(self.machine.run, self.machine.passwd_entries, self.machine.group_entries)

    def answer(self, argv, stdin='', uid=1000):
        return helper.answer(self.system, uid, argv, stdin).split('\n')

    def names(self):
        return [entry.pw_name for entry in self.machine.passwd]

    def test_accounts(self):
        # Users with a login shell, and those for sharing only (nologin's); not
        # the system's, and not those locked with /bin/false.
        self.assertEqual([account.name for account in self.system.accounts()], ['tester', 'visitor', 'sharer'])
        self.assertEqual([account.logs_on for account in self.system.accounts()], [True, True, False])

    def test_add(self):
        self.assertEqual(self.answer(['add', 'anna', 'Anna Lee'], 'pw1\n'), ['ok', ''])
        self.assertIn('anna', self.names())
        self.assertIn(('/usr/sbin/useradd', '-m', '-s', '/usr/sbin/nologin', '-G', 'users', '-c', 'Anna Lee', 'anna'),
                      [tuple(argv) for argv, _ in self.machine.calls])
        self.assertIn('anna', self.machine.smb)
        # For sharing only, and still an account: it can be changed.
        self.assertFalse(self.system.account('anna').logs_on)
        self.assertEqual(self.answer(['fullname', 'anna', 'Anna']), ['ok', ''])

    def test_add_refusals(self):
        self.assertEqual(self.answer(['add', 'Bad Name', 'x'], 'pw\n')[:2], ['error', str(helper.BAD_USERNAME)])
        self.assertEqual(self.answer(['add', 'anna', 'a:b'], 'pw\n')[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'anna', 'a,b'], 'pw\n')[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'anna', 'x' * 257], 'pw\n')[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'anna', 'x'], '\n')[:2], ['error', str(helper.PASSWORD_TOO_SHORT)])
        self.assertEqual(self.answer(['add', 'anna', 'x'], 'a\rb\n')[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'anna', 'x'], 'pw\nmore\n')[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertEqual(self.answer(['add', 'tester', 'x'], 'pw\n')[:2], ['error', str(helper.USER_EXISTS)])
        self.assertEqual(self.answer(['add', 'daemon', 'x'], 'pw\n')[:2], ['error', str(helper.USER_EXISTS)])
        self.assertEqual(self.machine.calls, [])

    def test_half_made_add_is_undone(self):
        self.machine.fail['smbpasswd'] = (1, 'smbpasswd: broken')
        reply = self.answer(['add', 'anna', 'Anna'], 'pw1\n')
        self.assertEqual(reply[:2], ['error', str(helper.UNEXP_NET_ERR)])
        self.assertNotIn('anna', self.names())
        self.assertEqual(self.machine.calls[-1][0], ['/usr/sbin/userdel', '-r', 'anna'])

    def test_no_password_on_a_command_line(self):
        self.answer(['add', 'anna', 'Anna'], 'Secret pw 1\n')
        self.answer(['password', 'anna'], 'Other one\n')
        for argv, stdin in self.machine.calls:
            self.assertFalse(any('Secret pw 1' in word or 'Other one' in word for word in argv), argv)
        sent = [stdin for _, stdin in self.machine.calls if stdin]
        self.assertTrue(any('Secret pw 1' in stdin for stdin in sent))
        self.assertTrue(any('Other one' in stdin for stdin in sent))

    def test_caller_must_be_in_sudo(self):
        self.assertEqual(self.answer(['add', 'anna', 'x'], 'pw\n', uid=1001)[:2], ['error', str(helper.ACCESS_DENIED)])
        self.assertEqual(self.answer(['add', 'anna', 'x'], 'pw\n', uid=0)[:2], ['error', str(helper.ACCESS_DENIED)])
        self.assertEqual(self.machine.calls, [])

    def test_delete(self):
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        self.assertEqual(self.answer(['delete', 'anna']), ['ok', ''])
        self.assertNotIn('anna', self.names())
        self.assertNotIn('anna', self.machine.smb)
        self.assertEqual(self.answer(['delete', 'anna'])[:2], ['error', str(helper.USER_NOT_FOUND)])
        self.assertEqual(self.answer(['delete', 'daemon'])[:2], ['error', str(helper.USER_NOT_FOUND)])

    def test_delete_refusals(self):
        # The account in use is never deleted, even by its own administrator.
        self.assertEqual(self.answer(['delete', 'tester'])[:2], ['error', str(helper.ACCESS_DENIED)])
        self.machine.groups['sudo'].gr_mem.append('visitor')
        self.assertEqual(self.answer(['delete', 'tester'], uid=1001), ['ok', ''])
        self.assertNotIn('tester', self.names())

    def test_delete_busy(self):
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        self.machine.fail['userdel'] = (8, 'userdel: user anna is currently used by process 42')
        self.assertEqual(self.answer(['delete', 'anna'])[:2], ['error', str(helper.BUSY)])
        self.assertIn('anna', self.machine.smb, 'the Samba entry stays with a busy account')

    def test_password(self):
        self.answer(['add', 'anna', 'Anna'], 'pw\n')
        self.assertEqual(self.answer(['password', 'anna'], 'new pw\n'), ['ok', ''])
        self.assertEqual(self.answer(['password', 'nobody'], 'x\n')[:2], ['error', str(helper.USER_NOT_FOUND)])
        self.assertEqual(self.answer(['password', 'anna'], '\n')[:2], ['error', str(helper.PASSWORD_TOO_SHORT)])

    def test_fullname(self):
        self.assertEqual(self.answer(['fullname', 'visitor', 'Visitor Two']), ['ok', ''])
        entry = next(e for e in self.machine.passwd if e.pw_name == 'visitor')
        self.assertEqual(entry.pw_gecos, 'Visitor Two')
        # Samba's copy follows.
        self.assertEqual(self.machine.smb_names, {'visitor': 'Visitor Two'})
        # An account Samba does not know is renamed all the same.
        self.machine.fail['pdbedit'] = (255, 'Username not found!')
        self.assertEqual(self.answer(['fullname', 'visitor', '-x']), ['ok', ''])
        self.assertEqual(self.answer(['fullname', 'visitor', 'a:b'])[:2], ['error', str(helper.INVALID_PARAMETER)])

    def test_group_add_and_remove(self):
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'visitor']), ['ok', ''])
        self.assertIn('visitor', self.machine.sudo_members())
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'visitor'])[:2], ['error', str(helper.MEMBER_IN_ALIAS)])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'visitor']), ['ok', ''])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'visitor'])[:2],
                         ['error', str(helper.MEMBER_NOT_IN_ALIAS)])

    def test_last_admin(self):
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'tester'], uid=1000)[:2],
                         ['error', str(helper.LAST_ADMIN)])
        # audio is not a group LunaticOS manages.
        self.assertEqual(self.answer(['group', 'remove', 'audio', 'tester'])[:2],
                         ['error', str(helper.INVALID_PARAMETER)])

    def test_last_admin_who_can_log_on(self):
        # An administrator for sharing only cannot log on, so does not count.
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'sharer']), ['ok', ''])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'tester'])[:2],
                         ['error', str(helper.LAST_ADMIN)])
        self.assertEqual(self.answer(['group', 'remove', 'sudo', 'sharer']), ['ok', ''])
        self.answer(['group', 'add', 'sudo', 'sharer'])
        self.assertEqual(self.answer(['delete', 'sharer']), ['ok', ''])

    def test_group_names(self):
        self.assertEqual(self.answer(['group', 'add', 'root', 'visitor'])[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertEqual(self.answer(['group', 'add', 'sudo', 'nobody'])[:2], ['error', str(helper.USER_NOT_FOUND)])

    def test_arguments(self):
        self.assertEqual(self.answer(['add'])[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertEqual(self.answer(['nothing', 'x'])[:2], ['error', str(helper.INVALID_PARAMETER)])
        self.assertEqual(self.answer([])[:2], ['error', str(helper.INVALID_PARAMETER)])

    def test_missing_command(self):
        def missing(argv, stdin=None):
            raise FileNotFoundError(argv[0])
        self.system.run = missing
        self.assertEqual(self.answer(['delete', 'visitor'])[:2], ['error', str(helper.NOT_SUPPORTED)])


class Names(unittest.TestCase):
    def test_check_name(self):
        self.assertEqual(helper.check_name('visitor'), 'visitor')
        for name in ('Visitor', 'a b', '1abc', 'x' * 33, '', None):
            with self.assertRaises(helper.Refused, msg=repr(name)):
                helper.check_name(name)


if __name__ == '__main__':
    unittest.main()
