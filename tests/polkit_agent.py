#!/usr/bin/env python3
"""session/polkit-agent.c: the queue of requests, every way one ends, "hide",
the users and the texts the prompt gets, and the log, with a made-up prompt
and a stand-in for polkitd on a private bus. No X, no root, no polkit.

    tests/polkit_agent.py

It runs .local/bridge/polkit-agent (bridge-wm/build.sh), or
$WIN4WINE_POLKIT_AGENT. Needs dbus-daemon and python3-gi.
"""
import json
import os
from pathlib import Path
import pwd
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import warnings

from gi.repository import Gio, GLib

ROOT = Path(__file__).resolve().parents[1]
AGENT = os.environ.get('WIN4WINE_POLKIT_AGENT', str(ROOT / '.local/bridge/polkit-agent'))
AUTHORITY, AUTHORITY_PATH = 'org.freedesktop.PolicyKit1', '/org/freedesktop/PolicyKit1/Authority'
PATH, INTERFACE = '/org/win4wine/PolicyKit1/AuthenticationAgent', 'org.freedesktop.PolicyKit1.AuthenticationAgent'
ENVIRONMENT = ('PATH', 'HOME', 'LANG', 'DISPLAY', 'XAUTHORITY', 'XDG_RUNTIME_DIR')
XML = '''<node><interface name="org.freedesktop.PolicyKit1.Authority">
<method name="RegisterAuthenticationAgent">
<arg type="(sa{sv})" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/></method>
<method name="EnumerateActions"><arg type="s" direction="in"/><arg type="a(ssssssuuua{ss})" direction="out"/></method>
</interface></node>'''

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


class Polkitd:
    """polkitd's Authority on the private bus, and its calls to the agent."""

    def __init__(self, address):
        self.address = address
        self.agents = []            # (subject, locale, path, sender) registered
        self.descriptions = {}      # action: description; None: EnumerateActions fails
        self.taken = False          # another agent is registered
        self.bus = self.connect()
        self.bus.register_object(AUTHORITY_PATH, Gio.DBusNodeInfo.new_for_xml(XML).interfaces[0], self.on_call,
                                 None, None)
        self.own()

    def connect(self):
        return Gio.DBusConnection.new_for_address_sync(
            self.address,
            Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION,
            None, None)

    def own(self):
        self.bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus', 'RequestName',
                           GLib.Variant('(su)', (AUTHORITY, 0)), None, Gio.DBusCallFlags.NONE, -1, None)

    def release(self):
        self.bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus', 'ReleaseName',
                           GLib.Variant('(s)', (AUTHORITY,)), None, Gio.DBusCallFlags.NONE, -1, None)

    def on_call(self, connection, sender, path, interface, method, parameters, invocation):
        if method == 'RegisterAuthenticationAgent':
            if self.taken:
                invocation.return_dbus_error('org.freedesktop.PolicyKit1.Error.Failed',
                                             'An authentication agent already exists for the given subject')
                return
            self.agents.append((*parameters.unpack(), sender))
            invocation.return_value(None)
        elif self.descriptions is None:
            invocation.return_dbus_error('org.freedesktop.PolicyKit1.Error.Failed', 'no')
        else:
            invocation.return_value(GLib.Variant('(a(ssssssuuua{ss}))', (
                [(action, text, '', '', '', '', 0, 0, 0, {}) for action, text in self.descriptions.items()],)))


class Invocation:
    """A call to the agent; its answer, once there."""

    def __init__(self):
        self.answer = None

    def done(self, bus, result, _):
        try:
            bus.call_finish(result)
            self.answer = 'done'
        except GLib.Error as e:
            self.answer = Gio.DBusError.get_remote_error(e).rsplit('.', 1)[1]


