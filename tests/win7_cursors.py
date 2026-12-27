#!/usr/bin/env python3
"""tests/win7_cursors.py ASSETS: a Windows 7 extraction (`w4w extract-win7`) has
the mouse pointer schemes the Mouse dialog lists: registry-cursors.reg gives
Windows 7's 12 schemes under HKLM's Control Panel\\Cursors\\Schemes, and every
file they name is in cursors/ (`w4w win7` puts them in C:\\windows\\Cursors,
where Wine patch user32-win7-pointer-scheme loads the chosen scheme's)."""
from pathlib import Path
import re
import sys

assets = Path(sys.argv[1]).resolve(strict=True)
text = (assets / 'registry-cursors.reg').read_text(encoding='utf-16')
assert text.startswith('Windows Registry Editor Version 5.00'), 'not a .reg file'
SCHEMES = r'[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Control Panel\Cursors\Schemes]'
schemes, key = {}, None
for line in text.splitlines():
    if line.startswith('['):
        key = line
    elif key == SCHEMES and line.startswith('"'):
        name, value = line[1:].split('"=', 1)
        assert value.startswith('hex(2):'), (name, value[:20])  # REG_EXPAND_SZ, UTF-16LE
        data = bytes(int(b, 16) for b in re.findall(r'[0-9a-fA-F]{2}', value[7:]))
        schemes[name] = data.decode('utf-16-le').rstrip('\0')
assert len(schemes) == 12, sorted(schemes)
for name in ('Windows Aero', 'Windows Black', 'Windows Inverted', 'Magnified'):
    assert name in schemes, name
for name, value in schemes.items():
    # The files, then (most schemes) the name's string: ",@%systemroot%\system32\main.cpl,-1011"
    files = value.split(',@')[0]
    for path in filter(None, files.split(',')):
        assert path.lower().startswith('%systemroot%\\cursors\\'), (name, path)
        assert (assets / 'cursors' / path[len('%SystemRoot%\\cursors\\'):]).is_file(), (name, path)
print(f'ok: {len(schemes)} pointer schemes and their cursors')
