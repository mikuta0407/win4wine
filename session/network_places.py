#!/usr/bin/env python3
"""Show what is on the local network in XP's My Network Places.

  network_places.py PREFIX --wine WINE [--options JSON] --write | --remove

.local/bridge/network-places (session/network-places.c) runs it: that program
stays for the session, follows mDNS/DNS-SD through Avahi and UPnP through SSDP,
and on a change runs this one with --write and the services on its input, one
JSON object a line:

  {"source": "mdns", "kind_of", "name", "host", "ip", "port", "txt": [...]}
  {"source": "upnp", "location", "ip", "description": {"friendlyName", ...}}

It keeps one shortcut per device and service in the user's Network Shortcuts
folder: web pages, printers, SSH, computers with shares, and computers that
announce nothing else. A web page opens in the Linux browser (XP Explorer's
iexplore.exe stand-in), SSH opens a terminal, a computer with SMB shares opens
as \\\\HOST in XP's folder window, and what cannot be opened shows XP's "not
accessible" message. The computers with shares are also listed in
C:\\xp\\network-places\\computers.txt, where the network provider
(xp-explorer/helpers/linuxnp.c) takes the workgroup's computers from.

Names and addresses come from the network and are not trusted: only private and
link-local addresses count, file names are cleaned, URLs are rebuilt from the
announced address (http and https only, percent encoded), and SSH gets that
address and never the announced name.

Only shortcuts that this program made are changed or removed; their list is kept
in C:\\xp\\network-places\\state.json. --remove takes them all out; the watch
runs it at its start and its end, so none stay behind from a crash or another
network.
"""
import argparse
import hashlib
import ipaddress
import json
import os
from pathlib import Path
import pwd
import re
import shutil
import subprocess
import sys
import unicodedata
import urllib.parse

ROOT = Path(__file__).resolve().parents[1]
STATE = 'drive_c/xp/network-places'
WINDOWS_STATE = r'C:\xp\network-places'
BROWSER = r'C:\xp\bin\iexplore.exe'
SHELL32 = r'C:\windows\system32\shell32.dll'
# XP's icons in shell32.dll.
ICONS = {'web': 13, 'computer': 15, 'printer': 16, 'router': 18, 'ssh': 24, 'media': 40}
KINDS = ('web', 'printer', 'ssh', 'computer')
SERVICE_TYPES = {
    '_http._tcp': 'web', '_https._tcp': 'web',
    '_ipp._tcp': 'printer', '_ipps._tcp': 'printer', '_printer._tcp': 'printer', '_pdl-datastream._tcp': 'printer',
    '_ssh._tcp': 'ssh', '_sftp-ssh._tcp': 'ssh',
    '_workstation._tcp': 'computer', '_smb._tcp': 'computer',
}
# A copy of linux-links.exe under the name whose shell32 is XP's
# (prefix/extras.py): only XP's makes a shortcut to \\\\HOST that opens.
WRITER = 'network-links.exe'
MAX_COMPUTERS = 200
# The shortcuts' names are our words, in the prefix's language (xp-shell.json);
# XP itself names a UPnP device by its own name, as the computers here are.
WORDS = {
    'en': {'printer': 'Printer on {name}', 'web': 'Web page on {name}', 'ssh': 'SSH on {name}',
           'port': '{ip} port {port}', 'close': 'Press Enter to close this window.'},
    'ja': {'printer': '{name} のプリンタ', 'web': '{name} の Web ページ', 'ssh': '{name} の SSH',
           'port': '{ip} ポート {port}', 'close': 'Enter キーを押すと、このウィンドウを閉じます。'},
}
language = 'en'


def word(key, **values):
    return WORDS.get(language, WORDS['en'])[key].format(**values)


# What was announced, and what to show of it. No input or output here.

def clean(text, limit=60):
    """An announced name as part of a file name, or '' when nothing is left."""
    text = unicodedata.normalize('NFC', str(text))
    # Control, format (bidirectional overrides) and unassigned characters, and
    # the line and paragraph separators.
    text = ''.join(' ' if c in '\\/:*?"<>|' or c.isspace() else c for c in text
                   if c.isspace() or unicodedata.category(c)[0] != 'C')
    text = ' '.join(text.split())[:limit].strip(' .')
    if re.fullmatch(r'(?i)(con|prn|aux|nul|com\d|lpt\d)(\..*)?', text):
        text = '_' + text
    return text


