#!/usr/bin/env python3
"""session/screen.c: the XP settings, and when the screen saver and the lock
screen start, and how the polkit agent gives way to them, with stand-ins for
idle-watch, the screen saver, the lock screen, logind-watch and the agent. No X
and no Wine. It builds screen.c (tests/c_screen.py), as do the tests of
which agent and lock screen the supervisor starts.

    tests/screen_guard.py
"""
import os
from pathlib import Path
import select
import signal
import struct
import sys
import tempfile
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))

try:
    import c_screen as screen
except ImportError as e:
    raise unittest.SkipTest(f'screen.c needs {e.name} to build') from None

ORIGINAL_BATTERIES = screen.on_batteries

# A stand-in: it notes its arguments and what it reads, and does what the
# test writes into ROLE.ctl ("say WORD", "exit STATUS").
FAKE = r'''
import os, sys, threading, time
role, directory = sys.argv[1], sys.argv[2]
base = os.path.join(directory, role)
with open(base + '.args', 'a') as f:
    f.write(' '.join(sys.argv[3:]) + '\n')
def read():
    for line in sys.stdin:
        with open(base + '.in', 'a') as f:
            f.write(line)
threading.Thread(target=read, daemon=True).start()
while True:
    if os.path.exists(base + '.ctl'):
        lines = open(base + '.ctl').read().splitlines()
        os.unlink(base + '.ctl')
        for line in lines:
            word, value = line.split()
            if word == 'exit':
                os._exit(int(value))
            print(value, flush=True)
    time.sleep(0.01)
'''

# A stand-in for the polkit agent, which answers by itself: the guard waits for
# it. DIRECTORY/agent.mode: "answers" hide after 0.3 s, noting what had already
# started then; "deaf" never does, and has a child, as the agent has its prompt;
# "dies" at "hide"; "exit N" ends at once.
AGENT = r'''
import os, subprocess, sys, time
directory = sys.argv[1]
base = os.path.join(directory, 'agent')
mode = open(base + '.mode').read().split() if os.path.exists(base + '.mode') else ['answers']
def note(suffix, text):
    with open(base + suffix, 'a') as f:
        f.write(text + '\n')
def there(name):
    path = os.path.join(directory, name)
    return open(path).read() if os.path.exists(path) else ''
note('.args', ' '.join(sys.argv[2:]) or '-')
if mode[0] == 'deaf':
    note('.child', str(subprocess.Popen(['sleep', '60']).pid))
if mode[0] == 'exit':
    os._exit(int(mode[1]))
for line in sys.stdin:
    word = line.strip()
    note('.in', word)
    if word == 'hide' and mode[0] == 'dies':
        os._exit(1)
    if word == 'hide' and mode[0] == 'answers':
        time.sleep(0.3)
        started = [n for n, mark in (('lock.args', '--grace'), ('lock.in', 'start'), ('saver.args', '/s'))
                   if mark in there(n)]
        note('.hidden', ' '.join(started) or 'first')
        print('hidden', flush=True)
'''


