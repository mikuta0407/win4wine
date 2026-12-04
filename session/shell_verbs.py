#!/usr/bin/env python3
""""Open in Linux Terminal" and "Mount" on .iso files for the ReactOS and Windows 7 shells.

  shell_verbs.py PREFIX --wine WINE [--remove]

The XP shell has both from prefix/extras.py: a context menu handler in
linuxcols.dll and the class of .iso files, beside C:\\xp\\bin's helpers. The
other shells' prefixes have no C:\\xp\\bin; session/linux_apps.py puts
linux-launch.exe into C:\\xp\\linux-apps for every shell. This puts
iso_mount.py and the disc image's icon beside it and registers the same two
commands as static verbs, which any shell's context menu shows:

- "Open in Linux Terminal" on a folder window's background: linux-launch.exe
  --terminal (session/linux-launch.c). Not on folders and drives themselves:
  a static verb there becomes the default of a double click where the class
  has no default verb of its own (Wine takes the first verb by name; see
  prefix/registry.py for Directory\\shell in the XP prefix);
- "Mount" on .iso files: linux-launch.exe --mount-iso, which runs iso_mount.py
  beside it (session/iso_mount.py). Wine's mountmgr.sys (patches 0169 to 0171)
  makes the mounted image a CD drive, whatever the shell.

The session (session/supervisor.py) runs it once the shell is up. VERSION in
C:\\xp\\linux-apps\\shell-verbs.json says what was registered; nothing is done
while it is current. A class that a program gave .iso files stays theirs.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
VERSION = 2
STATE = 'drive_c/xp/linux-apps'
WINDOWS_STATE = r'C:\xp\linux-apps'
MARKERS = ('reactos-shell.json', 'win7-shell.json')
ISO_CLASS = 'Win4Wine.DiscImage'
FILES = ((ROOT / 'session/iso_mount.py', 'iso_mount.py'), (ROOT / 'resources/iso-disc.ico', 'iso-disc.ico'))
# The verbs are win4wine's own words, in the shell's language (its marker's
# "lang"); English for a language without them.
WORDS = {
    'en': {'terminal': 'Open in Linux Terminal', 'image': 'Disc Image File', 'mount': '&Mount'},
    'ja': {'terminal': 'Linux の端末で開く', 'image': 'ディスク イメージ ファイル', 'mount': 'マウント(&M)'},
}
# A folder window's background has no item: %V is its folder.
TERMINAL_KEYS = ((r'Directory\Background', '%V'),)


def reg_string(value):
    return '"' + value.replace('\\', '\\\\').replace('"', '\\"') + '"'


def language(prefix):
    """The shell's language, from its marker."""
    for name in MARKERS:
        try:
            return json.loads((prefix / name).read_text()).get('lang', 'en')
        except (OSError, ValueError, AttributeError):
            continue
    return 'en'


def registry(iso_class_free, lang='en'):
    """The .reg text of the verbs (or of their removal when ISO_CLASS_FREE is None)."""
    launcher = WINDOWS_STATE + r'\linux-launch.exe'
    words = WORDS.get(lang, WORDS['en'])
    lines = ['Windows Registry Editor Version 5.00', '']
    for key, argument in TERMINAL_KEYS:
        lines += [f'[HKEY_CLASSES_ROOT\\{key}\\shell\\LinuxTerminal]', '@=' + reg_string(words['terminal']), '',
                  f'[HKEY_CLASSES_ROOT\\{key}\\shell\\LinuxTerminal\\command]',
                  '@=' + reg_string(f'"{launcher}" --terminal "{argument}"'), '']
    iso = f'HKEY_CLASSES_ROOT\\{ISO_CLASS}'
    lines += [f'[{iso}]', '@=' + reg_string(words['image']), '',
              f'[{iso}\\DefaultIcon]', '@=' + reg_string(WINDOWS_STATE + r'\iso-disc.ico'), '',
              f'[{iso}\\shell]', '@="mount"', '',
              f'[{iso}\\shell\\mount]', '@=' + reg_string(words['mount']), '',
              f'[{iso}\\shell\\mount\\command]', '@=' + reg_string(f'"{launcher}" --mount-iso "%1"'), '']
    if iso_class_free:
        lines += ['[HKEY_CLASSES_ROOT\\.iso]', '@=' + reg_string(ISO_CLASS), '']
    return '\r\n'.join(lines) + '\r\n'


