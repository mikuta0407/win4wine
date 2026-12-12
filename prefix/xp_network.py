#!/usr/bin/env python3
"""XP's network components, installed from the user's XP INFs.

XP's Network Connections (netshell.dll) shows a connection's Properties with
XP's INetCfg (netcfgx.dll): the adapter, the items the connection uses and
their own properties, Internet Protocol (TCP/IP)'s among them. INetCfg reads
the components from the registry, where XP's setup installs them from their
INFs: each one's key under Control\\Network\\{its class} is named by its
instance GUID and holds the INF's description of it, its characteristics and
what its install section's AddReg writes relative to the key (HKR): Ndi, with
its notify object, service and binding interfaces. INetCfg builds the
bindings (Control\\Network's Config) itself when there are none.

This writes XP's default components so, from nettcpip.inf, netmscli.inf,
netserv.inf and netpschd.inf (extract/extract.py's tray group), in the INFs'
language, and the NetBIOS over TCP/IP service's key (NetBT), whose settings
TCP/IP's properties write when they are applied. The instance GUIDs are
fixed, so that writing them again changes nothing. Wine patches 0269 and
0270 give the Linux interfaces' adapters the driver values INetCfg wants.
prefix/extras.py imports it.

  xp_network.py TRAY      print the registry file
"""
import argparse
from pathlib import Path
import re
import sys
import uuid

NETWORK = r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\Network'
CLIENT = '{4D36E973-E325-11CE-BFC1-08002BE10318}'
SERVICE = '{4D36E974-E325-11CE-BFC1-08002BE10318}'
PROTOCOL = '{4D36E975-E325-11CE-BFC1-08002BE10318}'
# XP's components after its setup, as a connection's Properties lists them
# (Client for Microsoft Networks, File and Printer Sharing, QoS Packet
# Scheduler, Internet Protocol (TCP/IP)), with the NetBIOS over TCP/IP ones
# the client and the server bind to: (class, INF, component ID).
COMPONENTS = ((PROTOCOL, 'nettcpip.inf', 'ms_tcpip'),
              (PROTOCOL, 'nettcpip.inf', 'ms_netbt'),
              (PROTOCOL, 'nettcpip.inf', 'ms_netbt_smb'),
              (CLIENT, 'netmscli.inf', 'ms_msclient'),
              (SERVICE, 'netserv.inf', 'ms_server'),
              (SERVICE, 'netpschd.inf', 'ms_psched'))
# Windows 2000's components after its setup: the same, but no QoS Packet
# Scheduler (Windows 2000 Professional does not install it), from Windows
# 2000's INFs (prefix/win2k.py).
WIN2K_COMPONENTS = tuple(c for c in COMPONENTS if c[2] != 'ms_psched')
SERVICES_KEY = r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services'
# The services of the components whose keys the components' settings write
# to and Wine has none of: NetBIOS over TCP/IP's (NetBT), its interfaces'
# settings. XP's TCP/IP settings ask for a restart when they can't open it.
SERVICES = ('netbt',)
NAMESPACE = uuid.UUID('9b4a4c55-5f43-4a43-9f1d-6c1e1c2b5a10')
# AddReg's flags: the value's type
FLG_BINARY, FLG_NOCLOBBER, FLG_MULTI_SZ, FLG_EXPAND_SZ, FLG_DWORD = 0x1, 0x2, 0x10000, 0x20000, 0x10001


def instance(component):
    """The component's instance GUID: the same in every prefix."""
    return '{' + str(uuid.uuid5(NAMESPACE, component)).upper() + '}'


def read_inf(path):
    data = path.read_bytes()
    if data[:2] in (b'\xff\xfe', b'\xfe\xff'):
        return data.decode('utf-16')
    if data[:3] == b'\xef\xbb\xbf':
        return data[3:].decode('utf-8')
    return data.decode('cp932', 'replace')


def fields(text):
    """The comma-separated fields of a line, quotes and comments taken out."""
    out, field, quoted, i = [], '', False, 0
    while i < len(text):
        c = text[i]
        if c == '"':
            if quoted and text[i + 1:i + 2] == '"':
                field += '"'
                i += 1
            else:
                quoted = not quoted
        elif c == ';' and not quoted:
            break
        elif c == ',' and not quoted:
            out.append(field.strip())
            field = ''
        else:
            field += c
        i += 1
    out.append(field.strip())
    return out


class Inf:
    def __init__(self, text):
        self.sections = {}
        section = None
        lines = text.splitlines()
        joined = []
        for raw in lines:
            if joined and joined[-1].rstrip().endswith('\\'):
                joined[-1] = joined[-1].rstrip()[:-1] + raw.strip()
            else:
                joined.append(raw)
        for raw in joined:
            line = raw.strip()
            if not line or line.startswith(';'):
                continue
            if line.startswith('['):
                section = line[1:].split(']')[0].strip().lower()
                self.sections.setdefault(section, [])
            elif section is not None:
                self.sections[section].append(line)
        self.strings = {}
        for name in ('strings',) + tuple(s for s in self.sections if s.startswith('strings.')):
            for line in self.sections.get(name, ()):
                if '=' in line:
                    key, value = line.split('=', 1)
                    self.strings[key.strip().lower()] = fields(value)[0]

    def expand(self, text):
        return re.sub(r'%([^%]*)%', lambda m: self.strings.get(m.group(1).lower(), m.group(0)) if m.group(1) else '%',
                      text)

    def entries(self, section):
        """KEY = VALUE lines of SECTION: (key, fields)."""
        for line in self.sections.get(section.lower(), ()):
            if '=' in line.split(';')[0]:
                key, value = line.split('=', 1)
                yield key.strip(), [self.expand(f) for f in fields(value)]

    def lines(self, section):
        for line in self.sections.get(section.lower(), ()):
            yield [self.expand(f) for f in fields(line)]

    def model(self, component):
        """(description, install section) of COMPONENT in the INF's models."""
        for _, values in self.entries('manufacturer'):
            models = values[0]
            for name in [models] + [f'{models}.{d}' for d in values[1:] if d]:
                for key, model in self.entries(name):
                    if len(model) > 1 and model[1].lower() == component:
                        return key and self.expand(key), model[0]
        return None, None

    def value(self, section, name):
        for key, values in self.entries(section):
            if key.lower() == name.lower():
                return values
        return []