def address(text):
    """TEXT as an IPv4 address of a device on a local network (private or link-local), or None."""
    try:
        ip = ipaddress.IPv4Address(text)
    except ValueError:
        return None
    if not ip.is_private or ip.is_loopback or ip.is_unspecified or int(ip) == 0xffffffff:
        return None
    return str(ip)


def make_url(scheme, ip, port, path):
    """An http or https URL of IP: no quote, backslash or space gets through."""
    if scheme not in ('http', 'https') or not address(ip) or not 0 < port < 65536:
        return ''
    netloc = ip if port == (80 if scheme == 'http' else 443) else f'{ip}:{port}'
    path = urllib.parse.quote(path[:1024], safe="/?#[]@!$&'()*+,;=:%-._~", errors='replace')
    return f'{scheme}://{netloc}/{path.lstrip("/")}'


def rebase_url(value, ip, base=None):
    """A URL that a device gave (relative to BASE), on the address it came from."""
    try:
        parts = urllib.parse.urlsplit(urllib.parse.urljoin(base, value) if base else value)
        port = parts.port or (443 if parts.scheme == 'https' else 80)
    except ValueError:
        return ''
    path = parts.path + (f'?{parts.query}' if parts.query else '') + (f'#{parts.fragment}' if parts.fragment else '')
    return make_url(parts.scheme, ip, port, path)


def txt_record(items):
    """DNS-SD TXT strings (bytes, or text) as {lower-case key: value}; the first of a key counts."""
    record = {}
    for item in items:
        key, found, value = (item.encode() if isinstance(item, str) else bytes(item)).partition(b'=')
        if found:
            record.setdefault(key.decode('ascii', 'replace').lower(), value.decode('utf-8', 'replace'))
    return record


def mdns_service(kind_of, name, host, ip, port, txt):
    """A resolved DNS-SD service as a service dict, or None."""
    kind, ip = SERVICE_TYPES.get(kind_of), address(ip)
    if not kind or not ip:
        return None
    record = txt_record(txt)
    url = ''
    if kind == 'web':
        url = make_url('https' if kind_of == '_https._tcp' else 'http', ip, port, record.get('path', '/'))
        if not url:
            return None
    elif kind == 'printer' and record.get('adminurl'):
        url = rebase_url(record['adminurl'], ip)
    elif kind == 'ssh' and not 0 < port < 65536:
        return None
    host = host.rstrip('.')
    if host.lower().endswith('.local'):
        host = host[:-6]
    return dict(source='mdns', kind=kind, ip=ip, port=port, url=url, host=host, name=name, icon='',
                smb=kind_of == '_smb._tcp')


def upnp_service(description, location, ip):
    """A UPnP device as a service dict."""
    device = description.get('deviceType', '').split(':device:')[-1].split(':')[0]
    value = description.get('presentationURL', '')
    url = rebase_url(value, ip, location) if value else ''
    if device in ('Printer', 'PrinterBasic', 'PrinterEnhanced'):
        kind = 'printer'
    else:
        kind = 'web' if url else 'computer'
    icon = 'router' if device in ('InternetGatewayDevice', 'WLANAccessPointDevice') \
        else 'media' if device.startswith('Media') else ''
    return dict(source='upnp', kind=kind, ip=ip, port=0, url=url, host='',
                name=description.get('friendlyName', ''), icon=icon, smb=False)


def devices(services):
    """The services grouped into devices: those that share an address or a host name."""
    groups = []   # (tokens, services)
    for service in services:
        tokens = {('ip', service['ip'])}
        if service['host'] and service['host'].lower() != 'localhost':
            tokens.add(('host', service['host'].lower()))
        members = [service]
        for group in [g for g in groups if g[0] & tokens]:
            tokens |= group[0]
            members = group[1] + members
            groups.remove(group)
        groups.append((tokens, members))
    return [members for _, members in groups]


def device_name(members):
    """The UPnP name, else the host name, else the service's name, else the address."""
    for names in ((s['name'] for s in members if s['source'] == 'upnp'), (s['host'] for s in members),
                  (s['name'] for s in members), (s['ip'] for s in members)):
        usable = sorted(filter(None, map(clean, names)), key=str.casefold)
        if usable:
            return usable[0]
    return 'Unknown device'


