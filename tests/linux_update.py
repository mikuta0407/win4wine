#!/usr/bin/env python3
"""session/linux-update.c, the helper of "Linux Update", against a stand-in for
PackageKit on a private bus, and with test lists. It checks that the only
transactions are RefreshCache and GetUpdates, without questions.

    tests/linux_update.py

It runs .local/bridge/linux-update (bridge-wm/build.sh), or
$WIN4WINE_LINUX_UPDATE. Needs dbus-daemon and python3-gi; no PackageKit, no
Wine, no root.
"""
import os
from pathlib import Path
import platform
import subprocess
import tempfile
import threading
import time
import unittest

from gi.repository import Gio, GLib

ROOT = Path(__file__).resolve().parents[1]
HELPER = os.environ.get('WIN4WINE_LINUX_UPDATE', str(ROOT / '.local/bridge/linux-update'))
NAME, PATH, TRANSACTION = 'org.freedesktop.PackageKit', '/org/freedesktop/PackageKit', '/1_abc'
XML = '''<node><interface name="org.freedesktop.PackageKit">
<method name="CreateTransaction"><arg type="o" direction="out"/></method>
<method name="GetTimeSinceAction"><arg type="u" direction="in"/><arg type="u" direction="out"/></method>
</interface><interface name="org.freedesktop.PackageKit.Transaction">
<method name="SetHints"><arg type="as" direction="in"/></method>
<method name="RefreshCache"><arg type="b" direction="in"/></method>
<method name="GetUpdates"><arg type="t" direction="in"/></method>
</interface><interface name="org.freedesktop.DBus.Properties">
<method name="Get"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
</interface></node>'''
AVAILABLE, LOW, ENHANCEMENT, NORMAL, BUGFIX, IMPORTANT, SECURITY, CRITICAL = 2, 3, 4, 5, 6, 7, 8, 26
# What the apt backend lists besides the updates: blocked, and to be installed,
# removed, obsoleted and downgraded, before PackageKit 1.3.0 and since.
NO_UPDATES = [9, 12, 13, 15, 20, 27, 28, 29, 30]
GET_UPDATES, REFRESH_CACHE = 1 << 9, 1 << 13    # in Roles
SUCCESS, FAILED = 1, 2
NEVER = -1


class PackageKit:
    """Its answers, and the calls it got."""

    def __init__(self, address):
        self.calls, self.hints = [], []
        self.since = 3600
        self.roles = GET_UPDATES | REFRESH_CACHE
        self.single, self.plural = [], []
        self.errors = {}    # {method: what goes wrong}
        self.vanish = False
        self.delays = {}    # {method, or 'Finished' after the method's name: seconds until the answer, or NEVER}
        self.bus = Gio.DBusConnection.new_for_address_sync(
            address, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION,
            None, None)
        node = Gio.DBusNodeInfo.new_for_xml(XML)
        self.bus.register_object(PATH, node.interfaces[0], self.on_call, None, None)
        self.bus.register_object(PATH, node.interfaces[2], self.on_call, None, None)
        self.bus.register_object(TRANSACTION, node.interfaces[1], self.on_call, None, None)
        self.name('RequestName', GLib.Variant('(su)', (NAME, 0)))

    def name(self, method, values):
        self.bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus', method, values,
                           None, Gio.DBusCallFlags.NONE, -1, None)

    def release(self):
        self.name('ReleaseName', GLib.Variant('(s)', (NAME,)))

    def emit(self, signal, kind, *values):
        self.bus.emit_signal(None, TRANSACTION, NAME + '.Transaction', signal, GLib.Variant(kind, values))

    def later(self, what, action, *values):
        delay = self.delays.get(what, 0)
        if delay > 0:
            GLib.timeout_add(int(delay * 1000), lambda: action(*values))
        elif delay != NEVER:
            action(*values)

    def on_call(self, connection, sender, path, interface, method, values, invocation):
        self.later(method, self.answer, method, values, invocation)

    def answer(self, method, values, invocation):
        if method == 'CreateTransaction':
            invocation.return_value(GLib.Variant('(o)', (TRANSACTION,)))
        elif method == 'GetTimeSinceAction':
            assert values.unpack() == (13,)
            invocation.return_value(GLib.Variant('(u)', (self.since,)))
        elif method == 'Get':
            assert values.unpack() == (NAME, 'Roles')
            invocation.return_value(GLib.Variant('(v)', (GLib.Variant('t', self.roles),)))
        elif method == 'SetHints':
            self.hints.append(values.unpack()[0])
            invocation.return_value(None)
        else:
            self.calls.append(method)
            invocation.return_value(None)
            self.later(method + ' Finished', self.finish, method)

    def finish(self, method):
        if self.vanish:
            self.release()
            return
        if method in self.errors:
            self.emit('ErrorCode', '(us)', 1, self.errors[method])
            self.emit('Finished', '(uu)', FAILED, 5)
            return
        if method == 'GetUpdates':
            for package in self.single:
                self.emit('Package', '(uss)', *package)
            if self.plural:
                self.emit('Packages', '(a(uss))', self.plural)
        self.emit('Finished', '(uu)', SUCCESS, 5)


