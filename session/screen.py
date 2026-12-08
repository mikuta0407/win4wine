"""The XP session's screen savers and lock screen, and what shares the screen
with them: the permission prompt.

The supervisor owns this and sleeps on its pipes (fds) and processes
(processes) with everything else; handle() then does what has happened. It
polls nothing, so an idle machine is not woken up.

 * session/idle-watch.c says when the user is idle and when they come back,
   with XP's own settings from Display Properties (HKCU\\Control Panel\\Desktop
   in the prefix's user.reg, which is watched with inotify; the wineserver
   writes it within half a minute of a change).
 * The screen saver is the .scr the user chose, run with /s as XP runs it.
 * Power Options' scheme (HKCU\\Control Panel\\PowerCfg, Wine patch 0215)
   says when the monitor goes off (DPMS, which the X server then does) and
   when the system goes to standby or hibernates (systemd, through logind,
   which locks the screen first as for any suspend). Without a scheme the
   session's "dpms" setting holds and the system does not sleep. In the
   Windows 7 session it is the active power plan instead (HKLM's
   Control\\Power in system.reg, Wine patch 0246), and screen savers are
   left out (win7=True).
 * One lock screen waits, ready but not shown (--standby), so that locking
   does not wait for a program to start; the next one is started when the
   screen is unlocked.
 * The polkit agent (session/polkit-agent.c) runs here too, as it must give
   way: its prompt holds the keyboard, so it has to be gone before a lock
   screen or a screen saver shows, or the password typed there would go into
   the hidden prompt. A problem with the agent never keeps the screen from
   locking. An agent that ends is started again.
 * The lock screen (greeter/xp-lock.c) comes up when it is asked for: by
   LockWorkStation (Wine patch 0167 writes IPC/lock-request), by logind (lid
   and suspend, session/logind-watch.c) or with "On resume, password
   protect" behind a starting screen saver. IPC/lock exists while the screen
   is locked; a lock screen that dies without unlocking is started again.

Between this and the lock screen (its stdin and stdout):
  to it:    start        to the waiting one: lock now, with the options after it
            yield        a screen saver starts over the locked screen
            saver-ended  the screen saver's process ended
            lock         lock now, also within the screen saver's grace time
  from it:  locked       it holds the keyboard and the pointer
            behind       it waits below the screen saver
and it exits with 0 when unlocked, 2 when it cannot work on this machine.

Between this and the agent:
  to it:    hide         before a lock screen or a screen saver: end the prompt
            show         the screen is unlocked and no screen saver runs
  from it:  hidden       the prompt's process has ended
After 2 s without "hidden" its process group is killed, which ends the prompt.
It exits with 2 when another agent is registered. Started while the screen is
not free, it gets --hidden.
"""
from collections import deque
import ctypes
import os
from pathlib import Path
import re
import select
import signal
import struct
import subprocess
import time
from typing import NamedTuple

import keyboard

IN_CLOSE_WRITE, IN_MOVED_TO = 0x8, 0x80
DESKTOP_KEY = r'Control Panel\Desktop'
# Seconds in which a screen saver can be dismissed without the password, as
# XP's ScreenSaverGracePeriod.
GRACE = 5
# Lock screens that may die in a row before one has locked anything
LOCK_FAILURES = 3
# Seconds the agent has to end its prompt before it is killed
HIDE_WAIT = 2


POWER_KEY = r'Control Panel\PowerCfg'
# USER_POWER_POLICY: IdleAc.Action, IdleTimeoutAc, VideoTimeoutAc and the
# same on batteries (Dc).
POWER_ACTIONS = {2: 'suspend', 3: 'hibernate'}   # PowerActionSleep, PowerActionHibernate


# Windows 7's power plans (system.reg): the subgroup and setting of the
# monitor's timeout, of sleep and of hibernation, in seconds.
WIN7_POWER_KEY = r'System\ControlSet001\Control\Power'
WIN7_VIDEO = ('7516b95f-f776-4464-8c53-06167f40cc99', '3c0bc021-c8a8-4e07-a973-6b14cbcb2b7e')
WIN7_SLEEP = ('238c9fa8-0aad-41ed-83f4-97be242c8f20', '29f6c1db-86da-48c5-9fdb-f2b67b1f44da')
WIN7_HIBERNATE = ('238c9fa8-0aad-41ed-83f4-97be242c8f20', '9d7815a6-7ee4-497e-8888-515a05f02364')


