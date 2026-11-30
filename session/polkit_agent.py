#!/usr/bin/env python3
"""The session's polkit agent: it has the permission prompt ask for an
administrator's password (plans/uac.md).

  polkit_agent.py [--dpi N] [--assets DIR] [--lock-request PATH] [--hidden]
  polkit_agent.py --process PID --prompt COMMAND    only for tests

--dpi, --assets and --lock-request (what Win+L in the prompt writes) go to the
prompt. With --hidden it starts as after "hide".

It registers with polkitd at /org/lunaticos/PolicyKit1/AuthenticationAgent as
the agent of this login session (XDG_SESSION_ID, or the one logind names for
this process), or of the process PID, and again each time polkitd appears on
the bus. Another agent being registered ends it with exit status 2.

It decides nothing. polkit takes an approval only from its own setuid helper
(polkit-agent-helper-1), which the prompt starts and which checks the
password with PAM. The agent only says that the prompt has ended.

polkitd calls it (org.freedesktop.PolicyKit1.AuthenticationAgent), and nobody
else may:

  BeginAuthentication(action, message, icon, details, cookie, identities)
      answered when the prompt has ended. One prompt shows at a time; further
      requests wait in the order they came, for 120 s at most.
  CancelAuthentication(cookie)
      ends that prompt, or takes the request out of the queue.

The prompt (greeter/xp-permission.py) gets one line of JSON on stdin, which
stays open while it runs: "cookie", "message", "action" (the action's
description, or its ID), "program" (the name of the process that asks, or
empty) and "users", the administrators as {"uid", "name", "fullname"}, the
session's user first. It answers with one line on stdout: "ok", "failed" (both
end the request, and polkit knows from its helper whether it is approved) or
"cancel". Anything else fails the request. SIGTERM ends it.

Lines on stdin, from the supervisor (session/screen.py):
  hide    end the prompt and cancel all requests, those to come too; then
          print "hidden", once the prompt's process has ended
  show    take requests again
The end of stdin ends the prompt and the agent.

The log (stderr) names the action, the program and the outcome, never the
cookie or polkit's message.
"""
import argparse
from collections import deque
import json
import os
from pathlib import Path
import pwd
import shlex
import signal
import subprocess
import sys

from gi.repository import Gio, GLib

ROOT = Path(__file__).resolve().parents[1]
PATH = '/org/lunaticos/PolicyKit1/AuthenticationAgent'
INTERFACE = 'org.freedesktop.PolicyKit1.AuthenticationAgent'
XML = f'''<node><interface name="{INTERFACE}">
<method name="BeginAuthentication">
<arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/>
<arg type="a{{ss}}" direction="in"/><arg type="s" direction="in"/><arg type="a(sa{{sv}})" direction="in"/>
</method>
<method name="CancelAuthentication"><arg type="s" direction="in"/></method>
</interface></node>'''
AUTHORITY = 'org.freedesktop.PolicyKit1'
AUTHORITY_PATH = '/org/freedesktop/PolicyKit1/Authority'
AUTHORITY_INTERFACE = AUTHORITY + '.Authority'
LOGIN, LOGIN_PATH = 'org.freedesktop.login1', '/org/freedesktop/login1'
CANCELLED = 'org.freedesktop.PolicyKit1.Error.Cancelled'
FAILED = 'org.freedesktop.PolicyKit1.Error.Failed'
DENIED = 'org.freedesktop.DBus.Error.AccessDenied'

WAIT = 120          # s a request may wait for its turn
KILL_AFTER = 1      # s a prompt has to end after SIGTERM
# polkit's texts may come from any program: how much of them the prompt gets
# (it draws less), so that its one line always fits into the pipe.
LONGEST_MESSAGE, LONGEST_TEXT, MOST_USERS = 2000, 200, 32
# The prompt's environment: nothing of the session's that it does not need.
ENVIRONMENT = ('PATH', 'HOME', 'LANG', 'DISPLAY', 'XAUTHORITY', 'XDG_RUNTIME_DIR')


