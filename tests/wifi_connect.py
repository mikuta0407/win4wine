#!/usr/bin/env python3
"""The wireless networks of session/settings.c (wifi-connect, wifi-disconnect,
wifi-active), which the XP and Windows 2000 notification area's Wireless
Network Connection window asks (xp-explorer/helpers/xptray.c), with a stand-in
for nmcli: a wrong key is known in seconds and its profile goes, a connection that takes longer than nmcli waits keeps its profile, a
saved profile is activated by its UUID, and a profile with another name than
its SSID is disconnected. And those of Windows 7's flyout (Wine's wlanapi.dll:
wifi-list, wifi-scan, wifi-autoconnect). No NetworkManager, no radio, no root.

    tests/wifi_connect.py [.local/bridge/settings]
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
SETTINGS = Path(sys.argv.pop(1) if len(sys.argv) > 1 else ROOT / '.local/bridge/settings')

# nmcli: the profiles are in the file "state.json" (UUID -> name, ssid, key,
# state, autoconnect), with "password" (the network's key) and "delay" (the
# seconds an activation takes, which are not slept: more than --wait is nmcli's
# timeout, its exit status 3, and the activation goes on). Its arguments are
# noted in "calls"; the key comes on the standard input and is not noted.
NMCLI = r'''#!/usr/bin/env python3
import json, os, signal, sys, time
d = os.path.dirname(sys.argv[0])
a = sys.argv[1:]
with open(os.path.join(d, 'calls'), 'a') as calls:
    calls.write(' '.join(a) + '\n')
path = os.path.join(d, 'state.json')
with open(path) as f:
    state = json.load(f)
profiles = state['profiles']
def save():
    with open(path, 'w') as f:
        json.dump(state, f)
def fail(status, text):
    save()
    sys.stderr.write('Error: ' + text + '\n')
    sys.exit(status)
wait = 90
if a[:1] == ['--wait']:
    wait = int(a[1])
    a = a[2:]
def activate(uuid, key):
    profile = profiles[uuid]
    if key is not None:
        profile['key'] = key
    if state.get('password') and profile.get('key') != state['password']:
        if key is None:
            profile['state'] = ''
            fail(4, 'Connection activation failed: (7) Secrets were required, but not provided.\n'
                    "Hint: use 'journalctl -xe NM_CONNECTION=" + uuid + "' to get more details.")
        # As NetworkManager with a key from passwd-file: the access point refuses
        # it, NetworkManager asks nmcli again, and that goes round while nmcli
        # lives (the device is configuring); without nmcli the activation fails.
        profile['state'] = 'config'
        save()
        def ended(*_):
            with open(path) as f:
                now = json.load(f)
            now['profiles'][uuid]['state'] = ''
            with open(path, 'w') as f:
                json.dump(now, f)
            os._exit(143)
        signal.signal(signal.SIGTERM, ended)
        time.sleep(wait)
        fail(3, 'Timeout expired (%d seconds)' % wait)
    if state.get('delay', 0) > wait:
        profile['state'] = 'activating'
        fail(3, 'Timeout expired (%d seconds)' % wait)
    time.sleep(0.2)
    profile['state'] = 'activated'
    save()
    print('Connection successfully activated')
if a[-2:] == ['device', 'status']:
    for uuid, profile in profiles.items():
        if profile['state']:
            print(uuid + ':wlan0')
    print(':p2p-dev-wlan0')
elif a[-3:-1] == ['device', 'show']:
    states = [profile['state'] for profile in profiles.values()]
    print('GENERAL.STATE:' + ('50 (connecting (configuring))' if 'config' in states else
                              '70 (connecting (getting IP configuration))' if 'activating' in states else
                              '100 (connected)' if 'activated' in states else '30 (disconnected)'))
elif 'connection.timestamp' in a:
    print(profiles[a[-1]].get('timestamp', 0))
elif a[:2] == ['connection', 'show'] or a[-2:] == ['connection', 'show'] or a[-3:-1] == ['connection', 'show']:
    active = a[-1] == '--active'
    for uuid, profile in profiles.items():
        if active and not profile['state']:
            continue
        print(uuid + ':802-11-wireless' + (':' + profile['state'] if active else ''))
    print('99999999-0000-0000-0000-000000000000:802-3-ethernet' + (':activated' if active else ''))
elif '802-11-wireless.ssid' in a:
    print(profiles[a[-1]]['ssid'])
elif a[:2] == ['connection', 'add']:
    if state.get('no-add'):
        fail(1, 'Failed to add connection: Insufficient privileges')
    values = dict(zip(a[2::2], a[3::2]))
    profiles[values['connection.uuid']] = {'name': values['con-name'], 'ssid': values['ssid'], 'key': None,
                                           'state': '', 'autoconnect': values['connection.autoconnect']}
    save()
elif a[:3] == ['connection', 'up', 'uuid']:
    key = None
    if a[4:] == ['passwd-file', '/dev/stdin']:
        key = sys.stdin.readline().rstrip('\n').split(':', 1)[1]
    if a[3] not in profiles:
        fail(10, 'unknown connection')
    activate(a[3], key)
elif a[:3] == ['connection', 'modify', 'uuid']:
    profiles[a[3]]['autoconnect'] = a[5]
    save()
elif a[:3] == ['connection', 'delete', 'uuid']:
    del profiles[a[3]]
    save()
elif a[:3] == ['connection', 'down', 'uuid']:
    profiles[a[3]]['state'] = ''
    save()
elif a[2:5] == ['SIGNAL,CHAN,RATE,SSID-HEX,BSSID,SECURITY', 'device', 'wifi']:
    print(state['list'])
elif a[:3] == ['device', 'wifi', 'connect']:
    profiles['aaaa0000-0000-0000-0000-000000000000'] = {
        'name': a[3], 'ssid': a[3], 'key': None, 'state': '', 'autoconnect': 'yes'}
    activate('aaaa0000-0000-0000-0000-000000000000', None)
else:
    fail(2, 'unexpected arguments')
'''

HOME = '11111111-2222-3333-4444-555555555555'
BSSID = 'AA:BB:CC:DD:EE:FF'


class Wifi(unittest.TestCase):
    def setUp(self):
        if not os.access(SETTINGS, os.X_OK):
            self.skipTest(f'{SETTINGS} is not built (bridge-wm/build.sh)')
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        (self.dir / 'nmcli').write_text(NMCLI)
        (self.dir / 'nmcli').chmod(0o755)
        self.state(profiles={})

    def state(self, **values):
        (self.dir / 'state.json').write_text(json.dumps(values))

    def profiles(self):
        return json.loads((self.dir / 'state.json').read_text())['profiles']

    def calls(self):
        try:
            return (self.dir / 'calls').read_text().splitlines()
        except FileNotFoundError:
            return []

    def run_settings(self, *arguments, **extra):
        env = dict(os.environ, PATH=f'{self.dir}:{os.environ["PATH"]}')
        env.pop('WIN4WINE_WIFI_WAIT', None)
        env.update(extra)
        return subprocess.run([str(SETTINGS), *arguments], env=env, capture_output=True, text=True)

    def key_file(self, key):
        path = self.dir / 'key'
        path.write_text(key + '\n')
        return path

    def test_new_network(self):
        """A new protected network: a profile with the key, connected by itself from then on."""
        self.state(profiles={}, password='correct horse')
        key = self.key_file('correct horse')
        done = self.run_settings('wifi-connect', 'Cafe: 2F', BSSID, 'wpa-psk', str(key))
        self.assertEqual((done.returncode, done.stdout), (0, ''), done.stderr)
        self.assertFalse(key.exists())
        (profile,) = self.profiles().values()
        self.assertEqual(profile, {'name': 'Cafe: 2F', 'ssid': 'Cafe: 2F', 'key': 'correct horse',
                                   'state': 'activated', 'autoconnect': 'yes'})
        # The key is on no command line.
        self.assertNotIn('correct horse', '\n'.join(self.calls()))
        self.assertIn('wifi-sec.key-mgmt wpa-psk', self.calls()[0])
        self.assertEqual(self.run_settings('wifi-active').stdout, 'Cafe: 2F\n')

    def test_wrong_key(self):
        """A key that the access point refuses is known in seconds, not when nmcli's wait ends,
        and the profile of this attempt goes."""
        self.state(profiles={HOME: {'name': 'Home', 'ssid': 'Home', 'key': 'x', 'state': '', 'autoconnect': 'yes'}},
                   password='correct horse')
        key = self.key_file('wrong')
        start = time.monotonic()
        done = self.run_settings('wifi-connect', 'Cafe', BSSID, 'wpa-psk', str(key))
        self.assertEqual((done.returncode, done.stdout), (5, ''), done.stderr)
        self.assertLess(time.monotonic() - start, 10)
        self.assertFalse(key.exists())
        self.assertEqual(list(self.profiles()), [HOME])
        self.assertEqual(self.run_settings('wifi-active').stdout, '')

    def test_saved_wrong_key(self):
        """A saved profile whose key no longer works: NetworkManager's words, not its hint; the profile stays."""
        self.state(profiles={HOME: {'name': 'Home', 'ssid': 'Home', 'key': 'old', 'state': '', 'autoconnect': 'yes'}},
                   password='new')
        done = self.run_settings('wifi-connect', 'Home', BSSID)
        self.assertEqual((done.returncode, done.stdout),
                         (1, 'error=Connection activation failed: (7) Secrets were required, but not provided.\n'))
        self.assertEqual(list(self.profiles()), [HOME])

    def test_saved_newest(self):
        """Of two saved profiles of a network, the one connected last."""
        other = '22222222-2222-3333-4444-555555555555'
        self.state(profiles={HOME: {'name': 'Home', 'ssid': 'Home', 'key': 'old', 'state': '', 'autoconnect': 'yes',
                                    'timestamp': 100},
                             other: {'name': 'Home 1', 'ssid': 'Home', 'key': 'k', 'state': '', 'autoconnect': 'yes',
                                     'timestamp': 200}}, password='k')
        done = self.run_settings('wifi-connect', 'Home', BSSID)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(self.profiles()[other]['state'], 'activated')

    def test_slow(self):
        """25 seconds, which was a failure when nmcli waited 20: now it waits 60."""
        self.state(profiles={}, password='k', delay=25)
        done = self.run_settings('wifi-connect', 'Cafe', BSSID, 'sae', str(self.key_file('k')))
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        # (the helper asks for the device's state meanwhile: not the second call every time)
        self.assertTrue([call for call in self.calls() if '--wait 60 connection up uuid' in call], self.calls())
        (profile,) = self.profiles().values()
        self.assertEqual((profile['state'], profile['autoconnect']), ('activated', 'yes'))

    def test_slower_than_the_wait(self):
        """Still activating when nmcli stops waiting: exit status 4, and the profile stays."""
        self.state(profiles={}, password='k', delay=25)
        done = self.run_settings('wifi-connect', 'Cafe', BSSID, 'wpa-psk', str(self.key_file('k')),
                                 WIN4WINE_WIFI_WAIT='20')
        self.assertEqual((done.returncode, done.stdout), (4, ''), done.stderr)
        (profile,) = self.profiles().values()
        self.assertEqual((profile['state'], profile['key']), ('activating', 'k'))
        self.assertFalse([call for call in self.calls() if 'delete' in call])

    def test_no_profile_made(self):
        """A profile that cannot be made is a failure with its reason; nothing is deleted."""
        self.state(profiles={}, **{'no-add': True})
        done = self.run_settings('wifi-connect', 'Cafe', BSSID, 'none', str(self.key_file('abcde')))
        self.assertEqual((done.returncode, done.stdout),
                         (1, 'error=Failed to add connection: Insufficient privileges\n'))
        self.assertEqual(len(self.calls()), 1)

    def test_saved(self):
        """A saved network comes up by its profile's UUID, whatever the profile is called."""
        self.state(profiles={HOME: {'name': 'Living room', 'ssid': 'Home', 'key': 'k', 'state': '',
                                    'autoconnect': 'yes'}}, password='k')
        done = self.run_settings('wifi-connect', 'Home', BSSID)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.calls()[-1], f'--wait 60 connection up uuid {HOME}')
        # A saved profile is never deleted, also when it fails.
        self.state(profiles={HOME: {'name': 'Living room', 'ssid': 'Home', 'key': 'old', 'state': '',
                                    'autoconnect': 'yes'}}, password='k')
        done = self.run_settings('wifi-connect', 'Home', BSSID)
        self.assertEqual(done.returncode, 1)
        self.assertTrue(done.stdout.startswith('error=Connection activation failed'))
        self.assertEqual(list(self.profiles()), [HOME])

    def test_open(self):
        self.assertEqual(self.run_settings('wifi-connect', 'Free', BSSID).returncode, 0)
        self.assertEqual(self.calls()[-1], f'--wait 60 device wifi connect Free bssid {BSSID}')

    def test_disconnect_other_name(self):
        """The profile's name is not the SSID: the active connection goes down by its UUID."""
        self.state(profiles={HOME: {'name': 'Living room', 'ssid': 'Home', 'key': 'k', 'state': 'activated',
                                    'autoconnect': 'yes'}})
        self.assertEqual(self.run_settings('wifi-active').stdout, 'Home\n')
        done = self.run_settings('wifi-disconnect', 'Home')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.calls()[-1], f'connection down uuid {HOME}')
        self.assertEqual(self.profiles()[HOME]['state'], '')
        self.assertEqual(self.run_settings('wifi-active').stdout, '')
        self.assertEqual(self.run_settings('wifi-disconnect', 'Home').returncode, 1)

    def test_list(self):
        """A line for each access point with a name; the BSSID's colons come escaped."""
        bssid = BSSID.replace(':', '\\:')
        self.state(profiles={HOME: {'name': 'Living room', 'ssid': 'Home', 'key': 'k', 'state': '', 'autoconnect': 'yes'}},
                   list=f'70:6:54 Mbit/s:486F6D65:{bssid}:WPA2 WPA3\n'
                        f'55:36:540 Mbit/s:436166653A203246:{bssid}:\n'
                        f'40:1:54 Mbit/s::{bssid}:WPA2')
        path = self.dir / 'networks'
        for command, rescan in (('wifi-list', 'no'), ('wifi-scan', 'yes')):
            path.unlink(missing_ok=True)
            done = self.run_settings(command, 'wlan0', str(path))
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn(f'device wifi list ifname wlan0 --rescan {rescan}', '\n'.join(self.calls()))
            self.assertEqual(path.read_text(), f'70 6 54 {BSSID} 1 486F6D65 WPA2 WPA3\n'
                                               f'55 36 540 {BSSID} 0 436166653A203246 \n')

    def test_autoconnect(self):
        profile = {'name': 'Living room', 'ssid': 'Home', 'key': 'k', 'state': 'activated', 'autoconnect': 'yes'}
        self.state(profiles={HOME: profile})
        for value in ('no', 'yes'):
            self.assertEqual(self.run_settings('wifi-autoconnect', 'Home', value).returncode, 0)
            self.assertEqual(self.profiles()[HOME]['autoconnect'], value)
        self.state(profiles={HOME: dict(profile, state='')})
        self.assertEqual(self.run_settings('wifi-autoconnect', 'Home', 'no').returncode, 1)
        self.assertEqual(self.profiles()[HOME]['autoconnect'], 'yes')

    def test_arguments(self):
        for arguments in (('wifi-connect', 'Cafe'), ('wifi-connect', '', BSSID), ('wifi-connect', 'Cafe', 'not a bssid'),
                          ('wifi-connect', 'Cafe', BSSID, 'wpa-eap', '/nonexistent'), ('wifi-disconnect', ''),
                          ('wifi-autoconnect', 'Cafe', 'maybe'), ('wifi-list', 'not an interface', '/nonexistent')):
            self.assertEqual(self.run_settings(*arguments).returncode, 2, arguments)
        self.assertEqual(self.calls(), [])


if __name__ == '__main__':
    unittest.main()