def unreachable(name):
    """The arguments of linux-launch.exe's "not accessible" message about NAME."""
    return ['--unreachable', re.sub(r'[^A-Za-z0-9._-]+', '-', name).strip('-.').upper() or 'COMPUTER']


def shared_computer(members):
    """(name, comment) of a device that offers SMB shares, or None: the name of
    \\\\name, its host name where that can be part of one, else its address; and
    the name it gave its service where that says more."""
    offers = sorted((s for s in members if s['smb']), key=lambda s: (not s['host'], s['host'].casefold(), s['ip']))
    if not offers:
        return None
    service = offers[0]
    host = service['host']
    # One label of a host name, or several: nothing that ends a line or a path.
    if host.casefold() == 'localhost' or not re.fullmatch(r'(?=.{1,63}$)[A-Za-z0-9_]([A-Za-z0-9_.-]*[A-Za-z0-9_])?', host):
        host = service['ip']
    comment = clean(service['name'])
    return host, '' if comment.casefold() == host.casefold() else comment


def computers(services):
    """[(name, comment)] of the computers with shares, one per name."""
    found = {}
    for name, comment in sorted(filter(None, map(shared_computer, devices(services))),
                                key=lambda c: (c[0].casefold(), c)):
        found.setdefault(name.casefold(), (name, comment))
    return list(found.values())[:MAX_COMPUTERS]


def device_entries(members, terminal):
    """The shortcuts of one device: {name, kind, target, arguments, icon, description}."""
    name = device_name(members)
    launcher = WINDOWS_STATE + r'\linux-launch.exe'
    result = []

    def entry(title, kind, icon, url='', command=None, description=''):
        result.append(dict(name=title, kind=kind, icon=ICONS[icon],
                           target=BROWSER if url else launcher,
                           arguments=url or subprocess.list2cmdline(command or unreachable(name)),
                           description=description or url))

    def of(kind):
        return sorted((s for s in members if s['kind'] == kind), key=lambda s: (s['url'], s['ip'], s['port']))

    # One page for each scheme, port and path, whichever address announced it.
    pages = {}
    for service in sorted(members, key=lambda s: (s['url'], s['ip'])):
        if service['url'] and service['kind'] == 'web':
            parts = urllib.parse.urlsplit(service['url'])
            port = parts.port or (443 if parts.scheme == 'https' else 80)
            pages.setdefault((parts.scheme, port, parts.path, parts.query), service['url'])
    # The same page over https and http: the http one, without a certificate warning.
    for scheme, port, path, query in list(pages):
        if scheme == 'https' and port == 443 and ('http', 80, path, query) in pages:
            del pages[(scheme, port, path, query)]

    printers = of('printer')
    if printers:
        url = next((s['url'] for s in printers if s['url']), '')
        if not url and pages:
            url = pages[min(pages, key=lambda k: (k[1] not in (80, 443), k))]
        for key in [k for k, v in pages.items() if v == url]:
            del pages[key]
        entry(word('printer', name=name), 'printer', 'printer', url=url, description=url or printers[0]['ip'])
    # The standard ports first, so that they get the name without a port.
    for index, key in enumerate(sorted(pages, key=lambda k: (k[1] not in (80, 443), k))):
        title = word('web', name=name) + (f' ({key[1]})' if index else '')
        entry(title, 'web', 'web', url=pages[key])
    if terminal:
        ports = {}
        for service in of('ssh'):
            ports.setdefault(service['port'], service['ip'])
        for index, (port, ip) in enumerate(sorted(ports.items(), key=lambda p: (p[0] != 22, p[0]))):
            # The address, never the announced name, and after "--": a name such
            # as -oProxyCommand=... would be an option that runs a command.
            script = 'ssh "$@" || { echo; echo "' + word('close') + '"; read -r _; }'
            command = [terminal, '-T', word('ssh', name=name), '-e', 'sh', '-c', script, 'ssh', '-p', str(port), '--', ip]
            entry(word('ssh', name=name) + (f' ({port})' if index else ''), 'ssh', 'ssh', command=command,
                  description=ip if port == 22 else word('port', ip=ip, port=port))
    shared = shared_computer(members)
    if shared or not result:
        icon = next((s['icon'] for s in members if s['icon']), 'computer')
        entry(name, 'computer', icon, description=sorted(s['ip'] for s in members)[0])
    if shared:
        result[-1].update(target='\\\\' + shared[0], arguments='')
    return result


