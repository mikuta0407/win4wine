#!/usr/bin/env python3
"""session/account_setup.py on a made-up root folder: the helper's copy, the
polkit action and rule, what --check sees and what --undo takes back. No root.

    tests/account_setup.py
"""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('account_setup', ROOT / 'session/account_setup.py')
setup = importlib.util.module_from_spec(spec)
spec.loader.exec_module(setup)


class Accounts(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.source = self.root / 'account_root.py'
        self.source.write_text('print("helper")\n')
        self.files = setup.Files(self.root / 'system', self.source)

    def test_apply_and_check(self):
        self.assertTrue(setup.needed(self.files, 'tester'))
        self.assertTrue(setup.apply(self.files, 'tester'))
        helper = self.files.path(setup.HELPER)
        self.assertEqual(helper.read_text(), 'print("helper")\n')
        self.assertEqual(helper.stat().st_mode & 0o777, 0o755)
        action = self.files.path(setup.ACTION).read_text()
        self.assertIn('org.lunaticos.account', action)
        # One password for the changes of a wizard (session/account.py's keeper).
        self.assertIn('<allow_active>auth_admin_keep</allow_active>', action)
        self.assertIn('<allow_any>no</allow_any>', action)
        self.assertIn('subject.user == "tester"', self.files.path(setup.RULE).read_text())
        self.assertIn('subject.isInGroup("sudo")', self.files.path(setup.RULE).read_text())
        self.assertFalse(setup.needed(self.files, 'tester'))
        self.assertFalse(setup.apply(self.files, 'tester'))

    def test_changed_helper_is_installed_again(self):
        setup.apply(self.files, 'tester')
        self.source.write_text('print("changed")\n')
        self.assertTrue(setup.needed(self.files, 'tester'))
        self.assertTrue(setup.apply(self.files, 'tester'))
        self.assertEqual(self.files.path(setup.HELPER).read_text(), 'print("changed")\n')

    def test_another_user_changes_the_rule(self):
        setup.apply(self.files, 'tester')
        self.assertTrue(setup.needed(self.files, 'anna'))
        setup.apply(self.files, 'anna')
        self.assertIn('subject.user == "anna"', self.files.path(setup.RULE).read_text())

    def test_undo(self):
        setup.apply(self.files, 'tester')
        setup.undo(self.files)
        for name in (setup.HELPER, setup.ACTION, setup.RULE):
            self.assertFalse(self.files.path(name).exists(), name)
        self.assertTrue(setup.needed(self.files, 'tester'))
        setup.undo(self.files)  # nothing there to take back: no error

    def test_user_names(self):
        with self.assertRaises(SystemExit):
            setup.check_user('Bad Name')
        with self.assertRaises(SystemExit):
            setup.check_user('no-such-user-lunaticos')
        with self.assertRaises(SystemExit):
            setup.check_user('root')


if __name__ == '__main__':
    unittest.main()
