#!/usr/bin/env python3
"""XP's accessories and games, installed from XP's own INFs.

XP's setup installs them as optional components: ACCESSOR.INF (Calculator,
Character Map, Paint, the New menu's templates, wallpapers, pointer schemes), GAMES.INF,
PINBALL.INF, MULTIMED.INF, WORDPAD.INF and COMMUNIC.INF. Each component names
the files it copies (CopyFiles, to the folders of [DestinationDirs]), its
registry (AddReg) and its Start menu items (ProfileItems). SYSSETUP.INF lists
Notepad, Command Prompt and the accessibility programs in a format of its own.

extract/extract.py takes the INFs and the files they name from the user's CD
into assets/accessories (source_files); prefix/extras.py installs them
(install). The names of files, folders and items are the INF's [Strings], so
the media's language gives them.

  xp_components.py ASSETS      list what install() would do, without a prefix
"""
import os
from pathlib import Path
import re
import sys

# INF: the components installed from it.
COMPONENTS = {
    # MousePoint: the Mouse dialog's pointer schemes and their cursors (C:\windows\Cursors)
    'accessor.inf': ('Calc', 'CharMap', 'Paint', 'Templates', 'Deskpaper', 'MousePoint'),
    'games.inf': ('Games', 'Freecell', 'Hearts', 'Minesweeper', 'Solitaire', 'Spider'),
    'pinball.inf': ('Pinball',),
    'multimed.inf': ('MPlay', 'Rec', 'Vol'),
    'wordpad.inf': ('MSWordPad',),
    'communic.inf': ('Hypertrm',),
}
# SYSSETUP.INF's Start menu sections and the programs taken from each.
SYSSETUP = 'syssetup.inf'
# eudcedit.exe (Private Character Editor) is in Accessories on Japanese XP;
# English XP's SYSSETUP.INF takes it out of the Start menu again.
SYSSETUP_ITEMS = {'Accessories': ('cmd.exe', 'notepad.exe', 'eudcedit.exe'), 'Accessibility': ('magnify.exe', 'osk.exe')}
# Files that XP's setup copies as part of the system, which these programs
# need: {name: directory IDs}. Notepad is in both the Windows folder and system32.
SYSTEM_FILES = {'notepad.exe': ('10', '11'), 'magnify.exe': ('11',), 'osk.exe': ('11',),
                # Private Character Editor (every XP has it)
                'eudcedit.exe': ('11',),
                # On-Screen Keyboard's switch input library and its helper
                'msswch.dll': ('11',), 'msswchx.exe': ('11',),
                # Magnifier's hook
                'mag_hook.dll': ('11',),
                # Paint's MFC; Solitaire's, FreeCell's and Hearts' cards
                'mfc42u.dll': ('11',), 'cards.dll': ('11',),
                # New: Compressed (zipped) Folder and Briefcase
                'zipfldr.dll': ('11',), 'syncui.dll': ('11',), 'syncapp.exe': ('11',),
                # New: Shortcut, XP's Create Shortcut wizard (NewLinkHere), which
                # Wine's appwiz.cpl lacks; under its own name, beside Wine's.
                'appwiz.cpl': ('xp',)}
# Files installed under another name than their own.
TARGET_NAMES = {'appwiz.cpl': 'xpappwiz.cpl'}
# HIVECLS.INF's command for New, Shortcut, with XP's wizard by its path.
SHORTCUT_COMMAND = r'RunDLL32 C:\xp\native\xpappwiz.cpl,NewLinkHere %1'
# Files of these components that Wine has as well: XP's run in their place.
NATIVE = ('notepad.exe', 'wordpad.exe', 'write.exe', 'cards')
# Classes that HIVECLS.INF registers whole for these: the Briefcase (its
# folder is syncui.dll's), Sound Recorder's Wave Sound and Media Player 5.1's
# media clips. Media Player checks its own (their protocol keys) at every
# start, and without them asks whether to repair "settings changed by another
# program".
CLASSES = ('Briefcase', r'CLSID\{85BBD920-42A0-1069-A2E4-08002B30309D}', 'SoundRec',
           'MPlayer', 'AVIFile', 'MIDFile', r'CLSID\{00022601-0000-0000-C000-000000000046}',
           r'CLSID\{00022602-0000-0000-C000-000000000046}', r'CLSID\{00022603-0000-0000-C000-000000000046}')
