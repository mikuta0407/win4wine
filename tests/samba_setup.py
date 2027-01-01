#!/usr/bin/env python3
"""session/samba-setup.c (.local/bridge/samba-setup, bridge-wm/build.sh, or
$WIN4WINE_SAMBA_SETUP) on a made-up root folder, with made-up passwd and group
files and stand-ins for useradd and testparm. No Samba, no root.

    tests/samba_setup.py
"""
import os
from pathlib import Path
import pwd
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SETUP = os.environ.get('WIN4WINE_SAMBA_SETUP', str(ROOT / '.local/bridge/samba-setup'))
BEGIN = '# win4wine: begin (session/samba-setup.c)'
USER = pwd.getpwuid(os.getuid() or 65534).pw_name


def configure(text, user='cr'):
    return subprocess.run([SETUP, '--configure', user], input=text, capture_output=True, text=True, check=True).stdout


def restore(text):
    return subprocess.run([SETUP, '--restore'], input=text, capture_output=True, text=True, check=True).stdout


def polkit_rule(user):
    return subprocess.run([SETUP, '--rule', user], capture_output=True, text=True, check=True).stdout

# The shape of Debian's smb.conf.
DEBIAN = '''#
# Sample configuration file
[global]
   workgroup = WORKGROUP
;   interfaces = eth0
   map to guest = bad user

#======================= Share Definitions =======================

[homes]
   comment = Home Directories
   valid users = %S

# a comment of the next section
[printers]
   path = /var/tmp

[print$]
   path = /var/lib/samba/printers

[mine]
   path = /srv/mine
'''


def active(text):
    """The lines Samba reads: (section, line)."""
    section, found = None, []
    for line in (line.strip() for line in text.split('\n')):
        if line.startswith('['):
            section = line.strip('[]')
        elif line and line[0] not in '#;':
            found.append((section, line))
    return found


class Configuring(unittest.TestCase):
    def test_sections(self):
        text = configure(DEBIAN, 'cr')
        sections = {section for section, _ in active(text)}
        self.assertEqual(sections, {'global', 'mine'})
        # Visitors act as their own account, whoever logs on.
        self.assertIn(('global', 'force user = win4wine-net'), active(text))
        for line in ('inherit owner = unix only', 'create mask = 0666', 'directory mask = 0777',
                     'hide unreadable = yes', 'wide links = no', 'ea support = no'):
            self.assertIn(('global', line), active(text))
        self.assertIn(('global', 'map to guest = bad user'), active(text))
        # The sharing user is never the guest account too (see samba_setup.py).
        self.assertFalse([line for _, line in active(text) if line.startswith('guest account')])
        self.assertIn(('global', 'load printers = no'), active(text))
        self.assertIn(('global', 'veto files = /.*/'), active(text))
        self.assertIn(('global', 'workgroup = WORKGROUP'), active(text))

    def test_again(self):
        once = configure(DEBIAN, 'cr')
        self.assertEqual(configure(once, 'cr'), once)
        self.assertEqual(once.count(BEGIN), 1)

    def test_the_python_version_s_block_is_replaced(self):
        # What session/samba_setup.py wrote: its marker named that file.
        old = configure(DEBIAN).replace(BEGIN, '# win4wine: begin (session/samba_setup.py)')
        self.assertEqual(restore(old), DEBIAN)
        self.assertEqual(configure(old), configure(DEBIAN))

    def test_restore(self):
        for text in (DEBIAN, '[global]\n   a = b\n', '[global]\n   a = b', '[share]\n   path = /x\n', ''):
            with self.subTest(text=text[:20]):
                made = configure(text, 'cr')
                self.assertIn(('global', 'force user = win4wine-net'), active(made))
                restored = restore(made)
                self.assertEqual([line for line in active(restored)], active(text))
        self.assertEqual(restore(configure(DEBIAN, 'cr')), DEBIAN)

    def test_rule(self):
        rule = polkit_rule('cr')
        d = 'd' if '"smbd.service"' in rule else ''  # Debian's names, where its Samba is installed
        for needed in (f'"smb{d}.service"', f'"nmb{d}.service"', '"start"', '"stop"', 'subject.user == "cr"',
                       'subject.local', 'subject.active'):
            self.assertIn(needed, rule)
        self.assertNotIn('manage-unit-files', rule)

    def test_user(self):
        with tempfile.TemporaryDirectory() as root:
            conf = Path(root) / 'etc/samba/smb.conf'
            conf.parent.mkdir(parents=True)
            conf.write_text(DEBIAN)

            def check(name):
                return subprocess.run([SETUP, '--root', root, '--user', name, '--check'],
                                      capture_output=True).returncode
            if os.getuid():
                self.assertEqual(check(USER), 1)   # needed: a good name
            for name in ('root', 'no-such-user-here', 'a"b', 'a\nb', ''):
                done = subprocess.run([SETUP, '--root', root, '--user', name], capture_output=True, text=True)
                self.assertEqual(done.returncode, 1, repr(name))
                self.assertEqual(conf.read_text(), DEBIAN)


# useradd's stand-in: it notes its call and adds the account to the passwd file.
USERADD = r"""import sys
from pathlib import Path
here = Path(sys.argv[0]).resolve().parent
with open(here / 'calls', 'a') as log:
    log.write(' '.join(sys.argv[1:]) + '\n')
with open(here / 'passwd', 'a') as passwd:
    passwd.write(f'{sys.argv[-1]}:x:996:989:visitors:/nonexistent:/usr/sbin/nologin\n')
"""
# testparm's: it keeps what it was shown, and refuses when "refuse" is there.
TESTPARM = r"""import sys
from pathlib import Path
here = Path(sys.argv[0]).resolve().parent
assert sys.argv[1] == '-s'
(here / 'checked').write_text(Path(sys.argv[2]).read_text())
if (here / 'refuse').exists():
    sys.exit('testparm says no')
"""


