#!/usr/bin/env python3
"""tools/share-rights.py on a made-up share under a temporary folder. Changes modes there: run it in a container
or virtual machine, not on the computer that works on the change.

    tests/share_rights.py
"""
import importlib.util
import io
import os
from pathlib import Path
import stat
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('share_rights', ROOT / 'tools/share-rights.py')
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)


def make(path, mode, text='x'):
    path.write_text(text)
    os.chmod(path, mode)
    return path


class Share(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.share = Path(temporary.name).resolve() / 'Holiday Photos'
        self.share.mkdir()
        os.chmod(self.share, 0o755)
        self.a = make(self.share / 'a.txt', 0o600)          # others cannot read it: listed
        self.b = make(self.share / 'b.txt', 0o644)          # others can: not listed
        self.dot = make(self.share / '.hidden', 0o600)      # a dot name: left out
        (self.share / 'link').symlink_to(self.a)            # a symbolic link: left out
        self.sub = self.share / 'sub'
        self.sub.mkdir()
        os.chmod(self.sub, 0o700)                           # others cannot pass it: listed
        self.c = make(self.sub / 'c.txt', 0o640)            # others cannot read it: listed
        self.elsewhere = make(Path(temporary.name) / 'outside.txt', 0o600)

    def found(self, **more):
        return sorted(tool.unreadable(str(self.share), **more))

    def test_list(self):
        self.assertEqual(self.found(), [(str(self.a), 0o600), (str(self.sub), 0o700), (str(self.c), 0o640)])

    def test_other_users_are_left_out(self):
        self.assertEqual(self.found(uid=os.getuid() + 1), [])

    def test_no_fix_changes_nothing(self):
        out = io.StringIO()
        with redirect_stdout(out), mock.patch('builtins.input', side_effect=AssertionError('asked')):
            self.assertEqual(tool.main([str(self.share)]), 0)
        self.assertIn('3 files and folders that visitors cannot read', out.getvalue())
        self.assertEqual(stat.S_IMODE(os.stat(self.a).st_mode), 0o600)

    def test_fix_after_an_answer(self):
        with redirect_stdout(io.StringIO()), mock.patch('builtins.input', return_value='y') as asked:
            tool.main(['--fix', str(self.share)])
        self.assertEqual(asked.call_count, 1)  # once per share
        self.assertEqual(stat.S_IMODE(os.stat(self.a).st_mode), 0o644)
        self.assertEqual(stat.S_IMODE(os.stat(self.c).st_mode), 0o644)
        self.assertEqual(stat.S_IMODE(os.stat(self.sub).st_mode), 0o755)
        self.assertEqual(stat.S_IMODE(os.stat(self.dot).st_mode), 0o600)
        self.assertEqual(stat.S_IMODE(os.stat(self.elsewhere).st_mode), 0o600)
        self.assertEqual(self.found(), [])

    def test_no_answer_changes_nothing(self):
        for answer in ('n', '', 'no'):
            with self.subTest(answer=answer), redirect_stdout(io.StringIO()), \
                    mock.patch('builtins.input', return_value=answer):
                tool.main(['--fix', str(self.share)])
            self.assertEqual(stat.S_IMODE(os.stat(self.a).st_mode), 0o600)
        with redirect_stdout(io.StringIO()), mock.patch('builtins.input', side_effect=EOFError):
            tool.main(['--fix', str(self.share)])
        self.assertEqual(stat.S_IMODE(os.stat(self.a).st_mode), 0o600)

    def test_prompt(self):
        with redirect_stdout(io.StringIO()), mock.patch('builtins.input', return_value='n') as asked:
            tool.main(['--fix', str(self.share)])
        self.assertEqual(asked.call_args.args[0], f'Let visitors read 3 files and folders in {self.share}? [y/N] ')

    def test_shares_from_the_usershare_folder(self):
        directory = self.share.parent / 'usershares'
        directory.mkdir()
        (directory / 'photos').write_text(f'path={self.share}\nusershare_acl=S-1-1-0:R\n')
        (directory / ':tmpXYZ').write_text('path=/nowhere\n')
        self.assertEqual(tool.shares(str(directory)), [str(self.share)])

    def test_not_a_folder(self):
        err = io.StringIO()
        with redirect_stdout(io.StringIO()), mock.patch('sys.stderr', err):
            self.assertEqual(tool.main([str(self.elsewhere)]), 1)
        self.assertIn('not a folder', err.getvalue())


if __name__ == '__main__':
    unittest.main()