# What XP's setup registers (SYSSETUP.INF's RegisterDlls) for the New menu.
REGISTER = ('zipfldr.dll',)
# MIDI: XP's General MIDI sound set, DirectMusic's
# default collection, and our synth driver on DirectMusic, which winmm loads
# from Drivers32 (Wine patch 0266) and the MIDI Mapper uses by its name.
GM = 'midi/gm.dls'
GM_PATH = r'C:\windows\system32\drivers\gm.dls'
SYNTH_DRIVER = r'C:\xp\bin\swsynth.dll'
SYNTH_NAME = 'GS Wavetable SW Synth'
PROGRAMS = r'C:\ProgramData\Microsoft\Windows\Start Menu\Programs'
FLAG_DELETE, FLAG_GROUP = 0x2, 0x4


def strip(line):
    """LINE without its comment (a ; outside quotes)."""
    quoted = False
    for i, c in enumerate(line):
        if c == '"':
            quoted = not quoted
        elif c == ';' and not quoted:
            return line[:i]
    return line


def fields(value):
    """The comma-separated fields of an INF value, unquoted ("" is a quote)."""
    out, current, quoted, i = [], '', False, 0
    while i < len(value):
        c = value[i]
        if c == '"':
            if quoted and value[i + 1:i + 2] == '"':
                current += '"'
                i += 1
            else:
                quoted = not quoted
        elif c == ',' and not quoted:
            out.append(current.strip())
            current = ''
        else:
            current += c
        i += 1
    out.append(current.strip())
    return out


class Inf:
    """An INF's sections ({name in lower case: [lines]}) and [Strings]."""

    def __init__(self, text):
        self.text = text
        self.sections, section, pending = {}, None, ''
        for raw in text.splitlines():
            line = strip(raw).strip()
            if line.endswith('\\'):
                pending += line[:-1]
                continue
            line, pending = pending + line, ''
            if line.startswith('['):
                section = self.sections.setdefault(line[1:line.index(']')].strip().lower(), [])
            elif line and section is not None:
                section.append(line)
        self.strings = {}
        for line in self.sections.get('strings', []):
            if '=' in line:
                key, value = line.split('=', 1)
                self.strings[key.strip().lower()] = fields(value)[0]

    def expand(self, value):
        return re.sub(r'%([^%]+)%', lambda m: self.strings.get(m[1].lower(), m[0]), value)

    def entries(self, section):
        """[(key, value)] of SECTION's KEY = VALUE lines."""
        out = []
        for line in self.sections.get(section.lower(), []):
            if '=' in line:
                key, value = line.split('=', 1)
                out.append((key.strip(), value.strip()))
        return out

    def directive(self, section, name):
        """The section names that SECTION's NAME = a, b lines list."""
        return [part.strip() for key, value in self.entries(section) if key.lower() == name.lower()
                for part in value.split(',') if part.strip()]

    def copies(self, component):
        """[(directory ID, subfolder, target name, source name)] of COMPONENT's CopyFiles."""
        dirs = {key.lower(): fields(value) for key, value in self.entries('DestinationDirs')}
        out = []
        for name in self.directive(component, 'CopyFiles'):
            destination = dirs.get(name.lower()) or dirs.get('defaultdestdir') or ['11']
            directory, subfolder = destination[0], self.expand(destination[1]) if len(destination) > 1 else ''
            for line in self.sections.get(name.lower(), []):
                parts = fields(line)
                target = self.expand(parts[0])
                source = self.expand(parts[1]) if len(parts) > 1 and parts[1] else target
                out.append((directory, subfolder, target, source.lower()))
        return out

    def profile_items(self, component):
        """The Start menu items COMPONENT adds: [{name, folder, directory ID,
        subfolder, file, working (ID, subfolder), tip}]; a folder alone has
        no file. Items that XP's setup deletes are left out."""
        out = []
        for section in self.directive(component, 'ProfileItems'):
            values = {key.lower(): fields(self.expand(value)) for key, value in self.entries(section)}
            name = values.get('name', [''])
            flags = int(name[1], 0) if len(name) > 1 and name[1] else 0
            if flags & FLAG_DELETE or not name[0]:
                continue
            if flags & FLAG_GROUP:
                out.append({'name': name[0], 'folder': name[0], 'file': ''})
                continue
            command = values.get('cmdline', ['', '', ''])
            command += [''] * (3 - len(command))
            working = values.get('workingdir', [''])
            out.append({'name': name[0], 'folder': values.get('subdir', [''])[0], 'directory': command[0],
                        'subfolder': command[1], 'file': command[2],
                        'working': (working[0], working[1] if len(working) > 1 else ''),
                        'tip': values.get('infotip', [''])[0]})
        return out


