#!/usr/bin/env python3
"""tests/lib/posix_acl.py on temporary folders: the mask, named users, default ACLs and can_pass. No Wine,
no root. Skipped where the file system has no POSIX ACLs.

    tests/posix_acl.py
"""
import importlib.util
import os
from pathlib import Path
import shutil
import stat
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('posix_acl', ROOT / 'tests/lib/posix_acl.py')
acl = importlib.util.module_from_spec(spec)
spec.loader.exec_module(acl)

NOBODY = 65534  # a made-up visitor account
USER_OBJ, USER, GROUP_OBJ, OTHER, MASK = acl.USER_OBJ, acl.USER, acl.GROUP_OBJ, acl.OTHER, acl.MASK


class PosixAclTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix='posix-acl-test-')
        probe = os.path.join(cls.dir, 'probe')
        os.mkdir(probe)
        try:
            acl.set_user(probe, NOBODY, 1)
        except OSError as e:
            shutil.rmtree(cls.dir)
            raise unittest.SkipTest('no POSIX ACLs here: %s' % os.strerror(e.errno))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, ignore_errors=True)

    def folder(self, name, mode):
        path = os.path.join(self.dir, name)
        os.mkdir(path)
        os.chmod(path, mode)
        return path

    def test_named_user_sets_the_mask_and_the_group_bits(self):
        f = self.folder('mask', 0o700)
        acl.set_user(f, NOBODY, 1)
        self.assertEqual(stat.S_IMODE(os.stat(f).st_mode), 0o710)
        self.assertIn((USER, NOBODY, 1), acl.read(f))
        self.assertIn((MASK, None, 1), acl.read(f))

    def test_chmod_switches_the_named_user_off_until_set_again(self):
        f = self.folder('chmod', 0o700)
        acl.set_user(f, NOBODY, 1)
        os.chmod(f, 0o700)
        self.assertFalse(acl.can_pass(f, NOBODY, []))
        acl.set_user(f, NOBODY, 1)
        self.assertTrue(acl.can_pass(f, NOBODY, []))

    def test_removing_the_last_named_user_gives_back_the_mode_and_no_attribute(self):
        f = self.folder('remove', 0o700)
        acl.set_user(f, NOBODY, 1)
        acl.set_user(f, NOBODY, 0)
        self.assertEqual(stat.S_IMODE(os.stat(f).st_mode), 0o700)
        with self.assertRaises(OSError):
            os.getxattr(f, acl.ACCESS)

    def test_read_without_attribute_gives_the_mode(self):
        f = self.folder('mode', 0o750)
        self.assertEqual(acl.read(f), [(USER_OBJ, None, 7), (GROUP_OBJ, None, 5), (OTHER, None, 0)])
        self.assertEqual(acl.read(f, acl.DEFAULT), [])

    def test_default_acl_makes_new_files_private_whatever_the_umask(self):
        f = self.folder('default', 0o755)
        acl.write(f, [(USER_OBJ, None, 7), (GROUP_OBJ, None, 0), (OTHER, None, 0)], acl.DEFAULT)
        old = os.umask(0o022)
        try:
            child_file = os.path.join(f, 'file')
            fd = os.open(child_file, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o666)
            os.close(fd)
            child_dir = os.path.join(f, 'sub')
            os.mkdir(child_dir, 0o777)
        finally:
            os.umask(old)
        self.assertEqual(stat.S_IMODE(os.stat(child_file).st_mode), 0o600)
        self.assertEqual(stat.S_IMODE(os.stat(child_dir).st_mode), 0o700)
        self.assertEqual(acl.read(child_dir, acl.DEFAULT), acl.read(f, acl.DEFAULT))

    def test_an_empty_default_acl_removes_the_attribute(self):
        f = self.folder('empty-default', 0o755)
        acl.write(f, [(USER_OBJ, None, 7), (GROUP_OBJ, None, 5), (OTHER, None, 5)], acl.DEFAULT)
        acl.write(f, [], acl.DEFAULT)
        self.assertEqual(acl.read(f, acl.DEFAULT), [])

    def test_can_pass_for_owner_named_user_group_and_other(self):
        f = self.folder('pass', 0o701)
        gid = os.stat(f).st_gid
        self.assertTrue(acl.can_pass(f, os.getuid(), []))   # the owner, by USER_OBJ
        self.assertTrue(acl.can_pass(f, NOBODY, []))         # other has x
        self.assertFalse(acl.can_pass(f, NOBODY, [gid]))     # the group matches and has no x: refused
        acl.set_user(f, NOBODY, 4)                           # a named entry without x decides by itself
        self.assertFalse(acl.can_pass(f, NOBODY, []))
        acl.set_user(f, NOBODY, 1)
        self.assertTrue(acl.can_pass(f, NOBODY, []))

    def test_a_write_needs_the_base_entries_and_no_duplicates(self):
        f = self.folder('bad', 0o755)
        with self.assertRaises(ValueError):
            acl.write(f, [(USER_OBJ, None, 7), (GROUP_OBJ, None, 5)])
        with self.assertRaises(ValueError):
            acl.write(f, [(USER_OBJ, None, 7), (GROUP_OBJ, None, 5), (OTHER, None, 5), (OTHER, None, 0)])
        self.assertEqual(stat.S_IMODE(os.stat(f).st_mode), 0o755)


if __name__ == '__main__':
    unittest.main()
