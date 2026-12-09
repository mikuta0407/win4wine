#!/usr/bin/env python3
"""Check My Network Places without Wine, Avahi or a network: what is made of
announcements, hostile ones included, and which files are touched.
session/network-shortcuts.c (.local/bridge/network-shortcuts, or
$WIN4WINE_NETWORK_SHORTCUTS) through its --check calls, with a stand-in for
Wine; session/network-places.c (.local/bridge/network-places, bridge-wm/build.sh,
or $WIN4WINE_NETWORK_PLACES) with its check options, a local HTTP server, and a
stand-in for Avahi on a private bus (needs dbus-daemon and python3-gi).

  tests/network_places.py
"""
import pwd
import http.server
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
SHORTCUTS = os.environ.get('WIN4WINE_NETWORK_SHORTCUTS', str(ROOT / '.local/bridge/network-shortcuts'))


class Shortcuts:
    """network-shortcuts' functions, called through its --check."""
    BROWSER = 'C:\\xp\\bin\\iexplore.exe'
    KINDS = ('web', 'printer', 'ssh', 'computer')
    MAX_COMPUTERS = 200
    language = 'en'
    process = None

    def call(self, f, *args, env=None):
        if env is not None:   # a run of its own (one that may be killed)
            result = subprocess.run([SHORTCUTS, '--check'], input=json.dumps({'f': f, 'a': list(args)}) + '\n',
                                    capture_output=True, text=True, env=env)
            return json.loads(result.stdout) if result.stdout.strip() else None
        if not self.process:
            self.process = subprocess.Popen([SHORTCUTS, '--check'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                            text=True, encoding='utf-8', errors='surrogateescape')
        self.process.stdin.write(json.dumps({'f': f, 'a': list(args), 'lang': self.language}) + '\n')
        self.process.stdin.flush()
        return json.loads(self.process.stdout.readline())

    def clean(self, text):
        return self.call('clean', text)

    def unreachable(self, name):
        return self.call('unreachable', name)

    def address(self, text):
        return self.call('address', text)

    def make_url(self, scheme, ip, port, path):
        return self.call('make_url', scheme, ip, port, path)

    def rebase_url(self, value, ip, base=None):
        return self.call('rebase_url', value, ip, base)

    def mdns_service(self, kind_of, name, host, ip, port, txt):
        return self.call('mdns_service', kind_of, name, host, ip, port,
                         [t.decode('utf-8', 'replace') if isinstance(t, bytes) else t for t in txt])

    def upnp_service(self, description, location, ip):
        return self.call('upnp_service', description, location, ip)

    def service(self, line):
        return self.call('service', line)

    def shortcuts(self, services, terminal, show=KINDS, limit=30):
        return self.call('shortcuts', services, terminal, list(show), limit)

    def device_entries(self, services, terminal):
        return self.call('device_entries', services, terminal)

    def computers(self, services):
        return [tuple(c) for c in self.call('computers', services)]

    def options(self, text):
        result = self.call('options', text)
        if 'error' in result:
            raise SystemExit(result['error'])
        return tuple(result['show']), result['limit']


np = Shortcuts()

WATCH = os.environ.get('WIN4WINE_NETWORK_PLACES', str(ROOT / '.local/bridge/network-places'))


def ssdp_event(data, source):
    """What network-places.c makes of an SSDP message, as a tuple, or None."""
    out = subprocess.run([WATCH, '--check-ssdp', source], input=data, capture_output=True, check=True).stdout
    fields = out.decode().rstrip('\n').split('\t')
    if fields[0] == 'none':
        return None
    return ('alive', fields[1], fields[2], int(fields[3])) if fields[0] == 'alive' else tuple(fields)


def parse_description(data):
    """What network-places.c makes of a device description, or None."""
    out = subprocess.run([WATCH, '--check-description'], input=data, capture_output=True, check=True).stdout
    lines = out.decode().splitlines()
    return None if lines == ['none'] else dict(line.split('=', 1) for line in lines)


def check_names():
    assert np.clean('  FRITZ!Box 7590 / "Cable"  ') == 'FRITZ!Box 7590 Cable'
    assert np.clean('..\\..\\evil\t\n\0name.') == 'evil name'
    assert np.clean('a‮gnp.exe b\ud800') == 'agnp.exe b'
    assert np.clean('CON') == '_CON' and np.clean('nul.local') == '_nul.local' and np.clean('Contoso') == 'Contoso'
    assert np.clean(' . ') == '' and len(np.clean('x' * 500)) == 60
    assert np.unreachable('Anna\'s "PC" & more') == ['--unreachable', 'ANNA-S-PC-MORE']
    assert np.unreachable('プリンタ') == ['--unreachable', 'COMPUTER']


def check_urls():
    assert np.make_url('http', '192.168.1.2', 80, '/') == 'http://192.168.1.2/'
    assert np.make_url('https', '192.168.1.2', 8443, 'a b"c\\') == 'https://192.168.1.2:8443/a%20b%22c%5C'
    # A path cannot name another host, and nothing but http and https passes.
    assert np.make_url('http', '192.168.1.2', 80, '//evil.example/x') == 'http://192.168.1.2/evil.example/x'
    assert np.make_url('file', '192.168.1.2', 80, '/etc/passwd') == ''
    assert np.make_url('http', 'evil.example', 80, '/') == '' and np.make_url('http', '127.0.0.1', 80, '/') == ''
    # Nor an announced address out on the internet, or none of a single device.
    for ip in ('8.8.8.8', '224.0.0.251', '0.0.0.0', '255.255.255.255'):
        assert np.address(ip) is None, ip
    assert np.address('169.254.3.4') and np.address('172.16.0.1')
    assert np.mdns_service('_http._tcp', 'x', 'x.local', '93.184.216.34', 80, []) is None
    assert np.make_url('http', '192.168.1.2', 0, '/') == '' and np.make_url('http', '192.168.1.2', 70000, '/') == ''
    assert np.rebase_url('http://evil.example:81/p?q=1', '10.0.0.1') == 'http://10.0.0.1:81/p?q=1'
    assert np.rebase_url('../ui', '10.0.0.1', 'http://10.0.0.1:5000/d/desc.xml') == 'http://10.0.0.1:5000/ui'
    assert np.rebase_url('javascript:alert(1)', '10.0.0.1') == ''
    assert np.rebase_url('http://10.0.0.1:99999/', '10.0.0.1') == ''
    for url in (np.make_url('http', '10.0.0.1', 80, '/ \r\n"\\\udcff'),):
        assert url and all(c not in url for c in ' "\\\r\n\t'), url


def check_mdns():
    web = np.mdns_service('_http._tcp', 'Admin', 'nas.local.', '10.0.0.5', 8080, [b'path=/admin', b'u=x'])
    assert web['url'] == 'http://10.0.0.5:8080/admin' and web['host'] == 'nas', web
    printer = np.mdns_service('_ipp._tcp', 'Laser', 'laser.local', '10.0.0.6', 631,
                              [b'adminurl=http://laser.local./status'])
    assert printer['url'] == 'http://10.0.0.6/status', printer
    assert np.mdns_service('_ipp._tcp', 'L', 'l.local', '10.0.0.6', 631, [])['url'] == ''
    assert np.mdns_service('_ssh._tcp', 'x', 'x.local', 'fe80::1', 22, []) is None
    assert np.mdns_service('_airplay._tcp', 'x', 'x.local', '10.0.0.1', 1, []) is None
    assert np.mdns_service('_ssh._tcp', 'x', 'x.local', '10.0.0.1', 0, []) is None


def message(first, **headers):
    return ('\r\n'.join([first, *(f'{k.replace("_", "-")}: {v}' for k, v in headers.items())]) + '\r\n\r\n').encode()


def check_ssdp():
    location = 'http://192.168.1.1:49000/desc.xml'
    alive = message('NOTIFY * HTTP/1.1', NT='upnp:rootdevice', NTS='ssdp:alive', USN='uuid:1::upnp:rootdevice',
                    LOCATION=location, CACHE_CONTROL='max-age = 120')
    assert ssdp_event(alive, '192.168.1.1') == ('alive', 'uuid:1', location, 120)
    found = message('HTTP/1.1 200 OK', ST='upnp:rootdevice', USN='uuid:1::upnp:rootdevice', LOCATION=location)
    assert ssdp_event(found, '192.168.1.1') == ('alive', 'uuid:1', location, 1800)
    # A description elsewhere, an address on the internet and other devices' types are ignored.
    assert ssdp_event(alive, '192.168.1.66') is None
    assert ssdp_event(alive.replace(b'192.168.1.1:', b'8.8.8.8:'), '8.8.8.8') is None
    for bad in (b'http://192.168.1.1:x/', b'file:///etc/passwd', b'http://user@evil/', b'http://[', b'http://192.168.1.1/\x01'):
        assert ssdp_event(alive.replace(location.encode(), bad), '192.168.1.1') is None, bad
    assert ssdp_event(alive.replace(b'NT: upnp:rootdevice', b'NT: uuid:1'), '192.168.1.1') is None
    bye = message('NOTIFY * HTTP/1.1', NT='uuid:1', NTS='ssdp:byebye', USN='uuid:1')
    assert ssdp_event(bye, '192.168.1.1') == ('gone', 'uuid:1')
    assert ssdp_event(message('M-SEARCH * HTTP/1.1', ST='ssdp:all'), '192.168.1.1') is None
    assert ssdp_event(b'\xff\x00 nonsense', '192.168.1.1') is None


DESCRIPTION = b'''<?xml version="1.0"?>
<root xmlns="urn:schemas-upnp-org:device-1-0"><device>
 <deviceType>urn:schemas-upnp-org:device:InternetGatewayDevice:1</deviceType>
 <friendlyName>Home &amp; Router</friendlyName><presentationURL>http://router.example/</presentationURL>
 <deviceList><device><friendlyName>Inner</friendlyName><presentationURL>/inner</presentationURL></device></deviceList>
</device></root>'''


def check_description():
    found = parse_description(DESCRIPTION)
    assert found['friendlyName'] == 'Home & Router' and found['presentationURL'] == 'http://router.example/', found
    router = np.upnp_service(found, 'http://192.168.1.1:49000/desc.xml', '192.168.1.1')
    assert (router['kind'], router['url'], router['icon']) == ('web', 'http://192.168.1.1/', 'router'), router
    bomb = (b'<?xml version="1.0"?><!DOCTYPE root [<!ENTITY a "aaaaaaaaaa"><!ENTITY b "&a;&a;&a;&a;">]>'
            b'<root><device><friendlyName>&b;</friendlyName></device></root>')
    external = (b'<!DOCTYPE root [<!ENTITY x SYSTEM "file:///etc/passwd">]>'
                b'<root><device><friendlyName>&x;</friendlyName></device></root>')
    for bad in (bomb, external, bomb.decode().replace('?>', ' encoding="utf-16"?>').encode('utf-16'),
                b'<root>', b'', b'<html></html>', b'<a>' * 100 + b'</a>' * 100,
                b'<?xml version="1.0" encoding="no-such"?><root/>'):
        assert parse_description(bad) is None, bad[:80]


def check_entries():
    router = np.upnp_service(parse_description(DESCRIPTION), 'http://192.168.1.1/d.xml', '192.168.1.1')
    services = [
        router,
        # The router's page over mDNS too, and over https: one shortcut, with the UPnP name.
        np.mdns_service('_http._tcp', 'web', 'gw.local', '192.168.1.1', 80, []),
        np.mdns_service('_https._tcp', 'web', 'gw.local', '192.168.1.1', 443, []),
        np.mdns_service('_workstation._tcp', 'gw [aa]', 'gw.local', '192.168.1.1', 9, []),
        # One computer on two addresses, announcing a second page and SSH on both.
        np.mdns_service('_http._tcp', 'a', 'nas.local', '192.168.1.5', 80, []),
        np.mdns_service('_http._tcp', 'b', 'nas.local', '192.168.1.5', 8080, []),
        np.mdns_service('_ssh._tcp', 'nas', 'nas.local', '192.168.1.5', 22, []),
        np.mdns_service('_ssh._tcp', 'nas', 'nas.local', '192.168.2.5', 22, []),
        np.mdns_service('_smb._tcp', 'nas', 'nas.local', '192.168.2.5', 445, []),
        np.mdns_service('_ipp._tcp', 'Laser', 'laser.local', '192.168.1.6', 631, []),
        np.mdns_service('_http._tcp', 'Laser', 'laser.local', '192.168.1.6', 80, []),
        np.mdns_service('_workstation._tcp', '-oProxyCommand=x [bb]', '-oProxyCommand=x.local', '192.168.1.7', 9, []),
    ]
    entries = {e['name']: e for e in np.shortcuts(services, 'x-terminal-emulator')}
    assert list(entries) == ['Web page on Home & Router', 'Web page on nas', 'Web page on nas (8080)',
                             'Printer on laser', 'SSH on nas', '-oProxyCommand=x', 'nas'], list(entries)
    # A computer with shares opens as one, whatever else it offers.
    assert (entries['nas']['target'], entries['nas']['arguments']) == ('\\\\nas', ''), entries['nas']
    assert np.computers(services) == [('nas', '')]
    assert entries['Web page on Home & Router']['arguments'] == 'http://192.168.1.1/'
    assert entries['Web page on nas (8080)']['arguments'] == 'http://192.168.1.5:8080/'
    assert entries['Printer on laser']['arguments'] == 'http://192.168.1.6/'
    assert entries['Printer on laser']['target'] == np.BROWSER
    # In a Japanese prefix, the names in Japanese.
    np.language = 'ja'
    try:
        names = [e['name'] for e in np.shortcuts(services, 'x-terminal-emulator')]
    finally:
        np.language = 'en'
    assert names == ['Home & Router の Web ページ', 'nas の Web ページ', 'nas の Web ページ (8080)',
                     'laser のプリンタ', 'nas の SSH', '-oProxyCommand=x', 'nas'], names
    ssh = entries['SSH on nas']
    assert ssh['arguments'].startswith('x-terminal-emulator -T "SSH on nas" -e sh -c ') and \
        ssh['arguments'].endswith(' ssh -p 22 -- 192.168.1.5'), ssh
    assert entries['-oProxyCommand=x']['arguments'] == '--unreachable OPROXYCOMMAND-X'
    # Without a terminal no SSH; a printer without a page says it is not accessible.
    entries = np.shortcuts([services[6], services[9]], None)
    assert [(e['name'], e['target'].rsplit('\\', 1)[-1], e['arguments']) for e in entries] == \
        [('Printer on laser', 'linux-launch.exe', '--unreachable LASER'),
         ('nas', 'linux-launch.exe', '--unreachable NAS')], entries
    assert [e['kind'] for e in np.shortcuts(services, 'xterm', show=('printer', 'ssh'))] == ['printer', 'ssh']
    assert [e['kind'] for e in np.shortcuts(services, 'xterm', limit=2)] == ['web', 'web']


def check_computers():
    def smb(name, host, ip):
        return np.mdns_service('_smb._tcp', name, host, ip, 445, [])
    services = [
        smb("Visitor's laptop", 'laptop.local', '10.0.0.2'),
        smb('MEDIA', 'media.local.', '10.0.0.3'),
        # Its second interface: one computer.
        smb('MEDIA', 'media.local.', '10.0.1.3'),
        # Names that cannot be part of \\NAME give the address.
        smb('evil\n\\x\tname', 'a\\b\n.local', '10.0.0.4'),
        smb('', '-oops.local', '10.0.0.5'),
        smb('me', 'localhost', '10.0.0.6'),
        smb('long', 'x' * 64, '10.0.0.7'),
        # Not offering shares.
        np.mdns_service('_workstation._tcp', 'pc', 'pc.local', '10.0.0.8', 9, []),
    ]
    assert np.computers(services) == [
        ('10.0.0.4', 'evil x name'), ('10.0.0.5', ''), ('10.0.0.6', 'me'), ('10.0.0.7', 'long'),
        ('laptop', "Visitor's laptop"), ('media', '')], np.computers(services)
    entry = np.device_entries([services[0]], None)
    assert [(e['name'], e['target']) for e in entry] == [('laptop', '\\\\laptop')], entry
    many = [smb(f'c{n}', f'c{n}.local', f'10.1.{n // 250}.{n % 250 + 1}') for n in range(np.MAX_COMPUTERS + 5)]
    assert len(np.computers(many)) == np.MAX_COMPUTERS


# linux-links.exe's stand-in, run as "wine WRITER": writes each line's file
# unless it is in FAIL, and answers as linux-links.exe does; with KILL, it kills
# network-shortcuts as a timeout would end it, after it listed the files.
FAKE_WINE = r"""#!/usr/bin/env python3
import os, signal, sys
here = os.path.dirname(os.path.abspath(sys.argv[0]))
if os.path.exists(os.path.join(here, 'KILL')):
    os.kill(os.getppid(), signal.SIGKILL)
    sys.exit(1)
fail = open(os.path.join(here, 'FAIL')).read().split('\n') if os.path.exists(os.path.join(here, 'FAIL')) else []
lines = sys.stdin.read().splitlines()
with open(os.path.join(here, 'runs'), 'a') as runs:
    runs.write(str(len(lines)) + ' ' + os.environ['WINEPREFIX'] + ' ' + os.path.basename(sys.argv[1]) + ' ' +
               os.environ['WINEDLLOVERRIDES'] + '\n')
links = os.environ['LINKS']
for line in lines:
    fields = line.split('\t')
    assert len(fields) == 6, fields
    name = fields[0].rsplit('\\', 1)[1]
    if name not in fail:
        open(os.path.join(links, name), 'w').write(line)
    print(('fail 0x1 ' if name in fail else 'ok ') + fields[0])
sys.exit(1 if fail else 0)
"""


def check_folder(base):
    prefix = base / 'prefix'
    (prefix / 'drive_c').mkdir(parents=True)
    links = prefix / 'drive_c/users' / pwd.getpwuid(os.getuid()).pw_name / 'AppData/Roaming/Microsoft/Windows/Network Shortcuts'
    state_dir = prefix / 'drive_c/xp/network-places'
    state_file, computers_file = state_dir / 'state.json', state_dir / 'computers.txt'
    links.mkdir(parents=True)
    mine = links / 'web page on NAS.lnk'
    mine.write_text('the user\'s own\n')
    tools = base / 'tools'
    (tools / 'bridge').mkdir(parents=True)
    (tools / 'bridge/linux-launch.exe').write_bytes(b'launch')
    (tools / 'bridge/linux-links.exe').write_bytes(b'links')
    wine = tools / 'wine'
    wine.write_text(FAKE_WINE)
    wine.chmod(0o755)
    env = dict(os.environ, WIN4WINE_BRIDGE=str(tools / 'bridge'), LINKS=str(links))
    env.pop('WINEDLLOVERRIDES', None)

    def folder(*args):
        return np.call('folder', args[0], str(prefix), str(wine), *args[1:], env=env)

    def sync(entries):
        return tuple(folder('sync', entries))

    def runs():
        path = tools / 'runs'
        return path.read_text().splitlines() if path.exists() else []

    def load():
        return json.loads(state_file.read_text())['links']

    def entry(name, url):
        return dict(name=name, kind='web', icon=13, target=np.BROWSER, arguments=url, description='d \tx')

    one, two = entry('Web page on nas', 'http://10.0.0.1/'), entry('Two', 'http://10.0.0.2/')
    folder('write_computers', [['laptop', "Visitor's laptop"], ['media', '']])
    assert computers_file.read_text() == "laptop\tVisitor's laptop\nmedia\t\n"
    assert sync([one, two]) == (2, 0)
    assert list(load()) == ['Web page on nas (2).lnk', 'Two.lnk'], load()
    assert runs() == [f'2 {prefix} network-links.exe winemenubuilder.exe=d'], runs()
    assert (state_dir / 'network-links.exe').read_bytes() == b'links'
    assert (state_dir / 'linux-launch.exe').read_bytes() == b'launch'
    line = (links / 'Two.lnk').read_text()
    assert line == ('C:\\users\\' + pwd.getpwuid(os.getuid()).pw_name + '\\AppData\\Roaming\\Microsoft\\Windows\\Network Shortcuts'
                    '\\Two.lnk\tC:\\xp\\bin\\iexplore.exe\thttp://10.0.0.2/\t\t'
                    'C:\\windows\\system32\\shell32.dll|13\td x'), line
    assert mine.read_text() == 'the user\'s own\n'
    assert sync([one, two]) == (0, 0) and len(runs()) == 1
    two = entry('Two', 'http://10.0.0.3/')
    assert sync([two]) == (1, 1) and runs()[-1].startswith('1 ')
    assert not (links / 'Web page on nas (2).lnk').exists() and mine.exists()
    # A failed write is tried again with the next change.
    (tools / 'FAIL').write_text('Three.lnk')
    three = entry('Three', 'http://10.0.0.4/')
    assert sync([two, three]) == (0, 0)
    assert load() == {'Two.lnk': load()['Two.lnk'], 'Three.lnk': ''}, load()
    (tools / 'FAIL').unlink()
    assert sync([two, three]) == (1, 0)
    (links / 'Two.lnk').unlink()
    assert sync([two, three]) == (1, 0)
    # An interrupted write: the file is listed already, and the next start removes it.
    (tools / 'KILL').write_text('')
    assert folder('sync', [two, three, entry('Four', 'http://10.0.0.5/')]) is None
    (tools / 'KILL').unlink()
    assert load()['Four.lnk'] == '', load()
    (links / 'Four.lnk').write_text('half\n')
    # A list that names a file elsewhere is not followed.
    state = json.loads(state_file.read_text())
    state['links']['../outside.lnk'] = ''
    state_file.write_text(json.dumps(state))
    outside = links.parent / 'outside.lnk'
    outside.write_text('kept\n')
    assert folder('remove_all') == 3
    assert not computers_file.exists()
    assert sorted(p.name for p in links.iterdir()) == ['web page on NAS.lnk'] and outside.exists()
    assert state_file.read_text() == '{\n "links": {}\n}\n', state_file.read_text()


def check_options():
    assert np.options(None) == (np.KINDS, 30)
    assert np.options('{"show": ["web"], "limit": 5, "grace": 1.5}') == (('web',), 5)
    for bad in ('[]', 'null', '{"shows": []}', '{"show": ["x"]}', '{"limit": -1}', '{"limit": 1.5}', '{"grace": "1"}'):
        try:
            np.options(bad)
        except SystemExit:
            continue
        raise AssertionError(bad)


def check_service():
    """network-places.c's lines into services, and what is refused of them."""
    web = np.service(json.dumps({'source': 'mdns', 'kind_of': '_http._tcp', 'name': 'Admin', 'host': 'nas.local',
                                 'ip': '10.0.0.5', 'port': 8080, 'txt': ['path=/admin', 'u=�']}))
    assert web == np.mdns_service('_http._tcp', 'Admin', 'nas.local', '10.0.0.5', 8080, [b'path=/admin']), web
    router = np.service(json.dumps({'source': 'upnp', 'location': 'http://192.168.1.1/d.xml', 'ip': '192.168.1.1',
                                    'description': {'friendlyName': 'Router', 'presentationURL': '/ui'}}))
    assert (router['name'], router['url']) == ('Router', 'http://192.168.1.1/ui'), router
    for bad in ('', 'null', '[]', '{"source": "mdns"}', '{"source": "upnp", "location": "x", "ip": "8.8.8.8", '
                '"description": {}}', '{"source": "mdns", "kind_of": "_http._tcp", "name": 1, "host": "h", '
                '"ip": "10.0.0.1", "port": "x", "txt": []}'):
        assert np.service(bad) is None, bad


def check_more_descriptions():
    latin = ('<?xml version="1.0" encoding="ISO-8859-1"?><root><device><friendlyName>Caf\xe9</friendlyName>'
             '</device></root>').encode('latin-1')
    assert parse_description(latin) == {'friendlyName': 'Café'}
    wide = '<root><device><deviceType>urn:x:device:MediaServer:1</deviceType></device></root>'
    assert parse_description(b'\xff\xfe' + wide.encode('utf-16-le')) == {'deviceType': 'urn:x:device:MediaServer:1'}
    assert parse_description(b'<root><device><friendlyName>\xff</friendlyName></device></root>') is None
    long = parse_description(b'<root><device><friendlyName>' + b'x' * 3000 + b'</friendlyName></device></root>')
    assert long == {'friendlyName': 'x' * 1024}, len(long['friendlyName'])


class Handler(http.server.BaseHTTPRequestHandler):
    """Device descriptions as the path asks: plain, chunked, moved, missing, too large."""
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        body = DESCRIPTION
        if self.path == '/moved':
            self.send_response(302)
            self.send_header('Location', '/desc.xml')
            self.send_header('Content-Length', '0')
            self.end_headers()
            return
        if self.path == '/missing':
            self.send_error(404)
            return
        self.send_response(200)
        if self.path == '/chunked':
            self.send_header('Transfer-Encoding', 'chunked')
            self.end_headers()
            for part in (body[:50], body[50:]):
                self.wfile.write(b'%x\r\n%s\r\n' % (len(part), part))
            self.wfile.write(b'0\r\n\r\n')
            return
        if self.path == '/large':
            body = b'<root><device><friendlyName>' + b'x' * (300 * 1024) + b'</friendlyName></device></root>'
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


def check_fetch():
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        base = f'http://127.0.0.1:{server.server_address[1]}'

        def fetched(path):
            return subprocess.run([WATCH, '--check-fetch', base + path], capture_output=True, text=True,
                                  check=True, timeout=30).stdout.splitlines()
        expected = ['deviceType=urn:schemas-upnp-org:device:InternetGatewayDevice:1',
                    'friendlyName=Home & Router', 'presentationURL=http://router.example/']
        assert fetched('/desc.xml') == expected, fetched('/desc.xml')
        assert fetched('/chunked') == expected, fetched('/chunked')
        for path in ('/moved', '/missing', '/large'):
            assert fetched(path)[0].startswith('failed: '), (path, fetched(path))
    finally:
        server.shutdown()
    print('network-places: device descriptions fetched with no redirect, within limits')


AVAHI_XML = """<node>
<interface name="org.freedesktop.Avahi.Server2"><method name="ServiceBrowserPrepare">
<arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="s" direction="in"/>
<arg type="s" direction="in"/><arg type="u" direction="in"/><arg type="o" direction="out"/></method></interface>
<interface name="org.freedesktop.Avahi.Server"><method name="ResolveService">
<arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/>
<arg type="s" direction="in"/><arg type="i" direction="in"/><arg type="u" direction="in"/>
<arg type="i" direction="out"/><arg type="i" direction="out"/><arg type="s" direction="out"/>
<arg type="s" direction="out"/><arg type="s" direction="out"/><arg type="s" direction="out"/>
<arg type="i" direction="out"/><arg type="s" direction="out"/><arg type="q" direction="out"/>
<arg type="aay" direction="out"/><arg type="u" direction="out"/></method></interface>
<interface name="org.freedesktop.Avahi.ServiceBrowser"><method name="Start"/></interface>
</node>"""

# network-shortcuts' stand-in: notes each run as N.MODE with what it got on stdin.
WRITER = r"""
import os, sys
directory = os.path.dirname(os.path.abspath(sys.argv[0]))
mode = sys.argv[-1].lstrip('-')
number = len([n for n in os.listdir(directory) if n.split('.')[-1] in ('write', 'remove')]) + 1
data = sys.stdin.read() if mode == 'write' else ''
open(os.path.join(directory, f'{number}.{mode}.new'), 'w').write(' '.join(sys.argv[1:-1]) + '\n' + data)
os.replace(os.path.join(directory, f'{number}.{mode}.new'), os.path.join(directory, f'{number}.{mode}'))
"""


def check_watch(base):
    """The services from Avahi into writes: resolved, settled, removed after the grace period."""
    from gi.repository import Gio, GLib
    (base / 'writer.py').write_text(WRITER)
    prefix = base / 'prefix'
    (prefix / 'drive_c/xp/bin').mkdir(parents=True)
    (prefix / 'drive_c/xp/bin/iexplore.exe').write_bytes(b'')
    daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--print-address'], stdout=subprocess.PIPE,
                              text=True)
    loop = GLib.MainLoop()
    watch = None
    try:
        address = daemon.stdout.readline().strip()
        bus = Gio.DBusConnection.new_for_address_sync(
            address, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION,
            None, None)
        browsers, resolved = {}, []
        info = {i.name: i for i in Gio.DBusNodeInfo.new_for_xml(AVAHI_XML).interfaces}

        def call(connection, sender, path, interface, method, parameters, invocation):
            if method == 'ServiceBrowserPrepare':
                kind_of = parameters.unpack()[2]
                path = f'/Client1/ServiceBrowser{len(browsers) + 1}'
                bus.register_object(path, info['org.freedesktop.Avahi.ServiceBrowser'], call, None, None)
                browsers[kind_of] = path
                invocation.return_value(GLib.Variant('(o)', (path,)))
            elif method == 'Start':
                invocation.return_value(None)
            else:
                index, protocol, name, kind_of, domain, _, _ = parameters.unpack()
                resolved.append(name)
                invocation.return_value(GLib.Variant('(iissssisqaayu)', (
                    index, protocol, name, kind_of, domain, 'nas.local', 0, '10.0.0.5', 8080,
                    [b'path=/admin', b'bad=\xff'], 0)))

        bus.register_object('/', info['org.freedesktop.Avahi.Server2'], call, None, None)
        bus.register_object('/', info['org.freedesktop.Avahi.Server'], call, None, None)
        bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus', 'RequestName',
                      GLib.Variant('(su)', ('org.freedesktop.Avahi', 0)), None, Gio.DBusCallFlags.NONE, -1, None)
        threading.Thread(target=loop.run, daemon=True).start()

        def runs(mode):
            return sorted((p for p in base.glob(f'*.{mode}')), key=lambda p: int(p.name.split('.')[0]))

        def wait(condition, what, timeout=15):
            end = time.monotonic() + timeout
            while not condition():
                assert time.monotonic() < end, f'timed out waiting for {what}'
                time.sleep(0.05)

        def item(signal_name, name, flags=0):
            bus.emit_signal(None, browsers['_http._tcp'], 'org.freedesktop.Avahi.ServiceBrowser', signal_name,
                            GLib.Variant('(iisssu)', (2, 0, name, '_http._tcp', 'local', flags)))

        watch = subprocess.Popen([WATCH, str(prefix), '--wine', 'wine', '--no-ssdp', '--options', '{"grace": 1}',
                                  '--writer', f'{sys.executable} {base / "writer.py"}'],
                                 env=dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=address))
        wait(lambda: len(runs('remove')) == 1, 'the first --remove')
        assert runs('remove')[0].read_text().splitlines()[0] == f'{prefix} --wine wine --options {{"grace": 1}}'
        wait(lambda: '_http._tcp' in browsers and len(browsers) == 10, 'the browsers')
        item('ItemNew', 'Our own', flags=16)
        item('ItemNew', 'Admin')
        started = time.monotonic()
        wait(lambda: runs('write'), 'a write')
        assert time.monotonic() - started > 2.5, 'changes are collected for three seconds'
        assert resolved == ['Admin'], resolved
        line = runs('write')[0].read_text().splitlines()[1]
        assert np.service(line)['url'] == 'http://10.0.0.5:8080/admin', line
        assert json.loads(line)['txt'] == ['path=/admin', 'bad=�'], line
        item('ItemRemove', 'Admin')
        time.sleep(0.5)
        item('ItemNew', 'Admin')   # back within the grace period: no write
        time.sleep(4)
        assert len(runs('write')) == 1, runs('write')
        item('ItemRemove', 'Admin')
        wait(lambda: len(runs('write')) == 2, 'the write without it')
        assert runs('write')[1].read_text().splitlines()[1:] == []
        watch.send_signal(signal.SIGTERM)
        assert watch.wait(timeout=10) == 0
        assert len(runs('remove')) == 2, 'removed at the end'
    finally:
        if watch and watch.poll() is None:
            watch.kill()
        loop.quit()
        daemon.terminate()
        daemon.wait()
        daemon.stdout.close()
    print('network-places: Avahi into writes, settled, with the grace period; removed at the start and the end')


def main():
    if not os.access(SHORTCUTS, os.X_OK):
        sys.exit(f'{SHORTCUTS} is not built (bridge-wm/build.sh)')
    for check in (check_names, check_urls, check_mdns, check_entries, check_computers, check_options,
                  check_service):
        check()
    with tempfile.TemporaryDirectory() as directory:
        check_folder(Path(directory))
    if not os.access(WATCH, os.X_OK):
        sys.exit(f'{WATCH} is not built (bridge-wm/build.sh)')
    for check in (check_ssdp, check_description, check_more_descriptions, check_fetch):
        check()
    with tempfile.TemporaryDirectory(dir=ROOT / '.local') as directory:
        check_watch(Path(directory))
    print('network-places: PASS')


if __name__ == '__main__':
    main()