def read(path):
    data = Path(path).read_bytes()
    return Inf(data.decode('utf-16') if data[:2] in (b'\xff\xfe', b'\xfe\xff') else data.decode('latin-1'))


def syssetup_items(inf):
    """SYSSETUP_ITEMS as profile items: its lines are NAME = FILE, COMMAND,
    ICON, INDEX, TIP, ..., and [StartMenuGroups] names the folder of each section."""
    groups = {key.lower(): inf.expand(fields(value)[0]) for key, value in inf.entries('StartMenuGroups')}
    out = []
    for section, files in SYSSETUP_ITEMS.items():
        for key, value in inf.entries(section):
            parts = fields(value) + [''] * 5
            if parts[0].lower() in files:
                out.append({'name': inf.expand(key), 'folder': groups.get(section.lower(), section),
                            'directory': '11', 'subfolder': '', 'file': parts[1], 'working': ('', ''),
                            'tip': inf.expand(parts[4])})
    return out


def source_files(infs):
    """The files to take from the CD for INFS ({INF name: Inf}): the
    components' CopyFiles and SYSTEM_FILES, by their names on the CD."""
    names = set(SYSTEM_FILES)
    for name, components in COMPONENTS.items():
        if name in infs:
            for component in components:
                names.update(source for *_, source in infs[name].copies(component))
    return sorted(names)


def folders(prefix, user):
    """{directory ID: ([folders of the prefix], Windows path)}; 'xp' is ours. System files
    go to syswow64, where XP's 32-bit programs look for them; programs also to
    system32, so that 64-bit Wine programs start them too. Program Files is
    both of Wine's, as for Windows Media Player."""
    c = prefix / 'drive_c'
    return {'xp': ([c / 'xp/native'], r'C:\xp\native'),
            '10': ([c / 'windows'], r'C:\windows'),
            '11': ([c / 'windows/syswow64'], r'C:\windows\system32'),
            '18': ([c / 'windows/help'], r'C:\windows\help'),
            '53': ([c / 'users' / user], rf'C:\users\{user}'),
            '16422': ([c / 'Program Files', c / 'Program Files (x86)'], r'C:\Program Files')}


def templates(prefix, user):
    """The user's Templates folder in the prefix: Wine's profile keeps it under
    AppData, where XP's shell looks for the New menu's template files
    (Shell Folders), not in the profile as XP's ACCESSOR.INF has it."""
    try:
        text = (prefix / 'user.reg').read_text(encoding='utf-8', errors='replace')
    except OSError:
        text = ''
    match = re.search(r'^"Templates"="([A-Za-z]):((?:[^"\\]|\\.)*)"$', text, re.M)
    if not match:
        return prefix / 'drive_c/users' / user / 'Templates'
    return prefix / f'dosdevices/{match[1].lower()}:' / match[2].replace('\\\\', '/').lstrip('/')


def plan(assets, prefix, user):
    """What install() does: [(source path, [target paths])], {INF name: Inf},
    [profile items with their Windows paths]."""
    source = assets / 'accessories'
    dirs = folders(prefix, user)
    user_templates = templates(prefix, user)
    infs = {name: read(source / name) for name in [*COMPONENTS, SYSSETUP] if (source / name).is_file()}
    copies = []

    def add(name, directory, subfolder, target):
        path = source / name
        if not path.is_file() or directory not in dirs:
            return
        targets = [folder / subfolder.replace('\\', '/') / target for folder in dirs[directory][0]]
        if directory == '53':  # only the templates (ACCESSOR.INF's Templates)
            targets = [user_templates / target]
        if directory == '11' and target.lower().endswith('.exe'):
            targets.append(prefix / 'drive_c/windows/system32' / target)
        copies.append((path, targets))

    for name, components in COMPONENTS.items():
        for component in components if name in infs else ():
            for directory, subfolder, target, source_name in infs[name].copies(component):
                add(source_name, directory, subfolder, target)
    for name, directories in SYSTEM_FILES.items():
        for directory in directories:
            add(name, directory, '', TARGET_NAMES.get(name, name))
    if (assets / GM).is_file():
        copies.append((assets / GM, [prefix / 'drive_c/windows' / system / 'drivers/gm.dls'
                                     for system in ('syswow64', 'system32')]))
    items = []
    for name, components in COMPONENTS.items():
        for component in components if name in infs else ():
            items += infs[name].profile_items(component)
    if SYSSETUP in infs:
        items += syssetup_items(infs[SYSSETUP])

    def windows(directory, subfolder):
        base = dirs.get(directory, ([], r'C:\windows\system32'))[1]
        return base + ('\\' + subfolder.strip('\\') if subfolder.strip('\\') else '')

    for item in items:
        item['link'] = PROGRAMS + '\\' + (item['folder'] + '\\' if item['folder'] else '') + item['name'] + '.lnk'
        if item['file']:
            folder = windows(item['directory'], item['subfolder'])
            item['target'] = folder + '\\' + item['file']
            working = item['working']
            item['working_path'] = windows(working[0], working[1]) if working[0] else folder
    return copies, infs, items