class Guard(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        for name in ('prefix/drive_c/windows/syswow64', 'ipc', 'logs', 'fake'):
            (self.root / name).mkdir(parents=True)
        (self.root / 'prefix/drive_c/windows/syswow64/ssstars.scr').write_bytes(b'')
        (self.root / 'fake.py').write_text(FAKE)
        (self.root / 'agent.py').write_text(AGENT)
        self.registry()
        self.guard = None

    def tearDown(self):
        if self.guard:
            self.guard.close()

    def fake(self, role):
        return [sys.executable, str(self.root / 'fake.py'), role, str(self.root / 'fake')]

    def registry(self, active='1', saver=r'C:\\windows\\system32\\ssstars.scr', timeout='60', secure='0',
                 scheme=None, batteries=None):
        """SCHEME: (action, standby seconds, monitor seconds) of an active Power Options scheme, on AC;
        BATTERIES: the same, running on batteries (none without)."""
        target = self.root / 'prefix/user.reg'
        temporary = target.with_name('user.tmp')
        power = ''
        if scheme:
            action, standby, video = scheme
            data = bytearray(80)
            data[0] = 1
            struct.pack_into('<I', data, 4, action)
            struct.pack_into('<I', data, 28, standby)
            struct.pack_into('<I', data, 56, video)
            if batteries:
                action, standby, video = batteries
                struct.pack_into('<I', data, 16, action)
                struct.pack_into('<I', data, 32, standby)
                struct.pack_into('<I', data, 60, video)
            # Wine's long values go on over lines.
            hexes = ','.join(f'{b:02x}' for b in data)
            power = ('\n[Control Panel\\\\PowerCfg] 1\n"CurrentPowerPolicy"="3"\n\n'
                     '[Control Panel\\\\PowerCfg\\\\PowerPolicies\\\\3] 1\n"Name"="x"\n'
                     f'"Policies"=hex:{hexes[:120]}\\\n  {hexes[120:]}\n')
        temporary.write_text('WINE REGISTRY Version 2\n\n[Control Panel\\\\Desktop] 1\n'
                             f'"ScreenSaveActive"="{active}"\n"SCRNSAVE.EXE"="{saver}"\n'
                             f'"ScreenSaveTimeOut"="{timeout}"\n"ScreenSaverIsSecure"="{secure}"\n' + power)
        temporary.replace(target)

    def start(self, lock=True, logind=False, standby=False, agent=None, win7=False, power_supply=None, **sounds):
        if agent:
            (self.root / 'fake/agent.mode').write_text(agent)
        self.guard = screen.Screen(
            prefix=self.root / 'prefix', ipc=self.root / 'ipc', logs=self.root / 'logs', env=None,
            saver_command=self.fake('saver'), idle_command=self.fake('idle'),
            lock_command=self.fake('lock') if lock else None,
            logind_command=self.fake('logind') if logind else None, dpms=0, standby=standby,
            agent_command=[sys.executable, str(self.root / 'agent.py'), str(self.root / 'fake')] if agent else None,
            win7=win7, power_supply=power_supply, **sounds)
        self.guard.start()
        if agent and not agent.startswith('exit'):
            self.pump(lambda: self.read('agent.args'))

    def read(self, name):
        try:
            return (self.root / 'fake' / name).read_text().splitlines()
        except FileNotFoundError:
            return []

    def pump(self, condition, timeout=10):
        """What supervisor.Session.wait does, until CONDITION holds."""
        end = time.monotonic() + timeout
        while not condition():
            if time.monotonic() > end:
                # Read only now: the stand-ins delete their .ctl files meanwhile.
                found = {name: self.read(name) for name in os.listdir(self.root / 'fake')}
                self.fail(f'timed out; {found!r}')
            select.select(self.guard.fds(), [], [], 0.02)
            self.guard.handle()

    def settle(self, seconds=0.5):
        end = time.monotonic() + seconds
        self.pump(lambda: time.monotonic() > end)

    def tell(self, role, *lines):
        self.pump(lambda: not (self.root / 'fake' / f'{role}.ctl').exists())
        temporary = self.root / 'fake' / f'{role}.new'
        temporary.write_text(''.join(line + '\n' for line in lines))
        temporary.replace(self.root / 'fake' / f'{role}.ctl')

    def request(self):
        temporary = self.root / 'ipc/lock-request.tmp'
        temporary.write_text('lock\n')
        temporary.replace(self.root / 'ipc/lock-request')

    @property
    def locked(self):
        return (self.root / 'ipc/lock').exists()

    def test_settings(self):
        prefix = self.root / 'prefix'
        self.assertEqual(screen.settings(prefix), screen.Settings(r'C:\windows\system32\ssstars.scr', 60, False))
        self.registry(active='0')
        self.assertEqual(screen.settings(prefix).timeout, 0)
        self.registry(saver='')
        self.assertEqual(screen.settings(prefix).timeout, 0)
        self.registry(secure='1')
        self.assertTrue(screen.settings(prefix).secure)

    def test_program(self):
        prefix = self.root / 'prefix'
        for path in (r'C:\windows\system32\ssstars.scr', r'C:\WINDOWS\System32\SSSTARS.SCR', 'ssstars.scr'):
            self.assertRegex(screen.program(prefix, path).lower(), r'^c:\\windows\\syswow64\\ssstars\.scr$')
        for path in (r'D:\savers\ssstars.scr', r'C:\other\ssstars.scr'):
            self.assertEqual(screen.program(prefix, path), path)

    def test_saver_once_per_idle_time(self):
        self.start()
        self.pump(lambda: self.read('idle.in') == ['dpms 0', 'sleep 0', 'idle 60'])
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('saver.args'))
        self.assertTrue(self.read('saver.args')[0].endswith(r'syswow64\ssstars.scr /s'))
        self.assertFalse(self.locked)
        self.tell('saver', 'exit 0')
        self.pump(lambda: self.guard.saver is None)
        self.settle()
        self.assertEqual(len(self.read('saver.args')), 1)
        self.tell('idle', 'say active', 'say idle')
        self.pump(lambda: len(self.read('saver.args')) == 2)

    def test_win7_saver(self):
        # Windows 7's Screen Saver Settings write the same values as XP's
        self.start(win7=True)
        self.pump(lambda: self.read('idle.in') == ['dpms 0', 'sleep 0', 'idle 60'])
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('saver.args'))
        self.assertTrue(self.read('saver.args')[0].endswith(r'ssstars.scr /s'))

    def test_settings_followed(self):
        self.start()
        self.pump(lambda: self.read('idle.in')[-1:] == ['idle 60'])
        self.registry(timeout='120')
        self.pump(lambda: self.read('idle.in')[-1:] == ['idle 120'])
        self.registry(timeout='120', secure='1')  # no new time: nothing to say
        self.settle()
        self.registry(active='0')
        self.pump(lambda: self.read('idle.in')[-1:] == ['off'])
        self.assertEqual(self.read('idle.in'), ['dpms 0', 'sleep 0', 'idle 60', 'idle 120', 'off'])

    def test_secure_saver(self):
        self.registry(secure='1')
        self.start()
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('lock.args') and self.read('saver.args'))
        self.assertEqual(self.read('lock.args'), ['--grace 5 --behind'])
        self.assertTrue(self.locked)
        self.tell('saver', 'exit 0')
        self.pump(lambda: self.read('lock.in') == ['saver-ended'])
        self.tell('lock', 'exit 0')
        self.pump(lambda: not self.locked)
        self.assertIsNone(self.guard.lock)

    def test_saver_over_locked_screen(self):
        self.start()
        self.request()
        self.pump(lambda: self.read('lock.args') == ['--grace 0'])
        self.tell('lock', 'say locked')
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('lock.in') == ['yield'] and self.read('saver.args'))
        self.request()  # asked again while locked
        self.pump(lambda: self.read('lock.in') == ['yield', 'lock'])
        self.assertEqual(len(self.read('lock.args')), 1)

    def test_sounds_only_for_switching(self):
        played = self.root / 'played'
        tool = self.root / 'bin/dm-tool'
        tool.parent.mkdir()
        tool.write_text('#!/bin/sh\n')
        tool.chmod(0o755)
        path = f"{tool.parent}{os.pathsep}{os.environ['PATH']}"
        with mock.patch.dict(os.environ, PATH=path):
            def play(word):
                return ['/bin/sh', '-c', f'echo {word} >> "{played}"']

            def heard():
                return played.read_text().split() if played.exists() else []

            self.start(switch_sound=play('switch'), return_sound=play('return'))
            self.request()
            self.pump(lambda: self.read('lock.args'))
            self.tell('lock', 'say locked', 'exit 0')
            self.pump(lambda: not self.locked)
            self.settle()
            self.assertEqual(heard(), [])
            (self.root / 'ipc/lock-request').write_text('switch\n')
            self.pump(lambda: len(self.read('lock.args')) == 2)
            self.tell('lock', 'say locked')
            self.pump(lambda: heard() == ['switch'])
            self.tell('lock', 'exit 0')
            self.pump(lambda: heard() == ['switch', 'return'])

    def lock_goes_to_logon(self, **options):
        """Whether a lock (Win+L) runs dm-tool, here a stand-in, once the screen is locked."""
        ran = self.root / 'ran'
        tool = self.root / 'bin/dm-tool'
        tool.parent.mkdir()
        tool.write_text(f'#!/bin/sh\necho "$1" >> "{ran}"\n')
        tool.chmod(0o755)
        with mock.patch.dict(os.environ, PATH=f"{tool.parent}{os.pathsep}{os.environ['PATH']}"):
            self.start(**options)
            self.request()
            self.pump(lambda: self.read('lock.args'))
            self.settle()
            self.assertFalse(ran.exists())
            self.tell('lock', 'say locked')
            self.pump(lambda: self.locked)
            self.settle()
        return ran.exists() and ran.read_text().split() == ['switch-to-greeter']

    def test_lock_with_fast_user_switching(self):
        self.assertTrue(self.lock_goes_to_logon(lock_switches=True))

    def test_xp_lock_is_black_before_the_logon_screen(self):
        """XP's own lock screen is told that the logon screen takes over, also one that waits."""
        program = self.root / 'xp-lock'
        program.write_text(f'#!/bin/sh\nexec "{sys.executable}" "$@"\n')
        program.chmod(0o755)
        fake = self.fake
        self.fake = lambda role: [str(program)] + fake(role)[1:] if role == 'lock' else fake(role)
        self.assertTrue(self.lock_goes_to_logon(lock_switches=True))
        self.assertIn('--switch', ' '.join(self.read('lock.args')))

    def test_lock_without_fast_user_switching(self):
        self.assertFalse(self.lock_goes_to_logon(lock_switches=True, no_switch=True))

    def test_lock_of_the_other_shells(self):
        self.assertFalse(self.lock_goes_to_logon())

    def test_lock_without_the_welcome_screen(self):
        """XP's logon options are watched, but another logon screen is shown: Win+L only locks."""
        self.assertFalse(self.lock_goes_to_logon(logon_config=self.root / 'greeter.json'))

    def test_no_switching_only_locks(self):
        played = self.root / 'played'
        self.start(switch_sound=['/bin/sh', '-c', f'echo switch >> "{played}"'], no_switch=True)
        (self.root / 'ipc/lock-request').write_text('switch\n')
        self.pump(lambda: self.read('lock.args'))
        self.tell('lock', 'say locked')
        self.pump(lambda: self.locked)
        self.settle()
        self.assertFalse(played.exists())

    def test_logon_options_watched(self):
        config = self.root / 'etc/greeter.json'
        config.parent.mkdir()
        config.write_text('{}')
        self.start(logon_config=config)
        self.settle()
        self.assertFalse(self.guard.logon_changed())
        (config.parent / 'other').write_text('')
        self.settle()
        self.assertFalse(self.guard.logon_changed())
        temporary = config.parent / 'greeter.json.new'
        temporary.write_text('{"classic_logon": true}')
        temporary.replace(config)
        self.settle()
        self.assertTrue(self.guard.logon_changed())
        self.assertFalse(self.guard.logon_changed())

    def test_lock_during_saver(self):
        self.start()
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('saver.args'))
        self.request()
        self.pump(lambda: self.read('lock.args') == ['--grace 0 --behind'])

    def test_lock_started_again(self):
        self.start()
        self.request()
        for count in (1, 2, 3, 4, 5):
            self.pump(lambda: len(self.read('lock.args')) == count)
            self.tell('lock', 'say locked', 'exit 1')
        self.pump(lambda: len(self.read('lock.args')) == 6)
        self.assertTrue(self.locked)

    def test_lock_that_never_locks_is_given_up(self):
        self.start()
        self.request()
        for count in (1, 2, 3):
            self.pump(lambda: len(self.read('lock.args')) == count)
            self.tell('lock', 'exit 1')
        self.pump(lambda: not self.locked)
        self.settle()
        self.assertEqual(len(self.read('lock.args')), 3)

    def test_lock_not_set_up(self):
        self.start()
        self.request()
        self.tell('lock', 'exit 2')
        self.pump(lambda: self.read('lock.args') and self.guard.lock is None)
        self.assertFalse(self.locked)

    def test_no_lock_screen(self):
        self.registry(secure='1')
        self.start(lock=False)
        self.request()
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('saver.args'))
        self.assertFalse(self.locked)

    def test_suspend_waits_for_the_lock(self):
        self.start(logind=True)
        self.tell('logind', 'say lock')
        self.pump(lambda: self.read('lock.args'))
        self.settle()
        self.assertEqual(self.read('logind.in'), [])
        self.tell('lock', 'say locked')
        self.pump(lambda: self.read('logind.in') == ['locked'])
        self.tell('logind', 'say lock')  # locked already: no wait
        self.pump(lambda: self.read('logind.in') == ['locked', 'locked'])

    def test_standby_locks_and_is_replaced(self):
        self.start(standby=True)
        self.pump(lambda: self.read('lock.args') == ['--standby'])
        self.assertFalse(self.locked)
        self.request()
        self.pump(lambda: self.read('lock.in') == ['start --grace 0'])
        self.assertTrue(self.locked)
        self.assertEqual(self.read('lock.args'), ['--standby'])
        self.tell('lock', 'say locked', 'exit 0')
        self.pump(lambda: self.read('lock.args') == ['--standby'] * 2)
        self.assertFalse(self.locked)

    def test_standby_behind_a_secure_saver(self):
        self.registry(secure='1')
        self.start(standby=True)
        self.pump(lambda: self.read('lock.args'))
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('lock.in') == ['start --grace 5 --behind'])
        self.tell('saver', 'exit 0')
        self.pump(lambda: self.read('lock.in')[-1] == 'saver-ended')

    def test_standby_that_dies_while_locked(self):
        self.start(standby=True)
        self.pump(lambda: self.read('lock.args'))
        self.request()
        self.pump(lambda: self.read('lock.in'))
        self.tell('lock', 'say locked', 'exit 1')
        self.pump(lambda: self.read('lock.args') == ['--standby', '--grace 0'])
        self.assertTrue(self.locked)

    def test_standby_given_up(self):
        self.start(standby=True)
        for count in (1, 2, 3, 4):
            self.pump(lambda: len(self.read('lock.args')) == count)
            self.tell('lock', 'exit 1')
        self.pump(lambda: self.guard.standby is None)
        self.settle()
        self.assertEqual(self.read('lock.args'), ['--standby'] * 4)
        self.request()  # one is started when asked for
        self.pump(lambda: self.read('lock.args')[-1] == '--grace 0')

    def test_standby_not_set_up(self):
        self.start(standby=True)
        self.pump(lambda: self.read('lock.args'))
        self.tell('lock', 'exit 2')
        self.pump(lambda: self.guard.standby is None)
        self.settle()
        self.assertEqual(self.read('lock.args'), ['--standby'])
        self.assertFalse(self.locked)

    # The polkit agent ----------------------------------------------

    @staticmethod
    def alive(pid):
        try:
            return Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()[0] != 'Z'
        except OSError:
            return False

    def test_agent_hides_before_the_lock_screen(self):
        self.start(agent='answers')
        self.request()
        self.pump(lambda: self.read('lock.args'))
        self.assertEqual(self.read('agent.hidden'), ['first'])
        self.assertEqual(self.read('agent.in'), ['hide'])
        self.tell('lock', 'say locked')
        self.request()                          # asked again: it is hidden
        self.settle()
        self.assertEqual(self.read('agent.in'), ['hide'])
        self.tell('lock', 'exit 0')
        self.pump(lambda: self.read('agent.in') == ['hide', 'show'])

    def test_agent_hides_before_the_waiting_lock_screen(self):
        self.start(agent='answers', standby=True)
        self.pump(lambda: self.read('lock.args'))
        self.assertEqual(self.read('agent.in'), [], 'a waiting lock screen shows nothing')
        self.request()
        self.pump(lambda: self.read('lock.in'))
        self.assertEqual(self.read('agent.hidden'), ['first'])

    def test_agent_hides_before_the_screen_saver(self):
        self.start(agent='answers')
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('saver.args'))
        self.assertEqual(self.read('agent.hidden'), ['first'])
        self.settle()
        self.assertEqual(self.read('agent.in'), ['hide'])
        self.tell('saver', 'exit 0')
        self.pump(lambda: self.read('agent.in') == ['hide', 'show'])

    def test_agent_shows_after_the_screen_saver_and_the_lock(self):
        self.registry(secure='1')
        self.start(agent='answers')
        for first, second in (('saver', 'lock'), ('lock', 'saver')):
            with self.subTest(ends_first=first):
                seen = len(self.read('agent.in'))
                for name in ('saver.args', 'lock.args'):  # what the agent looks for
                    (self.root / 'fake' / name).unlink(missing_ok=True)
                self.tell('idle', 'say active', 'say idle')
                self.pump(lambda: self.read('saver.args') and self.guard.lock)
                self.tell(first, 'exit 0')
                self.pump(lambda: getattr(self.guard, first) is None)
                self.settle()
                self.assertEqual(self.read('agent.in')[seen:], ['hide'])
                self.tell(second, 'exit 0')
                self.pump(lambda: self.read('agent.in')[seen:] == ['hide', 'show'])
        self.assertEqual(self.read('agent.hidden'), ['first', 'first'])

    def test_agent_stays_hidden_while_the_lock_is_started_again(self):
        self.start(agent='answers')
        self.request()
        self.pump(lambda: self.read('lock.args'))
        self.tell('lock', 'say locked', 'exit 1')
        self.pump(lambda: len(self.read('lock.args')) == 2)
        self.settle()
        self.assertEqual(self.read('agent.in'), ['hide'])

    def lock_time(self):
        began = time.monotonic()
        self.request()
        self.pump(lambda: self.read('lock.args'))
        return time.monotonic() - began

    def test_deaf_agent_holds_up_the_lock_for_two_seconds(self):
        self.start(agent='deaf')
        self.pump(lambda: self.read('agent.child'))
        agent, child = self.guard.agent.process.pid, int(self.read('agent.child')[0])
        took = self.lock_time()
        self.assertGreater(took, screen.HIDE_WAIT - 0.1)
        self.assertLess(took, screen.HIDE_WAIT + 1)
        self.pump(lambda: not self.alive(agent) and not self.alive(child))
        self.assertTrue(self.locked)
        self.pump(lambda: len(self.read('agent.args')) == 2)
        self.assertEqual(self.read('agent.args'), ['-', '--hidden'], 'started again, hidden')
        self.tell('lock', 'exit 0')
        self.pump(lambda: self.read('agent.in')[-1:] == ['show'])

    def test_stopped_agent(self):
        self.start(agent='answers')
        self.settle()
        os.kill(self.guard.agent.process.pid, signal.SIGSTOP)
        self.assertLess(self.lock_time(), screen.HIDE_WAIT + 1)
        self.assertTrue(self.locked)

    def test_agent_that_dies_at_hide(self):
        self.start(agent='dies')
        self.assertLess(self.lock_time(), 1.5)
        self.assertTrue(self.locked)

    def test_dead_agent_holds_up_nothing(self):
        self.start(agent='answers')
        self.settle()
        self.guard.agent.process.kill()
        self.guard.agent.process.wait()
        self.assertLess(self.lock_time(), 1)
        self.assertEqual(self.read('agent.in'), [])
        self.pump(lambda: self.read('agent.args') == ['-', '--hidden'])

    def test_agent_started_again(self):
        self.start(agent='exit 1')
        self.pump(lambda: self.guard.agent is None)
        self.settle()
        self.assertEqual(len(self.read('agent.args')), 4)
        self.assertLess(self.lock_time(), 1)

    def test_another_agent(self):
        self.start(agent='exit 2')
        self.pump(lambda: self.guard.agent is None)
        self.settle()
        self.assertEqual(len(self.read('agent.args')), 1)

    def test_agent_without_a_lock_screen(self):
        self.start(agent='answers', lock=False)
        self.request()
        self.settle()
        self.assertEqual(self.read('agent.in'), [])
        self.tell('idle', 'say idle')
        self.pump(lambda: self.read('saver.args'))
        self.assertEqual(self.read('agent.hidden'), ['first'])

    def test_agent_ends_with_the_session(self):
        self.start(agent='answers')
        process = self.guard.agent.process
        self.guard.close()
        self.assertIsNotNone(process.poll())

    def test_power(self):
        prefix = self.root / 'prefix'
        self.assertIsNone(screen.power(prefix))
        self.registry(scheme=(2, 600, 1200))
        self.assertEqual(screen.power(prefix, batteries=False), screen.Power(1200, 600, 'suspend'))
        self.assertEqual(screen.power(prefix, batteries=True), screen.Power(0, 0, 'suspend'))
        self.registry(scheme=(3, 900, 0))
        self.assertEqual(screen.power(prefix, batteries=False), screen.Power(0, 900, 'hibernate'))
        self.registry(scheme=(0, 900, 60))  # no action: the time alone does nothing
        self.assertEqual(screen.power(prefix, batteries=False), screen.Power(60, 0, 'suspend'))

    def test_win7_power(self):
        """Windows 7's active power plan: its own values, else the defaults; only in the Windows 7 session."""
        prefix = self.root / 'prefix'
        self.registry(scheme=(2, 600, 1200))
        base = 'System\\\\ControlSet001\\\\Control\\\\Power'
        plan = '381b4222-f694-41f0-9685-ff5bb260df2e'

        def default(subgroup, setting, ac, dc):
            return (f'[{base}\\\\PowerSettings\\\\{subgroup}\\\\{setting}\\\\DefaultPowerSchemeValues'
                    f'\\\\{plan}] 1\n"AcSettingIndex"=dword:{ac:08x}\n"DcSettingIndex"=dword:{dc:08x}\n\n')
        text = ('WINE REGISTRY Version 2\n\n'
                f'[{base}\\\\User\\\\PowerSchemes] 1\n"ActivePowerScheme"="{plan}"\n\n'
                + default('7516B95F-F776-4464-8C53-06167F40CC99', '3c0bc021-c8a8-4e07-a973-6b14cbcb2b7e', 600, 300)
                + default('238C9FA8-0AAD-41ED-83F4-97BE242C8F20', '29f6c1db-86da-48c5-9fdb-f2b67b1f44da', 0, 900)
                + default('238C9FA8-0AAD-41ED-83F4-97BE242C8F20', '9d7815a6-7ee4-497e-8888-515a05f02364', 1800, 0))
        (prefix / 'system.reg').write_text(text)
        self.assertEqual(screen.power(prefix, batteries=False, win7=True), screen.Power(600, 1800, 'hibernate'))
        self.assertEqual(screen.power(prefix, batteries=True, win7=True), screen.Power(300, 900, 'suspend'))
        # The other sessions keep XP's scheme.
        self.assertEqual(screen.power(prefix, batteries=False), screen.Power(1200, 600, 'suspend'))
        # A changed value of the plan
        text += (f'[{base}\\\\User\\\\PowerSchemes\\\\{plan}\\\\7516b95f-f776-4464-8c53-06167f40cc99'
                 '\\\\3c0bc021-c8a8-4e07-a973-6b14cbcb2b7e] 1\n"ACSettingIndex"=dword:000002d0\n\n')
        (prefix / 'system.reg').write_text(text)
        self.assertEqual(screen.power(prefix, batteries=False, win7=True), screen.Power(720, 1800, 'hibernate'))
        (prefix / 'system.reg').unlink()
        self.assertIsNone(screen.power(prefix, batteries=False, win7=True))

    def test_power_followed(self):
        bin_ = self.root / 'bin'
        bin_.mkdir()
        (bin_ / 'systemctl').write_text(f'#!/bin/sh\necho "$*" >> {self.root}/fake/systemctl\n')
        (bin_ / 'systemctl').chmod(0o755)
        path = os.environ['PATH']
        os.environ['PATH'] = f'{bin_}:{path}'
        self.addCleanup(os.environ.__setitem__, 'PATH', path)
        screen.on_batteries = lambda: False
        self.addCleanup(setattr, screen, 'on_batteries', ORIGINAL_BATTERIES)
        self.start()
        self.pump(lambda: self.read('idle.in') == ['dpms 0', 'sleep 0', 'idle 60'])
        self.tell('idle', 'say sleep')  # no scheme: no sleep
        self.settle()
        self.assertEqual(self.read('systemctl'), [])
        self.registry(scheme=(2, 600, 1200))
        self.pump(lambda: self.read('idle.in')[3:] == ['dpms 1200', 'sleep 600'])
        self.registry(scheme=(2, 600, 300))  # only what changed
        self.pump(lambda: self.read('idle.in')[5:] == ['dpms 300'])
        self.tell('idle', 'say sleep')
        self.pump(lambda: self.read('systemctl') == ['suspend'])
        self.registry(scheme=(3, 900, 300))
        self.pump(lambda: self.read('idle.in')[6:] == ['sleep 900'])
        self.tell('idle', 'say awake', 'say sleep')
        self.pump(lambda: self.read('systemctl') == ['suspend', 'hibernate'])
        self.registry()  # the scheme is gone: the session's dpms, no sleep
        self.pump(lambda: self.read('idle.in')[7:] == ['dpms 0', 'sleep 0'])

    def test_power_source_followed(self):
        """Pulling the charger out applies the scheme's battery times at once, plugging it in the others."""
        supplies = self.root / 'power_supply'
        for name, kind in (('AC', 'Mains'), ('BAT0', 'Battery')):
            (supplies / name).mkdir(parents=True)
            (supplies / name / 'type').write_text(kind + '\n')
        online = supplies / 'AC/online'
        online.write_text('1\n')
        self.registry(scheme=(2, 600, 1200), batteries=(2, 300, 120))
        self.start(power_supply=supplies)
        self.pump(lambda: self.read('idle.in') == ['dpms 1200', 'sleep 600', 'idle 60'])
        online.write_text('0\n')
        self.guard.power_changed()
        self.pump(lambda: self.read('idle.in')[3:] == ['dpms 120', 'sleep 300'])
        self.guard.power_changed()  # the battery's charge: nothing new
        self.settle()
        self.assertEqual(len(self.read('idle.in')), 5)
        online.write_text('1\n')
        self.guard.power_changed()
        self.pump(lambda: self.read('idle.in')[5:] == ['dpms 1200', 'sleep 600'])

    def test_idle_watch_restarted(self):
        self.start()
        for count in (1, 2, 3, 4):
            self.pump(lambda: len(self.read('idle.args')) == count)
            self.tell('idle', 'exit 1')
        self.pump(lambda: self.guard.idle is None)
        self.settle()
        self.assertEqual(len(self.read('idle.args')), 4)


