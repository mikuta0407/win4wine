#!/usr/bin/env python3
"""Check linux-apps (session/linux-apps.c): desktop entries to Start menu shortcuts.

Without --wine, checks the parts that need no Wine on self-made desktop
entries and a self-made icon: which entries are shown, names, folders, the
command line and the .ico file. With --wine, also writes the shortcuts into a
new, discarded prefix on an owned Xvfb: a second pass changes nothing, a
shortcut started through Wine's start.exe runs its Linux command (without the
session's WINEDEBUG), and linux-apps-watch (session/linux-apps-watch.c) runs it
again for an added and a removed entry, which removes only its own shortcuts
and the folders it made, as --remove does. Build first: bridge-wm/build.sh
(linux-apps, linux-launch.exe, linux-links.exe, linux-apps-watch).
"""
import argparse
import json
import os
import shutil
from pathlib import Path
import struct
import subprocess
import tempfile
import time
import zlib

ROOT = Path(__file__).resolve().parents[1]
LINUX_APPS = ROOT / '.local/bridge/linux-apps'
PROGRAMS = 'drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs'
STATE = 'drive_c/xp/linux-apps'


def linux_apps(*args, check=True):
    return subprocess.run([str(LINUX_APPS), *args], capture_output=True, text=True, check=check)


def sync(prefix, wine, *args):
    """(written, removed) of a run; a run that changes nothing prints nothing."""
    out = linux_apps(str(prefix), '--wine', str(wine), *args).stdout
    numbers = [int(word) for word in out.replace(',', ' ').split() if word.isdigit()]
    return (0, numbers[0]) if '--remove' in args else tuple(numbers) or (0, 0)


def png(size, rgba):
    """A plain PNG of one colour, so that no image is copied from anywhere."""
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    rows = b''.join(b'\0' + bytes(rgba) * size for _ in range(size))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def entry(directory, name, text):
    path = directory / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('[Desktop Entry]\nType=Application\n' + text)
    return path


def fixture(base, marker):
    home, system = base / 'home', base / 'system'
    apps, user_apps = system / 'applications', home / 'applications'
    entry(apps, 'editor.desktop', 'Name=Editor\nName[ja]=エディター\nComment=Edit text\n'
          'Exec=true %F\nIcon=w4w-test\nCategories=Utility;TextEditor;\nStartupWMClass=EditorWindow\n')
    entry(apps, 'browser.desktop', 'Name=Browser\nExec=true --name=%c %U\nCategories=Network;WebBrowser;\n')
    entry(apps, 'top.desktop', 'Name=Top\nExec=true\nTerminal=true\nCategories=System;Monitor;\n')
    entry(apps, 'plain.desktop', 'Name=Plain: one\nExec=true\n')
    entry(apps, 'twin.desktop', 'Name=Plain: one\nExec=true\n')
    entry(apps, 'hidden.desktop', 'Name=Hidden\nExec=true\nNoDisplay=true\n')
    entry(apps, 'other-desktop.desktop', 'Name=Other\nExec=true\nOnlyShowIn=GNOME;\n')
    entry(apps, 'missing.desktop', 'Name=Missing\nExec=true\nTryExec=w4w-no-such-program\n')
    entry(apps, 'masked.desktop', 'Name=Masked\nExec=true\n')
    entry(apps, 'wine/Programs/windows-app.desktop', 'Name=Windows app\nExec=true\n')
    entry(apps, 'kde/sub.desktop', 'Name=Sub\nExec=true\nCategories=Game;\n')
    entry(apps, 'launch.desktop', 'Name=Launch\nCategories=Utility;\n'
          f'Exec=sh -c "echo \\\\${{WINEDEBUG-unset}} > {marker}"\n')
    entry(user_apps, 'masked.desktop', 'Name=Masked\nExec=true\nHidden=true\n')
    icons = system / 'icons/hicolor'
    (icons / '48x48/apps').mkdir(parents=True)
    (icons / '48x48/apps/w4w-test.png').write_bytes(png(48, (200, 40, 30, 255)))
    (icons / 'index.theme').write_text('[Icon Theme]\nName=Hicolor\nDirectories=48x48/apps\n\n'
                                       '[48x48/apps]\nSize=48\nType=Fixed\n')
    return home, system


