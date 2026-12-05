#!/usr/bin/env python3
"""Mount USB sticks and memory cards as they come, for any shell.

  removable.py PREFIX --wine WINE

The session (session/supervisor.py, setting "removable") runs it. UDisks2 does
the mounting, at /media/USER/LABEL, so Linux programs see the files too, and
Wine's mountmgr.sys, which follows UDisks2, makes the removable disk of it
(Wine patches 0172 to 0174). The rest of XP's hotplug behaviour is Windows
programs' (xptray.exe, autoplay.exe), which follow WM_DEVICECHANGE.

The ReactOS and Windows 7 shells have no xptray.exe: there an encrypted stick
stays locked (the dialog cannot start, as when it is cancelled) and a disk that
cannot be mounted gets no message.

It follows "udisksctl monitor", sleeping in read() while nothing happens, and
after each change to a block device reads "udisksctl dump" once. A file system
of a removable drive is mounted once, when it appears: one that was ejected and
stayed (a card in its reader) is left unmounted until it goes and comes back.
Nothing but mount is asked of a stick, except of an encrypted one (LUKS):
for that it asks for the password once, with XP's dialog (xptray.exe --unlock),
and unlocks it; the unlocked device is then mounted like any other. The password
goes from the dialog's output to udisksctl's input, through pipes, and nowhere
else. The dialog answers on its output with "passphrase:..." for each try, and
reads "ok", "wrong", "failed" or "gone" (pulled out) on its input; it exits
without another line when cancelled. At the end of the session what was unlocked
here is unmounted and locked again.

A file system that cannot be mounted gets XP's "The disk in drive E: is not
formatted." message (xptray.exe --not-formatted).
"""
import argparse
import os
import re
import select
import signal
import subprocess
import sys
import time

BLOCKS = '/org/freedesktop/UDisks2/block_devices/'
BLOCK = 'org.freedesktop.UDisks2.Block'
FILESYSTEM = 'org.freedesktop.UDisks2.Filesystem'
DRIVE = 'org.freedesktop.UDisks2.Drive'
ENCRYPTED = 'org.freedesktop.UDisks2.Encrypted'
PASSPHRASE = b'passphrase:'
CLOSING = 2.0    # seconds the end of the session has to lock what was unlocked
QUIET = 0.3      # seconds without another change before the devices are read
LATEST = 2.0     # and at the latest after the first
RESTART = 60     # "udisksctl monitor" is started again at most this often


def log(text):
    print(text, flush=True)


def parse_dump(text):
    """{object path: {interface: {property: text}}} of "udisksctl dump".
    A property over several lines (a list) is joined with newlines."""
    objects, interfaces, properties, name = {}, None, None, None
    for line in text.splitlines():
        indent = len(line) - len(line.lstrip(' '))
        stripped = line.strip()
        if not stripped:
            name = None
        elif indent == 0 and stripped.startswith('/') and stripped.endswith(':'):
            interfaces = objects.setdefault(stripped[:-1], {})
            properties = name = None
        elif indent == 2 and stripped.endswith(':') and interfaces is not None:
            properties = interfaces.setdefault(stripped[:-1], {})
            name = None
        elif indent == 4 and properties is not None and ':' in stripped:
            name, _, value = stripped.partition(':')
            properties[name] = value.strip()
        elif indent > 4 and name:
            properties[name] += '\n' + stripped
    return objects


def object_path(value):
    """An object path as "udisksctl dump" prints it, or "/" for none."""
    return (value or '').strip("'") or '/'


def removable_drive(objects, block):
    """The Drive properties of BLOCK's removable drive, or None if it is not on
    one or is to be left alone. An unlocked encrypted device has no drive of its
    own, and UDisks2 calls it a system device: its encrypted device's drive and
    hints are the ones that count."""
    outer = block
    backing = object_path(block.get('CryptoBackingDevice'))
    if backing != '/':
        outer = objects.get(backing, {}).get(BLOCK)
        if outer is None:
            return None
    drive = objects.get(object_path(outer.get('Drive')), {}).get(DRIVE, {})
    if drive.get('Removable') != 'true' or block.get('Size', '0') == '0':
        return None
    if outer.get('HintSystem') == 'true' or 'true' in (block.get('HintIgnore'), outer.get('HintIgnore')):
        return None
    return drive


