#!/usr/bin/env python3
"""session/polkit_agent.py: the queue of requests, every way one ends, "hide",
the users and the texts the prompt gets, and the log, with a made-up prompt.
No D-Bus, no X, no root; tools/bench/polkit-test.sh tries it with polkit.

    tests/polkit_agent.py
"""
from contextlib import redirect_stderr
import io
import json
import os
from pathlib import Path
import pwd
import signal
import sys
import tempfile
import time
import unittest
import warnings

from gi.repository import GLib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'session'))

import polkit_agent  # noqa: E402

# A stand-in for the prompt: it notes what it gets as N.json, N counting the
# prompts, and does what the test writes into N.ctl ("say WORD", "exit
# STATUS", "crash").
FAKE = r'''
import json, os, signal, sys, threading, time
directory, mode = sys.argv[1], sys.argv[2]
if mode == 'stubborn':
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
request = json.loads(sys.stdin.readline())
base = os.path.join(directory, str(len([n for n in os.listdir(directory) if n.endswith('.json')]) + 1))
def watch():
    sys.stdin.read()
    open(base + '.eof', 'w').close()
threading.Thread(target=watch, daemon=True).start()
with open(base + '.new', 'w') as f:
    json.dump({'pid': os.getpid(), 'group': os.getpgrp(), 'request': request, 'env': sorted(os.environ)}, f)
os.replace(base + '.new', base + '.json')
while True:
    if os.path.exists(base + '.ctl'):
        lines = open(base + '.ctl').read().splitlines()
        os.unlink(base + '.ctl')
        for line in lines:
            word, _, value = line.partition(' ')
            if word == 'exit':
                os._exit(int(value))
            if word == 'crash':
                os.kill(os.getpid(), signal.SIGKILL)
            print(value, flush=True)
    time.sleep(0.01)
'''

POLKITD = ':1.7'


class Invocation:
    """What the agent answers a D-Bus call with."""

    def __init__(self):
        self.answers = []

    def return_value(self, value):
        self.answers.append('done')

    def return_dbus_error(self, name, message):
        self.answers.append(name.rsplit('.', 1)[1])

    @property
    def answer(self):
        assert len(self.answers) <= 1, self.answers
        return self.answers[0] if self.answers else None