def check_open(base, system):
    """--open FILE REPLY: a .desktop file that the user opens (linux-launch.exe --desktop)"""
    place, reply, ran = base / 'opened files', base / 'reply', base / 'ran'
    place.mkdir()

    def opened(name, text, *trusted, mode=0o644, where=place):
        path = where / name
        path.write_text(f'[Desktop Entry]\n{text}')
        path.chmod(mode)
        reply.unlink(missing_ok=True)
        ran.unlink(missing_ok=True)
        code = linux_apps('--open', str(path), str(reply), *trusted, check=False).returncode
        kind, _, rest = reply.read_text().partition('\n')
        end = time.monotonic() + (3 if kind == 'ok' else .3)
        while not ran.exists() and time.monotonic() < end:
            time.sleep(.02)
        time.sleep(.05)
        assert (code == 0) == (kind != 'error'), (name, code, kind)
        return kind, rest.strip(), ran.read_text().strip() if ran.exists() else None

    run = f'Type=Application\nName=Run\nExec=sh -c "pwd > \'{ran}\'"\n'
    os.makedirs(os.environ['HOME'], exist_ok=True)
    home = os.path.realpath(os.environ['HOME'])
    # Not a program and not installed: the command is shown, nothing runs until the user agrees.
    kind, command, out = opened('from the web 日本.desktop', run)
    assert (kind, out) == ('ask', None) and str(ran) in command, (kind, command, out)
    assert opened('from the web 日本.desktop', run, 'trusted') == ('ok', '', home)
    # Executable, or among the installed applications.
    assert opened('mine.desktop', run, mode=0o755) == ('ok', '', home)
    assert opened('installed.desktop', run, where=system / 'applications') == ('ok', '', home)
    (system / 'applications/installed.desktop').unlink()
    link = place / 'link.desktop'
    link.symlink_to(system / 'applications/plain.desktop')
    assert linux_apps('--open', str(link), str(reply), check=False).returncode == 0 and reply.read_text() == 'ok\n\n'
    assert opened('path.desktop', run + f'Path={place}\n', mode=0o755) == ('ok', '', os.path.realpath(place))
    assert opened('web.desktop', 'Type=Link\nURL=https://example.org/\n')[:2] == ('ask', 'https://example.org/') \
        or not shutil.which('xdg-open')
    # What cannot be started says why.
    for name, text in (('directory', 'Type=Directory\nName=x\n'), ('quote', 'Type=Application\nExec="open\n'),
                       ('missing', 'Type=Application\nExec=w4w-no-such-program\n'), ('empty', '')):
        kind, reason, out = opened(f'{name}.desktop', text, mode=0o755)
        assert kind == 'error' and reason and out is None, (name, kind, reason, out)