def removable(objects):
    """{object path: (device, identity, mounted)} of the file systems on
    removable drives, the ones to mount: sticks, cards and USB CD drives, and
    what is inside the encrypted ones once unlocked."""
    found = {}
    for path, interfaces in objects.items():
        block, filesystem = interfaces.get(BLOCK), interfaces.get(FILESYSTEM)
        if not path.startswith(BLOCKS) or block is None or filesystem is None:
            continue
        if block.get('IdUsage') != 'filesystem' or removable_drive(objects, block) is None:
            continue
        identity = (block.get('IdUUID', ''), block.get('Size'))
        found[path] = (block['Device'], identity, bool(filesystem.get('MountPoints')))
    return found


def containers(objects):
    """{object path: (device, identity, locked, name, size)} of the LUKS devices
    on removable drives. Other encryption (BitLocker, VeraCrypt) is left alone:
    udisksctl cannot take its password through a pipe."""
    found = {}
    for path, interfaces in objects.items():
        block, encrypted = interfaces.get(BLOCK), interfaces.get(ENCRYPTED)
        if not path.startswith(BLOCKS) or block is None or encrypted is None:
            continue
        drive = removable_drive(objects, block)
        if drive is None or block.get('IdType') != 'crypto_LUKS':
            continue
        identity = (block.get('IdUUID', ''), block.get('Size'))
        # Without a model the vendor may be a bare USB ID ("090c"): no name then,
        # and the dialog says "Removable Disk".
        model = drive.get('Model')
        name = block.get('IdLabel') or (' '.join(filter(None, (drive.get('Vendor'), model))) if model else '')
        locked = object_path(encrypted.get('CleartextDevice')) == '/'
        found[path] = (block['Device'], identity, locked, name, block['Size'])
    return found


def concerns_devices(line):
    """Whether a line of "udisksctl monitor" tells of a change to a block device."""
    # "12:34:30.376: Added /org/.../block_devices/sdb"
    # "12:34:31.399: /org/.../block_devices/sdb1: org...Filesystem: Properties Changed"
    return bool(re.match(r'\d\d:\d\d:\d\d\.\d+: ', line)) and BLOCKS in line


def removed(line):
    """The block device a line of "udisksctl monitor" says is gone, or None."""
    match = re.match(r'\d\d:\d\d:\d\d\.\d+: Removed (' + BLOCKS + r'\S+)', line)
    return match and match[1]


def drive_letter(prefix, device, wait=3.0):
    """The Windows drive of DEVICE, as mountmgr links it in dosdevices, or None."""
    deadline = time.monotonic() + wait
    while True:
        for letter in 'defghijklmnopqrstuvwxy':
            try:
                if os.readlink(f'{prefix}/dosdevices/{letter}::') == device:
                    return letter.upper() + ':'
            except OSError:
                continue
        if time.monotonic() >= deadline:
            return None
        time.sleep(0.2)


class Dialog:
    """The password dialog of one locked device."""

    def __init__(self, path, device, process):
        self.path, self.device, self.process = path, device, process
        self.output = b''

    def tell(self, word):
        try:
            self.process.stdin.write(word.encode() + b'\n')
            self.process.stdin.flush()
        except (OSError, ValueError):
            pass  # it has closed