def shortcuts(services, terminal, show=KINDS, limit=30):
    """The shortcuts for the services, at most LIMIT: web pages first, bare computers last."""
    found = [e for members in devices(services) for e in device_entries(members, terminal) if e['kind'] in show]
    found.sort(key=lambda e: (KINDS.index(e['kind']), e['name'].casefold(), e['description']))
    return found[:limit]


# The shortcuts in the prefix.

class Folder:
    def __init__(self, prefix, wine, user=None):
        user = user or pwd.getpwuid(os.getuid()).pw_name
        self.prefix, self.wine = prefix, wine
        relative = f'users/{user}/AppData/Roaming/Microsoft/Windows/Network Shortcuts'
        self.links = prefix / 'drive_c' / relative
        self.windows_links = 'C:\\' + relative.replace('/', '\\')
        self.state_dir = prefix / STATE
        self.state_file = self.state_dir / 'state.json'
        self.computers_file = self.state_dir / 'computers.txt'

    def load(self):
        """{file name: hash} of the shortcuts made here."""
        try:
            links = json.loads(self.state_file.read_text())['links']
            return {n: h for n, h in links.items() if n == Path(n).name and n.endswith('.lnk')}
        except (OSError, ValueError, KeyError, AttributeError):
            return {}

    def save(self, links):
        self.state_dir.mkdir(parents=True, exist_ok=True)
        temporary = self.state_file.with_suffix('.tmp')
        temporary.write_text(json.dumps({'links': links}, ensure_ascii=False, indent=1) + '\n')
        temporary.replace(self.state_file)

    def write_computers(self, found):
        """The list of computers with shares, in one piece."""
        text = ''.join(f'{name}\t{comment}\n' for name, comment in found)
        if not found:
            self.computers_file.unlink(missing_ok=True)
            return
        self.state_dir.mkdir(parents=True, exist_ok=True)
        temporary = self.computers_file.with_suffix('.tmp')
        temporary.write_text(text, encoding='utf-8')
        temporary.replace(self.computers_file)

    def remove_all(self):
        self.write_computers([])
        old = self.load()
        for name in old:
            (self.links / name).unlink(missing_ok=True)
        if old:
            self.save({})
        return len(old)

    def install_programs(self):
        """What the shortcuts start, and what writes them (WRITER)."""
        self.state_dir.mkdir(parents=True, exist_ok=True)
        for built, name in (('linux-launch.exe', 'linux-launch.exe'), ('linux-links.exe', WRITER)):
            source = ROOT / '.local/bridge' / built
            target = self.state_dir / name
            if not target.is_file() or target.read_bytes() != source.read_bytes():
                temporary = target.with_suffix('.tmp')
                shutil.copyfile(source, temporary)
                temporary.replace(target)

    def named(self, entries, old):
        """{file name: entry}, without two of a name or one of the user's own."""
        ours = {n.casefold() for n in old}
        try:
            used = {p.name.casefold() for p in self.links.iterdir()} - ours
        except FileNotFoundError:
            used = set()
        result = {}
        for item in entries:
            name, number = f'{item["name"]}.lnk', 2
            while name.casefold() in used:
                name, number = f'{item["name"]} ({number}).lnk', number + 1
            used.add(name.casefold())
            result[name] = item
        return result

    def line(self, name, item):
        description = ''.join(c for c in item['description'] if unicodedata.category(c)[0] not in 'CZ' or c == ' ')
        return '\t'.join((f'{self.windows_links}\\{name}', item['target'], item['arguments'], '',
                          f'{SHELL32}|{item["icon"]}', description[:250]))

    def sync(self, entries):
        """Bring the shortcuts up to date; returns (written, removed)."""
        old = self.load()
        new = self.named(entries, old)
        lines = {name: self.line(name, item) for name, item in new.items()}
        hashes = {name: hashlib.sha256(line.encode()).hexdigest() for name, line in lines.items()}
        gone = old.keys() - new.keys()
        for name in gone:
            (self.links / name).unlink(missing_ok=True)
        write = [n for n in new if old.get(n) != hashes[n] or not (self.links / n).is_file()]
        # Listed before they are written, so that an interrupted write leaves none unlisted.
        self.save({name: hashes[name] if name not in write else '' for name in new})
        if not write:
            return 0, len(gone)
        self.install_programs()
        env = dict(os.environ, WINEPREFIX=str(self.prefix))
        # Saving a link would otherwise ask winemenubuilder to make a Linux menu entry.
        overrides = env.get('WINEDLLOVERRIDES', '')
        env['WINEDLLOVERRIDES'] = (overrides + ';' if overrides else '') + 'winemenubuilder.exe=d'
        env.pop('WINEARCH', None)
        result = subprocess.run([self.wine, str(self.state_dir / WRITER)], env=env,
                                input=''.join(lines[n] + '\n' for n in write), capture_output=True, text=True,
                                encoding='utf-8', errors='replace', timeout=120)
        done = {line[3:] for line in result.stdout.split('\n') if line.startswith('ok ')}
        done = {n for n in write if f'{self.windows_links}\\{n}' in done}
        if len(done) != len(write):
            print('network-places: linux-links.exe wrote', len(done), 'of', len(write), result.returncode,
                  result.stdout[-1000:], result.stderr[-1000:], file=sys.stderr, flush=True)
        self.save({name: hashes[name] if name not in write or name in done else '' for name in new})
        return len(done), len(gone)