def reg_string(text):
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"') + '"'


def reg_hex(kind, data):
    return f'hex({kind:x}):' + ','.join(f'{b:02x}' for b in data)


def reg_value(flags, data):
    """A .reg value for AddReg's FLAGS and DATA fields, or None."""
    kind = flags & ~FLG_NOCLOBBER
    if kind == FLG_DWORD:
        number = int(data[0], 0) if data and data[0] else 0
        return f'dword:{number & 0xffffffff:08x}'
    if kind == FLG_MULTI_SZ:
        return reg_hex(7, ''.join(s + '\0' for s in data if s).encode('utf-16-le') + b'\0\0')
    if kind == FLG_EXPAND_SZ:
        return reg_hex(2, ((data[0] if data else '') + '\0').encode('utf-16-le'))
    if kind & FLG_BINARY and not kind & 0xffff0000:
        return 'hex:' + ','.join(f'{int(b, 16):02x}' for b in data if b)
    if kind == 0:
        return reg_string(data[0] if data else '')
    return None


def add_reg(inf, section, root, keys):
    """What SECTION's AddReg writes relative to ROOT (HKR), into KEYS."""
    for name in inf.value(section, 'AddReg'):
        for line in inf.lines(name):
            if len(line) < 3 or line[0].upper() != 'HKR':
                continue
            subkey, value_name = line[1], line[2]
            flags = int(line[3], 0) if len(line) > 3 and line[3] else 0
            value = reg_value(flags, line[4:])
            key = root + ('\\' + subkey if subkey else '')
            keys.setdefault(key, {})
            if value is not None:
                keys[key]['@' if not value_name else reg_string(value_name)] = value


def component_keys(inf, klass, component):
    """{key: {name: .reg value}} of one component, or {} when the INF lacks it."""
    description, install = inf.model(component)
    if not install:
        return {}
    root = f'{NETWORK}\\{klass}\\{instance(component)}'
    keys = {root: {'"ComponentId"': reg_string(component),
                   '"Description"': reg_string(description or component),
                   '"InfSection"': reg_string(install)}}
    characteristics = inf.value(install, 'Characteristics')
    if characteristics:
        keys[root]['"Characteristics"'] = f'dword:{int(characteristics[0], 0):08x}'
    add_reg(inf, install, root, keys)
    return keys


def service_keys(inf, component):
    """{key: {name: .reg value}} of the SERVICES the component's install adds.

    The INF's service, but demand-started and without its driver: there is
    none to load, only its settings to keep."""
    keys = {}
    install = inf.model(component)[1]
    if not install:
        return keys
    for key, values in inf.entries(install + '.Services'):
        if key.lower() != 'addservice' or len(values) < 3 or values[0].lower() not in SERVICES:
            continue
        name, section = values[0], values[2]
        root = f'{SERVICES_KEY}\\{name}'
        keys[root] = {'"Start"': 'dword:00000003'}
        for field, value_name in (('DisplayName', 'DisplayName'), ('Description', 'Description'),
                                  ('LoadOrderGroup', 'Group')):
            text = inf.value(section, field)
            if text and text[0]:
                keys[root][f'"{value_name}"'] = reg_string(text[0])
        for field, value_name in (('ServiceType', 'Type'), ('ErrorControl', 'ErrorControl')):
            number = inf.value(section, field)
            if number and number[0]:
                keys[root][f'"{value_name}"'] = f'dword:{int(number[0], 0):08x}'
        add_reg(inf, section, root, keys)
    return keys


def registry(tray, components=COMPONENTS):
    """The .reg text of XP's components (or COMPONENTS') from the INFs in
    TRAY, or None."""
    keys = {}
    for klass, name, component in components:
        path = Path(tray) / name
        if not path.is_file():
            return None
        inf = Inf(read_inf(path))
        found = component_keys(inf, klass, component)
        if not found:
            return None
        root = f'{NETWORK}\\{klass}\\{instance(component)}'
        found[root]['"InfPath"'] = reg_string(name)
        keys.update(found)
        keys.update(service_keys(inf, component))
    out = ['Windows Registry Editor Version 5.00', '']
    for key, values in keys.items():
        out.append(f'[{key}]')
        out += [f'{name}={value}' for name, value in values.items()]
        out.append('')
    return '\r\n'.join(out) + '\r\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('tray', type=Path)
    text = registry(parser.parse_args().tray)
    if text is None:
        sys.exit('The INFs lack a component')
    sys.stdout.write(text)