def check_run(base, system):
    """--run REPLY NAME ARGS: a command typed into the Run dialog (linux-launch.exe --run)"""
    programs, reply, ran = base / 'programs', base / 'run reply', base / 'typed'
    programs.mkdir()
    apps = system / 'applications'
    added = []

    def program(name, text):
        (programs / name).write_text(text)
        (programs / name).chmod(0o755)

    def entry(name, text):
        added.append(apps / name)
        added[-1].write_text(f'[Desktop Entry]\nType=Application\nName=x\n{text}')

    def run(*typed):
        reply.unlink(missing_ok=True)
        ran.unlink(missing_ok=True)
        linux_apps('--run', str(reply), *typed, check=False)
        kind = reply.read_text().partition('\n')[0]
        end = time.monotonic() + (3 if kind == 'ok' else .3)
        while not (ran.exists() and ran.read_text().endswith('end\n')) and time.monotonic() < end:
            time.sleep(.02)
        return kind, ran.read_text().splitlines()[:-1] if ran.exists() else None

    def how(name):
        return linux_apps('--command', name, check=False).stdout.strip().replace(str(programs) + '/', '')

    path = os.environ['PATH']
    os.environ['PATH'] = f'{programs}:{path}'
    try:
        record = f'#!/bin/sh\nfor a in "$0" "$@"; do echo "$a"; done > "{ran}"; echo end >> "{ran}"\n'
        program('w4w-window', record)
        program('w4w-text', record)
        program('w4w-plain', record)
        # In place of the terminal: "-e" and the command, which it runs.
        program('x-terminal-emulator', '#!/bin/sh\n[ "$1" = -e ] && shift && exec "$@" < /dev/null > /dev/null\n')
        entry('w4w-window.desktop', 'Exec=w4w-window --new %U\n')
        entry('w4w-text.desktop', 'Exec=w4w-text %F\nTerminal=true\n')
        # A program that only runs a file is not that application.
        entry('w4w-script.desktop', 'Exec=w4w-plain /usr/share/x.py\n')
        entry('org.example.Elsewhere.desktop', 'Exec=/bin/true --flatpak org.example.Elsewhere %U\n')
        assert how('w4w-window') == 'w4w-window'
        assert how('W4W-Window') == 'w4w-window'
        assert how('w4w-text') == 'terminal: w4w-text'
        assert how('w4w-plain') == 'terminal, held: w4w-plain'
        # A script is what it ends in (Debian's firefox starts firefox-esr).
        program('w4w-to-window', '#!/bin/sh\nX="$(command -v x)"\n[ -x "$X.real" ] && exec "$X.real" "$@"\n\nexec w4w-window "$@"\n')
        program('w4w-to-text', '#!/bin/sh\nexec w4w-text "$@"\n')
        program('w4w-to-any', '#!/bin/sh\nexec "$SOMETHING" "$@"\n')
        assert how('w4w-to-window') == 'w4w-to-window'
        assert how('w4w-to-text') == 'terminal: w4w-to-text'
        assert how('w4w-to-any') == 'terminal, held: w4w-to-any'
        assert how('elsewhere') == '/bin/true --flatpak org.example.Elsewhere'
        assert how('sh').startswith('terminal: '), how('sh')
        assert how('w4w-no-such-program') == ''
        assert how('../programs/w4w-plain') == ''
        # No shell reads the arguments; "~/" is the home folder.
        home = os.environ['HOME']
        arguments = ('a b', '$HOME;x', '*', '~/日本', 'x~/y', '')
        expected = ['a b', '$HOME;x', '*', f'{home}/日本', 'x~/y', '']
        for name in ('w4w-window', 'w4w-text', 'w4w-plain'):
            assert run(name, *arguments) == ('ok', [f'{programs}/{name}', *expected]), (name, run(name, *arguments))
        assert run('w4w-no-such-program') == ('none', None)
        # A shell with a command waits as well: the message comes after its output.
        program('x-terminal-emulator', f'#!/bin/sh\nshift; "$@" < /dev/null > "{ran}.new"; printf "\\nend\\n" >> "{ran}.new"; mv "{ran}.new" "{ran}"\n')
        kind, lines = run('sh', '-c', 'echo a | tr a b')
        assert kind == 'ok' and lines[0].endswith('\x07b') and 'Enter' in lines[-1], lines
    finally:
        os.environ['PATH'] = path
        for file in added:
            file.unlink()