class Mounter:
    def __init__(self, prefix, wine, run=subprocess.run, popen=None):
        self.prefix, self.wine, self.run = prefix, wine, run
        self.popen = popen
        self.handled = {}   # object path: identity of the file system mounted or tried
        self.asked = {}     # object path: identity of the encrypted device seen
        self.waiting = []   # (object path, device, name, size, quiet) still to be asked for
        self.dialog = None
        self.closed = []    # dialogs' processes that are ending
        self.unlocked = {}  # object path: device of what was unlocked here
        self.started = False

    def udisksctl(self, *arguments, secret=None, timeout=60):
        env = dict(os.environ, LC_ALL='C.UTF-8')
        if secret is None:
            return self.run(['udisksctl', *arguments], env=env, stdin=subprocess.DEVNULL, capture_output=True,
                            text=True, errors='replace', timeout=timeout)
        done = self.run(['udisksctl', *arguments], env=env, input=secret, capture_output=True, timeout=timeout)
        done.stdout, done.stderr = (text.decode('utf-8', 'replace') for text in (done.stdout, done.stderr))
        return done

    def forget(self, path):
        """A device went: what appears under its name is new, also a stick that
        is back before the devices are read."""
        self.handled.pop(path, None)
        self.asked.pop(path, None)
        self.unlocked.pop(path, None)
        self.waiting = [entry for entry in self.waiting if entry[0] != path]
        if self.dialog and self.dialog.path == path:
            # The next one is asked for once the devices are read: another
            # partition of the same stick may be going too.
            self.end_dialog('gone')

    def devices(self):
        done = self.udisksctl('dump')
        if done.returncode:
            log(f'udisksctl dump failed: {done.stderr.strip()}')
            return None
        return parse_dump(done.stdout)

    def reconcile(self):
        """Mount the removable file systems that have appeared since the last time,
        and ask for the password of the locked devices that have."""
        objects = self.devices()
        if objects is None:
            return
        self.closed = [process for process in self.closed if process.poll() is None]
        found = removable(objects)
        self.handled = {path: identity for path, identity in self.handled.items()
                        if path in found and found[path][1] == identity}
        for path, (device, identity, mounted) in sorted(found.items()):
            if path in self.handled:
                continue
            self.handled[path] = identity
            if not mounted:
                self.mount(device)
        self.encrypted(containers(objects))

    def encrypted(self, found):
        gone = [path for path, identity in self.asked.items() if path not in found or found[path][1] != identity]
        for path in gone:
            self.forget(path)
        for path, (device, identity, locked, name, size) in sorted(found.items()):
            if path in self.asked:
                continue
            self.asked[path] = identity
            if locked:
                # What was there at the start gets no "hardware inserted" sound.
                self.waiting.append((path, device, name, size, not self.started))
        self.started = True
        # Unlocked by another program meanwhile.
        self.waiting = [entry for entry in self.waiting if found[entry[0]][2]]
        if self.dialog and not found[self.dialog.path][2]:
            self.end_dialog('ok')
        self.ask()

    # ---- the password ------------------------------------------------------

    def ask(self):
        """Show the dialog for the next locked device, one at a time."""
        if self.dialog or not self.waiting:
            return
        path, device, name, size, quiet = self.waiting.pop(0)
        command = [self.wine, r'C:\xp\bin\xptray.exe', '--unlock', name, size, *(['--quiet'] if quiet else [])]
        try:
            process = (self.popen or subprocess.Popen)(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        except OSError as error:
            log(f'no password dialog for {device}: {error}')
            return
        log(f'{device} is encrypted: asking for its password')
        self.dialog = Dialog(path, device, process)

    def dialog_output(self):
        """The file to wait on for the dialog, or None."""
        return self.dialog.process.stdout.fileno() if self.dialog else None

    def end_dialog(self, word=None):
        dialog, self.dialog = self.dialog, None
        if word:
            dialog.tell(word)
        else:
            dialog.process.kill()
        for pipe in (dialog.process.stdin, dialog.process.stdout):
            try:
                pipe.close()
            except OSError:
                pass
        self.closed.append(dialog.process)

    def hear(self):
        """Read what the dialog says: a password to try, or that it has closed."""
        heard = self.dialog
        data = os.read(heard.process.stdout.fileno(), 4096)
        if not data:
            dialog, self.dialog = self.dialog, None
            try:
                status = dialog.process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                dialog.process.kill()
                status = dialog.process.wait()
            log(f'{dialog.device} stays locked' if status == 1 else
                f'the password dialog of {dialog.device} ended with status {status}')
            self.ask()
            return
        *lines, heard.output = (heard.output + data).split(b'\n')
        for line in lines:
            if self.dialog is heard and line.startswith(PASSPHRASE):
                self.unlock(line[len(PASSPHRASE):].rstrip(b'\r'))

    def unlock(self, secret):
        dialog = self.dialog
        if not secret:
            dialog.tell('wrong')
            return
        started = time.monotonic()
        try:
            # --key-file takes the bytes as they are: no newline after them.
            done = self.udisksctl('unlock', '--no-user-interaction', '-b', dialog.device, '--key-file', '/dev/stdin',
                                  secret=secret, timeout=120)
            error = done.stderr.strip() if done.returncode else None
        except subprocess.TimeoutExpired:
            error = 'udisksctl did not answer'
        if error is None:
            log(f'{done.stdout.strip()} ({time.monotonic() - started:.1f} s)')
            self.unlocked[dialog.path] = dialog.device
            self.end_dialog('ok')
            self.reconcile()
        elif 'Incorrect passphrase' in error:
            log(f'{dialog.device}: incorrect password ({time.monotonic() - started:.1f} s)')
            dialog.tell('wrong')
        else:
            log(f'{dialog.device} could not be unlocked: {error}')
            self.end_dialog('failed')
            self.ask()

    def close(self):
        """The session ends: lock what was unlocked here, so that the next person
        at the computer does not find it open."""
        if self.dialog:
            self.end_dialog()
        deadline = time.monotonic() + CLOSING
        while self.unlocked:
            objects = self.devices()
            if objects is None:
                return
            for path, device in list(self.unlocked.items()):
                cleartext = object_path(objects.get(path, {}).get(ENCRYPTED, {}).get('CleartextDevice'))
                if cleartext == '/':
                    del self.unlocked[path]
                    continue
                inside = objects.get(cleartext, {})
                if inside.get(FILESYSTEM, {}).get('MountPoints'):
                    done = self.udisksctl('unmount', '--no-user-interaction', '-b', inside[BLOCK]['Device'],
                                          timeout=10)
                    if done.returncode:
                        log(done.stderr.strip())
                        continue
                done = self.udisksctl('lock', '--no-user-interaction', '-b', device, timeout=10)
                if done.returncode:
                    log(done.stderr.strip())
                else:
                    log(done.stdout.strip())
                    del self.unlocked[path]
            if time.monotonic() >= deadline:
                break
            if self.unlocked:
                time.sleep(0.2)
        for device in self.unlocked.values():
            log(f'{device} is left unlocked')

    def mount(self, device):
        started = time.monotonic()
        try:
            done = self.udisksctl('mount', '--no-user-interaction', '-b', device)
            error = done.stderr.strip() if done.returncode else None
        except subprocess.TimeoutExpired:
            error = 'udisksctl did not answer'
        if error is None:
            log(f'{done.stdout.strip()} ({time.monotonic() - started:.1f} s)')
        elif 'AlreadyMounted' not in error:
            log(f'{device} could not be mounted: {error}')
            self.tell(device)

    def tell(self, device):
        letter = drive_letter(self.prefix, device)
        if letter:
            subprocess.Popen([self.wine, r'C:\xp\bin\xptray.exe', '--not-formatted', letter],
                             stdin=subprocess.DEVNULL)


def follow(mounter):
    """Reconcile at the start and after every change, until the monitor ends."""
    # Its output must come line by line, not when a buffer fills.
    # Its errors are not logged: udisks 2.10 warns of a failed check of its own
    # at many changes. That it ended is.
    monitor = subprocess.Popen(['stdbuf', '-oL', 'udisksctl', 'monitor'], stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                               env=dict(os.environ, LC_ALL='C.UTF-8'))
    output = monitor.stdout.fileno()
    pending = b''
    first = None
    try:
        # The monitor names the daemon once it watches: from then on no change is
        # missed, so the devices there are can be read.
        deadline = time.monotonic() + 5
        while b'name-owner' not in pending and select.select([output], [], [], max(0, deadline - time.monotonic()))[0]:
            data = os.read(output, 65536)
            if not data:
                return
            pending += data
        pending = pending.rpartition(b'\n')[2]
        mounter.reconcile()
        while True:
            timeout = None if first is None else max(0, min(QUIET, first + LATEST - time.monotonic()))
            dialog = mounter.dialog_output()
            ready = select.select([output] + ([] if dialog is None else [dialog]), [], [], timeout)[0]
            if dialog in ready:
                mounter.hear()
            if output in ready:
                data = os.read(output, 65536)
                if not data:
                    return
                *lines, pending = (pending + data).split(b'\n')
                lines = [line.decode('utf-8', 'replace') for line in lines]
                for path in filter(None, map(removed, lines)):
                    mounter.forget(path)
                if first is None and any(map(concerns_devices, lines)):
                    first = time.monotonic()
                if first is None or time.monotonic() < first + LATEST:
                    continue
            elif ready:
                continue
            if first is not None:
                first = None
                mounter.reconcile()
    finally:
        monitor.kill()
        monitor.wait()
        monitor.stdout.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('prefix')
    parser.add_argument('--wine', required=True)
    args = parser.parse_args()
    mounter = Mounter(args.prefix, args.wine)

    def end(*_):
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        sys.exit(0)

    signal.signal(signal.SIGTERM, end)
    try:
        run(mounter)
    finally:
        mounter.close()


def run(mounter):
    while True:
        started = time.monotonic()
        try:
            follow(mounter)
        except FileNotFoundError as error:
            sys.exit(f'{error.filename} is missing (the Debian package udisks2)')
        except (OSError, subprocess.TimeoutExpired) as error:
            log(f'{type(error).__name__}: {error}')
        log('udisksctl monitor ended')
        time.sleep(max(0, started + RESTART - time.monotonic()))


if __name__ == '__main__':
    main()