class Agent(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        warnings.simplefilter('ignore', DeprecationWarning)
        cls.daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--print-address'],
                                      stdout=subprocess.PIPE, text=True)
        cls.address = cls.daemon.stdout.readline().strip()
        cls.loop = GLib.MainLoop()
        threading.Thread(target=cls.loop.run, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.loop.quit()
        cls.daemon.terminate()
        cls.daemon.wait()

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        (self.root / 'fake.py').write_text(FAKE)
        self.polkitd = Polkitd(self.address)
        self.addCleanup(self.polkitd.bus.close_sync, None)
        self.stranger = self.polkitd.connect()
        self.addCleanup(self.stranger.close_sync, None)
        self.agent = None
        self.said = []
        self.addCleanup(self.kill_prompts)    # what a failed test left behind

    def tearDown(self):
        if self.agent and self.agent.poll() is None:
            self.agent.stdin.close()
            self.agent.wait(timeout=5)

    def kill_prompts(self):
        for number in self.prompts():
            pid = json.loads((self.root / f'{number}.json').read_text())['pid']
            try:
                if str(self.root).encode() in Path(f'/proc/{pid}/cmdline').read_bytes():
                    os.kill(pid, signal.SIGKILL)
            except OSError:
                pass

    def start(self, mode='plain', prompt=None, register=True, wait=None, kill_after=0.3, options=(), env=None):
        prompt = prompt or f'{sys.executable} {self.root}/fake.py {self.root} {mode}'
        command = [AGENT, '--process', str(os.getpid()), '--prompt', prompt, '--kill-after', str(kill_after),
                   *options]
        if wait is not None:
            command += ['--wait', str(wait)]
        self.log = self.root / 'agent.log'
        with self.log.open('w') as log:
            self.agent = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log,
                                          text=True, env=dict(env or os.environ, DBUS_SYSTEM_BUS_ADDRESS=self.address))
        self.addCleanup(self.agent.stdout.close)
        threading.Thread(target=self.listen, args=(self.agent.stdout,), daemon=True).start()
        if register:
            self.pump(lambda: self.polkitd.agents, 'the registration')
            self.name = self.polkitd.agents[-1][3]

    def listen(self, output):
        for line in output:
            self.said.append(line.strip())

    def ask(self, cookie='cookie-1', action='org.example.action', message='Authentication is required',
            details=None, identities=None, bus=None):
        invocation = Invocation()
        if identities is None:
            identities = [('unix-user', {'uid': GLib.Variant('u', os.getuid())})]
        (bus or self.polkitd.bus).call(
            self.name, PATH, INTERFACE, 'BeginAuthentication',
            GLib.Variant('(sssa{ss}sa(sa{sv}))', (action, message, '', details or {}, cookie, identities)),
            None, Gio.DBusCallFlags.NONE, 600000, None, invocation.done, None)
        return invocation

    def cancel(self, cookie, bus=None):
        invocation = Invocation()
        (bus or self.polkitd.bus).call(self.name, PATH, INTERFACE, 'CancelAuthentication',
                                       GLib.Variant('(s)', (cookie,)), None, Gio.DBusCallFlags.NONE, 600000, None,
                                       invocation.done, None)
        return invocation

    def command(self, word):
        self.agent.stdin.write(word + '\n')
        self.agent.stdin.flush()

    def pump(self, condition, what='it', timeout=10):
        end = time.monotonic() + timeout
        while not condition():
            if time.monotonic() > end:
                self.fail(f'timed out waiting for {what}; prompts {self.prompts()}, log:\n{self.read_log()}')
            time.sleep(0.01)

    def answered(self, *invocations):
        self.pump(lambda: all(i.answer for i in invocations), 'answers')
        return tuple(i.answer for i in invocations) if len(invocations) > 1 else invocations[0].answer

    def read_log(self):
        try:
            return self.log.read_text()
        except (AttributeError, OSError):
            return ''

    def prompts(self):
        return sorted(int(p.stem) for p in self.root.glob('*.json'))

    def prompt(self, number=1):
        self.pump(lambda: number in self.prompts(), f'prompt {number}')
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
        return self.answered(invocation)

    # Registering ----------------------------------------------------

    def test_registers_for_the_process(self):
        self.start(env=dict(os.environ, LC_ALL='', LC_MESSAGES='ja_JP.UTF-8'))
        (kind, values), locale, path, _ = self.polkitd.agents[0]
        self.assertEqual((kind, sorted(values), values['pid'], locale, path),
                         ('unix-process', ['pid', 'start-time', 'uid'], os.getpid(), 'ja_JP.UTF-8', PATH))
        started = int(Path('/proc/self/stat').read_text().rsplit(')', 1)[1].split()[19])
        self.assertEqual((values['start-time'], values['uid']), (started, os.getuid()))

    def test_registers_again_when_polkitd_returns(self):
        self.start()
        first = self.ask('a')
        self.prompt(1)
        self.polkitd.release()
        self.assertEqual(self.answered(first), 'Cancelled')
        self.assertEqual(self.answered(self.ask('b')), 'AccessDenied')
        self.polkitd.own()
        self.pump(lambda: len(self.polkitd.agents) == 2, 'a second registration')
        second = self.ask('c')
        self.assertEqual(self.prompt(2)['request']['cookie'], 'c')
        self.assertEqual(self.ends(2, second, 'say ok', 'exit 0'), 'done')

    def test_another_agent(self):
        self.polkitd.taken = True
        self.start(register=False)
        self.assertEqual(self.agent.wait(timeout=5), 2)
        self.assertIn('another agent is registered already', self.read_log())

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
        time.sleep(0.3)
        self.assertIsNone(invocation.answer)
        self.assertFalse((self.root / '1.eof').exists(), 'stdin stays open while the prompt runs')
        self.assertEqual(self.ends(1, invocation, 'exit 0'), 'done')

    def test_prompt_that_cannot_start(self):
        self.start(prompt='/no/such/prompt')
        first, second = self.ask('secret-a'), self.ask('secret-b')
        self.assertEqual(self.answered(first, second), ('Failed', 'Failed'))
        self.assertIn('cannot start the prompt', self.read_log())
        self.assertNotIn('secret', self.read_log())

    # The queue ------------------------------------------------------

    def test_one_at_a_time_in_order(self):
        self.start()
        requests = [self.ask(f'cookie-{n}') for n in (1, 2, 3)]
        for number in (1, 2, 3):
            self.assertEqual(self.prompt(number)['request']['cookie'], f'cookie-{number}')
            time.sleep(0.3)
            self.assertEqual(self.prompts(), list(range(1, number + 1)), 'one prompt at a time')
            self.assertEqual(self.ends(number, requests[number - 1], 'say ok', 'exit 0'), 'done')

    def test_cancel_the_prompt(self):
        self.start()
        first, second = self.ask('a'), self.ask('b')
        pid = self.prompt(1)['pid']
        self.assertEqual(self.answered(self.cancel('a')), 'done')
        self.assertEqual(self.answered(first), 'Cancelled')
        self.pump(lambda: not self.alive(pid), 'the prompt to end')
        self.assertEqual(self.prompt(2)['request']['cookie'], 'b')
        self.assertIsNone(second.answer)

    def test_cancel_a_waiting_request(self):
        self.start()
        first, second, third = self.ask('a'), self.ask('b'), self.ask('c')
        self.prompt(1)
        self.cancel('b')
        self.assertEqual(self.answered(second), 'Cancelled')
        self.answered(self.cancel('no-such-cookie'))
        self.assertEqual(self.ends(1, first, 'say ok', 'exit 0'), 'done')
        self.assertEqual(self.prompt(2)['request']['cookie'], 'c')
        self.assertIsNone(third.answer)

    def test_waiting_too_long(self):
        self.start(wait=0.4)
        first, second = self.ask('a'), self.ask('b')
        self.assertEqual(self.answered(second), 'Cancelled')
        time.sleep(0.6)
        self.assertIsNone(first.answer, 'the time a prompt is open does not count')
        self.assertEqual(self.ends(1, first, 'say ok', 'exit 0'), 'done')
        self.assertEqual(self.prompts(), [1])

    # hide, show and the end -----------------------------------------

    def test_hide_and_show(self):
        self.start()
        first, second = self.ask('a'), self.ask('b')
        pid = self.prompt(1)['pid']
        self.command('hide')
        self.assertEqual(self.answered(second), 'Cancelled')
        self.pump(lambda: self.said, '"hidden"')
        self.assertEqual(self.said, ['hidden'])
        self.assertFalse(self.alive(pid), 'hidden only once the prompt has ended')
        self.assertEqual(self.answered(first), 'Cancelled')
        self.assertEqual(self.answered(self.ask('c')), 'Cancelled')
        self.command('hide')
        self.pump(lambda: len(self.said) == 2, 'a second "hidden"')
        self.command('show')
        fourth = self.ask('d')
        self.assertEqual(self.prompt(2)['request']['cookie'], 'd')
        self.assertEqual(self.ends(2, fourth, 'say ok', 'exit 0'), 'done')

    def test_started_hidden(self):
        self.start(options=['--hidden'])
        self.assertEqual(self.answered(self.ask('a')), 'Cancelled')
        self.command('show')
        second = self.ask('b')
        self.assertEqual(self.ends(1, second, 'say ok', 'exit 0'), 'done')

    def test_hide_a_stubborn_prompt(self):
        self.start('stubborn', kill_after=0.5)
        first = self.ask('a')
        pid = self.prompt(1)['pid']
        began = time.monotonic()
        self.command('hide')
        self.pump(lambda: self.said, '"hidden"')
        self.assertFalse(self.alive(pid), 'hidden only when the process is gone')
        self.assertGreater(time.monotonic() - began, 0.45)
        self.assertLess(time.monotonic() - began, 2)
        self.assertEqual(self.answered(first), 'Cancelled')
        self.assertIn('the prompt does not end: killed', self.read_log())

    def test_hide_twice_while_it_ends(self):
        self.start('stubborn')
        self.ask('a')
        self.prompt(1)
        self.cancel('a')
        self.command('hide')
        self.command('hide')
        self.pump(lambda: len(self.said) == 2, 'two "hidden"')

    def test_hide_after_the_answer(self):
        self.start()
        first = self.ask('a')
        self.tell(1, 'say ok')
        time.sleep(0.3)
        self.command('hide')
        self.pump(lambda: self.said, '"hidden"')
        self.assertEqual(self.answered(first), 'Cancelled')

    def test_end_of_input(self):
        self.start()
        first, second = self.ask('a'), self.ask('b')
        pid = self.prompt(1)['pid']
        self.agent.stdin.close()
        self.assertEqual(self.agent.wait(timeout=5), 0)
        self.assertFalse(self.alive(pid))
        self.assertEqual(self.answered(first, second), ('Cancelled', 'Cancelled'))

    def test_sigterm(self):
        self.start()
        first = self.ask('a')
        pid = self.prompt(1)['pid']
        self.agent.terminate()
        self.assertEqual(self.agent.wait(timeout=5), 0)
        self.assertFalse(self.alive(pid))
        self.assertEqual(self.answered(first), 'Cancelled')

    # Who asks, and who is asked -------------------------------------

    def test_only_polkitd_may_call(self):
        self.start()
        self.assertEqual(self.answered(self.ask(bus=self.stranger)), 'AccessDenied')
        first = self.ask('a')
        self.prompt(1)
        self.assertEqual(self.answered(self.cancel('a', bus=self.stranger)), 'AccessDenied')
        time.sleep(0.3)
        self.assertIsNone(first.answer)
        self.assertEqual(self.prompts(), [1])
        self.assertIn('which is not polkitd', self.read_log())

    def test_users(self):
        own, nobody = os.getuid(), pwd.getpwnam('nobody').pw_uid
        self.start()

        def user(uid, kind='u'):
            return ('unix-user', {'uid': GLib.Variant(kind, uid)})
        self.ask(identities=[('unix-group', {'gid': GLib.Variant('u', 27)}), user(0), user(3999999999),
                             ('unix-netgroup', {'name': GLib.Variant('s', 'x')}), ('unix-user', {}),
                             user(nobody, 'i'), user(own), user(0)])
        users = self.prompt()['request']['users']
        expected = [own] + [u for u in (0, nobody) if u != own]
        self.assertEqual([u['uid'] for u in users], expected)
        entry = pwd.getpwuid(own)
        self.assertEqual(users[0], {'uid': own, 'name': entry.pw_name, 'fullname': entry.pw_gecos.split(',')[0]})

    def test_no_user(self):
        self.start()
        for identities in ([], [('unix-group', {'gid': GLib.Variant('u', 27)})],
                           [('unix-user', {'uid': GLib.Variant('u', 3999999999)})]):
            self.assertEqual(self.answered(self.ask(identities=identities)), 'Failed')
        time.sleep(0.3)
        self.assertEqual(self.prompts(), [])

    # What the prompt gets -------------------------------------------

    def test_request(self):
        self.polkitd.descriptions = {'org.example.action': 'Manage things'}
        self.start(env=dict(os.environ, WIN4WINE_SECRET_TEST='x', LC_TIME='C'))
        self.ask(details={'polkit.subject-pid': str(os.getpid()), 'polkit.caller-pid': '1'})
        got = self.prompt()
        self.assertEqual(got['request'], {
            'cookie': 'cookie-1', 'message': 'Authentication is required', 'action': 'Manage things',
            'program': Path('/proc/self/comm').read_text().rstrip('\n'), 'users': got['request']['users']})
        # LC_CTYPE is Python's own addition under the C locale.
        extra = [n for n in got['env'] if n not in ENVIRONMENT and not n.startswith('LC_')]
        self.assertEqual(extra, [])
        self.assertIn('LC_TIME', got['env'])
        self.assertEqual(got['group'], os.getpgid(self.agent.pid), "in the agent's process group")

    def test_installed_since(self):
        self.start()
        self.polkitd.descriptions = {'org.example.new': 'New things'}
        self.ask(action='org.example.new')
        self.assertEqual(self.prompt()['request']['action'], 'New things')

    def test_without_a_description(self):
        self.polkitd.descriptions = None
        self.start()
        self.ask()
        self.assertEqual(self.prompt()['request']['action'], 'org.example.action')

    def test_program(self):
        proc = self.root / 'proc'
        for pid, name in (('10', b'parent\n'), ('11', b'bad \xff\x1b name\n')):
            (proc / pid).mkdir(parents=True)
            (proc / pid / 'comm').write_bytes(name)
        self.start(options=['--proc', str(proc)])
        cases = ((dict(subject='10', caller='11'), 'parent'), (dict(subject='12', caller='10'), 'parent'),
                 (dict(caller='11'), 'bad �\x1b name'), *((dict(subject=bad), '') for bad in
                                                               ('', '../10', '-1', '²', '12')), (dict(), ''))
        for number, (pids, expected) in enumerate(cases, 1):
            with self.subTest(pids=pids):
                invocation = self.ask(f'c{number}', details={f'polkit.{k}-pid': v for k, v in pids.items()})
                self.assertEqual(self.prompt(number)['request']['program'], expected)
                self.ends(number, invocation, 'exit 0')
        self.assertIn('bad \ufffd? name', self.read_log())

    def test_odd_and_long_texts(self):
        message = 'Start ‮bluetooth‬ <b>&amp;</b>\r\n\x07 über ' + 'x' * 100000
        action = 'a\nforged: ok ' + 'z' * 1000
        self.polkitd.descriptions = {action: 'y' * 100000}
        self.start()
        invocation = self.ask(action=action, message=message)
        request = self.prompt()['request']
        self.assertEqual(request['message'], message[:2000])
        self.assertEqual(request['action'], 'y' * 200)
        self.assertEqual(self.ends(1, invocation, 'say ok', 'exit 0'), 'done')
        for line in self.read_log().splitlines():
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
        self.prompt(2)
        self.cancel(cookie)
        self.answered(second)
        third, fourth = self.ask(cookie, message=message), self.ask(cookie, message=message)
        self.assertEqual(self.answered(self.ask(cookie, message=message, identities=[])), 'Failed')
        self.assertEqual(self.answered(self.ask(cookie, message=message, bus=self.stranger)), 'AccessDenied')
        self.prompt(3)
        self.command('hide')
        self.answered(third, fourth)
        log = self.read_log()
        self.assertIn('org.example.action', log)
        self.assertIn('failed', log)
        for secret in (cookie, password, message):
            self.assertNotIn(secret, log)


if __name__ == '__main__':
    if not os.access(AGENT, os.X_OK):
        sys.exit(f'{AGENT} is not built (bridge-wm/build.sh)')
    unittest.main()