def links_input(items):
    """session/linux-links.c's input for the ITEMS with a program."""
    return ''.join('\t'.join((item['link'], item['target'], '', item['working_path'], '', item['tip'])) + '\n'
                   for item in items if item['file'])


def registry(infs, user):
    """.reg texts: the components' AddReg, by INF and root."""
    import xpreg
    extra = {'10': r'C:\windows', '11': r'C:\windows\system32', '16422': r'C:\Program Files',
             '53': rf'C:\users\{user}', '18': r'C:\windows\help'}
    texts = []
    for name, components in COMPONENTS.items():
        if name not in infs:
            continue
        for root in ('HKCR', 'HKLM', 'HKCU'):
            text = xpreg.hive_entries(infs[name].text, root, ('',), extra=extra, install=components)
            if text.count('\n') > 2:
                texts.append(text)
    return texts


def overrides():
    """.reg text: XP's programs and cards.dll over Wine's of the same name."""
    lines = ['Windows Registry Editor Version 5.00', '', r'[HKEY_CURRENT_USER\Software\Wine\DllOverrides]']
    lines += [f'"{name}"="native"' for name in NATIVE]
    command = SHORTCUT_COMMAND.replace('\\', '\\\\')
    lines += ['', r'[HKEY_CLASSES_ROOT\.lnk\ShellNew]', f'"Command"="{command}"']
    return '\r\n'.join(lines) + '\r\n\r\n'


def midi_registry():
    """.reg text: DirectMusic's GM collection is XP's gm.dls (Wine reads the
    value unexpanded, so a plain path), the synth driver in Drivers32, and the
    MIDI Mapper plays through it."""
    def quoted(value):
        return '"' + value.replace('\\', '\\\\') + '"'
    return '\r\n'.join([
        'Windows Registry Editor Version 5.00', '',
        r'[HKEY_LOCAL_MACHINE\Software\Microsoft\DirectMusic]', f'"GMFilePath"={quoted(GM_PATH)}', '',
        r'[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Drivers32]',
        f'"midi1"={quoted(SYNTH_DRIVER)}', '',
        r'[HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Multimedia\MIDIMap]',
        f'"CurrentInstrument"={quoted(SYNTH_NAME)}', '"UseScheme"=dword:00000000', '', ''])


def install(assets, prefix, user, regedit, run_links, register):
    """Copy the files, write the registry, make the Start menu items.
    REGEDIT(text) imports a .reg text, RUN_LINKS(text) runs linux-links.exe,
    REGISTER(windows path) runs regsvr32."""
    import shutil
    copies, infs, items = plan(assets, prefix, user)
    for path, targets in copies:
        for target in targets:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)
    for text in registry(infs, user):
        regedit(text)
    regedit(overrides())
    if (assets / GM).is_file():
        regedit(midi_registry())
    for name in REGISTER:
        if (assets / 'accessories' / name).is_file():
            register(rf'C:\windows\system32\{name}')
    for item in items:
        if not item['file']:
            programs = prefix / 'drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs'
            folder = programs / item['folder'].replace('\\', '/')
            folder.mkdir(parents=True, exist_ok=True)
    run_links(links_input(items))
    return copies, items


if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'xp-explorer/scripts'))
    copies, infs, items = plan(Path(sys.argv[1]), Path('/PREFIX'), os.environ.get('USER', 'user'))
    for path, targets in copies:
        print(path.name, '->', ', '.join(str(t) for t in targets))
    print()
    print(links_input(items), end='')
    for text in registry(infs, 'user'):
        print(text)
