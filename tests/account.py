#!/usr/bin/env python3
"""session/account.py with a fake pkexec on a made-up PATH: no root, no polkit,
no accounts changed. The fake records its arguments and stdin, and answers as
the helper does, or as pkexec does when it refuses.

    tests/account.py
"""
import importlib.util
import io
import os
from pathlib import Path
import stat
import sys
import tempfile
import unittest
from contextlib import redirect_stderr

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'session'))
spec = importlib.util.spec_from_file_location('account_helper', ROOT / 'session/account.py')
account = importlib.util.module_from_spec(spec)
spec.loader.exec_module(account)

FAKE = '''#!/bin/sh
# A stand-in for pkexec: records its arguments and stdin, then answers as told.
printf '%s\\n' "$@" > "$RECORD.argv"
cat > "$RECORD.stdin"
case "$FAKE_MODE" in
    refuse) exit 126 ;;
    missing) exit 127 ;;
    garbage) echo "something else"; exit 0 ;;
    error) printf 'error\\n2221\\nThere is no account nobody\\n'; exit 0 ;;
    *) echo ok; exit 0 ;;
esac
'''


class Pkexec(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        fake = self.dir / 'bin/pkexec'
        fake.parent.mkdir()
        fake.write_text(FAKE)
        fake.chmod(fake.stat().st_mode | stat.S_IXUSR)
        self.record = self.dir / 'record'
        saved = dict(os.environ)
        self.addCleanup(lambda: (os.environ.clear(), os.environ.update(saved)))
        os.environ['PATH'] = f'{fake.parent}:{os.environ.get("PATH", "")}'
        os.environ['RECORD'] = str(self.record)

    def run_request(self, request, mode=''):
        os.environ['FAKE_MODE'] = mode
        return account.answer(request).split('\n')

    def argv(self):
        return self.record.with_name('record.argv').read_text().split('\n')[:-1]

    def stdin(self):
        return self.record.with_name('record.stdin').read_text()

    def test_each_operation(self):
        self.assertEqual(self.run_request({'op': 'add', 'name': 'anna', 'fullname': 'Anna Lee',
                                           'password': 'pw one'}), ['ok', ''])
        self.assertEqual(self.argv(), ['--disable-internal-agent', account.HELPER, 'add', 'anna', 'Anna Lee'])
        self.assertEqual(self.stdin(), 'pw one')
        self.run_request({'op': 'delete', 'name': 'anna'})
        self.assertEqual(self.argv(), ['--disable-internal-agent', account.HELPER, 'delete', 'anna'])
        self.assertEqual(self.stdin(), '')
        self.run_request({'op': 'password', 'name': 'anna', 'password': 'x y'})
        self.assertEqual(self.argv()[-2:], ['password', 'anna'])
        self.assertEqual(self.stdin(), 'x y')
        self.run_request({'op': 'fullname', 'name': 'anna', 'fullname': 'Anna'})
        self.assertEqual(self.argv()[-3:], ['fullname', 'anna', 'Anna'])
        self.run_request({'op': 'group', 'action': 'remove', 'group': 'sudo', 'name': 'anna'})
        self.assertEqual(self.argv()[-4:], ['group', 'remove', 'sudo', 'anna'])

    def test_names_in_lower_case(self):
        # XP's names have no case: "Anna" in the wizard is the Linux user anna.
        for request, argv in (({'op': 'add', 'name': 'Anna', 'fullname': 'Anna Lee', 'password': 'Pw'},
                               ['add', 'anna', 'Anna Lee']),
                              ({'op': 'delete', 'name': 'ANNA'}, ['delete', 'anna']),
                              ({'op': 'password', 'name': 'Anna', 'password': 'Pw'}, ['password', 'anna']),
                              ({'op': 'fullname', 'name': 'Anna', 'fullname': 'ANNA'}, ['fullname', 'anna', 'ANNA']),
                              ({'op': 'group', 'action': 'add', 'group': 'sudo', 'name': 'Anna'},
                               ['group', 'add', 'sudo', 'anna'])):
            self.assertEqual(self.run_request(request), ['ok', ''], request)
            self.assertEqual(self.argv()[2:], argv, request)
            # The password and the full name keep their capitals.
            self.assertEqual(self.stdin(), request.get('password', ''), request)

    def test_no_password_on_a_command_line(self):
        self.run_request({'op': 'add', 'name': 'anna', 'fullname': 'A', 'password': 'Secret 1 !'})
        self.assertNotIn('Secret 1 !', self.argv())
        self.assertEqual(self.stdin(), 'Secret 1 !')

    def test_names_refused_before_pkexec(self):
        for request in ({'op': 'add', 'name': 'Bad Name', 'fullname': 'x', 'password': 'p'},
                        {'op': 'delete', 'name': ''},
                        {'op': 'fullname', 'name': 'anna', 'fullname': 'a:b'},
                        {'op': 'add', 'name': 'anna', 'fullname': 'a,b', 'password': 'p'},
                        {'op': 'add', 'name': 'anna', 'fullname': 'x', 'password': ''},
                        {'op': 'password', 'name': 'anna', 'password': 'a\nb'},
                        {'op': 'group', 'action': 'add', 'group': 'root', 'name': 'anna'},
                        {'op': 'group', 'action': 'upgrade', 'group': 'sudo', 'name': 'anna'},
                        {'op': 'rename', 'name': 'anna'}):
            reply = self.run_request(request)
            self.assertEqual(reply[0], 'error', request)
            self.assertIn(reply[1], {str(account.BAD_USERNAME), str(account.INVALID_PARAMETER),
                                     str(account.PASSWORD_TOO_SHORT)}, request)
        self.assertFalse(self.record.with_name('record.argv').exists())

    def test_pkexec_refuses(self):
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'}, 'refuse')[:2],
                         ['error', str(account.ACCESS_DENIED)])

    def test_helper_missing(self):
        # pkexec says 127 for a missing helper, and for a refusal: the helper's file tells them apart.
        saved, account.HELPER = account.HELPER, str(self.dir / 'no-such-helper')
        self.addCleanup(setattr, account, 'HELPER', saved)
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'}, 'missing')[:2],
                         ['error', str(account.NOT_SUPPORTED)])

    def test_refused_as_127(self):
        saved, account.HELPER = account.HELPER, str(self.dir / 'helper')
        self.addCleanup(setattr, account, 'HELPER', saved)
        (self.dir / 'helper').write_text('')
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'}, 'missing')[:2],
                         ['error', str(account.ACCESS_DENIED)])

    def test_no_pkexec(self):
        os.environ['PATH'] = str(self.dir / 'nothing')
        self.assertEqual(account.answer({'op': 'delete', 'name': 'anna'}).split('\n')[:2],
                         ['error', str(account.NOT_SUPPORTED)])

    def test_helper_refusal_passes_on(self):
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'nobody'}, 'error'),
                         ['error', '2221', 'There is no account nobody', ''])

    def test_garbage_answer(self):
        self.assertEqual(self.run_request({'op': 'delete', 'name': 'anna'}, 'garbage')[:2],
                         ['error', str(account.UNEXP_NET_ERR)])

    def test_request_file(self):
        request, result = self.dir / 'request', self.dir / 'result'
        request.write_text(f'op=delete\nname=anna\nresult={result}\n')
        os.environ['FAKE_MODE'] = ''
        log = io.StringIO()
        with redirect_stderr(log):
            account.main(str(request))
        self.assertFalse(request.exists())
        self.assertEqual(result.read_text(), 'ok\n')
        self.assertIn("'anna'", log.getvalue())


if __name__ == '__main__':
    unittest.main()
