#!/usr/bin/env python3
"""The permission prompt apart from its window (greeter/permission.c, driven by
lines with --drive): the keyboard and the pointer, every way an attempt with
the helper ends, the ways out, and that the password goes nowhere but into the
helper's stdin, with a made-up helper. No X.

    tests/permission_drive.py ASSETS

ASSETS is extract/extract.py's output, with credui.dll and luna.msstyles. It
runs .local/bridge/xp-permission (bridge-wm/build.sh), or
$WIN4WINE_XP_PERMISSION.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = os.environ.get('WIN4WINE_XP_PERMISSION', str(ROOT / '.local/bridge/xp-permission'))
ASSETS = None
PASSWORD, WRONG = 'Find-me-42', 'Find-me-wrong-43'
COOKIE = '7-c00k1e'
WRONG_PASSWORD = 'The password is not correct. Try again.'
IDLE, GRAB_LIMIT = 120, 5

# A stand-in for polkit-agent-helper-1: MODE says what it does. It notes its
# arguments, its environment and its cookie, never what it reads after that.
HELPER = r'''
import json, os, sys, time
mode, record, user = sys.argv[1:4]
cookie = sys.stdin.readline().rstrip('\n')
with open(record, 'a') as f:
    f.write(json.dumps({'argv': sys.argv, 'env': dict(os.environ), 'pid': os.getpid(), 'cookie': cookie,
                        'user': user}) + '\n')
def say(line):
    print(line, flush=True)
def password():
    say('PAM_PROMPT_ECHO_OFF Password: ')
    return sys.stdin.readline().rstrip('\n')
if mode == 'noisy':
    sys.stderr.write('noise\n' * 300000)
    sys.stderr.flush()
    mode = 'pam'
if mode == 'pam':
    say('SUCCESS' if password() == 'Find-me-42' else 'FAILURE')
elif mode == 'locked':
    password()
    say('PAM_ERROR_MSG The account is\x1b[31m locked.')
    say('FAILURE')
elif mode == 'info':
    say('PAM_TEXT_INFO Touch the reader')
    time.sleep(60)
elif mode == 'visible':
    say('PAM_PROMPT_ECHO_ON Name: ')
    time.sleep(60)
elif mode == 'twice':
    password()
    say('PAM_PROMPT_ECHO_OFF New password: ')
    if sys.stdin.readline():
        open(record + '.twice', 'w').close()
elif mode == 'garbage':
    say('WELCOME')
    time.sleep(60)
elif mode == 'unfinished':
    password()
    sys.stdout.write('SUCCESS')
elif mode == 'hang':
    password()
    time.sleep(60)
elif mode == 'deaf':
    pass  # ends before anything
'''



class Driven:
    """A prompt driven by lines: each command answers with its state."""

    def __init__(self, test, command, request, errors):
        self.test = test
        self.process = subprocess.Popen([PROGRAM, '--assets', str(ASSETS), '--drive', '--helper', command],
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors, text=True,
                                        env=dict(os.environ, LANG='en_US.UTF-8', LC_ALL='en_US.UTF-8'))
        self.process.stdin.write(json.dumps(request) + '\n')
        self.process.stdin.flush()
        self.state = {}
        self.places = {}
        self.send('state')

    def ask(self, line):
        self.process.stdin.write(line + '\n')
        self.process.stdin.flush()
        return json.loads(self.process.stdout.readline())

    def send(self, line):
        self.state = self.ask(line)
        return self.state

    def __getattr__(self, name):
        return self.state[name]

    def place(self, name):
        """A point on the dialog's part NAME."""
        if name not in self.places:
            width, height = self.state['size']
            self.places[name] = next((x, y) for y in range(height - 1, 0, -3) for x in range(2, width, 3)
                                     if self.ask(f'target {x} {y}') == name)
        return self.places[name]

    # As the window passes things on.
    def shown(self):
        self.send('shown')

    def grabbed(self):
        self.send('grabbed')

    def key(self, name, character=''):
        self.send(f'key {name} {character}' if character else f'key {name}')

    def motion(self, x, y):
        self.send(f'motion {x} {y}')

    def press(self, x, y):
        self.send(f'press {x} {y}')

    def release(self, x, y):
        self.send(f'release {x} {y}')

    def tick(self):
        self.send('tick')

    def advance(self, seconds):
        self.send(f'advance {seconds}')

    def stop(self):
        self.send('stop')

    def read(self, seconds=0.05):
        self.send(f'wait {seconds}')

    def close(self):
        if self.process.poll() is None:
            self.process.stdin.close()
            self.process.wait(timeout=10)
        self.process.stdout.close()


