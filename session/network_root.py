#!/usr/bin/python3 -I
"""Clear a network interface's neighbour (ARP) cache for Windows XP's Network
Connections' Repair. Runs as root, through pkexec.

  win4wine-network neigh-flush NAME

Installed as /usr/local/libexec/win4wine-network, a root-owned copy of this
file (session/account_setup.py makes it). It runs only from there, as pkexec's
caller: it refuses to run otherwise, so that no file the user can write ever
runs as root. polkit asks for an administrator's password first (the action
org.win4wine.network), as Windows asks an administrator for a repair.

The session's settings helper (session/settings.py neigh-flush) runs it for
Wine's FlushIpNetTable. Exit status 0 when the cache was cleared.
"""
import os
from pathlib import Path
import re
import subprocess
import sys

INSTALLED = '/usr/local/libexec/win4wine-network'
# ip, by its absolute path: pkexec does not give a search path.
IP = next((path for path in ('/usr/sbin/ip', '/usr/bin/ip', '/sbin/ip', '/bin/ip') if os.path.isfile(path)),
          '/usr/sbin/ip')
# A Linux network interface's name: up to 15 bytes, no slash or white space.
INTERFACE = re.compile(r'[^/\s]{1,15}')
TIMEOUT = 30


def check_setup():
    """Refuse to run unless this is the installed copy, as root, from pkexec."""
    if os.geteuid() != 0:
        raise SystemExit('win4wine-network runs as root (through pkexec)')
    if os.path.realpath(__file__) != INSTALLED:
        raise SystemExit(f'win4wine-network runs only from {INSTALLED}')
    if 'PKEXEC_UID' not in os.environ:
        raise SystemExit('win4wine-network runs only through pkexec')


def neigh_flush(name):
    """The interface's IPv4 neighbours removed, as Windows' FlushIpNetTable removes
    an interface's ARP entries."""
    if not INTERFACE.fullmatch(name) or name in ('.', '..') or not (Path('/sys/class/net') / name).is_dir():
        print(f'No interface {name!r}', file=sys.stderr)
        return 2
    done = subprocess.run([IP, '-4', 'neigh', 'flush', 'dev', name], stdout=subprocess.DEVNULL, timeout=TIMEOUT,
                          check=False)
    return done.returncode


def main(argv):
    check_setup()
    if len(argv) == 2 and argv[0] == 'neigh-flush':
        return neigh_flush(argv[1])
    print('Usage: win4wine-network neigh-flush NAME', file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
