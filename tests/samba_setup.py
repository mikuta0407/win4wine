#!/usr/bin/env python3
"""session/samba_setup.py on a made-up root folder. No Samba, no root.

    tests/samba_setup.py
"""
import importlib.util
import os
from pathlib import Path
import pwd
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('samba_setup', ROOT / 'session/samba_setup.py')
setup = importlib.util.module_from_spec(spec)
spec.loader.exec_module(setup)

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
        text = setup.configure(DEBIAN, 'cr')
        sections = {section for section, _ in active(text)}
        self.assertEqual(sections, {'global', 'mine'})
        self.assertIn(('global', 'force user = cr'), active(text))
        self.assertIn(('global', 'map to guest = bad user'), active(text))
        # The sharing user is never the guest account too (see samba_setup.py).
        self.assertFalse([line for _, line in active(text) if line.startswith('guest account')])
        self.assertIn(('global', 'load printers = no'), active(text))
        self.assertIn(('global', 'veto files = /.*/'), active(text))
        self.assertIn(('global', 'workgroup = WORKGROUP'), active(text))

    def test_again(self):
        once = setup.configure(DEBIAN, 'cr')
        self.assertEqual(setup.configure(once, 'cr'), once)
        # Another user takes the first one's place.
        other = setup.configure(once, 'other')
        self.assertNotIn('force user = cr\n', other)
        self.assertEqual(other.count(setup.BEGIN), 1)

    def test_restore(self):
        for text in (DEBIAN, '[global]\n   a = b\n', '[global]\n   a = b', '[share]\n   path = /x\n', ''):
            with self.subTest(text=text[:20]):
                made = setup.configure(text, 'cr')
                self.assertIn(('global', 'force user = cr'), active(made))
                restored = setup.restore(made)
                self.assertEqual([line for line in active(restored)], active(text))
        self.assertEqual(setup.restore(setup.configure(DEBIAN, 'cr')), DEBIAN)

    def test_rule(self):
        rule = setup.polkit_rule('cr')
        for needed in ('"smbd.service"', '"nmbd.service"', '"start"', '"stop"', 'subject.user == "cr"',
                       'subject.local', 'subject.active'):
            self.assertIn(needed, rule)
        self.assertNotIn('manage-unit-files', rule)

    def test_user(self):
        me = pwd.getpwuid(os.getuid()).pw_name
        if os.getuid():
            self.assertEqual(setup.check_user(me), me)
        for name in ('root', 'no-such-user-here', 'a"b', 'a\nb', ''):
            with self.assertRaises(SystemExit, msg=repr(name)):
                setup.check_user(name)


class Applying(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.files = setup.Files(temporary.name)
        self.files.conf.parent.mkdir(parents=True)
        self.files.conf.write_text(DEBIAN)
        self.checked = []

    def apply(self):
        return setup.apply(self.files, 'cr', lambda path: self.checked.append(path.read_text()))

    def test_apply_and_undo(self):
        self.assertTrue(setup.needed(self.files, 'cr'))
        self.assertTrue(self.apply())
        self.assertEqual(self.checked, [self.files.conf.read_text()])
        self.assertEqual(self.files.original.read_text(), DEBIAN)
        self.assertEqual(self.files.rule.read_text(), setup.polkit_rule('cr'))
        self.assertFalse(setup.needed(self.files, 'cr'))
        self.assertFalse(self.apply())
        setup.undo(self.files)
        self.assertEqual(self.files.conf.read_text(), DEBIAN)
        self.assertFalse(self.files.rule.exists())

    def test_refused(self):
        def refuse(path):
            raise SystemExit('testparm says no')
        with self.assertRaises(SystemExit):
            setup.apply(self.files, 'cr', refuse)
        self.assertEqual(self.files.conf.read_text(), DEBIAN)
        self.assertFalse(self.files.rule.exists())
        self.assertEqual(sorted(p.name for p in self.files.conf.parent.iterdir()),
                         ['smb.conf', 'smb.conf.lunaticos-orig'])

    def test_no_samba(self):
        self.files.conf.unlink()
        with self.assertRaises(SystemExit):
            setup.needed(self.files, 'cr')


if __name__ == '__main__':
    unittest.main()