def check_offline(base):
    marker = base / 'marker'
    home, system = fixture(base, marker)
    # gdk-pixbuf recognizes image types through the MIME database of the data
    # directories, and from 2.44 reads images with glycin, which looks for its
    # loaders' configuration (glycin-loaders/N+/conf.d) there as well; give it
    # the system's of both, without the system's applications.
    mime = base / 'mime-only'
    mime.mkdir()
    (mime / 'mime').symlink_to('/usr/share/mime')
    if os.path.isdir('/usr/share/glycin-loaders'):
        (mime / 'glycin-loaders').symlink_to('/usr/share/glycin-loaders')
    os.environ.update(XDG_DATA_HOME=str(home), XDG_DATA_DIRS=f'{system}:{mime}', LANG='ja_JP.UTF-8',
                      HOME=str(base / 'user'), XDG_CURRENT_DESKTOP='')
    os.environ.pop('LC_ALL', None)
    os.environ.pop('LC_MESSAGES', None)
    wanted = json.loads(linux_apps('--wanted').stdout)
    links = {k: v['link'] for k, v in wanted.items()}
    terminal = 'x-terminal-emulator' if shutil.which('x-terminal-emulator') else 'xterm'
    expected = {
        'editor.desktop': 'アクセサリ\\エディター (Linux).lnk',
        'browser.desktop': 'インターネット\\Browser (Linux).lnk',
        'top.desktop': 'アクセサリ\\システム ツール\\Top (Linux).lnk',
        'plain.desktop': 'Plain_ one (Linux).lnk',
        'twin.desktop': 'Plain_ one (Linux 2).lnk',
        'kde-sub.desktop': 'ゲーム\\Sub (Linux).lnk',
        'launch.desktop': 'アクセサリ\\Launch (Linux).lnk',
    }
    assert links == expected, links
    assert wanted['editor.desktop']['arguments'] == 'true', wanted['editor.desktop']
    assert wanted['editor.desktop']['description'] == 'Edit text'
    assert wanted['browser.desktop']['arguments'] == 'true --name=Browser', wanted['browser.desktop']
    assert wanted['top.desktop']['arguments'] == f'{terminal} -e true', wanted['top.desktop']
    assert wanted['launch.desktop']['arguments'] == \
        f'sh -c "echo ${{WINEDEBUG-unset}} > {marker}"', wanted['launch.desktop']
    assert linux_apps('--split-exec', 'a "b c" "d\\"e" f\\g').stdout.splitlines() == ['a', 'b c', 'd"e', 'f\\g']
    assert linux_apps('--split-exec', '"open', check=False).returncode == 1
    check_open(base, system)
    check_run(base, system)
    icon = base / 'test.ico'
    assert linux_apps('--icon', 'w4w-test', str(icon), check=False).returncode == 0
    data = icon.read_bytes()
    reserved, kind, count = struct.unpack_from('<HHH', data)
    assert (reserved, kind, count) == (0, 1, 3), (reserved, kind, count)
    sizes = [struct.unpack_from('<BB', data, 6 + 16 * i) for i in range(count)]
    assert sizes == [(16, 16), (32, 32), (48, 48)], sizes
    offset = struct.unpack_from('<I', data, 6 + 16 * 2 + 12)[0]
    assert data[offset + 40:offset + 44] == bytes((30, 40, 200, 255)), data[offset + 40:offset + 44]
    assert linux_apps('--icon', 'w4w-no-such-icon', str(base / 'none.ico'), check=False).returncode == 1
    print('linux-apps: entries, names, folders, commands and icons OK')
    return system, marker


def wait_for(condition, what, timeout=30):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        if condition():
            return
        time.sleep(0.2)
    raise AssertionError(f'Timed out waiting for {what}')


def check_watch(base):
    """linux-apps-watch runs its command at the start and once after changes,
    also in an applications directory that appears only later."""
    watch = ROOT / '.local/bridge/linux-apps-watch'
    if not os.access(watch, os.X_OK):
        print('linux-apps: linux-apps-watch is not built (bridge-wm/build.sh); skipped')
        return
    data = base / 'watch'
    (data / 'home').mkdir(parents=True)
    (data / 'system/applications/sub').mkdir(parents=True)
    runs = data / 'runs'
    env = dict(os.environ, XDG_DATA_HOME=str(data / 'home/share'), XDG_DATA_DIRS=str(data / 'system'))
    watcher = subprocess.Popen([str(watch), '--', 'sh', '-c', f'echo run >> {runs}'], env=env)

    def count():
        return len(runs.read_text().splitlines()) if runs.exists() else 0
    try:
        wait_for(lambda: count() == 1, 'the first run', 5)
        (data / 'home/share/applications').mkdir(parents=True)
        (data / 'home/share/applications/a.desktop').write_text('[Desktop Entry]\n')
        wait_for(lambda: count() == 2, 'a run for a new directory', 10)
        time.sleep(0.5)
        (data / 'home/share/applications/b.desktop').write_text('[Desktop Entry]\n')
        for n in range(3):
            (data / f'system/applications/sub/{n}.desktop').write_text('[Desktop Entry]\n')
        wait_for(lambda: count() == 3, 'one run for several changes', 10)
        time.sleep(3)
        assert count() == 3, count()
    finally:
        watcher.terminate()
        watcher.wait(timeout=10)
    print('linux-apps: linux-apps-watch runs once per burst of changes, also in new directories')


