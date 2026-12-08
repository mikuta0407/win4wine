#!/usr/bin/env python3
"""Check session/logoff.c, which ends the login session's other programs at a log off.

Whose login session may be ended (only that of the session's own supervisor), and what the
ending does to real processes: one that ends, one that ignores SIGTERM, one that is spared,
one that passes the signal on to a child with its own SIGINT, as redshift-gtk does, and
this process and its parent, which are never signalled. No Wine, no X, no logind.
"""
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tests'))
from c_build import build  # noqa: E402
import ctypes  # noqa: E402

lib = build(['logoff.c'])
if isinstance(lib, str):
    raise SystemExit(f'SKIP: session/logoff.c needs {lib} to build')
glib = ctypes.CDLL('libglib-2.0.so.0')
glib.g_strdup.restype = ctypes.c_void_p
glib.g_strdup.argtypes = [ctypes.c_char_p]
glib.g_free.argtypes = [ctypes.c_void_p]
glib.g_ptr_array_new.restype = ctypes.c_void_p
glib.g_ptr_array_free.restype = ctypes.c_void_p
glib.g_ptr_array_free.argtypes = [ctypes.c_void_p, ctypes.c_int]
glib.g_strfreev.argtypes = [ctypes.c_void_p]
Show = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_char_p)
lib.logoff_login_scope.restype = ctypes.c_void_p
lib.logoff_login_scope.argtypes = [ctypes.c_char_p, ctypes.c_char_p, Show]
lib.logoff_end.argtypes = [ctypes.POINTER(ctypes.c_int), ctypes.c_int, ctypes.POINTER(ctypes.c_int), ctypes.c_int,
                           ctypes.c_double, ctypes.c_void_p, ctypes.c_void_p]


class logoff:
    """session/logoff.c with the names of the Python module it replaced."""
    CGROUPS = Path('/sys/fs/cgroup')

    @staticmethod
    def ancestors(pid):
        found = []
        while True:
            try:
                stat = Path(f'/proc/{pid}/stat').read_bytes()
            except OSError:
                return found
            pid = int(stat[stat.rindex(b')') + 2:].split()[1])
            if pid <= 0:
                return found
            found.append(pid)

    @staticmethod
    def login_scope(display, cgroup, show):
        callback = Show(lambda name: glib.g_strdup(show(name.decode()).encode()))
        pointer = lib.logoff_login_scope(display.encode() if display else None, cgroup.encode(), callback)
        if not pointer:
            return None
        result = Path(ctypes.string_at(pointer).decode())
        glib.g_free(pointer)
        return result

    @staticmethod
    def end(pids, keep=(), wait=5):
        lists = [glib.g_ptr_array_new(), glib.g_ptr_array_new()]
        lib.logoff_end((ctypes.c_int * len(pids))(*pids), len(pids), (ctypes.c_int * max(1, len(keep)))(*keep),
                       len(keep), wait, *lists)
        result = []
        for array in lists:
            glib.g_ptr_array_add(ctypes.c_void_p(array), None)
            strings = ctypes.cast(glib.g_ptr_array_free(array, 0), ctypes.POINTER(ctypes.c_char_p))
            items = []
            while strings[len(items)] is not None:
                items.append(strings[len(items)].decode())
            glib.g_strfreev(ctypes.cast(strings, ctypes.c_void_p))
            result.append(items)
        return result


def check(what, good):
    if not good:
        raise SystemExit(f'FAIL {what}')
    print('PASS', what)


SCOPE = '/user.slice/user-1000.slice/session-82.scope'


def scope(display=':0', cgroup=f'0::{SCOPE}\n', **session):
    values = {'Type': 'x11', 'Display': ':0', 'Leader': os.getppid(), **session}
    asked = []

    def show(name):
        asked.append(name)
        return ''.join(f'{key}={value}\n' for key, value in values.items())

    return logoff.login_scope(display, cgroup, show), asked


check('the session\'s own supervisor: its scope', scope() == (logoff.CGROUPS / SCOPE[1:], ['82']))
check('a session named like c8', scope(cgroup='0::/user.slice/user-104.slice/session-c8.scope\n')[1] == ['c8'])
check('the leader further up: still its own', scope(Leader=logoff.ancestors(os.getpid())[-1])[0] is not None)
check('over ssh (tty): nothing', scope(Type='tty', Display='')[0] is None)
check('another display (Xvfb): nothing', scope(display=':90')[0] is None)
check('no display: nothing', scope(display=None, Display='')[0] is None)
check('not from the session\'s first process: nothing', scope(Leader=2 ** 22 + 1)[0] is None)
check('no leader: nothing', scope(Leader='')[0] is None)
check('a container: nothing, and logind is not asked', scope(cgroup='0::/\n') == (None, []))
check('a user service: nothing', scope(cgroup='0::/user.slice/user-1000.slice/user@1000.service/app.slice/x.scope\n')[0] is None)

# Each says when it is ready, so that no signal comes before it is set up.
READY = 'print(flush=True)\n'


def start(code):
    process = subprocess.Popen([sys.executable, '-c', 'import os, signal, subprocess, sys, time\n' + code],
                               stdout=subprocess.PIPE, text=True)
    line = process.stdout.readline()
    return process, line.strip()


SLEEP = READY + 'time.sleep(60)'
plain, _ = start(SLEEP)
deaf, _ = start('signal.signal(signal.SIGTERM, signal.SIG_IGN)\n' + SLEEP)
spared, _ = start(SLEEP)
# As redshift-gtk: its child is in the same scope, and gets SIGINT from it on SIGTERM.
parent, child = start('''
child = subprocess.Popen([sys.executable, '-c', "import time; print(flush=True); time.sleep(60)"],
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
child.stdout.readline()
def quit(*args):
    child.send_signal(signal.SIGINT)
    child.wait()
    sys.exit(7)
signal.signal(signal.SIGTERM, quit)
print(child.pid, flush=True)
time.sleep(60)''')
gone = subprocess.Popen([sys.executable, '-c', ''])
os.waitid(os.P_PID, gone.pid, os.WEXITED | os.WNOWAIT)  # a zombie
missing = subprocess.Popen([sys.executable, '-c', ''])
missing.wait()

began = time.monotonic()
ended, left = logoff.end([os.getpid(), os.getppid(), 1, plain.pid, deaf.pid, spared.pid, parent.pid, int(child),
                          gone.pid, missing.pid], keep=[spared.pid], wait=2)
took = time.monotonic() - began
names = lambda entries: sorted(int(entry.rsplit('(', 1)[1][:-1]) for entry in entries)
check('this process and its parent were not signalled', True)  # or we would not be here
check('the plain one ended', plain.wait(timeout=1) == -signal.SIGTERM and plain.pid in names(ended))
check('the one passing it on ended itself', parent.wait(timeout=1) == 7 and parent.pid in names(ended))
check('and its child with it', int(child) in names(ended) and not Path(f'/proc/{child}').exists())
check('the one ignoring SIGTERM is left, after the whole wait', deaf.poll() is None and names(left) == [deaf.pid]
      and 2 <= took < 3)
check('the spared one still runs', spared.poll() is None)
check('a zombie and a missing one are skipped', not {gone.pid, missing.pid} & set(names(ended + left)))
began = time.monotonic()
last = logoff.end([spared.pid], wait=5)
check('no waiting when all are gone', names(last[0]) == [spared.pid] and time.monotonic() - began < 1)
deaf.kill()
for process in (deaf, spared, gone):
    process.wait()
