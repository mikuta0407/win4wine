"""Read the selected registry defaults from the user's Win2k setup media."""
from pathlib import Path
import re
import tempfile


NT_ROOT = r'SOFTWARE\Microsoft\Windows NT\CurrentVersion'
# Display Properties' colour schemes and the current one: Control Panel\Appearance.
USER_ROOTS = ('AppEvents', r'Control Panel\PowerCfg', r'Control Panel\Cursors', r'Control Panel\Appearance')
# The Mouse dialog's pointer schemes (OPTIONAL.INF, the Accessibility component).
CURSOR_SCHEMES = (r'Software\Microsoft\Windows\CurrentVersion\Control Panel\Cursors\Schemes',)
MACHINE_ROOTS = (
    NT_ROOT + r'\Time Zones', NT_ROOT + r'\Fonts', NT_ROOT + r'\FontSubstitutes',
    NT_ROOT + r'\FontLink', NT_ROOT + r'\IniFileMapping\control.ini',
    # Display Properties' screen saver (system.ini [boot] SCRNSAVE.EXE) is the
    # user's Control Panel\Desktop value, which the session reads.
    NT_ROOT + r'\IniFileMapping\system.ini\boot', r'SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\PowerCfg',
)
SYSTEM_ROOTS = (r'SYSTEM\CurrentControlSet\Control\Keyboard Layouts',)
# An empty flags field is REG_SZ (0), as OPTIONAL.INF's pointer schemes have it.
ROW = re.compile(r'^(HKCU|HKLM)\s*,\s*"([^"]+)"\s*,\s*("(?:[^"]|"")*"|[^,;]*)\s*,\s*(0x[\da-f]+|0|)(.*)$',
                 re.IGNORECASE)


KEY_ROW = re.compile(r'^(HKCU|HKLM)\s*,\s*"([^"]+)"\s*$', re.IGNORECASE)


def matches(key, roots):
    key = key.casefold()
    return any(key == root.casefold() or key.startswith(root.casefold() + '\\') for root in roots)


def build_inf(source, user, language, machine_roots=MACHINE_ROOTS):
    """Keep exact strings and data in a temporary local INF. Wine parses AddReg."""
    raw = source.read_bytes()
    encoding = 'utf-16' if raw.startswith((b'\xff\xfe', b'\xfe\xff')) else ('cp932' if language == 'ja' else 'cp1252')
    contents = re.sub(r'\\[ \t]*\r?\n[ \t]*', '', raw.decode(encoding))
    entries, strings = [], []
    in_strings = False
    for line in contents.splitlines():
        line = line.strip()
        if line.startswith('['):
            in_strings = line.casefold().startswith(('[strings]', '[strings.'))
            if in_strings:
                strings.append(line)
            continue
        if in_strings:
            strings.append(line)
            continue
        key_only = KEY_ROW.fullmatch(line)
        if key_only and user and key_only.group(1).upper() == 'HKCU' and matches(key_only.group(2), USER_ROOTS):
            # A key without values (hivedef.inf's Control Panel\Cursors,
            # which a genuine install has and the Mouse dialog writes into).
            entries.append(f'HKCU,"{key_only.group(2)}"')
            continue
        entry = ROW.fullmatch(line)
        if not entry:
            continue
        hive, key, name, flag, data = entry.groups()
        hive = hive.upper()
        if user and hive == 'HKCU' and matches(key, USER_ROOTS):
            flags = int(flag or '0', 0)
            if flags & 4:  # The port only installs defaults.
                continue
            entries.append(f'HKCU,"{key}",{name},{flags | 2:#010x}{data}')
            if matches(key, ('AppEvents',)):
                entries.append(f'HKU,".Default\\{key}",{name},{flags | 2:#010x}{data}')
        elif not user and hive == 'HKLM' and matches(key, machine_roots):
            flags = int(flag or '0', 0)
            if flags & 4:
                continue
            if matches(key, (NT_ROOT + r'\Time Zones',)):
                flags &= ~2   # Replace Wine's default display records for the Win2k applet.
            else:
                flags |= 2   # Preserve existing user or Wine values.
            for view in (0x1000, 0x4000):
                entries.append(f'HKLM,"{key}",{name},{(flags & ~0x5000) | view:#010x}{data}')
    if not entries:
        raise ValueError(f'No setup defaults in {source.name}')
    return '\r\n'.join([
        '[Version]', 'Signature="$Windows NT$"', '', '[Win4WineDefaults]', 'AddReg=Defaults',
        '', '[Defaults]', *entries, '', *strings, '',
    ])


def install(prefix, assets):
    """Install defaults into this prefix using only locally extracted INFs."""
    player = Path(__file__).resolve().parents[1] / '.local/bridge/win2k-defaults.exe'
    directory = Path(assets) / 'setup'
    for filename, user, roots in (
        ('hivedef.inf', True, ()), ('hivesft.inf', False, MACHINE_ROOTS),
        ('hivesys.inf', False, SYSTEM_ROOTS), ('optional.inf', False, CURSOR_SCHEMES),
    ):
        source = directory / filename
        if not source.is_file():
            continue
        with tempfile.NamedTemporaryFile(dir=prefix.path, suffix='.inf') as staged:
            staged.write(build_inf(source, user, prefix.lang, roots).encode('utf-16'))
            staged.flush()
            prefix.run(str(player), 'Z:' + staged.name.replace('/', '\\'))