class Prompted(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        (self.root / 'helper.py').write_text(HELPER)
        self.record = self.root / 'record'
        self.errors = open(self.root / 'errors', 'w+')
        self.addCleanup(self.errors.close)
        self.prompts = []

    def tearDown(self):
        for prompt in self.prompts:
            prompt.close()
        for text in (self.log(), json.dumps(self.records())):
            self.assertNotIn(PASSWORD, text)
            self.assertNotIn(WRONG, text)
        self.assertNotIn(COOKIE, self.log())

    def log(self):
        self.errors.flush()
        return (self.root / 'errors').read_text()

    def prompt(self, mode='pam', ready=True, command=None, users=('anna', 'ben')):
        command = command or f'{sys.executable} {self.root / "helper.py"} {mode} {self.record}'
        request = {'cookie': COOKIE, 'message': 'Authentication is required to start ‘bluetooth.service’.',
                   'action': 'Manage system services or other units', 'program': 'systemctl',
                   'users': [{'uid': 1000 + i, 'name': name, 'fullname': ''} for i, name in enumerate(users)]}
        prompt = Driven(self, command, request, self.errors)
        self.prompts.append(prompt)
        prompt.shown()
        if ready:
            prompt.grabbed()
        return prompt

    def records(self):
        try:
            return [json.loads(line) for line in self.record.read_text().splitlines()]
        except FileNotFoundError:
            return []

    def type(self, prompt, text):
        for character in text:
            prompt.key('space' if character == ' ' else character, character)

    def enter(self, prompt, text):
        self.type(prompt, text)
        prompt.key('Return', '\r')

    def until(self, prompt, condition, timeout=20):
        end = time.monotonic() + timeout
        while not condition():
            self.assertLess(time.monotonic(), end, self.log())
            prompt.read()

    def finished(self, prompt):
        self.until(prompt, lambda: not prompt.checking or prompt.answer)
        return prompt.answer

    @staticmethod
    def click(prompt, name, release=None):
        prompt.press(*prompt.place(name))
        prompt.release(*prompt.place(release or name))

    @staticmethod
    def gone(pid, timeout=5):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            try:
                if Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()[0] == 'Z':
                    return True
            except OSError:
                return True
            time.sleep(0.01)
        return False

    # Input ----------------------------------------------------------

    def test_typing(self):
        p = self.prompt()
        self.type(p, 'abc')
        p.key('BackSpace')
        p.key('Left')
        p.key('a')              # with Ctrl or Alt: no character
        p.key('Tab', '\t')
        self.assertEqual(p.password, 'ab')
        self.type(p, 'ü€ ^' * 60)
        self.assertEqual(len(p.password), 127)
        self.assertIsNone(p.answer)

    def test_nothing_before_the_grabs(self):
        p = self.prompt(ready=False)
        self.enter(p, 'abc')
        self.click(p, 'ok')
        self.click(p, 'user')
        self.assertEqual((p.password, p.user, p.checking, p.answer), ('', 0, False, None))
        self.click(p, 'cancel')
        self.assertEqual(p.answer, 'cancel')
        q = self.prompt(ready=False)
        q.key('Escape')
        self.assertEqual(q.answer, 'cancel')

    def test_empty_password(self):
        p = self.prompt()
        p.key('Return', '\r')
        self.click(p, 'ok')
        self.assertEqual((p.checking, p.answer, self.records()), (False, None, []))

    def test_users(self):
        p = self.prompt(users=('anna', 'ben', 'cleo'))
        self.type(p, 'x')
        p.key('Up')
        self.assertEqual((p.name, p.password), ('anna', 'x'), 'the first stays')
        p.key('Down')
        self.assertEqual((p.name, p.password), ('ben', ''))
        p.key('Down')
        p.key('Down')
        self.assertEqual(p.name, 'cleo')
        self.type(p, 'x')
        self.click(p, 'user')
        self.assertEqual((p.name, p.password), ('anna', ''))
        self.click(p, 'user')
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'ok')
        self.assertEqual(self.records()[0]['user'], 'ben')
        one = self.prompt(users=('anna',))
        self.type(one, 'x')
        self.click(one, 'user')
        one.key('Down')
        self.assertEqual((one.name, one.password), ('anna', 'x'))

    def test_password_box(self):
        """A click in the password box (in Windows 7's look, inside the user's
        tile) keeps the user and what was typed."""
        p = self.prompt()
        self.type(p, 'x')
        box = p.ask('place password')
        if not box:
            self.skipTest('this look names no password box')
        x, y, w, h = box['rect']
        p.press(x + w // 2, y + h // 2)
        p.release(x + w // 2, y + h // 2)
        self.assertEqual((p.name, p.password), ('anna', 'x'))

    def test_pointer(self):
        p = self.prompt()
        x, y = p.place('ok')
        x, y = x - 1, y - 1
        p.motion(x + 1, y + 1)
        self.assertEqual((p.hover, p.pressed), ('ok', None))
        p.press(x + 1, y + 1)
        self.assertEqual(p.pressed, 'ok')
        p.motion(0, 0)
        self.assertEqual((p.hover, p.pressed), (None, 'ok'))
        p.release(0, 0)
        self.assertIsNone(p.pressed)
        self.type(p, PASSWORD)
        self.click(p, 'cancel', release='ok')   # not where it went down
        self.assertEqual((p.checking, p.answer), (False, None))
        self.click(p, 'ok')
        self.assertEqual(self.finished(p), 'ok')

    # The helper -----------------------------------------------------

    def test_right_password(self):
        p = self.prompt()
        self.enter(p, PASSWORD)
        self.assertTrue(p.checking)
        self.assertEqual(self.finished(p), 'ok')
        self.assertEqual([r['cookie'] for r in self.records()], [COOKIE])
        self.assertEqual(self.records()[0]['argv'][-1], 'anna')
        self.assertEqual(p.password, '')

    def test_no_input_while_checking(self):
        p = self.prompt('hang')
        self.enter(p, WRONG)
        self.type(p, 'abc')
        p.key('Return', '\r')
        p.key('Down')
        self.click(p, 'ok')
        self.click(p, 'user')
        self.assertEqual((p.password, p.user, p.answer), (WRONG, 0, None))
        self.until(p, self.records)
        self.assertEqual(len(self.records()), 1)

    def test_wrong_then_right(self):
        p = self.prompt()
        self.enter(p, WRONG)
        self.assertIsNone(self.finished(p))
        self.assertEqual((p.password, p.error), ('', WRONG_PASSWORD))
        self.type(p, 'F')
        self.assertEqual(p.error, '')
        p.key('BackSpace')
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'ok')

    def test_three_wrong(self):
        p = self.prompt()
        for attempt in (1, 2, 3):
            self.assertIsNone(p.answer)
            self.enter(p, WRONG)
            self.finished(p)
        self.assertEqual((p.answer, len(self.records())), ('failed', 3))

    def test_what_pam_says(self):
        p = self.prompt('locked')
        self.enter(p, WRONG)
        self.assertIsNone(self.finished(p))
        self.assertEqual(p.error, 'The account is [31m locked.')
        q = self.prompt('info')
        self.enter(q, WRONG)
        self.until(q, lambda: q.error)
        self.assertEqual((q.error, q.answer), ('Touch the reader', None))

    def ends_as_failed(self, mode, **options):
        p = self.prompt(mode, **options)
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'failed', mode)
        for record in self.records():
            self.assertTrue(self.gone(record['pid']), mode)

    def test_a_question_whose_answer_shows(self):
        self.ends_as_failed('visible')

    def test_a_second_question(self):
        self.ends_as_failed('twice')
        self.assertFalse(Path(f'{self.record}.twice').exists(), 'no second answer')

    def test_something_else(self):
        self.ends_as_failed('garbage')

    def test_nothing_at_all(self):
        self.ends_as_failed('deaf')

    def test_an_unfinished_line(self):
        self.ends_as_failed('unfinished')

    def test_a_helper_that_cannot_start(self):
        self.ends_as_failed('pam', command='/no/such/helper')

    def test_much_on_stderr(self):
        p = self.prompt('noisy')
        self.enter(p, PASSWORD)
        self.assertEqual(self.finished(p), 'ok')

    def test_cancel_while_checking(self):
        for way in ('key', 'click', 'stop', 'idle'):
            with self.subTest(way=way):
                self.record.unlink(missing_ok=True)
                p = self.prompt('hang')
                self.enter(p, WRONG)
                self.until(p, self.records)
                if way == 'key':
                    p.key('Escape')
                elif way == 'click':
                    self.click(p, 'cancel')
                elif way == 'stop':
                    p.stop()
                else:
                    p.advance(IDLE)
                    p.tick()
                self.assertEqual(p.answer, 'cancel')
                self.assertTrue(self.gone(self.records()[0]['pid']), 'the helper ends')
                time.sleep(0.1)
                p.read(1)
                self.assertEqual(p.answer, 'cancel', 'the first answer stays')

    # The end --------------------------------------------------------

    def test_idle(self):
        p = self.prompt()
        p.advance(IDLE - 1)
        p.tick()
        p.key('a', 'a')
        p.advance(IDLE - 1)
        p.tick()
        p.press(0, 0)
        p.advance(IDLE - 1)
        p.motion(5, 5)                      # moving the pointer is no input
        p.tick()
        self.assertIsNone(p.answer)
        p.advance(1)
        p.tick()
        self.assertEqual(p.answer, 'cancel')

    def test_no_grab(self):
        p = self.prompt(ready=False)
        p.advance(GRAB_LIMIT - 0.1)
        p.tick()
        self.assertIsNone(p.answer)
        self.assertAlmostEqual(p.timeout, 0.1, places=2)
        p.advance(0.2)
        p.tick()
        self.assertEqual(p.answer, 'failed')
        q = self.prompt()
        q.advance(GRAB_LIMIT + 1)
        q.tick()
        self.assertIsNone(q.answer)

    def test_stop(self):
        p = self.prompt()
        self.type(p, 'abc')
        p.stop()
        self.assertEqual((p.answer, p.password), ('cancel', ''))
        self.enter(p, PASSWORD)
        self.assertFalse(p.checking)

    def test_caret(self):
        p = self.prompt()
        p.tick()
        states = []
        for _ in range(4):
            p.advance(0.54)
            p.tick()
            states.append(p.caret)
        self.assertEqual(states, [False, True, False, True])