class Power(NamedTuple):
    video: int      # seconds idle before the monitor goes off, 0 for never
    sleep: int      # seconds idle before ACTION, 0 for never
    action: str     # 'suspend' or 'hibernate'


def on_batteries():
    """Whether the machine runs on its batteries: none of its mains supplies is online."""
    mains, online = False, False
    for supply in Path('/sys/class/power_supply').glob('*'):
        try:
            kind = (supply / 'type').read_text().strip()
            if kind == 'Mains':
                mains = True
                online = online or (supply / 'online').read_text().strip() == '1'
        except OSError:
            continue
    return mains and not online


def power_sections(prefix):
    """The keys under Windows 7's Control\\Power in the prefix's system.reg:
    their paths below it (in lower case) -> their values (names in lower
    case; dwords as numbers, strings as text)."""
    start = '[' + WIN7_POWER_KEY.replace('\\', '\\\\').lower() + '\\\\'
    sections, values = {}, None
    try:
        lines = (Path(prefix) / 'system.reg').read_text(encoding='utf-8', errors='replace').splitlines()
    except OSError:
        return sections
    for line in lines:
        if line.startswith('['):
            name = line[:line.rfind(']')].lower()
            values = None
            if name.startswith(start):
                values = sections.setdefault(name[len(start):].replace('\\\\', '\\'), {})
        elif values is not None:
            m = re.match(r'"((?:[^"\\]|\\.)*)"=(?:dword:([0-9a-fA-F]{8})|"((?:[^"\\]|\\.)*)")$', line)
            if m:
                values[keyboard.unescape(m.group(1)).lower()] = \
                    int(m.group(2), 16) if m.group(2) else keyboard.unescape(m.group(3))
    return sections


def win7_power(prefix, batteries=None):
    """The active power plan's times in a Windows 7 prefix, as the AC or
    battery part applies now; None without Windows 7's power plans. Sleep
    comes first; hibernation only when the plan does not sleep."""
    sections = power_sections(prefix)
    plan = str(sections.get('user\\powerschemes', {}).get('activepowerscheme', '')).lower()
    if not plan:
        return None
    part = 'dc' if (on_batteries() if batteries is None else batteries) else 'ac'

    def seconds(subgroup, setting):
        value = sections.get(f'user\\powerschemes\\{plan}\\{subgroup}\\{setting}', {}).get(f'{part}settingindex')
        if value is None:
            value = sections.get(f'powersettings\\{subgroup}\\{setting}\\defaultpowerschemevalues\\{plan}',
                                 {}).get(f'{part}settingindex', 0)
        return value if isinstance(value, int) else 0
    video, sleep, hibernate = seconds(*WIN7_VIDEO), seconds(*WIN7_SLEEP), seconds(*WIN7_HIBERNATE)
    if sleep:
        return Power(video, sleep, 'suspend')
    return Power(video, hibernate, 'hibernate' if hibernate else 'suspend')


def power(prefix, batteries=None, win7=False):
    """The active Power Options scheme's times, as the AC or battery part
    applies now; None when the prefix has no scheme. WIN7: the Windows 7
    session's power plan instead."""
    if win7:
        return win7_power(prefix, batteries)
    current = keyboard.registry_values(Path(prefix), POWER_KEY).get('CurrentPowerPolicy', '')
    if not current.isdigit():
        return None
    data = keyboard.registry_binary(Path(prefix), rf'{POWER_KEY}\PowerPolicies\{current}', 'Policies')
    if not data or len(data) < 64:
        return None
    (action_ac,) = struct.unpack_from('<I', data, 4)
    (action_dc,) = struct.unpack_from('<I', data, 16)
    idle_ac, idle_dc = struct.unpack_from('<II', data, 28)
    video_ac, video_dc = struct.unpack_from('<II', data, 56)
    if on_batteries() if batteries is None else batteries:
        action, idle, video = action_dc, idle_dc, video_dc
    else:
        action, idle, video = action_ac, idle_ac, video_ac
    if action not in POWER_ACTIONS:
        idle = 0
    return Power(video, idle, POWER_ACTIONS.get(action, 'suspend'))


