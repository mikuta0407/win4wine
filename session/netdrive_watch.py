#!/usr/bin/env python3
"""Take XP's network drives off line while their computer cannot be reached.

  netdrive_watch.py PREFIX

The session runs it. A share that smb_connect.py mounted with gvfs is a link in
PREFIX/dosdevices/unc/SERVER/SHARE. When its server stops answering (it is
switched off or out of the Wi-Fi's reach), every access to the mount blocks for
20 seconds before it fails, several times for what a program asks about a drive:
My Computer would hang for minutes. So the link is taken away, and the drive
fails at once, as a disconnected one does; when the server answers again, the
link is put back. gvfs's mount stays and reconnects by itself.

Only a server that has answered since the watch began is taken for gone, and
only its SMB ports are looked at: nothing here touches the mount itself while
the server is away.
"""
import os
from pathlib import Path
import socket
import sys
import time

import smb_connect

INTERVAL = 5
CONNECT_SECONDS = 3
PORTS = (445, 139)


def connect(address, port):
    try:
        socket.create_connection((address, port), CONNECT_SECONDS).close()
    except OSError:
        return False
    return True


def addresses(host):
    try:
        found = socket.getaddrinfo(host, PORTS[0], type=socket.SOCK_STREAM)
    except (OSError, UnicodeError):
        return []
    return list(dict.fromkeys(entry[4][0] for entry in found))


def shares(prefix):
    """{(server, share): target} of the links of the mounted shares."""
    unc = Path(prefix) / 'dosdevices/unc'
    found = {}
    try:
        servers = os.listdir(unc)
    except OSError:
        return found
    for server in servers:
        try:
            names = os.listdir(unc / server)
        except OSError:
            continue
        for share in names:
            if share.startswith('.'):
                continue  # a link being replaced
            try:
                found[server, share] = os.readlink(unc / server / share)
            except OSError:
                continue
    return found


def letters(prefix, server, share):
    """The drive letters that are on the share."""
    found = set()
    for letter in 'abcdefghijklmnopqrstuvwxyz':
        try:
            if os.readlink(Path(prefix) / f'dosdevices/{letter}:') == f'unc/{server}/{share}':
                found.add(letter)
        except OSError:
            continue
    return found


class Watch:
    def __init__(self, prefix, lookup=addresses, answers=connect, mounted=os.path.isdir, gvfs=smb_connect.Gvfs):
        self.prefix, self.lookup, self.answers, self.mounted, self.gvfs = prefix, lookup, answers, mounted, gvfs
        self.known = {}  # server: its addresses when it last answered
        self.away = {}  # (server, share): (target, drive letters)

    def reachable(self, server):
        """Whether SERVER answers, or None where that was never seen."""
        # Its name may go away with it (mDNS): then its last addresses count.
        candidates = self.lookup(smb_connect.resolve(server)) or self.known.get(server, [])
        for _ in range(2):  # a single lost packet is no reason
            for address in candidates:
                if any(self.answers(address, port) for port in PORTS):
                    self.known[server] = candidates
                    return True
            if server not in self.known:
                return None
        return False

    def take_away(self, server, share, target):
        link = Path(self.prefix) / 'dosdevices/unc' / server / share
        with smb_connect.lock():
            try:
                if os.readlink(link) != target:
                    return
                link.unlink()
            except OSError:
                return  # disconnected meanwhile
        self.away[server, share] = target, letters(self.prefix, server, share)
        print(f'\\\\{server}\\{share}: the computer does not answer; disconnected', flush=True)

    def bring_back(self, server, share):
        target, drives = self.away[server, share]
        link = Path(self.prefix) / 'dosdevices/unc' / server / share
        if link.is_symlink() or (drives and not drives & letters(self.prefix, server, share)):
            del self.away[server, share]  # connected anew, or its drive disconnected
            return
        if self.mounted(target):
            with smb_connect.lock():
                if not link.is_symlink():
                    smb_connect.replace_link(link, target)
        else:
            # gvfs gave the mount up: again, with what the keyring has.
            request = dict(op='mount', server=server, share=share, user=smb_connect.link_login(target),
                           domain=smb_connect.link_login(target, 'domain'))
            reply = smb_connect.answer(request, self.prefix, self.gvfs)
            if not reply.startswith('ok\n'):
                return
        del self.away[server, share]
        print(f'\\\\{server}\\{share}: the computer answers again; connected', flush=True)

    def step(self):
        mounted = shares(self.prefix)
        reachable = {server: self.reachable(server) for server in {server for server, _ in (*mounted, *self.away)}}
        for (server, share), target in mounted.items():
            if reachable[server] is False:
                self.take_away(server, share, target)
        for server, share in list(self.away):
            if reachable[server]:
                self.bring_back(server, share)


def main(prefix):
    watch = Watch(prefix)
    while True:
        watch.step()
        time.sleep(INTERVAL)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