def log(message):
    print(f'polkit-agent: {message}', file=sys.stderr, flush=True)


def plain(text):
    """TEXT for one line of the log."""
    return ''.join(c if c.isprintable() else '?' for c in text[:LONGEST_TEXT])


def environment(source=os.environ):
    return {name: value for name, value in source.items() if name in ENVIRONMENT or name.startswith('LC_')}


def administrators(identities, own):
    """The users among polkit's identities, in its order, with the uid OWN first."""
    found = {}
    for kind, values in identities:
        if kind != 'unix-user' or 'uid' not in values:
            continue
        try:
            entry = pwd.getpwuid(values['uid'])
        except (KeyError, OverflowError):
            continue
        found.setdefault(entry.pw_uid, {'uid': entry.pw_uid, 'name': entry.pw_name,
                                        'fullname': entry.pw_gecos.split(',')[0][:LONGEST_TEXT]})
    return sorted(found.values(), key=lambda user: user['uid'] != own)[:MOST_USERS]


def program_name(details, proc='/proc'):
    """The name of the process that asks (for pkexec, the one that ran it)."""
    for key in ('polkit.subject-pid', 'polkit.caller-pid'):
        pid = details.get(key, '')
        if pid.isascii() and pid.isdigit():
            try:
                return Path(proc, pid, 'comm').read_bytes().decode(errors='replace').rstrip('\n')[:LONGEST_TEXT]
            except OSError:
                pass
    return ''


class Request:
    def __init__(self, invocation, action, message, details, cookie, users):
        self.invocation, self.action, self.message, self.cookie, self.users = invocation, action, message, cookie, users
        self.program = program_name(details)
        self.timer = None       # while it waits
        self.process = None     # its prompt
        self.output = b''
        self.reader = self.killer = None    # GLib sources
        self.ended_by = None    # why the agent ends its prompt