def check_wine(base, wine, system, marker):
    prefix = base / 'prefix'
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEARCH='win64', WINEDEBUG='-all',
               WINEDLLOVERRIDES='mscoree,mshtml=')
    read_fd, write_fd = os.pipe()
    with (base / 'xvfb.log').open('w') as log:
        xvfb = subprocess.Popen(['Xvfb', '-displayfd', str(write_fd), '-screen', '0', '1024x768x24',
                                 '-nolisten', 'tcp'], pass_fds=(write_fd,), stdout=log, stderr=log)
    os.close(write_fd)
    watcher = None
    try:
        with os.fdopen(read_fd) as number:
            env['DISPLAY'] = ':' + number.readline().strip()
        subprocess.run([str(wine), 'wineboot', '-i'], env=env, check=True, timeout=300,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        env.pop('WINEARCH')
        (prefix / 'xp-shell.json').write_text('{}\n')
        programs = prefix / PROGRAMS
        mine = programs / 'アクセサリ' / 'mine.txt'
        os.environ.update(WINEPREFIX=str(prefix), WINEDEBUG='-all', DISPLAY=env['DISPLAY'])
        before = set(programs.rglob('*'))
        # The seven entries that are shown, and win4wine's own settings window
        assert sync(prefix, wine) == (8, 0)
        links = sorted(str(p.relative_to(programs)) for p in programs.rglob('*.lnk'))
        assert len(links) == 8 and 'アクセサリ/エディター (Linux).lnk' in links, links
        assert '設定/win4wine の設定.lnk' in links, links
        assert (prefix / STATE / 'icons/editor.desktop.ico').is_file()
        # The applications of Linux windows for the proxy (Windows 7's jump lists and pinning)
        rows = {line.split('\t')[0]: line.split('\t')[1:] for line in
                (prefix / STATE / 'relaunch.tsv').read_text(encoding='utf-8').splitlines()}
        launch = 'C:\\xp\\linux-apps\\linux-launch.exe'
        assert rows['editorwindow'] == ['エディター', f'{launch} true',
                                        'C:\\xp\\linux-apps\\icons\\editor.desktop.ico,0'], rows
        assert rows['editor'] == rows['editorwindow'], rows
        assert rows['browser'] == ['Browser', f'{launch} true --name=Browser', ''], rows
        assert 'hidden' not in rows and 'missing' not in rows, rows
        assert sync(prefix, wine) == (0, 0)
        # A shortcut opened through the Windows shell runs its Linux command.
        subprocess.run([str(wine), 'start', 'C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\'
                        'アクセサリ\\Launch (Linux).lnk'], env=env, check=True, timeout=60)
        wait_for(marker.is_file, 'the launched Linux command')
        assert marker.read_text().strip() == 'unset', marker.read_text()
        print('linux-apps: shortcuts written once; a shortcut starts its Linux program')
        # A file of the user's own in a folder made here keeps that folder.
        mine.write_text('kept\n')
        watcher = subprocess.Popen([str(ROOT / '.local/bridge/linux-apps-watch'), '--', str(LINUX_APPS),
                                    str(prefix), '--wine', str(wine)], env=env)
        entry(system / 'applications', 'added.desktop', 'Name=Added\nExec=true\nCategories=Office;\n')
        wait_for((programs / 'オフィス' / 'Added (Linux).lnk').is_file, 'the added entry')
        for name in ('added.desktop', 'kde/sub.desktop', 'editor.desktop', 'launch.desktop'):
            (system / 'applications' / name).unlink()
        wait_for(lambda: not (programs / 'オフィス').exists() and not (programs / 'ゲーム').exists(),
                 'removed entries and their folders')
        assert mine.is_file() and not (programs / 'アクセサリ' / 'エディター (Linux).lnk').exists()
        assert sorted(json.loads((prefix / STATE / 'state.json').read_text())['links']) == \
            ['browser.desktop', 'plain.desktop', 'top.desktop', 'twin.desktop', 'win4wine-settings']
        print('linux-apps: linux-apps-watch follows added and removed entries')
        watcher.terminate()
        watcher.wait(timeout=10)
        watcher = None
        assert sync(prefix, wine, '--remove') == (0, 5)
        left = sorted(str(p.relative_to(programs)) for p in set(programs.rglob('*')) - before)
        assert left == ['アクセサリ', 'アクセサリ/mine.txt'], left
        print('linux-apps: --remove leaves only what it did not make')
    finally:
        if watcher:
            watcher.terminate()
            watcher.wait(timeout=10)
        subprocess.run([str(wine.parent / 'wineserver'), '-k'], env=env, timeout=30, check=False)
        xvfb.terminate()
        xvfb.wait(timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--wine', type=Path, help='the patched Wine, to also write and start shortcuts')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='linux-apps-', dir=ROOT / '.local') as directory:
        base = Path(directory).resolve()
        system, marker = check_offline(base)
        check_watch(base)
        if args.wine:
            check_wine(base, args.wine.resolve(), system, marker)
    print('linux-apps: PASS')


if __name__ == '__main__':
    main()
