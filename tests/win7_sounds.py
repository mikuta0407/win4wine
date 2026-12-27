#!/usr/bin/env python3
"""tests/win7_sounds.py ASSETS: a Windows 7 extraction (`w4w extract-win7`) has
the sounds the session and MessageBeep play: registry-sounds.reg gives each
event a current sound under HKEY_CURRENT_USER\\AppEvents, and the files are
in media/ (`w4w win7` puts them in C:\\windows\\Media)."""
from pathlib import Path
import re
import sys

assets = Path(sys.argv[1]).resolve(strict=True)
text = (assets / 'registry-sounds.reg').read_text(encoding='utf-16')
assert text.startswith('Windows Registry Editor Version 5.00'), 'not a .reg file'
current = {}
key = None
for line in text.splitlines():
    if line.startswith('['):
        key = line.strip('[]')
    elif key and line.startswith('@=') and key.endswith('\\.Current'):
        current[key] = line[2:]


def sound(event):
    """The current sound file of EVENT in the default scheme ('' when none)."""
    value = current.get(rf'HKEY_CURRENT_USER\AppEvents\Schemes\Apps\.Default\{event}\.Current', '')
    if value.startswith('hex(2):'):  # REG_EXPAND_SZ, UTF-16LE
        data = bytes(int(b, 16) for b in re.findall(r'[0-9a-fA-F]{2}', value[7:]))
        return data.decode('utf-16-le').rstrip('\0')
    return value.strip('"')


# The session's events (session/supervisor.c) and MessageBeep's (Wine patch message-beep-sound-scheme)
for event in ('WindowsLogon', 'WindowsLogoff', 'SystemExit', '.Default',
              'SystemHand', 'SystemExclamation', 'SystemAsterisk'):
    path = sound(event)
    assert path.lower().startswith('%systemroot%\\media\\'), (event, path)
    name = path[len('%SystemRoot%\\media\\'):]
    assert (assets / 'media' / name).is_file(), (event, name)
assert sound('SystemQuestion') == '', 'Windows 7 has no Question sound'
assert any(line == r'[HKEY_CURRENT_USER\Control Panel\Sound]' for line in text.splitlines())
assert len(list((assets / 'media').rglob('*.wav'))) > 50
print('ok: the Windows 7 sound scheme and its sounds')