class Agent(unittest.TestCase):
    def setUp(self):
        # Newer Python and PyGObject than Debian 13's warn on stderr, where the log is.
        warnings.simplefilter('ignore', DeprecationWarning)
        warnings.filterwarnings('ignore', message='.*unix_fd_add_full')
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.addCleanup(self.kill_prompts)    # what a failed test left behind
        (self.root / 'fake.py').write_text(FAKE)
        self.said, self.quits = [], []
        self.log = io.StringIO()
        capture = redirect_stderr(self.log)
        capture.__enter__()
        self.addCleanup(capture.__exit__, None, None, None)
        self.agent = None

    def tearDown(self):
        if self.agent:
            self.agent.close()
            self.pump(lambda: not self.agent.current, 3)

    def kill_prompts(self):
        for number in self.prompts():
            pid = json.loads((self.root / f'{number}.json').read_text())['pid']
            try:
                if str(self.root).encode() in Path(f'/proc/{pid}/cmdline').read_bytes():
                    os.kill(pid, signal.SIGKILL)
            except OSError:
                pass

    def start(self, mode='plain', command=None, **options):
        command = command or [sys.executable, str(self.root / 'fake.py'), str(self.root), mode]
        options.setdefault('kill_after', 0.3)
        self.agent = polkit_agent.Agent(command, say=self.said.append, quit=lambda: self.quits.append(1), **options)
        self.agent.polkitd = POLKITD

    def ask(self, cookie='cookie-1', action='org.example.action', message='Authentication is required',
            details=None, identities=None, sender=POLKITD):
        invocation = Invocation()
        identities = identities if identities is not None else [('unix-user', {'uid': os.getuid()})]
        self.agent.call(sender, 'BeginAuthentication',
                        (action, message, '', details or {}, cookie, identities), invocation)
        return invocation

    def cancel(self, cookie, sender=POLKITD):
        invocation = Invocation()
        self.agent.call(sender, 'CancelAuthentication', (cookie,), invocation)
        return invocation

    def pump(self, condition, timeout=10):
        end = time.monotonic() + timeout
        while not condition():
            if time.monotonic() > end:
                self.fail(f'timed out; prompts {self.prompts()}, log:\n{self.log.getvalue()}')
            if not GLib.MainContext.default().iteration(False):
                time.sleep(0.005)

    def settle(self, seconds=0.3):
        end = time.monotonic() + seconds
        self.pump(lambda: time.monotonic() > end)

    def prompts(self):
        return sorted(int(p.stem) for p in self.root.glob('*.json'))

    def prompt(self, number=1):
        self.pump(lambda: number in self.prompts())
        return json.loads((self.root / f'{number}.json').read_text())

    def tell(self, number, *lines):
        self.prompt(number)
        temporary = self.root / f'{number}.tmp'
        temporary.write_text(''.join(line + '\n' for line in lines))
        temporary.replace(self.root / f'{number}.ctl')

    @staticmethod
    def alive(pid):
        try:
            os.kill(pid, 0)
            return True
        except ProcessLookupError:
            return False

    def ends(self, number, invocation, *lines):
        self.tell(number, *lines)
        self.pump(lambda: invocation.answer)
        return invocation.answer

    # Every way a request ends ---------------------------------------

    def test_answers(self):
        self.start()
        for number, (lines, expected) in enumerate((
                (('say ok', 'exit 0'), 'done'),
                (('say failed', 'exit 0'), 'done'),
                (('say cancel', 'exit 0'), 'Cancelled'),
                (('exit 0',), 'Failed'),
                (('exit 1',), 'Failed'),
                (('crash',), 'Failed'),
                (('say yes', 'exit 0'), 'Failed'),
                (('say ok ', 'exit 0'), 'Failed'),
                (('say cancel', 'say ok', 'exit 0'), 'Failed'),
                (('say ' + 'x' * 100000, 'exit 0'), 'Failed')), 1):
            with self.subTest(lines=lines[0][:20]):
                invocation = self.ask(f'cookie-{number}')
                self.assertEqual(self.ends(number, invocation, *lines), expected)

    def test_not_answered_before_the_prompt_ends(self):
        self.start()
        invocation = self.ask()
        self.tell(1, 'say ok')
        self.settle()
        self.assertIsNone(invocation.answer)
        self.assertFalse((self.root / '1.eof').exists(), 'stdin stays open while the prompt runs')
        self.assertEqual(self.ends(1, invocation, 'exit 0'), 'done')

    def test_prompt_that_cannot_start(self):
        self.start(command=['/no/such/prompt'])
        first, second = self.ask('a'), self.ask('b')
        self.assertEqual((first.answer, second.answer), ('Failed', 'Failed'))
        self.assertIsNone(self.agent.current)

    # The queue ------------------------------------------------------

    def test_one_at_a_time_in_order(self):
        self.start()
        requests = [self.ask(f'cookie-{n}') for n in (1, 2, 3)]
        for number in (1, 2, 3):
            self.assertEqual(self.prompt(number)['request']['cookie'], f'cookie-{number}')
            self.settle()
            self.assertEqual(self.prompts(), list(range(1, number + 1)), 'one prompt at a time')
            self.assertEqual(self.ends(number, requests[number - 1], 'say ok', 'exit 0'), 'done')

    def test_cancel_the_prompt(self):
        self.start()
        first, second = self.ask('a'), self.ask('b')
        pid = self.prompt(1)['pid']
        self.assertEqual(self.cancel('a').answer, 'done')
        self.pump(lambda: first.answer)
        self.assertEqual(first.answer, 'Cancelled')
        self.assertFalse(self.alive(pid))
        self.assertEqual(self.prompt(2)['request']['cookie'], 'b')
        self.assertIsNone(second.answer)

    def test_cancel_a_waiting_request(self):
        self.start()
        first, second, third = self.ask('a'), self.ask('b'), self.ask('c')
        self.prompt(1)
        self.cancel('b')
        self.assertEqual(second.answer, 'Cancelled')
        self.cancel('no-such-cookie')
        self.assertEqual(self.ends(1, first, 'say ok', 'exit 0'), 'done')
        self.assertEqual(self.prompt(2)['request']['cookie'], 'c')
        self.assertIsNone(third.answer)

    def test_waiting_too_long(self):
        self.start(wait=0.4)
        first, second = self.ask('a'), self.ask('b')
        self.pump(lambda: second.answer)
        self.assertEqual(second.answer, 'Cancelled')
        self.settle(0.6)
        self.assertIsNone(first.answer, 'the time a prompt is open does not count')
        self.assertEqual(self.ends(1, first, 'say ok', 'exit 0'), 'done')
        self.assertEqual(self.prompts(), [1])

    # hide, show and the end -----------------------------------------

    def test_hide_and_show(self):
        self.start()
        first, second = self.ask('a'), self.ask('b')
        pid = self.prompt(1)['pid']
        self.agent.command('hide')
        self.assertEqual(second.answer, 'Cancelled')
        self.assertEqual(self.said, [], 'not before the prompt has ended')
        self.pump(lambda: self.said)
        self.assertEqual(self.said, ['hidden'])
        self.assertFalse(self.alive(pid))
        self.assertEqual(first.answer, 'Cancelled')
        self.assertEqual(self.ask('c').answer, 'Cancelled')
        self.agent.command('hide')
        self.assertEqual(self.said, ['hidden', 'hidden'])
        self.agent.command('show')
        fourth = self.ask('d')
        self.assertEqual(self.prompt(2)['request']['cookie'], 'd')
        self.assertEqual(self.ends(2, fourth, 'say ok', 'exit 0'), 'done')

    def test_hide_a_stubborn_prompt(self):
        self.start('stubborn', kill_after=0.5)
        first = self.ask('a')
        pid = self.prompt(1)['pid']
        began = time.monotonic()
        self.agent.command('hide')
        self.pump(lambda: self.said)
        self.assertFalse(self.alive(pid), 'hidden only when the process is gone')
        self.assertGreater(time.monotonic() - began, 0.45)
        self.assertLess(time.monotonic() - began, 2)
        self.assertEqual(first.answer, 'Cancelled')

    def test_hide_twice_while_it_ends(self):
        self.start('stubborn')
        self.ask('a')
        self.prompt(1)
        self.cancel('a')
        self.agent.command('hide')
        self.agent.command('hide')
        self.pump(lambda: len(self.said) == 2)

    def test_hide_after_the_answer(self):
        self.start()
        first = self.ask('a')
        self.tell(1, 'say ok')
        self.settle()
        self.agent.command('hide')
        self.pump(lambda: self.said)
        self.assertEqual(first.answer, 'Cancelled')

    def test_close(self):
        self.start()
        first, second = self.ask('a'), self.ask('b')
        pid = self.prompt(1)['pid']
        self.agent.close()
        self.assertEqual(self.quits, [])
        self.pump(lambda: self.quits)
        self.assertFalse(self.alive(pid))
        self.assertEqual((first.answer, second.answer), ('Cancelled', 'Cancelled'))
        self.agent.command('show')
        self.assertEqual(self.ask('c').answer, 'Cancelled')

    def test_close_without_a_prompt(self):
        self.start()
        self.agent.close()
        self.assertEqual(self.quits, [1])

    # Who asks, and who is asked -------------------------------------

    def test_only_polkitd_may_call(self):
        self.start()
        self.assertEqual(self.ask(sender=':1.8').answer, 'AccessDenied')
        first = self.ask('a')
        self.prompt(1)
        self.assertEqual(self.cancel('a', sender=':1.8').answer, 'AccessDenied')
        self.settle()
        self.assertIsNone(first.answer)
        self.agent.polkitd = None  # polkitd is gone
        self.assertEqual(self.ask('b').answer, 'AccessDenied')
        self.assertEqual(self.ask('c', sender=None).answer, 'AccessDenied')
        self.assertEqual(self.prompts(), [1])

    def test_users(self):
        own, nobody = os.getuid(), pwd.getpwnam('nobody').pw_uid
        self.start()
        self.ask(identities=[('unix-group', {'gid': 27}), ('unix-user', {'uid': 0}),
                             ('unix-user', {'uid': 3999999999}), ('unix-netgroup', {'name': 'x'}),
                             ('unix-user', {}), ('unix-user', {'uid': nobody}), ('unix-user', {'uid': own}),
                             ('unix-user', {'uid': 0})])
        users = self.prompt()['request']['users']
        expected = [own] + [u for u in (0, nobody) if u != own]
        self.assertEqual([u['uid'] for u in users], expected)
        self.assertEqual(users[0]['name'], pwd.getpwuid(own).pw_name)
        self.assertEqual(sorted(users[0]), ['fullname', 'name', 'uid'])

    def test_no_user(self):
        self.start()
        for identities in ([], [('unix-group', {'gid': 27})], [('unix-user', {'uid': 3999999999})]):
            self.assertEqual(self.ask(identities=identities).answer, 'Failed')
        self.settle()
        self.assertEqual(self.prompts(), [])

    # What the prompt gets -------------------------------------------

    def test_request(self):
        os.environ['WIN4WINE_SECRET_TEST'] = 'x'
        self.addCleanup(os.environ.pop, 'WIN4WINE_SECRET_TEST')
        self.start(describe={'org.example.action': 'Manage things'}.get)
        self.ask(details={'polkit.subject-pid': str(os.getpid()), 'polkit.caller-pid': '1'})
        got = self.prompt()
        self.assertEqual(got['request'], {
            'cookie': 'cookie-1', 'message': 'Authentication is required', 'action': 'Manage things',
            'program': Path('/proc/self/comm').read_text().rstrip('\n'), 'users': got['request']['users']})
        # LC_CTYPE is Python's own addition under the C locale.
        extra = [n for n in got['env'] if n not in polkit_agent.ENVIRONMENT and not n.startswith('LC_')]
        self.assertEqual(extra, [])
        self.assertEqual(got['group'], os.getpgrp(), "in the agent's process group")

    def test_without_a_description(self):
        def describe(action):
            raise GLib.Error('no')
        self.start(describe=describe)
        self.ask()
        self.assertEqual(self.prompt()['request']['action'], 'org.example.action')

    def test_program(self):
        proc = self.root / 'proc'
        for pid, name in (('10', b'parent\n'), ('11', b'bad \xff\x1b name\n')):
            (proc / pid).mkdir(parents=True)
            (proc / pid / 'comm').write_bytes(name)

        def name(**pids):
            return polkit_agent.program_name({f'polkit.{k}-pid': v for k, v in pids.items()}, proc)
        self.assertEqual(name(subject='10', caller='11'), 'parent')
        self.assertEqual(name(subject='12', caller='10'), 'parent')
        self.assertEqual(name(caller='11'), 'bad �\x1b name')
        for bad in ('', '../10', '-1', '²', '12'):
            self.assertEqual(name(subject=bad), '')
        self.assertEqual(name(), '')

    def test_odd_and_long_texts(self):
        message = 'Start ‮bluetooth‬ <b>&amp;</b>\r\n\x07 über ' + 'x' * 100000
        self.start(describe=lambda action: 'y' * 100000)
        invocation = self.ask(action='a\nforged: ok ' + 'z' * 1000, message=message)
        request = self.prompt()['request']
        self.assertEqual(request['message'], message[:2000])
        self.assertEqual(len(request['action']), 200)
        self.assertEqual(self.ends(1, invocation, 'say ok', 'exit 0'), 'done')
        for line in self.log.getvalue().splitlines():
            self.assertTrue(line.startswith('polkit-agent: '), line)
            self.assertLess(len(line), 700)

    # The log --------------------------------------------------------

    def test_log_keeps_secrets(self):
        cookie, password, message = '3-c00k1e-5ecret', 'Find-me-42', 'a message of the asking program'
        self.start()
        # A prompt that went wrong and printed what was typed.
        first = self.ask(cookie, message=message)
        self.assertEqual(self.ends(1, first, f'say {password}', 'exit 1'), 'Failed')
        second = self.ask(cookie, message=message)
        self.cancel(cookie)
        self.pump(lambda: second.answer)
        third, fourth = self.ask(cookie, message=message), self.ask(cookie, message=message)
        self.assertEqual(self.ask(cookie, message=message, identities=[]).answer, 'Failed')
        self.assertEqual(self.ask(cookie, message=message, sender=':1.9').answer, 'AccessDenied')
        self.agent.command('hide')
        self.pump(lambda: third.answer and fourth.answer)
        self.agent.command('show')
        # Starting the prompt fails with the request in hand.
        self.agent.prompt = ['/no/such/prompt']
        self.assertEqual(self.ask(cookie, message=message).answer, 'Failed')
        log = self.log.getvalue()
        self.assertIn('org.example.action', log)
        self.assertIn('failed', log)
        for secret in (cookie, password, message):
            self.assertNotIn(secret, log)


if __name__ == '__main__':
    unittest.main()