# What network-places.c passes on.

def service(line):
    """A service dict of one line of network-places.c's, or None."""
    try:
        given = json.loads(line)
        if given.get('source') == 'mdns':
            return mdns_service(given['kind_of'], given['name'], given['host'], given['ip'], int(given['port']),
                                list(given['txt']))
        if given.get('source') == 'upnp':
            description = {k: v for k, v in given['description'].items() if isinstance(v, str)}
            return upnp_service(description, given['location'], given['ip']) if address(given['ip']) else None
    except (ValueError, KeyError, TypeError, AttributeError):
        pass
    return None


def options(text):
    """session.json's "network_places" object: show, limit and grace."""
    given = json.loads(text) if text else {}
    if not isinstance(given, dict) or set(given) - {'show', 'limit', 'grace'}:
        raise SystemExit('network_places takes only "show", "limit" and "grace"')
    show, limit, grace = given.get('show', list(KINDS)), given.get('limit', 30), given.get('grace', 60)
    if not isinstance(show, list) or any(kind not in KINDS for kind in show):
        raise SystemExit(f'network_places "show" is a list of {", ".join(KINDS)}')
    if not isinstance(limit, int) or limit < 0 or not isinstance(grace, (int, float)) or grace < 0:
        raise SystemExit('network_places "limit" and "grace" are numbers, 0 or more')
    return tuple(show), limit, grace


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('prefix', type=Path, help='the dedicated XP prefix')
    parser.add_argument('--wine', default=os.environ.get('WINE', 'wine'))
    parser.add_argument('--options', help='JSON: "show" (kinds), "limit" (shortcuts), "grace" (seconds)')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--write', action='store_true', help='make the shortcuts of the services on stdin')
    mode.add_argument('--remove', action='store_true', help='remove the shortcuts made here')
    args = parser.parse_args()
    prefix = args.prefix.resolve(strict=True)
    if not (prefix / 'xp-shell.json').is_file():
        raise SystemExit('Expected a dedicated XP prefix')
    global language
    try:
        language = json.loads((prefix / 'xp-shell.json').read_text()).get('language', 'en')
    except (OSError, ValueError, AttributeError):
        pass
    show, limit, _ = options(args.options)  # the grace period is the watch's
    folder = Folder(prefix, args.wine)
    if args.remove:
        removed = folder.remove_all()
        if removed:
            print(f'network-places: {removed} removed', flush=True)
        return
    terminal = None
    if shutil.which('ssh'):
        terminal = next((t for t in ('x-terminal-emulator', 'xterm') if shutil.which(t)), None)
    found = list(filter(None, map(service, sys.stdin)))
    folder.write_computers(computers(found))
    written, removed = folder.sync(shortcuts(found, terminal, show, limit))
    if written or removed:
        print(f'network-places: {written} written, {removed} removed', flush=True)


if __name__ == '__main__':
    main()