class Program(unittest.TestCase):
    """The program itself, before it has a window; the rest of it is tried in a session."""

    def run_it(self, stdin, *options):
        environment = {n: v for n, v in os.environ.items() if n not in ('DISPLAY', 'WAYLAND_DISPLAY')}
        return subprocess.run([PROGRAM, '--assets', str(ASSETS), *options], input=stdin, capture_output=True,
                              text=True, timeout=30, env=environment)

    def test_no_request(self):
        for stdin in ('', 'half a line'):
            self.assertEqual(self.run_it(stdin).stdout, 'cancel\n')

    def test_failures(self):
        line = json.dumps({'cookie': COOKIE, 'message': 'm', 'action': 'a', 'program': 'p',
                           'users': [{'uid': 1000, 'name': 'anna', 'fullname': ''}]}) + '\n'
        bad_users = [json.dumps({'cookie': COOKIE, 'message': 'm', 'action': 'a', 'program': 'p', 'users': users}) + '\n'
                     for users in ([], [{'name': '-x'}], [{'name': ''}], [{'name': 'a\tb'}], [{'uid': 1}], 'anna')]
        no_cookie = [json.dumps({'cookie': cookie, 'message': 'm', 'action': 'a', 'program': 'p',
                                 'users': [{'name': 'anna'}]}) + '\n' for cookie in ('', 'a\nb', 5)]
        for stdin in ('nonsense\n', '{}\n', *bad_users, *no_cookie, line):  # the last: no display
            result = self.run_it(stdin)
            self.assertEqual((result.stdout, result.returncode), ('failed\n', 0), (stdin, result.stderr))
            self.assertNotIn(COOKIE, result.stderr)

    def test_plain(self):
        line = json.dumps({'cookie': COOKIE, 'message': 'm', 'action': 'a', 'program': 'p',
                           'users': [{'name': 'anna'}]}) + '\n'
        cases = (('a\tb  c', 20, 'a b c'), ('x' * 30, 10, 'x' * 9 + '…'), ('  right\u202eto\u200bleft ', 40, 'righttoleft'),
                 ('a\x1b[31mb\u2028c\u3000d', 40, 'a [31mb c d'), ('', 5, ''), ('ユーザー アカウント', 6, 'ユーザー …'))
        done = subprocess.run([PROGRAM, '--assets', str(ASSETS), '--drive'],
                              input=line + ''.join(f'plain {length} {text}\n' for text, length, _ in cases
                                                   if '\n' not in text),
                              capture_output=True, text=True, timeout=30)
        self.assertEqual([json.loads(answer) for answer in done.stdout.splitlines()],
                         [expected for _, _, expected in cases])


if __name__ == '__main__':
    if len(sys.argv) < 2 or sys.argv[1].startswith('-'):
        sys.exit(__doc__)
    ASSETS = Path(sys.argv.pop(1)).resolve()
    if not os.access(PROGRAM, os.X_OK):
        sys.exit(f'{PROGRAM} is not built (bridge-wm/build.sh)')
    unittest.main()