class Settings(NamedTuple):
    saver: str      # the .scr as a Windows path, '' for none
    timeout: int    # seconds idle before it starts, 0 for never
    secure: bool    # "On resume, password protect"


def settings(prefix):
    """The Screen Saver tab's settings in the prefix, with Windows' defaults."""
    values = {k.lower(): v for k, v in keyboard.registry_values(Path(prefix), DESKTOP_KEY).items()}
    saver = values.get('scrnsave.exe', '').strip()
    try:
        timeout = int(values.get('screensavetimeout', 300))
    except ValueError:
        timeout = 300
    if values.get('screensaveactive', '1') == '0' or not saver or saver.lower() == '(none)':
        timeout = 0
    return Settings(saver, max(0, timeout), values.get('screensaverissecure', '0') == '1')


def program(prefix, path):
    """PATH of a screen saver as a program started from Linux finds it.

    The Screen Saver tab is a 32-bit program: its system32 is the prefix's
    syswow64, where XP's screen savers are (prefix/extras.py). What Wine
    starts from outside is 64-bit and would look in the real system32."""
    match = re.match(r'(?i)^(?:(c:\\windows)\\system32\\)?([^\\:]+)$', path)
    if not match:
        return path
    windows = Path(prefix) / 'drive_c/windows'
    name = match.group(2).lower()

    def there(directory):
        try:
            return any(entry.lower() == name for entry in os.listdir(windows / directory))
        except OSError:
            return False
    if there('system32') or not there('syswow64'):
        return path
    return f'{match.group(1) or "C:\\windows"}\\syswow64\\{match.group(2)}'


class Watch:
    """inotify on directories, for the files written into them or renamed there."""

    def __init__(self, *directories):
        libc = ctypes.CDLL(None, use_errno=True)
        self.fd = libc.inotify_init1(os.O_NONBLOCK | os.O_CLOEXEC)
        if self.fd < 0:
            raise OSError(ctypes.get_errno(), 'inotify')
        self.directories = {}
        for directory in directories:
            number = libc.inotify_add_watch(self.fd, os.fsencode(directory), IN_CLOSE_WRITE | IN_MOVED_TO)
            if number < 0:
                os.close(self.fd)
                raise OSError(ctypes.get_errno(), f'inotify {directory}')
            self.directories[number] = Path(directory)

    def paths(self):
        """The files changed since the last call."""
        found = set()
        while True:
            try:
                data = os.read(self.fd, 65536)
            except BlockingIOError:
                return found
            offset = 0
            while offset + 16 <= len(data):
                number, _, _, length = struct.unpack_from('iIII', data, offset)
                name = data[offset + 16:offset + 16 + length].rstrip(b'\0')
                if number in self.directories:
                    found.add(self.directories[number] / os.fsdecode(name))
                offset += 16 + length

    def close(self):
        os.close(self.fd)


class Helper:
    """A child process that talks in lines on its stdin and stdout."""

    def __init__(self, command, log, env):
        with open(log, 'ab', buffering=0) as errors:
            errors.write(f'\n--- start {time.time()} ---\n'.encode())
            self.process = subprocess.Popen(command, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                            stderr=errors, start_new_session=True)
        self.out = self.process.stdout.fileno()
        os.set_blocking(self.out, False)
        self.buffer = b''
        self.ended = False  # its stdout is at its end

    def send(self, word):
        try:
            self.process.stdin.write(word.encode() + b'\n')
            self.process.stdin.flush()
        except (OSError, ValueError):
            pass  # It exited; its exit is handled.

    def lines(self):
        while not self.ended:
            try:
                data = os.read(self.out, 4096)
            except BlockingIOError:
                break
            if not data:
                self.ended = True
            self.buffer += data
        *lines, self.buffer = self.buffer.split(b'\n')
        return [line.decode(errors='replace').strip() for line in lines]

    def fds(self):
        return [] if self.ended else [self.out]

    def close(self):
        for pipe in (self.process.stdin, self.process.stdout):
            try:
                pipe.close()
            except OSError:
                pass


