"""End what else runs in the login session at a log off, as XP ends every program.

The supervisor ends what it started. A Linux program that left its process
group is not among that, such as Redshift's icon from the StartUp folder: it
used to go only when the X server did, and then without ending its redshift,
which stayed after each log off (plans/performance.md, task 13). So at the end
of a login each process of logind's session gets SIGTERM while the X server is
still there.

Only the session's own supervisor may do this: the one that comes from the
first process of an X11 login session and draws on that session's display. A
supervisor started by hand (over ssh, from a terminal, on the bench) ends
nothing, as the programs around it are not its session's.
"""
import os
from pathlib import Path
import re
import select
import signal
import subprocess
import time

PROC = Path('/proc')
CGROUPS = Path('/sys/fs/cgroup')
WAIT = 5  # seconds for the programs to end; one that takes longer is left alone

def ancestors(pid):
    """The processes PID comes from, its parent first."""
    found = []
    while True:
        try:
            stat = (PROC / str(pid) / 'stat').read_bytes()
        except OSError:
            return found
        pid = int(stat[stat.rindex(b')') + 2:].split()[1])
        if pid <= 0:
            return found
        found.append(pid)

def show_session(name):
    return subprocess.run(['loginctl', 'show-session', name, '-p', 'Type', '-p', 'Display', '-p', 'Leader'],
                          capture_output=True, text=True, check=True, timeout=5).stdout

def login_scope(display, cgroup=None, show=show_session):
    """The cgroup directory of this process's login session, if this is its X session on DISPLAY."""
    if cgroup is None:
        cgroup = (PROC / 'self/cgroup').read_text()
    # cgroup v2's line; logind puts a login's processes into session-ID.scope.
    found = re.search(r'^0::(/.*/session-([^/\n]+)\.scope)$', cgroup, re.MULTILINE)
    if not found or not display:
        return None
    values = dict(line.split('=', 1) for line in show(found[2]).splitlines() if '=' in line)
    if (values.get('Type') != 'x11' or values.get('Display') != display or
            int(values.get('Leader') or 0) not in ancestors(os.getpid())):
        return None
    return CGROUPS / found[1].lstrip('/')

def members(scope):
    return [int(pid) for pid in (scope / 'cgroup.procs').read_text().split()]

def end(pids, keep=(), wait=WAIT):
    """SIGTERM to PIDS, but not to this process, those it comes from or KEEP.

    Waits at most WAIT seconds for them. Returns the ended and the remaining
    ones, each a list of "name (PID)"."""
    spare = {os.getpid(), *ancestors(os.getpid()), *keep}
    waiting = {}  # pidfd: "name (PID)"
    ended = []
    try:
        for pid in pids:
            if pid in spare:
                continue
            try:
                fd = os.pidfd_open(pid)
            except ProcessLookupError:
                continue
            try:
                name = f'{(PROC / str(pid) / "comm").read_text().strip()} ({pid})'
                if select.select([fd], [], [], 0)[0]:  # gone, not yet collected by its parent
                    os.close(fd)
                    continue
                signal.pidfd_send_signal(fd, signal.SIGTERM)
            except OSError:  # gone meanwhile, or another user's
                os.close(fd)
                continue
            waiting[fd] = name
        deadline = time.monotonic() + wait
        while waiting:
            ready = select.select(list(waiting), [], [], max(0, deadline - time.monotonic()))[0]
            if not ready:
                break
            for fd in ready:
                ended.append(waiting.pop(fd))
                os.close(fd)
        return ended, list(waiting.values())
    finally:
        for fd in waiting:
            os.close(fd)