class Agent:
    """The requests and their prompts, apart from D-Bus."""

    def __init__(self, prompt, describe=lambda action: action, *, uid=None, wait=WAIT, kill_after=KILL_AFTER,
                 say=None, quit=lambda: None):
        """PROMPT is its command; DESCRIBE gives an action's description."""
        self.prompt, self.describe = list(prompt), describe
        self.uid = os.getuid() if uid is None else uid
        self.wait, self.kill_after = wait, kill_after
        self.say = say or self.print
        self.quit = quit
        self.polkitd = None     # its unique name on the bus
        self.queue = deque()
        self.current = None
        self.hidden = False
        self.hides = 0          # "hidden" lines owed
        self.closing = False

    @staticmethod
    def print(word):
        try:
            print(word, flush=True)
        except OSError:
            pass  # The supervisor is gone; the end of stdin ends the agent.

    # polkitd's calls ------------------------------------------------

    def call(self, sender, method, parameters, invocation):
        """A method call; PARAMETERS as unpacked from D-Bus."""
        if not self.polkitd or sender != self.polkitd:
            log(f'refused {plain(method)} from {plain(sender or "?")}, which is not polkitd')
            invocation.return_dbus_error(DENIED, 'Only polkitd may ask')
        elif method == 'BeginAuthentication':
            self.begin(invocation, *parameters)
        elif method == 'CancelAuthentication':
            invocation.return_value(None)
            self.cancel(parameters[0])
        else:
            invocation.return_dbus_error('org.freedesktop.DBus.Error.UnknownMethod', 'Unknown method')

    def begin(self, invocation, action, message, icon, details, cookie, identities):
        users = administrators(identities, self.uid)
        request = Request(invocation, action, message, details, cookie, users)
        if not users:
            self.answer(request, FAILED, 'no user who could be asked')
        elif self.hidden:
            self.answer(request, CANCELLED, 'cancelled: the screen is not free')
        else:
            request.timer = GLib.timeout_add(int(self.wait * 1000), self.on_waited, request)
            self.queue.append(request)
            self.advance()

    def cancel(self, cookie):
        if self.current and self.current.cookie == cookie:
            self.end_prompt('cancelled by polkit')
        for request in [r for r in self.queue if r.cookie == cookie]:
            self.drop(request, 'cancelled by polkit while waiting')

    def forget(self, why):
        """Cancel everything, when WHY says that nobody may be asked now."""
        for request in list(self.queue):
            self.drop(request, why)
        if self.current:
            self.end_prompt(why)

    # The queue ------------------------------------------------------

    def answer(self, request, error, outcome):
        log(f'{plain(request.action)} ({plain(request.program)}): {outcome}')
        if error:
            request.invocation.return_dbus_error(error, outcome)
        else:
            request.invocation.return_value(None)

    def drop(self, request, why):
        """A request that waits, cancelled."""
        self.queue.remove(request)
        if request.timer:
            GLib.source_remove(request.timer)
            request.timer = None
        self.answer(request, CANCELLED, why)

    def on_waited(self, request):
        request.timer = None
        self.drop(request, f'cancelled: waited {self.wait:g} s for its turn')
        return False

    def advance(self):
        while self.current is None and self.queue and not self.hidden:
            request = self.queue.popleft()
            if request.timer:
                GLib.source_remove(request.timer)
                request.timer = None
            try:
                self.start(request)
            except Exception as e:  # The request is answered whatever happens.
                # Only the kind of error: its text might quote the request.
                self.answer(request, FAILED, f'failed: cannot start the prompt ({type(e).__name__})')

    def start(self, request):
        try:
            action = self.describe(request.action) or request.action
        except Exception as e:
            log(f'no description of {plain(request.action)}: {type(e).__name__}')
            action = request.action
        line = json.dumps({'cookie': request.cookie, 'message': request.message[:LONGEST_MESSAGE],
                           'action': action[:LONGEST_TEXT], 'program': request.program,
                           'users': request.users}).encode() + b'\n'
        log(f'{plain(request.action)} ({plain(request.program)}): asking')
        # In the agent's process group: whoever kills that ends the prompt too.
        request.process = subprocess.Popen(self.prompt, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                           env=environment(), bufsize=0)
        self.current = request
        try:
            pidfd = os.pidfd_open(request.process.pid)
            os.set_blocking(request.process.stdout.fileno(), False)
            os.set_blocking(request.process.stdin.fileno(), False)
            request.reader = GLib.unix_fd_add_full(GLib.PRIORITY_DEFAULT, request.process.stdout.fileno(),
                                                   GLib.IOCondition.IN | GLib.IOCondition.HUP, self.on_output,
                                                   request)
            GLib.unix_fd_add_full(GLib.PRIORITY_DEFAULT, pidfd, GLib.IOCondition.IN, self.on_exit, request)
        except Exception:
            request.process.kill()
            request.process.wait()
            self.current = None
            raise
        try:
            # It fits into an empty pipe (LONGEST_MESSAGE), unless the cookie is huge.
            if request.process.stdin.write(line) != len(line):
                request.process.kill()
        except OSError:
            pass  # It exited; its exit is handled.

    # The prompt -----------------------------------------------------

    def read(self, request):
        """Take what the prompt wrote; False at the end of its stdout."""
        while True:
            data = request.process.stdout.read(4096)
            if data is None:
                return True
            if not data:
                return False
            request.output = (request.output + data)[:64]  # longer than any answer

    def on_output(self, fd, condition, request):
        if self.read(request):
            return True
        request.reader = None
        return False

    def end_prompt(self, why):
        request = self.current
        if request.ended_by:
            return
        request.ended_by = why
        request.process.terminate()
        request.killer = GLib.timeout_add(int(self.kill_after * 1000), self.on_stubborn, request)

    def on_stubborn(self, request):
        request.killer = None
        if request.process.poll() is None:
            log('the prompt does not end: killed')
            request.process.kill()
        return False

    def on_exit(self, fd, condition, request):
        os.close(fd)
        request.process.wait()
        self.read(request)
        for source in (request.reader, request.killer):
            if source:
                GLib.source_remove(source)
        request.reader = request.killer = None
        for pipe in (request.process.stdin, request.process.stdout):
            pipe.close()
        self.current = None
        said = request.output[:-1] if request.output.endswith(b'\n') else request.output
        if request.ended_by:
            self.answer(request, CANCELLED, request.ended_by)
        elif said in (b'ok', b'failed'):
            # polkit has heard from its helper, or not.
            self.answer(request, None, f'the prompt says {said.decode()}')
        elif said == b'cancel':
            self.answer(request, CANCELLED, 'cancelled in the prompt')
        else:
            self.answer(request, FAILED, f'failed: the prompt ended with status {request.process.returncode} '
                        'and no answer')
        while self.hides:
            self.hides -= 1
            self.say('hidden')
        if self.closing:
            self.quit()
        else:
            self.advance()
        return False

    # The supervisor -------------------------------------------------

    def command(self, word):
        if word == 'hide':
            self.hidden = True
            self.forget('cancelled: the screen is not free')
            if self.current:
                self.hides += 1
            else:
                self.say('hidden')
        elif word == 'show' and not self.closing:
            self.hidden = False
        elif word:
            log(f'unknown command {plain(word)}')

    def close(self):
        """End the prompt, then quit."""
        if self.closing:
            return
        self.closing = self.hidden = True
        self.forget('cancelled: the agent ends')
        if not self.current:
            self.quit()