class Screen:
    def __init__(self, *, prefix, ipc, logs, env, saver_command, idle_command=None, lock_command=None,
                 logind_command=None, dpms=0, standby=False, agent_command=None, win7=False):
        """SAVER_COMMAND runs a Windows program (the session's Wine); a
        command that is None leaves its part out. DPMS: seconds idle before
        the monitor goes off, 0 for never. STANDBY: keep a lock screen
        started and waiting. AGENT_COMMAND: the polkit agent. WIN7: the
        Windows 7 session: its power plan, and no screen savers (idle-watch
        then serves the power times only)."""
        self.prefix, self.ipc, self.logs, self.env = Path(prefix), Path(ipc), Path(logs), env
        self.saver_command = list(saver_command)
        self.idle_command, self.lock_command, self.logind_command = idle_command, lock_command, logind_command
        self.dpms = dpms
        self.win7 = win7
        self.idle = self.logind = self.lock = None  # Helpers
        self.standby = None                         # the lock screen that waits
        self.standby_wanted = standby
        self.standby_restarts = deque()
        self.agent_command = agent_command
        self.agent = None
        self.agent_hidden = False                   # told to hide its prompt
        self.agent_restarts = deque()
        self.saver = None                           # its process
        self.watch = None
        self.current = Settings('', 0, False)
        self.sent = None            # the idle command idle-watch has
        self.power = None           # the Power Options times it has
        self.sleeper = None         # systemctl suspend or hibernate
        self.lock_ready = False     # the lock screen reported that it is up
        self.lock_failures = 0
        self.suspending = False     # logind waits for the screen to be locked
        self.idle_restarts = deque()
        self.started = False

    # The supervisor's side ------------------------------------------

    def start(self):
        if self.started:
            return
        self.started = True
        self.request.unlink(missing_ok=True)
        self.watch = Watch(self.prefix, self.ipc)
        if self.idle_command:
            self.start_idle()
        if self.logind_command and self.lock_command:
            self.logind = Helper(self.logind_command, self.logs / 'logind.log', self.env)
        self.start_agent()
        self.start_standby()

    @property
    def request(self):
        return self.ipc / 'lock-request'

    @property
    def lock_file(self):
        return self.ipc / 'lock'

    def fds(self):
        fds = [self.watch.fd] if self.watch else []
        for helper in self.helpers():
            fds += helper.fds()
        return fds

    def helpers(self):
        return [h for h in (self.idle, self.logind, self.lock, self.standby, self.agent) if h]

    def processes(self):
        helpers = [h.process for h in self.helpers()]
        return helpers + ([self.saver] if self.saver else [])

    def handle(self):
        if not self.started:
            return
        changed = self.watch.paths() if self.watch else set()
        if {self.prefix / 'user.reg', self.prefix / 'system.reg'} & changed:
            self.apply_settings()
        if self.request in changed and self.request.exists():
            self.request.unlink(missing_ok=True)
            self.request_lock()
        if self.logind:
            for line in self.logind.lines():
                if line == 'lock':
                    self.suspending = True
                    self.request_lock()
            if self.logind.process.poll() is not None:
                print('logind-watch exited: no lock on suspend; see logind.log', flush=True)
                self.logind.close()
                self.logind = None
                self.suspending = False
        if self.sleeper and self.sleeper.poll() is not None:
            self.sleeper = None
        if self.saver and self.saver.poll() is not None:
            self.saver = None
            if self.lock:
                self.lock.send('saver-ended')
        if self.lock:
            self.handle_lock()
        if self.standby:
            self.handle_standby()
        if self.idle:
            self.handle_idle()
        # Last, when it is known what the screen shows now.
        if self.agent:
            self.handle_agent()

    def stop_saving(self):
        """No more screen savers (the shell failed); the lock stays."""
        if self.idle:
            self.halting([self.idle.process])
            self.idle.close()
            self.idle = None
        self.idle_command = None

    def close(self, halt):
        """End everything, with HALT (supervisor.Session.halt)."""
        processes = self.processes()
        if processes:
            halt(*processes)
        for helper in self.helpers():
            helper.close()
        self.idle = self.logind = self.lock = self.standby = self.agent = self.saver = None
        if self.watch:
            self.watch.close()
            self.watch = None
        self.lock_file.unlink(missing_ok=True)
        self.started = False

    @staticmethod
    def halting(processes):
        for process in processes:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()

    # Idle time and screen saver -------------------------------------

    def start_idle(self):
        self.idle = Helper(self.idle_command, self.logs / 'idle-watch.log', self.env)
        self.sent = self.power = None
        self.apply_settings()

    def apply_settings(self):
        self.current = settings(self.prefix)
        if not self.idle:
            return
        scheme = power(self.prefix, win7=self.win7) or Power(self.dpms, 0, 'suspend')
        if scheme != self.power:
            if not self.power or scheme.video != self.power.video:
                self.idle.send(f'dpms {scheme.video}')
            if not self.power or scheme.sleep != self.power.sleep:
                self.idle.send(f'sleep {scheme.sleep}')
            self.power = scheme
        command = f'idle {self.current.timeout}' if self.current.timeout and not self.win7 else 'off'
        if command != self.sent:
            # Only a change: a new time starts idle-watch's report afresh.
            self.sent = command
            self.idle.send(command)

    def handle_idle(self):
        for line in self.idle.lines():
            if line == 'idle':
                self.start_saver()
            elif line == 'sleep' and self.power and self.power.sleep:
                self.sleep(self.power.action)
        if self.idle.process.poll() is not None:
            self.idle.close()
            self.idle = None
            now = time.monotonic()
            self.idle_restarts.append(now)
            while self.idle_restarts and now - self.idle_restarts[0] > 120:
                self.idle_restarts.popleft()
            if len(self.idle_restarts) > 3:
                print('idle-watch keeps exiting: no screen saver; see idle-watch.log', flush=True)
            else:
                self.start_idle()

    def sleep(self, action):
        """Power Options' standby or hibernation, through logind: it locks the
        screen first (logind-watch) and refuses what the machine cannot do."""
        with open(self.logs / 'power.log', 'ab', buffering=0) as log:
            log.write(f'{time.time()} {action}\n'.encode())
            try:
                # Not waited for: logind asks this loop to lock the screen first.
                self.sleeper = subprocess.Popen(['systemctl', action], env=self.env, stdin=subprocess.DEVNULL, stdout=log,
                                 stderr=subprocess.STDOUT, start_new_session=True)
            except OSError as e:
                log.write(f'{e}\n'.encode())

    def start_saver(self):
        """idle-watch reports "idle" once until the user comes back, so a
        screen saver that ends by itself is not started again before that."""
        current = settings(self.prefix)
        if self.saver or not current.timeout:
            return
        self.hide_agent()
        if self.lock:
            self.lock.send('yield')
        elif current.secure and self.lock_command:
            self.start_lock(behind=True, grace=GRACE)
        with open(self.logs / 'screensaver.log', 'ab', buffering=0) as log:
            log.write(f'\n--- {current.saver} {time.time()} ---\n'.encode())
            try:
                self.saver = subprocess.Popen([*self.saver_command, program(self.prefix, current.saver), '/s'],
                                              env=self.env,
                                              stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                              start_new_session=True)
            except OSError as e:
                log.write(f'{e}\n'.encode())
                if self.lock:
                    self.lock.send('saver-ended')

    # Lock screen ----------------------------------------------------

    def request_lock(self):
        if not self.lock_command:
            self.locked()
        elif self.lock:
            self.lock.send('lock')
            if self.lock_ready:
                self.locked()
        else:
            self.lock_failures = 0
            self.start_lock(behind=self.saver is not None, grace=0)

    def start_lock(self, behind, grace):
        self.hide_agent()  # first: nothing else may be reading the keyboard
        self.lock_ready = False
        self.lock_file.write_text('locked\n')
        options = ['--grace', str(grace)] + (['--behind'] if behind else [])
        waiting, self.standby = self.standby, None
        if waiting:
            if waiting.process.poll() is None:
                # Should it die now, handle_lock starts another.
                waiting.send(' '.join(['start', *options]))
                self.lock = waiting
                return
            waiting.close()
        try:
            self.lock = Helper([*self.lock_command, *options], self.logs / 'lock.log', self.env)
        except OSError as e:
            print(f'cannot start the lock screen: {e}', flush=True)
            self.unlocked()

    def handle_lock(self):
        status = self.lock.process.poll()  # first, so that its last lines are read below
        for line in self.lock.lines():
            if line in ('locked', 'behind'):
                self.lock_ready = True
                self.lock_failures = 0
                self.locked()
        if status is None:
            return
        self.lock.close()
        self.lock = None
        if status == 0:
            self.unlocked()
        elif status == 2:
            self.standby_wanted = False
            print('the lock screen cannot work here; see lock.log', flush=True)
            self.unlocked()
        else:
            # It died with the screen locked, or on its way there.
            if not self.lock_ready:
                self.lock_failures += 1
            if self.lock_failures < LOCK_FAILURES:
                print(f'the lock screen ended with status {status}: starting it again', flush=True)
                self.start_lock(behind=self.saver is not None, grace=0)
            else:
                print('the lock screen keeps failing: giving up; see lock.log', flush=True)
                self.unlocked()

    def unlocked(self):
        self.lock_file.unlink(missing_ok=True)
        self.locked()  # nothing left to wait for
        self.start_standby()

    def start_standby(self):
        """A lock screen for the next time, ready but not shown."""
        if not (self.standby_wanted and self.lock_command) or self.standby or self.lock:
            return
        try:
            self.standby = Helper([*self.lock_command, '--standby'], self.logs / 'lock.log', self.env)
        except OSError as e:
            print(f'cannot start the lock screen ahead: {e}', flush=True)

    def handle_standby(self):
        status = self.standby.process.poll()
        self.standby.lines()  # it has nothing to say; this notices the end of its stdout
        if status is None:
            return
        self.standby.close()
        self.standby = None
        now = time.monotonic()
        self.standby_restarts.append(now)
        while self.standby_restarts and now - self.standby_restarts[0] > 120:
            self.standby_restarts.popleft()
        # Without one, a lock screen is started when it is asked for.
        if status == 2 or len(self.standby_restarts) > 3:
            self.standby_wanted = False
            print(f'the waiting lock screen ended with status {status}: none is kept; see lock.log', flush=True)
        else:
            self.start_standby()

    # Permission prompt ----------------------------------------------

    def start_agent(self):
        if not self.agent_command:
            return
        self.agent_hidden = bool(self.lock or self.saver)
        options = ['--hidden'] if self.agent_hidden else []
        try:
            self.agent = Helper([*self.agent_command, *options], self.logs / 'polkit.log', self.env)
        except OSError as e:
            print(f'cannot start the polkit agent: no permission prompt: {e}', flush=True)
            self.agent_command = None

    def hide_agent(self):
        """Have the agent end its prompt, and return once that is gone, after
        HIDE_WAIT seconds at the latest."""
        if not self.agent or self.agent_hidden:
            return
        self.agent_hidden = True
        self.agent.lines()  # nothing old is taken for the answer
        self.agent.send('hide')
        deadline = time.monotonic() + HIDE_WAIT
        while 'hidden' not in self.agent.lines():
            left = deadline - time.monotonic()
            if self.agent.process.poll() is not None or left <= 0:
                if left <= 0:
                    print('the polkit agent does not hide its prompt: killed', flush=True)
                self.kill_agent()
                return
            # Briefly: the agent may end and leave its stdout to its prompt.
            select.select(self.agent.fds(), [], [], min(left, 0.05))

    def kill_agent(self):
        """The agent and its prompt, which is in the agent's process group."""
        try:
            os.killpg(self.agent.process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        self.agent.process.wait()

    def handle_agent(self):
        status = self.agent.process.poll()
        self.agent.lines()  # a late "hidden"; this notices the end of its stdout
        if status is None:
            if self.agent_hidden and not self.lock and not self.saver:
                self.agent_hidden = False
                self.agent.send('show')
            return
        self.kill_agent()  # a prompt it left behind
        self.agent.close()
        self.agent = None
        now = time.monotonic()
        self.agent_restarts.append(now)
        while self.agent_restarts and now - self.agent_restarts[0] > 120:
            self.agent_restarts.popleft()
        if status == 2:
            print('another polkit agent is registered: no permission prompt until the next logon; see polkit.log',
                  flush=True)
            self.agent_command = None
        elif len(self.agent_restarts) > 3:
            print(f'the polkit agent keeps ending (status {status}): no permission prompt until the next logon; '
                  'see polkit.log', flush=True)
            self.agent_command = None
        else:
            self.start_agent()

    def locked(self):
        """Let logind suspend the machine, if it waits for the lock."""
        if self.suspending and self.logind:
            self.logind.send('locked')
        self.suspending = False
