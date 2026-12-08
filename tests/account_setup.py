#!/usr/bin/env python3
"""session/account_setup.py on a made-up root folder: the helper's copy and the
polkit action, the removal of an earlier version's rule, what --check sees and
what --undo takes back. No root.

    tests/account_setup.py
"""
import importlib.util
import os
from pathlib import Path
import pwd
import subprocess
import sys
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
        self.network_source = self.root / 'network_root.py'
        self.network_source.write_text('print("network")\n')
        self.files = setup.Files(self.root / 'system', self.source, self.network_source)

    def test_apply_and_check(self):
        self.assertTrue(setup.needed(self.files))
        self.assertTrue(setup.apply(self.files))
        helper = self.files.path(setup.HELPER)
        self.assertEqual(helper.read_text(), 'print("helper")\n')
        self.assertEqual(helper.stat().st_mode & 0o777, 0o755)
        action = self.files.path(setup.ACTION).read_text()
        self.assertIn('org.win4wine.account', action)
        # One password for the changes of a wizard (session/account.py's keeper).
        self.assertIn('<allow_active>auth_admin_keep</allow_active>', action)
        self.assertIn('<allow_any>no</allow_any>', action)
        # The Repair's helper: its own copy and action, after a password too.
        network = self.files.path(setup.NETWORK_HELPER)
        self.assertEqual(network.read_text(), 'print("network")\n')
        self.assertEqual(network.stat().st_mode & 0o777, 0o755)
        network_action = self.files.path(setup.NETWORK_ACTION).read_text()
        self.assertIn('org.win4wine.network', network_action)
        self.assertIn('<allow_active>auth_admin_keep</allow_active>', network_action)
        self.assertIn('/usr/local/libexec/win4wine-network', network_action)
        # A new installation has no rule, and nothing it writes lets anyone through.
        self.assertFalse(self.files.path(setup.OLD_RULE).exists())
        for path in (self.root / 'system').rglob('*'):
            if path.is_file():
                self.assertNotIn('polkit.Result.YES', path.read_text(), path)
        self.assertNotIn('polkit.Result.YES', setup.ACTION_TEXT)
        self.assertFalse(setup.needed(self.files))
        self.assertFalse(setup.apply(self.files))

    def old_installation(self):
        setup.apply(self.files)
        rule = self.files.path(setup.OLD_RULE)
        rule.parent.mkdir(parents=True)
        rule.write_text('polkit.addRule(function() { return polkit.Result.YES; });\n')
        return rule

    def test_the_old_rule_goes(self):
        rule = self.old_installation()
        self.assertTrue(setup.needed(self.files))
        self.assertTrue(setup.apply(self.files))
        self.assertFalse(rule.exists())
        self.assertFalse(setup.needed(self.files))

    def test_as_run(self):
        """--check says there is something to do while the rule is there."""
        def run(*options):
            return subprocess.run([sys.executable, str(ROOT / 'session/account_setup.py'), '--root',
                                   str(self.files.root), '--user', pwd.getpwuid(os.getuid() or 65534).pw_name,
                                   *options], capture_output=True, text=True)
        run()
        self.assertEqual(run('--check').returncode, 0)
        rule = self.files.path(setup.OLD_RULE)
        rule.parent.mkdir(parents=True)
        rule.write_text('old\n')
        self.assertEqual(run('--check').returncode, 1)
        self.assertTrue(rule.exists(), '--check changes nothing')
        done = run()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertFalse(rule.exists())
        self.assertEqual(run('--check').returncode, 0)

    def test_changed_helper_is_installed_again(self):
        setup.apply(self.files)
        self.source.write_text('print("changed")\n')
        self.assertTrue(setup.needed(self.files))
        self.assertTrue(setup.apply(self.files))
        self.assertEqual(self.files.path(setup.HELPER).read_text(), 'print("changed")\n')

    def test_undo(self):
        self.old_installation()
        setup.undo(self.files)
        for name in (setup.HELPER, setup.ACTION, setup.OLD_RULE):
            self.assertFalse(self.files.path(name).exists(), name)
        self.assertTrue(setup.needed(self.files))
        setup.undo(self.files)  # nothing there to take back: no error

    def test_user_names(self):
        with self.assertRaises(SystemExit):
            setup.check_user('Bad Name')
        with self.assertRaises(SystemExit):
            setup.check_user('no-such-user-win4wine')
        with self.assertRaises(SystemExit):
            setup.check_user('root')


if __name__ == '__main__':
    unittest.main()