class Setting(unittest.TestCase):
    """Which agent and which lock screen the supervisor gives the guard."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.assets = Path(temporary.name)
        for name in ('credui/credui.dll', 'themes/Luna/luna.msstyles', 'helper', 'agent'):
            (self.assets / name).parent.mkdir(parents=True, exist_ok=True)
            (self.assets / name).write_bytes(b'')

    def command(self, shell=None, lock_screen=True):
        return screen.agent_command(self.assets / 'agent', self.assets / 'helper', self.assets, shell, 120,
                                    '/ipc/lock-request' if lock_screen else None)

    def test_command(self):
        command = self.command()
        self.assertEqual(command[0], str(self.assets / 'agent'))
        self.assertEqual(command[1:], ['--dpi', '120', '--assets', str(self.assets), '--lock-request',
                                       '/ipc/lock-request'])
        self.assertNotIn('--lock-request', self.command(lock_screen=False))

    def test_something_missing(self):
        for name in ('agent', 'helper', 'credui/credui.dll', 'themes/Luna/luna.msstyles'):
            (self.assets / name).rename(self.assets / 'away')
            self.assertIsNone(self.command(), name)
            (self.assets / 'away').rename(self.assets / name)

    def test_other_shells(self):
        """ReactOS's and Windows 7's prompts want their own shell's files."""
        (self.assets / 'manifest.json').write_text('{}')
        for shell, names in (('reactos', ('resources/credui.dll', 'fonts/tahoma.ttf')),
                             ('win7', ('themes/Aero/aero.msstyles', 'system32/imageres.dll',
                                       'system32/authui.dll'))):
            self.assertIsNone(self.command(shell), shell)
            for name in names:
                (self.assets / name).parent.mkdir(parents=True, exist_ok=True)
                (self.assets / name).write_bytes(b'')
            command = self.command(shell, lock_screen=False)
            self.assertEqual(command[1:], ['--dpi', '120', '--assets', str(self.assets)], shell)

    def test_lock_screens(self):
        """Windows 7's and ReactOS's lock screens (greeter/shell-lock.c), with their shell's files."""
        program = '/bridge/shell-lock'
        for shell, name in (('win7', 'system32/authui.dll'), ('reactos', 'system32/msgina.dll')):
            self.assertIsNone(screen.shell_lock_command(program, shell, self.assets, 'ja', 120), shell)
            (self.assets / name).parent.mkdir(parents=True, exist_ok=True)
            (self.assets / name).write_bytes(b'')
            command = screen.shell_lock_command(program, shell, self.assets, 'ja', 120)
            self.assertEqual(command, [program, '--shell', shell, '--assets', str(self.assets),
                                       '--lang', 'ja', '--dpi', '120'])


if __name__ == '__main__':
    unittest.main()
