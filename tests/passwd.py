#!/usr/bin/env python3
"""greeter/passwd.c answers passwd's questions: with a stand-in for passwd, which
asks as PAM does and writes down what it is told. Needs gcc and GLib's development files.

    tests/passwd.py
"""
import ctypes
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
STAND_IN = """#!/bin/bash
echo "Changing password for anna." >&2
while IFS= read -r -u 3 question; do
    printf '%s' "$question" >&2
    IFS= read -r answer || { echo >&2; echo "passwd: Authentication token manipulation error" >&2; exit 10; }
    printf '%s\\n' "$answer" >> "$HERE/answers"
    echo >&2
done 3< "$HERE/questions"
[[ ! -f $HERE/fails ]] || { cat "$HERE/fails" >&2; exit 10; }
"""


class Passwd(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temporary.cleanup)
        cls.dir = Path(temporary.name)
        flags = subprocess.run(['pkg-config', '--cflags', '--libs', 'glib-2.0'], check=True, capture_output=True,
                               text=True).stdout.split()
        subprocess.run(['gcc', '-std=gnu11', '-shared', '-fPIC', '-o', str(cls.dir / 'libtest.so'),
                        str(ROOT / 'greeter/passwd.c'), *flags], check=True)
        cls.library = ctypes.CDLL(str(cls.dir / 'libtest.so'))
        (cls.dir / 'passwd').write_text(STAND_IN)
        (cls.dir / 'passwd').chmod(0o755)
        os.environ.update(PATH=f'{cls.dir}:{os.environ["PATH"]}', HERE=str(cls.dir))

    def change(self, questions, fails=''):
        """What passwd was told, and the problem (None: changed)."""
        (self.dir / 'questions').write_text(''.join(q + '\n' for q in questions))
        (self.dir / 'answers').write_text('')
        (self.dir / 'fails').unlink(missing_ok=True)
        if fails:
            (self.dir / 'fails').write_text(fails)
        problem = ctypes.c_char_p()
        done = self.library.password_change(b'old', b'new pw', ctypes.byref(problem))
        self.assertEqual(bool(done), problem.value is None)
        return (self.dir / 'answers').read_text().splitlines(), problem.value

    def test_with_a_password(self):
        self.assertEqual(self.change(['Current password: ', 'New password: ', 'Retype new password: ']),
                         (['old', 'new pw', 'new pw'], None))
        self.assertEqual(self.change(['(current) UNIX password: ', 'Enter new UNIX password: ',
                                      'Retype new UNIX password: ']), (['old', 'new pw', 'new pw'], None))

    def test_without_one(self):
        self.assertEqual(self.change(['New password: ', 'Retype new password: ']), (['new pw', 'new pw'], None))

    def test_refused(self):
        # It asks again after a bad new password: no third answer.
        told, problem = self.change(['Current password: ', 'New password: ', 'Retype new password: ', 'New password: '])
        self.assertEqual(told, ['old', 'new pw', 'new pw'])
        self.assertEqual(problem, b'Authentication token manipulation error')
        told, problem = self.change(['Current password: '], 'You must choose a longer password.\n')
        self.assertEqual(problem, b'You must choose a longer password.')


if __name__ == '__main__':
    unittest.main()