class Service:
    """The agent on the system bus."""

    def __init__(self, loop, prompt, process=None, hidden=False):
        self.loop = loop
        self.status = 0
        self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
        self.locale = next((os.environ[n] for n in ('LC_ALL', 'LC_MESSAGES', 'LANG') if os.environ.get(n)),
                           'en_US.UTF-8')
        self.subject = self.process_subject(process) if process else self.session_subject()
        self.descriptions = {}
        self.agent = Agent(prompt, self.describe, quit=loop.quit)
        self.agent.hidden = hidden  # before polkitd can ask
        interface = Gio.DBusNodeInfo.new_for_xml(XML).interfaces[0]
        self.bus.register_object(PATH, interface, self.on_call, None, None)
        Gio.bus_watch_name_on_connection(self.bus, AUTHORITY, Gio.BusNameWatcherFlags.AUTO_START,
                                         self.on_polkitd, self.on_polkitd_gone)
        self.buffer = b''
        GLib.unix_fd_add_full(GLib.PRIORITY_DEFAULT, sys.stdin.fileno(),
                              GLib.IOCondition.IN | GLib.IOCondition.HUP, self.on_input)
        for number in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
            GLib.unix_signal_add(GLib.PRIORITY_HIGH, number, self.on_signal)

    def ask(self, name, path, interface, method, arguments, reply):
        return self.bus.call_sync(name, path, interface, method, arguments, GLib.VariantType(reply),
                                  Gio.DBusCallFlags.NONE, 10000, None).unpack()

    def session_subject(self):
        session = os.environ.get('XDG_SESSION_ID')
        if not session:
            path = self.ask(LOGIN, LOGIN_PATH, LOGIN + '.Manager', 'GetSessionByPID',
                            GLib.Variant('(u)', (os.getpid(),)), '(o)')[0]
            session = self.ask(LOGIN, path, 'org.freedesktop.DBus.Properties', 'Get',
                               GLib.Variant('(ss)', (LOGIN + '.Session', 'Id')), '(v)')[0]
        return 'unix-session', {'session-id': GLib.Variant('s', session)}

    def process_subject(self, pid):
        started = int(Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()[19])
        return 'unix-process', {'pid': GLib.Variant('u', pid), 'start-time': GLib.Variant('t', started),
                                'uid': GLib.Variant('i', os.stat(f'/proc/{pid}').st_uid)}

    def fetch_descriptions(self):
        """Every action's description in the session's language."""
        try:
            actions = self.ask(AUTHORITY, AUTHORITY_PATH, AUTHORITY_INTERFACE, 'EnumerateActions',
                               GLib.Variant('(s)', (self.locale,)), '(a(ssssssuuua{ss}))')[0]
            self.descriptions = {entry[0]: entry[1] for entry in actions}
        except GLib.Error as e:     # asked again when a prompt needs one
            log(f'no descriptions of the actions: {e.message}')
        return False

    def describe(self, action):
        """The description of ACTION."""
        if action not in self.descriptions:     # not fetched, or installed since
            self.fetch_descriptions()
        return self.descriptions.get(action, action)

    def on_polkitd(self, bus, name, owner):
        self.agent.polkitd = owner
        self.descriptions = {}
        try:
            self.bus.call_sync(AUTHORITY, AUTHORITY_PATH, AUTHORITY_INTERFACE, 'RegisterAuthenticationAgent',
                               GLib.Variant('((sa{sv})ss)', (self.subject, self.locale, PATH)), None,
                               Gio.DBusCallFlags.NONE, 10000, None)
        except GLib.Error as e:
            taken = 'already exists' in e.message
            log('another agent is registered already' if taken else f'cannot register: {e.message}')
            self.status = 2 if taken else 1
            self.agent.close()
            return
        kind, values = self.subject
        what = values['session-id' if kind == 'unix-session' else 'pid'].unpack()
        log(f'registered for the {kind.removeprefix("unix-")} {what}')
        # Now, while nobody waits: it takes 0.2 s on an Atom.
        GLib.idle_add(self.fetch_descriptions)

    def on_polkitd_gone(self, bus, name):
        if self.agent.polkitd:
            log('polkitd is gone')
            self.agent.polkitd = None
            # It has forgotten the requests, and no helper can answer it.
            self.agent.forget('cancelled: polkitd is gone')

    def on_call(self, bus, sender, path, interface, method, parameters, invocation):
        try:
            self.agent.call(sender, method, parameters.unpack(), invocation)
        except Exception as e:
            log(f'{plain(method)} failed: {type(e).__name__}')
            invocation.return_dbus_error(FAILED, 'The agent failed')

    def on_input(self, fd, condition):
        data = os.read(fd, 256)
        if not data:
            self.agent.close()
            return False
        self.buffer += data
        *lines, self.buffer = self.buffer.split(b'\n')
        for line in lines:
            self.agent.command(line.decode(errors='replace').strip())
        return True

    def on_signal(self):
        self.agent.close()
        return True


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--dpi', type=int, default=96, help="the XP shell's LogPixels, for the prompt")
    parser.add_argument('--assets', help="extract/extract.py's output, for the prompt")
    parser.add_argument('--lock-request', help="the file that asks the session to lock, for the prompt's Win+L")
    parser.add_argument('--hidden', action='store_true', help='the screen is not free: cancel all until "show"')
    parser.add_argument('--process', type=int, help='register for this process, not the session (tests)')
    parser.add_argument('--prompt', help='another prompt (tests)')
    args = parser.parse_args()
    if args.prompt:
        prompt = shlex.split(args.prompt)
    else:
        prompt = [sys.executable, str(ROOT / 'greeter/xp-permission.py'), '--dpi', str(args.dpi)]
        for option, value in (('--assets', args.assets), ('--lock-request', args.lock_request)):
            if value:
                prompt += [option, value]
    loop = GLib.MainLoop()
    try:
        service = Service(loop, prompt, args.process, args.hidden)
    except GLib.Error as e:     # no system bus, or logind names no session
        log(f'cannot start: {e.message}')
        return 1
    loop.run()
    return service.status


if __name__ == '__main__':
    sys.exit(main())