class Machine(unittest.TestCase):
    """A root folder with Debian's smb.conf, and the programs' stand-ins."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.conf = self.root / 'etc/samba/smb.conf'
        self.original = self.conf.with_name('smb.conf.win4wine-orig')
        self.rule = self.root / 'etc/polkit-1/rules.d/50-win4wine-samba.rules'
        self.conf.parent.mkdir(parents=True)
        self.conf.write_text(DEBIAN)
        self.tools = self.root / 'tools'
        self.tools.mkdir()
        for name, text in (('useradd', USERADD), ('testparm', TESTPARM)):
            (self.tools / name).write_text(f'#!{sys.executable}\n' + text)
            (self.tools / name).chmod(0o755)
        (self.tools / 'passwd').write_text('root:x:0:0:root:/root:/bin/bash\n')
        (self.tools / 'group').write_text('root:x:0:\nwin4wine-net:x:989:\nusers:x:100:someone\n')
        self.options = ['--testparm', str(self.tools / 'testparm')]

    def with_account(self):
        self.options += ['--passwd', str(self.tools / 'passwd'), '--group', str(self.tools / 'group'),
                         '--useradd', str(self.tools / 'useradd')]

    def run_setup(self, *options, user=USER):
        return subprocess.run([SETUP, '--root', str(self.root), *self.options, *(['--user', user] if user else []),
                               *options], capture_output=True, text=True)

    def needed(self):
        code = self.run_setup('--check').returncode
        self.assertIn(code, (0, 1))
        return code == 1

    def apply(self):
        """Whether it changed anything."""
        done = self.run_setup()
        self.assertEqual(done.returncode, 0, done.stderr)
        return 'set up already' not in done.stdout

    def calls(self):
        path = self.tools / 'calls'
        return path.read_text().splitlines() if path.exists() else []


class Account(Machine):
    def setUp(self):
        super().setUp()
        self.with_account()

    def test_created_before_the_settings_and_checked(self):
        self.assertTrue(self.needed())
        self.assertTrue(self.apply())
        self.assertEqual(self.calls(), ['--system --user-group --no-create-home --home-dir /nonexistent --shell '
                                        '/usr/sbin/nologin --comment win4wine network visitors win4wine-net'])
        self.assertFalse(self.needed())
        self.assertFalse(self.apply())
        self.assertEqual(len(self.calls()), 1)

    def test_needed_for_the_account_alone(self):
        self.conf.write_text(configure(DEBIAN))
        self.rule.parent.mkdir(parents=True)
        self.rule.write_text(polkit_rule(USER))
        self.assertTrue(self.needed())
        with open(self.tools / 'passwd', 'a') as passwd:
            passwd.write('win4wine-net:x:996:989::/nonexistent:/usr/sbin/nologin\n')
        self.assertFalse(self.needed())

    def test_other_groups_stop_before_any_change(self):
        with open(self.tools / 'passwd', 'a') as passwd:
            passwd.write('win4wine-net:x:996:989::/nonexistent:/usr/sbin/nologin\n')
        (self.tools / 'group').write_text('win4wine-net:x:989:\nusers:x:100:someone,win4wine-net\n')
        done = self.run_setup()
        self.assertEqual(done.returncode, 1)
        self.assertIn('is in other groups (100)', done.stderr)
        self.assertEqual(self.conf.read_text(), DEBIAN)
        self.assertFalse(self.rule.exists())

    def test_an_old_visitor_is_needed_to_change(self):
        # Samba set up before this change had "force user = cr": --check says so.
        self.conf.write_text(DEBIAN.replace('[global]', '[global]\n   force user = cr', 1))
        with open(self.tools / 'passwd', 'a') as passwd:
            passwd.write('win4wine-net:x:996:989::/nonexistent:/usr/sbin/nologin\n')
        self.assertTrue(self.needed())


class Applying(Machine):
    def test_apply_and_undo(self):
        self.assertTrue(self.needed())
        self.assertTrue(self.apply())
        self.assertEqual((self.tools / 'checked').read_text(), self.conf.read_text())
        self.assertEqual(self.conf.read_text(), configure(DEBIAN))
        self.assertEqual(self.conf.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.original.read_text(), DEBIAN)
        self.assertEqual(self.rule.read_text(), polkit_rule(USER))
        self.assertFalse(self.needed())
        self.assertFalse(self.apply())
        self.assertEqual(self.calls(), [], 'no account is made on a made-up root')
        done = self.run_setup('--undo', user=None)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.conf.read_text(), DEBIAN)
        self.assertFalse(self.rule.exists())

    def test_refused(self):
        (self.tools / 'refuse').write_text('')
        done = self.run_setup()
        self.assertEqual(done.returncode, 1)
        self.assertIn('testparm says no', done.stderr)
        self.assertEqual(self.conf.read_text(), DEBIAN)
        self.assertFalse(self.rule.exists())
        self.assertEqual(sorted(p.name for p in self.conf.parent.iterdir()), ['smb.conf', 'smb.conf.win4wine-orig'])

    def test_no_samba(self):
        self.conf.unlink()
        done = self.run_setup('--check')
        self.assertEqual(done.returncode, 1)
        self.assertIn('is samba installed?', done.stderr)
        self.assertEqual(self.run_setup().returncode, 1)


if __name__ == '__main__':
    if not os.access(SETUP, os.X_OK):
        sys.exit(f'{SETUP} is not built (bridge-wm/build.sh)')
    unittest.main()