def removal():
    lines = ['Windows Registry Editor Version 5.00', '']
    lines += [f'[-HKEY_CLASSES_ROOT\\{key}\\shell\\LinuxTerminal]' for key, _ in TERMINAL_KEYS]
    lines += [f'[-HKEY_CLASSES_ROOT\\{ISO_CLASS}]', '']
    return '\r\n'.join(lines) + '\r\n'


class Prefix:
    def __init__(self, prefix, wine):
        self.prefix = prefix
        self.wine = wine
        self.env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all',
                        WINEDLLOVERRIDES='mscoree,mshtml=;winemenubuilder.exe=d')
        self.env.pop('WINEARCH', None)

    def iso_class(self):
        """The class .iso files have now, '' for none."""
        query = subprocess.run([self.wine, 'reg', 'query', r'HKCR\.iso', '/ve'], env=self.env, capture_output=True,
                               text=True, errors='replace', check=False)
        value = re.search(r'REG_(?:EXPAND_)?SZ[ \t]+(.*)', query.stdout) if not query.returncode else None
        # "(value not set)": a key without a default value.
        return '' if not value or value[1].strip() == '(value not set)' else value[1].strip()

    def regedit(self, text):
        """Import TEXT into both registry views: the 64-bit one (Windows 7's
        explorer) and, where there is one, the 32-bit one (ReactOS's)."""
        with tempfile.NamedTemporaryFile('w', suffix='.reg', encoding='utf-16', delete=False) as file:
            file.write(text)
        programs = ['regedit']
        if (self.prefix / 'drive_c/windows/syswow64/regedit.exe').is_file():
            programs.append(r'C:\windows\syswow64\regedit.exe')
        try:
            for program in programs:
                subprocess.run([self.wine, program, '/S', 'Z:' + file.name.replace('/', '\\')], env=self.env,
                               check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        finally:
            os.unlink(file.name)


def install(prefix, wine):
    state = prefix / STATE
    marker = state / 'shell-verbs.json'
    try:
        if json.loads(marker.read_text()) == {'version': VERSION, 'lang': language(prefix)} and \
                all((state / name).is_file() for _, name in FILES):
            return False
    except (OSError, ValueError, AttributeError):
        pass
    state.mkdir(parents=True, exist_ok=True)
    for source, name in FILES:
        target = state / name
        if not target.is_file() or target.read_bytes() != source.read_bytes():
            temporary = target.with_suffix('.tmp')
            shutil.copyfile(source, temporary)
            temporary.replace(target)
    reg = Prefix(prefix, wine)
    current = reg.iso_class()
    reg.regedit(registry(current in ('', ISO_CLASS), language(prefix)))
    temporary = marker.with_suffix('.tmp')
    temporary.write_text(json.dumps({'version': VERSION, 'lang': language(prefix)}) + '\n')
    temporary.replace(marker)
    return True


def remove(prefix, wine):
    reg = Prefix(prefix, wine)
    reg.regedit(removal())
    for name in ('shell-verbs.json', *(name for _, name in FILES)):
        (prefix / STATE / name).unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('prefix', type=Path, help="the ReactOS or Windows 7 shell's prefix")
    parser.add_argument('--wine', default=os.environ.get('WINE', 'wine'))
    parser.add_argument('--remove', action='store_true', help='take the verbs and files back')
    args = parser.parse_args()
    prefix = args.prefix.resolve(strict=True)
    if not any((prefix / name).is_file() for name in MARKERS):
        raise SystemExit('Expected the prefix of the ReactOS or Windows 7 shell (the XP shell has these already)')
    if args.remove:
        remove(prefix, args.wine)
        print('shell-verbs: removed')
    elif install(prefix, args.wine):
        print('shell-verbs: registered', flush=True)


if __name__ == '__main__':
    try:
        main()
    except (OSError, subprocess.SubprocessError) as failure:
        print('shell-verbs:', failure, file=sys.stderr)
        sys.exit(1)