class Bus(unittest.TestCase):
    """A private bus."""

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.top = Path(directory.name)
        self.daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--print-address'],
                                       stdout=subprocess.PIPE, text=True)
        self.addCleanup(self.stop)
        self.address = self.daemon.stdout.readline().strip()

    def stop(self):
        self.daemon.terminate()
        self.daemon.wait()
        self.daemon.stdout.close()

    def packagekit(self):
        loop = GLib.MainLoop()
        thread = threading.Thread(target=loop.run)
        thread.start()
        self.addCleanup(thread.join)
        self.addCleanup(loop.quit)
        return PackageKit(self.address)


class LinuxUpdate(Bus):
    def run_helper(self, *arguments):
        return subprocess.run([HELPER, *arguments], timeout=30, stderr=subprocess.PIPE, text=True,
                              env={**os.environ, 'DBUS_SYSTEM_BUS_ADDRESS': self.address})

    def ask(self, *lines, distribution='solus'):
        """The answer's first line, its values, and its updates; what it printed is in self.printed."""
        request, result = self.top / 'request', self.top / 'result'
        request.write_text('\n'.join([*lines, f'distribution={distribution}', f'result={result}', '']))
        done = self.run_helper(str(request))
        self.assertEqual(done.returncode, 0, done.stderr)
        self.printed = done.stderr
        self.assertFalse(request.exists())
        first, *rest = result.read_text().splitlines()
        pairs = [line.split('=', 1) for line in rest if '=' in line]
        return first, dict(p for p in pairs if p[0] != 'update'), [p[1] for p in pairs if p[0] == 'update']

    def test_list(self):
        service = self.packagekit()
        service.single = [(NORMAL, 'zlib;1.3-2;x86_64;Solus', 'Compression | library\nsecond line')]
        service.plural = [(CRITICAL << 16 | SECURITY, 'openssl;3.5-1;x86_64;Solus', 'Secure sockets'),
                          (NORMAL, 'Bash;5.3-9;x86_64;Solus', '')]
        first, values, updates = self.ask('op=list')
        self.assertEqual((first, values['status'], values['error']), ('ok', 'ok', ''))
        self.assertEqual(updates, ['other|Bash|5.3-9|', 'important|openssl|3.5-1|Secure sockets',
                                   'other|zlib|1.3-2|Compression | library second line'])
        self.assertAlmostEqual(int(values['checked']), time.time() - 3600, delta=5)
        self.assertEqual(service.calls, ['GetUpdates'])
        self.assertIn('interactive=false', service.hints[0])

    def test_important(self):
        """Security updates, critical or not, and critical ones; not PackageKit's own "important"."""
        service = self.packagekit()
        service.plural = [(SECURITY, 'a;1;x86_64;R', ''), (LOW << 16 | SECURITY, 'b;1;x86_64;R', ''),
                          (CRITICAL << 16 | SECURITY, 'c;1;x86_64;R', ''), (CRITICAL << 16 | NORMAL, 'd;1;x86_64;R', ''),
                          (CRITICAL, 'e;1;x86_64;R', ''), (NORMAL, 'f;1;x86_64;R', ''), (IMPORTANT, 'g;1;x86_64;R', '')]
        updates = self.ask('op=list')[2]
        self.assertEqual([update.split('|')[:2] for update in updates],
                         [['important', name] for name in 'abcde'] + [['other', name] for name in 'fg'])

    def kinds(self, distribution):
        return [update.split('|')[:2] for update in self.ask('op=list', distribution=distribution)[2]]

    def test_ubuntu(self):
        """No update is important there, also when PackageKit marks some: it does not see the others."""
        service = self.packagekit()
        service.plural = [(SECURITY << 16 | SECURITY, 'a;1;amd64;ubuntu-noble-security-main', ''),
                          (BUGFIX << 16 | BUGFIX, 'b;1;amd64;ubuntu-noble-updates-main', ''),
                          (CRITICAL, 'c;1;amd64;ubuntu-noble-updates-main', '')]
        for distribution in ('ubuntu debian', 'linuxmint ubuntu debian'):
            with self.subTest(distribution):
                self.assertEqual(self.kinds(distribution), [['other', 'a'], ['other', 'b'], ['other', 'c']])
        for distribution in ('debian', 'fedora', 'solus'):
            with self.subTest(distribution):
                self.assertEqual(self.kinds(distribution), [['important', 'a'], ['other', 'b'], ['important', 'c']])

    def test_only_updates(self):
        """Not what the updates bring or remove, nor what is held back."""
        service = self.packagekit()
        for form in ('single', 'plural'):
            with self.subTest(form):
                service.single, service.plural = [], []
                setattr(service, form, [(info, f'no{info};1;amd64;R', '') for info in NO_UPDATES] +
                        [(NORMAL, 'yes;1;amd64;R', '')])
                self.assertEqual(self.ask('op=list')[2], ['other|yes|1|'])

    def test_every_update(self):
        """All that the backends call an update (PackageKit 1.2.8 to 1.4.1): dnf and dnf5
        say "available" of one without an advisory, and how severe it is in the high bits."""
        service = self.packagekit()
        backends = {'ubuntu': [LOW, ENHANCEMENT, NORMAL, BUGFIX, SECURITY],
                    'fedora': [AVAILABLE, ENHANCEMENT, NORMAL, BUGFIX, SECURITY],
                    'solus': [NORMAL, SECURITY]}
        for distribution, infos in backends.items():
            for severity in (0, LOW, NORMAL, IMPORTANT, CRITICAL):
                with self.subTest(distribution, severity=severity):
                    service.plural = [(severity << 16 | info, f'p{info};1;x86_64;R', '') for info in infos]
                    self.assertEqual([name for kind, name in self.kinds(distribution)], [f'p{info}' for info in infos])

    def test_solus(self):
        """The eopkg backend tells security updates apart: 5 and 8 are all it says."""
        service = self.packagekit()
        service.single = [(NORMAL, 'nano;8.1-1;x86_64;Solus', ''), (SECURITY, 'openssl;3.5-1;x86_64;Solus', '')]
        self.assertEqual(self.kinds('solus'), [['other', 'nano'], ['important', 'openssl']])

    def test_check(self):
        service = self.packagekit()
        service.since = 2 ** 32 - 1     # never
        first, values, updates = self.ask('op=check')
        self.assertEqual((values['status'], values['checked'], updates), ('ok', '0', []))
        self.assertEqual(service.calls, ['RefreshCache', 'GetUpdates'])
        self.assertTrue(all('interactive=false' in hints for hints in service.hints))

    def test_error(self):
        service = self.packagekit()
        service.errors['RefreshCache'] = 'No network\nconnection'
        first, values, updates = self.ask('op=check')
        self.assertEqual((first, values['status'], values['error']), ('ok', 'error', 'No network connection'))
        self.assertEqual(service.calls, ['RefreshCache'])

    def test_stops(self):
        self.packagekit().vanish = True
        first, values, updates = self.ask('op=list')
        self.assertEqual((values['status'], values['error']), ('error', 'PackageKit stopped'))

    def test_never_answers(self):
        """Whatever it does not answer, the helper says so when the time is over."""
        for what in ('CreateTransaction', 'SetHints', 'RefreshCache', 'RefreshCache Finished', 'GetUpdates',
                     'GetUpdates Finished'):
            with self.subTest(what):
                service = self.packagekit()
                service.delays[what] = NEVER
                start = time.monotonic()
                first, values, updates = self.ask('op=check', 'seconds=2')
                self.assertLess(time.monotonic() - start, 3)
                self.assertEqual((first, values['status'], values['error']), ('ok', 'error', 'PackageKit took too long'))
                service.release()

    def test_slow(self):
        """The time is for all the calls together, not for each."""
        service = self.packagekit()
        service.delays = dict.fromkeys(['CreateTransaction', 'SetHints', 'RefreshCache', 'GetUpdates'], 0.8)
        start = time.monotonic()
        self.assertEqual(self.ask('op=check', 'seconds=3')[1]['error'], 'PackageKit took too long')
        self.assertLess(time.monotonic() - start, 4)
        self.assertEqual(self.ask('op=check', 'seconds=20')[1]['status'], 'ok')

    def test_no_time_of_check(self):
        """The updates are shown also when it does not say when it last looked."""
        service = self.packagekit()
        service.single = [(NORMAL, 'zlib;1.3-2;x86_64;Solus', '')]
        service.delays['GetTimeSinceAction'] = NEVER
        start = time.monotonic()
        first, values, updates = self.ask('op=list')
        self.assertLess(time.monotonic() - start, 7)
        self.assertEqual((values['status'], values['checked'], updates), ('ok', '0', ['other|zlib|1.3-2|']))

    def test_missing(self):
        first, values, updates = self.ask('op=check')
        self.assertEqual((values['status'], values['checked'], updates), ('missing', '0', []))

    def test_test_list(self):
        file = self.top / 'list'
        file.write_text('▲ rsync 3.5.3-27.x86_64 [Solus]\n\nimportant|openssl|3.5-1|Secure | sockets\n')
        first, values, updates = self.ask('op=check', f'test={file}')
        self.assertEqual(updates, ['important|openssl|3.5-1|Secure | sockets', 'other|rsync|3.5.3-27|'])
        self.assertEqual(int(values['checked']), int(file.stat().st_mtime))
        file.write_text('')
        self.assertEqual(self.ask('op=list', f'test={file}')[1]['status'], 'ok')
        file.write_text('\nhello\n')
        self.assertIn('line 2 is not an update', self.ask('op=list', f'test={file}')[1]['error'])
        file.unlink()
        self.assertEqual(self.ask('op=list', f'test={file}')[1]['status'], 'error')

    def test_quiet(self):
        """The updates are printed only with debug; what went wrong always is."""
        service = self.packagekit()
        service.single = [(NORMAL, 'zlib;1.3-2;x86_64;Solus', '')]
        self.ask('op=list')
        self.assertEqual(self.printed, '')
        self.ask('op=list', 'debug=1')
        self.assertIn('zlib', self.printed)
        service.errors['GetUpdates'] = 'No network'
        self.ask('op=list')
        self.assertIn('No network', self.printed)

    def test_installed(self):
        self.assertEqual(self.run_helper('--installed').returncode, 1)
        service = self.packagekit()
        self.assertEqual(self.run_helper('--installed').returncode, 0)
        service.roles = REFRESH_CACHE
        self.assertEqual(self.run_helper('--installed').returncode, 1)
        self.assertEqual(service.calls, [])

    def test_installed_slow(self):
        """It counts as one that lists updates if it does not say so in time, and the login goes on."""
        service = self.packagekit()
        service.roles = 0
        service.delays['Get'] = NEVER
        start = time.monotonic()
        self.assertEqual(self.run_helper('--installed').returncode, 0)
        self.assertLess(time.monotonic() - start, 4)

    def test_installed_not_running(self):
        """D-Bus starts it to ask; it counts also if that fails."""
        services = self.top / 'services'
        services.mkdir()
        (services / f'{NAME}.service').write_text(f'[D-BUS Service]\nName={NAME}\nExec=/bin/touch {self.top}/started\n')
        config = self.top / 'bus.conf'
        config.write_text('<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" '
                          '"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd"><busconfig>'
                          f'<listen>unix:path={self.top}/bus</listen><servicedir>{services}</servicedir>'
                          '<policy context="default"><allow send_destination="*"/><allow eavesdrop="true"/>'
                          '<allow own="*"/></policy></busconfig>')
        self.stop()
        self.daemon = subprocess.Popen(['dbus-daemon', f'--config-file={config}', '--nofork', '--print-address'],
                                       stdout=subprocess.PIPE, text=True)
        self.address = self.daemon.stdout.readline().strip()
        self.assertEqual(self.run_helper('--installed').returncode, 0)
        self.assertTrue((self.top / 'started').exists())

    def test_system(self):
        """The distribution's name, whatever else the answer says."""
        name = platform.freedesktop_os_release()['NAME']
        self.assertEqual(self.ask('op=list')[1]['system'], name)
        self.packagekit()
        self.assertEqual(self.ask('op=list')[1]['system'], name)

    def test_unknown(self):
        self.assertEqual(self.ask('op=install')[0], 'error')


if __name__ == '__main__':
    unittest.main()
