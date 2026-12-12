#!/usr/bin/env python3
"""Create or stage a dedicated 64-bit (WoW64) prefix for ReactOS's shell.

  reactos.py create ASSETS PREFIX [--home DIR] [--wine WINE] [--lang ja|en] [--theme THEME]
  reactos.py stage PREFIX [--wine WINE]
  reactos.py theme PREFIX THEME [--wine WINE]

THEME is classic (ReactOS's default classic look, the default) or one of
ReactOS's visual styles: lautus, lunar or mizu.

ASSETS comes from extract/reactos.py. ReactOS's explorer runs as
C:\\ros\\ros-explorer.exe, a 32-bit process; it loads ReactOS's shell DLLs,
which are placed in syswow64 (several are KnownDlls, so the explorer's own
directory is not searched). The prefix keeps Wine's DLLs for every other
program (DllOverrides builtin) and gives ros-explorer.exe the native ones
(AppDefaults), as prefix/create.py does for XP's explorer. The session runs
"stage" before each start: a Wine update of the prefix replaces the DLLs and
the shell's registrations, and Wine rewrites the font links when the prefix
starts under another locale.
"""
import argparse
import filecmp
import hashlib
import itertools
import json
import os
from pathlib import Path
import pwd
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MARKER = 'reactos-shell.json'
# Bump when the registry settings below change; stage then applies them again.
VERSION = 14
# Loaded natively by ros-explorer.exe only; Wine has builtin modules of these names.
# TCP/IP's instance among the network protocols (ReactOS's setup makes a new one).
TCPIP_INSTANCE = '{8A1F5D2C-3B44-4E0B-9D6E-57696E347734}'
SHELL_DLLS = ('shell32', 'browseui', 'shdocvw', 'shlwapi', 'comctl32', 'zipfldr')
# ReactOS-only modules (no Wine builtin of the name): ros-explorer.exe loads them by name.
EXTRA_DLLS = ('msgina',)
SXS = 'x86_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.2982_none_deadbeef'
LOCALES = {'ja': 'ja_JP.UTF-8', 'en': 'en_US.UTF-8'}
# Fixes to ReactOS 0.4.16's own DLLs, applied to C:\ros\native before they are
# placed: name -> (SHA-256 of the release's file, [(offset, old bytes, new bytes)],
# SHA-256 after). A file with another digest is left as it is.
#
# shell32.dll, CChangeNotifyServer::ShouldNotify
# (dll/win32/shell32/shelldesktop/CChangeNotifyServer.cpp): SHCNE_DRIVEADD is
# one of SHCNE_GLOBALEVENTS, sent to every registered window whatever its
# folder. CDefView::OnChangeNotify takes any absolute ID list (its first item,
# My Computer, is a "special folder") as one of its own items, so every open
# folder window showed a new drive as an item "E:\". The mask's SHCNE_DRIVEADD
# bit is cleared: a new drive goes to the windows of My Computer and to the
# folder trees (registered at the desktop, recursively) as any other new item.
FIXES = {
    'shell32': ('88858710130e8e97eecfc246e61dd1aaf45b410718f4b818be39a9a69a01cf72',
                [(0x15ee0, bytes.fromhex('81e2e081050c'), bytes.fromhex('81e2e080050c'))],
                'bd0ca5fa32731b2affb9c4cf6040edac5899b05b3d2694fac45a576fe1ed1d71'),
}
# The code pages Wine records for each language (locale_current)
CODEPAGES = {'ja': '932,932', 'en': '1252,437'}
# ReactOS's visual styles: directory and file, color and size names (their COLORNAMES and SIZENAMES).
THEMES = {'lautus': ('Lautus', 'Normal Color', 'Normal Size'), 'lunar': ('Lunar', 'ReactOS', 'Normal Size'),
          'mizu': ('Mizu', 'Normal Color', 'Normal Size')}

# ReactOS's default classic colors (win32ss/gdi/ntgdi/stockobj.c), the
# "Windows Standard" scheme of Windows 2000, by their registry names.
COLORS = (
    ('Scrollbar', (212, 208, 200)), ('Background', (58, 110, 165)), ('ActiveTitle', (10, 36, 106)),
    ('InactiveTitle', (128, 128, 128)), ('Menu', (212, 208, 200)), ('Window', (255, 255, 255)),
    ('WindowFrame', (0, 0, 0)), ('MenuText', (0, 0, 0)), ('WindowText', (0, 0, 0)),
    ('TitleText', (255, 255, 255)), ('ActiveBorder', (212, 208, 200)), ('InactiveBorder', (212, 208, 200)),
    ('AppWorkSpace', (128, 128, 128)), ('Hilight', (10, 36, 106)), ('HilightText', (255, 255, 255)),
    ('ButtonFace', (212, 208, 200)), ('ButtonShadow', (128, 128, 128)), ('GrayText', (128, 128, 128)),
    ('ButtonText', (0, 0, 0)), ('InactiveTitleText', (212, 208, 200)), ('ButtonHilight', (255, 255, 255)),
    ('ButtonDkShadow', (64, 64, 64)), ('ButtonLight', (212, 208, 200)), ('InfoText', (0, 0, 0)),
    ('InfoWindow', (255, 255, 225)), ('ButtonAlternateFace', (181, 181, 181)), ('HotTrackingColor', (0, 0, 128)),
    ('GradientActiveTitle', (166, 202, 240)), ('GradientInactiveTitle', (192, 192, 192)),
    ('MenuHilight', (49, 106, 197)), ('MenuBar', (236, 233, 216)),
)
# ReactOS's default window metrics (boot/bootdata/hivedef.inf): Tahoma 8pt,
# bold captions, 18-pixel captions and menus.
METRICS = (('CaptionWidth', '18'), ('CaptionHeight', '18'), ('SmCaptionWidth', '12'), ('SmCaptionHeight', '15'),
           ('MenuWidth', '18'), ('MenuHeight', '18'), ('ScrollWidth', '16'), ('ScrollHeight', '16'),
           ('BorderWidth', '1'), ('IconSpacing', '75'), ('IconVerticalspacing', '75'))
FONTS = (('CaptionFont', 700), ('SmCaptionFont', 400), ('MenuFont', 400), ('StatusFont', 400),
         ('MessageFont', 400), ('IconFont', 400))
# The user interface fonts that the CJK fallback is linked to.
LINKED_FONTS = ('Tahoma', 'MS Shell Dlg', 'MS Shell Dlg 2', 'Microsoft Sans Serif', 'Segoe UI', 'MS UI Gothic')
# Wine's own desktop items that ReactOS's desktop does not have: Internet
# Explorer (Wine's is not set up in this prefix) and the Unix root folder.
# The Start menu folders that ReactOS names in the user's language (userenv's
# IDS_STARTUP, shell32's IDS_ADMINTOOLS) and Wine in English: Wine's name, which
# is also the user's value in Shell Folders, and the common folder's value.
MENU_FOLDERS = (('StartUp', 'Common StartUp'), ('Administrative Tools', 'Common Administrative Tools'))
MENU_FOLDER_NAMES = {'ja': ('スタートアップ', '管理ツール')}
# ReactOS's own accessories and games (extract/reactos.py APPS) and the
# sections of its shortcuts.inf that list them: the folder of each, in the
# INF's strings, where the session's Linux programs (session/linux-apps.c)
# have the same folder under another name in Japanese.
APPS_FOLDER = 'drive_c/reactos/apps'
APP_SECTIONS = {'accessoriesshortcuts': ('ACCESSORIES',), 'systemtoolsshortcuts': ('ACCESSORIES', 'SYSTOOLS'),
                'accessibilityshortcuts': ('ACCESSORIES', 'ACCESSIBILITY'),
                'entertainmentshortcuts': ('ACCESSORIES', 'ENTERTAINMENT'), 'gamesshortcuts': ('GAMES',)}
APP_FOLDER_NAMES = {'ja': {'ACCESSORIES': 'アクセサリ', 'SYSTOOLS': 'システム ツール', 'ENTERTAINMENT': 'エンターテイメント',
                           'GAMES': 'ゲーム'}}
INF_LANGUAGES = {'ja': '0411'}
HIDDEN_DESKTOP_ITEMS = ('{871C5380-42A0-1069-A2EA-08002B30309D}', '{9D20AAE8-0625-44B0-9CA7-71889C2254D9}')


def logfont(height, weight, face='Tahoma'):
    return struct.pack('<5l8B64s', height, 0, 0, 0, weight, 0, 0, 0, 1, 0, 0, 0, 0,
                       face.encode('utf-16le').ljust(64, b'\0')).hex()


class Prefix:
    def __init__(self, path, wine, lang):
        self.path = path
        self.wine = Path(shutil.which(str(wine)) or wine).resolve(strict=True)
        self.lang = lang
        locale = LOCALES[lang]
        self.env = dict(os.environ, WINEPREFIX=str(path), WINEDEBUG=os.environ.get('WINEDEBUG', '-all'),
                        WINEDLLOVERRIDES='mscoree,mshtml=', LANG=locale, LC_ALL=locale)
        self.env.pop('WINEARCH', None)

    @property
    def system(self):
        return self.path / 'drive_c/windows/syswow64'

    def run(self, *args, timeout=300, check=True, env=None):
        return subprocess.run([str(self.wine), *args], env=env or self.env, check=check, timeout=timeout,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def reg(self, key, name, value, kind='REG_SZ', view=None):
        args = ['reg', 'add', key, *(('/ve',) if name is None else ('/v', name)), '/t', kind, '/d', str(value), '/f']
        self.run(*args, *((f'/reg:{view}',) if view else ()))

    def wait(self):
        server = str(self.wine.with_name('wineserver'))
        subprocess.run([server, '-w'], env=self.env, check=False, timeout=120)

    def stop(self):
        server = str(self.wine.with_name('wineserver'))
        subprocess.run([server, '-k'], env=self.env, check=False, timeout=15)
        self.wait()

    def place(self, source, target):
        """Copy SOURCE over TARGET unless equal, without truncating a mapped image."""
        if target.is_file() and filecmp.cmp(source, target, shallow=False):
            return
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=target.parent, prefix='.ros-stage-', delete=False) as temp:
            path = Path(temp.name)
        try:
            shutil.copyfile(source, path)
            os.replace(path, target)
        finally:
            path.unlink(missing_ok=True)

    def place_settings(self, assets):
        """ReactOS's settings dialogs (ASSETS/settings, extract/reactos.py
        SETTINGS) in the 32-bit system directory, where its Control Panel and
        rundll32 find them. Assets extracted before they were wanted have none."""
        settings = Path(assets) / 'settings'
        if settings.is_dir():
            for source in settings.iterdir():
                # Assets extracted earlier have ReactOS's w32time.dll, which
                # sets the clock itself: Wine's (patch 0258) leaves that to
                # the Linux system, and takes the place of ReactOS's in a
                # prefix that had it.
                if source.name.lower() == 'w32time.dll':
                    placed = self.system / source.name
                    builtin = self.wine.parent.parent / 'lib/wine/i386-windows/w32time.dll'
                    if placed.is_file() and filecmp.cmp(source, placed, shallow=False) and builtin.is_file():
                        self.place(builtin, placed)
                    continue
                self.place(source, self.system / source.name)
        # The INFs of the mouse and keyboard devices that Wine patch 0318
        # makes of the Linux ones, out of Wine's own driver search.
        for name in ('msmouse.inf', 'keyboard.inf', 'input.inf'):
            if (Path(assets) / 'inf' / name).is_file():
                self.place(Path(assets) / 'inf' / name, self.path / 'drive_c/windows/inf/win4wine' / name)
        # ReactOS's setupapi.dll for the device classes' icons (their Icon,
        # -id, registrations()): Wine's has none.
        if (Path(assets) / 'resources/setupapi.dll').is_file():
            self.place(Path(assets) / 'resources/setupapi.dll', self.path / 'drive_c/reactos/res/setupapi.dll')

    def power_schemes(self, assets):
        """Power Options' schemes as ReactOS sets them up for a new user, in
        the prefix's language (registry.inf, extract/reactos.py): Wine has
        none, and ReactOS's Power Options cannot open without them. Wine patch
        0252 reads and writes them where ReactOS keeps them (as XP); the
        session (session/screen.c) follows the active one. A prefix that has
        them already keeps the user's choices."""
        inf = Path(assets) / 'inf/registry.inf'
        if not inf.is_file():
            return
        sys.path.insert(0, str(ROOT / 'xp-explorer/scripts'))
        import xpreg
        # Setup's INFs, one after another, each in UTF-16 with its byte order mark.
        texts = [part.decode('utf-16-le', 'replace') for part in inf.read_bytes().split(b'\xff\xfe')[1:]]
        # The names in the user's language: [Strings.LLLL], or the primary language's [Strings.00LL].
        language = {'ja': 0x411}.get(self.lang, 0x409)
        regs = []
        for root, key, hive in (('HKCU', r'Control Panel\PowerCfg', 'user.reg'),
                                ('HKLM', r'SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\PowerCfg',
                                 'system.reg')):
            # (the machine's in the 32-bit view: under Software\\Wow6432Node)
            present = key.split('\\', 1)[1].replace('\\', '\\\\') + '\\\\GlobalPowerPolicy]'
            if present.lower() in (self.path / hive).read_text(errors='replace').lower():
                continue
            text = next((t for t in texts if f'{root},"{key}' in t), None)
            if text is None:
                continue
            strings = {}
            for name in (f'strings.{language & 0x3ff:04x}', f'strings.{language:04x}'):
                strings.update(inf_section(text, name))
            regs.append(xpreg.hive_entries(text, root, (key,), extra=strings))
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'power.reg'
            for reg in regs:
                # The machine's part where the 32-bit Power Options reads it.
                path.write_text(reg, encoding='utf-16')
                self.run(r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(path).replace('/', '\\'))

    def pointer_schemes(self, assets):
        """The Mouse dialog's pointer scheme as ReactOS sets it up
        (registry.inf, extract/reactos.py): its one scheme, ReactOS Default
        (ReactOS's own cursors), and that scheme as the user's. Wine has
        neither. Once: a prefix that has the scheme keeps the user's choice.
        Wine patches 0333 and 0343 load the cursors a scheme or Browse
        sets, in running programs too."""
        inf = Path(assets) / 'inf/registry.inf'
        key = r'SOFTWARE\Microsoft\Windows\CurrentVersion\Control Panel\Cursors\Schemes'
        if not inf.is_file():
            return
        # Wine makes the key, empty; a scheme in it is ReactOS's or the user's.
        section = '[software\\\\' + key.split('\\', 1)[1].replace('\\', '\\\\').lower() + ']'
        lines = (self.path / 'system.reg').read_text(errors='replace').splitlines()
        start = next((i for i, line in enumerate(lines) if line.lower().startswith(section)), None)
        if start is not None and any(line.startswith('"') for line in
                                     itertools.takewhile(lambda line: not line.startswith('['), lines[start + 1:])):
            return
        sys.path.insert(0, str(ROOT / 'xp-explorer/scripts'))
        import xpreg
        texts = [part.decode('utf-16-le', 'replace') for part in inf.read_bytes().split(b'\xff\xfe')[1:]]
        regs = []
        for root, name in (('HKLM', key), ('HKCU', r'Control Panel\Cursors')):
            text = next((t for t in texts if f'{root},"{name}"' in t), None)
            if text is not None:
                regs.append(xpreg.hive_entries(text, root, (name,)))
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'pointers.reg'
            for reg in regs:
                path.write_text(reg, encoding='utf-16')
                self.run(r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(path).replace('/', '\\'))

    def folder_options(self, assets):
        """The View tab of Folder Options lists its Advanced settings from
        HKLM\\...\\Explorer\\Advanced\\Folder, which ReactOS's setup writes
        (registry.inf, extract/reactos.py) and Wine does not: copy that tree,
        in the 32-bit view that ReactOS's shell32 reads. The settings
        themselves stay where the user's choices are."""
        inf = Path(assets) / 'inf/registry.inf'
        if not inf.is_file():
            return
        sys.path.insert(0, str(ROOT / 'xp-explorer/scripts'))
        import xpreg
        key = r'SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\Advanced\Folder'
        texts = [part.decode('utf-16-le', 'replace') for part in inf.read_bytes().split(b'\xff\xfe')[1:]]
        text = next((t for t in texts if f'HKLM,"{key}' in t), None)
        if text is None:
            return
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'folder.reg'
            path.write_text(xpreg.hive_entries(text, 'HKLM', (key,)), encoding='utf-16')
            self.run(r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(path).replace('/', '\\'))

    def network(self, assets):
        """ReactOS's Network Connections (netshell.dll, netcfgx.dll and
        ncpa.cpl, extract/reactos.py SETTINGS) as ReactOS's setup leaves them:
        its INetCfg in ReactOS's explorer, whose folders show the connections
        (Wine has a netcfgx.dll of its own), the class of TCP/IP's property
        pages and TCP/IP itself (nettcpip.inf), in the prefix's language.
        Wine patch 0268 makes the adapters of the Linux interfaces, and sends
        the TCP/IP settings that the pages change to NetworkManager."""
        settings, inf = Path(assets) / 'settings', Path(assets) / 'inf/nettcpip.inf'
        if not (settings / 'netshell.dll').is_file() or not inf.is_file():
            return
        self.reg(r'HKCU\Software\Wine\AppDefaults\ros-explorer.exe\DllOverrides', 'netcfgx', 'native')
        clsid = r'HKCR\CLSID\{A907657F-6FDF-11D0-8EFB-00C04FD912B2}\InProcServer32'
        self.reg(clsid, None, r'C:\windows\system32\netcfgx.dll', view=32)
        self.reg(clsid, 'ThreadingModel', 'Both', view=32)
        text = inf.read_bytes().decode('utf-16', 'replace')
        language = {'ja': 0x411}.get(self.lang, 0x409)
        strings = inf_section(text, 'strings')
        for name in (f'strings.{language & 0x3ff:04x}', f'strings.{language:04x}'):
            strings.update(inf_section(text, name))
        key = (r'HKLM\System\CurrentControlSet\Control\Network\{4D36E975-E325-11CE-BFC1-08002BE10318}'
               + '\\' + TCPIP_INSTANCE)
        self.reg(key, 'ComponentId', 'ms_tcpip')
        self.reg(key, 'Description', strings.get('MS_TCPIP.DisplayName', 'Internet Protocol Version 4 (TCP/IPv4)'))
        self.reg(key, 'Characteristics', 0xa0, 'REG_DWORD')
        self.reg(key + r'\Ndi', 'ClsId', '{A907657F-6FDF-11D0-8EFB-00C04FD912B2}')
        self.reg(key + r'\Ndi', 'HelpText', strings.get('TCPIP_DEF', 'Transmission Control Protocol/Internet Protocol'))
        self.reg(key + r'\Ndi', 'Service', 'Tcpip')
        # nettcpip.inf's; without it ReactOS's TCP/IP pages cannot save their settings
        parameters = registry_values(self.path / 'system.reg',
                                     r'System\\ControlSet001\\Services\\Tcpip\\Parameters')
        if 'SearchList' not in parameters:
            self.reg(r'HKLM\System\CurrentControlSet\Services\Tcpip\Parameters', 'SearchList', '')
        # the folder, and the connections' notification icons that the taskbar loads
        self.run(r'C:\windows\syswow64\regsvr32.exe', '/s', r'C:\windows\system32\netshell.dll')

    def volume_lines(self):
        """Volume Control shows the lines the user chose under Options >
        Properties, none until then: show the master volume of PulseAudio's
        default device, as XP's does on its own. A choice of the user's stays."""
        key = r'Software\Microsoft\Windows\CurrentVersion\Applets\Volume Control\PulseAudio Output\Master Volume'
        if '[' + key.replace('\\', '\\\\') + ']' in (self.path / 'user.reg').read_text(errors='replace'):
            return
        # SNDVOL_REG_LINESTATE: the flags (0x4: hidden), the line's name in 64 characters.
        state = struct.pack('<I', 0) + 'Master Volume'.encode('utf-16-le').ljust(128, b'\0')
        self.reg('HKCU\\' + key, 'LineStates', state.hex(), 'REG_BINARY')

    def place_files(self):
        native = self.path / 'drive_c/ros/native'
        fix_dlls(native)
        for name in SHELL_DLLS + EXTRA_DLLS:
            self.place(native / f'{name}.dll', self.system / f'{name}.dll')
        # ReactOS's Common Controls 6 beside the shell, which takes it from
        # there (Wine 0147); the assembly stays Wine's, for every other 32-bit
        # program (a replaced one gave them Wine's version 5, without buttons
        # or edit controls).
        self.place(native / 'sxs/comctl32.dll', self.path / 'drive_c/ros/comctl32.dll')
        # Wine's 32-bit rundll32 under a name that gets ReactOS's shell DLLs:
        # rundll32.exe runs shell32's entry points that only ReactOS's shell32
        # has in it (Wine 0313), as the Control Panel's Folder Options.
        rundll32 = self.wine.parent.parent / 'lib/wine/i386-windows/rundll32.exe'
        if rundll32.is_file():
            self.place(rundll32, self.path / 'drive_c/ros/ros-rundll32.exe')
        wine_controls = self.wine.parent.parent / 'lib/wine/i386-windows/comctl32_v6.dll'
        assembly = self.path / f'drive_c/windows/winsxs/{SXS}/comctl32.dll'
        if wine_controls.is_file() and assembly.is_file():
            self.place(wine_controls, assembly)

    def registrations(self):
        """What a Wine update of the prefix rewrites or a locale change resets."""
        # The device classes' icons (Wine patch 0318, place_settings).
        self.reg(r'HKLM\Software\Wine\Setupapi', 'ClassIcons', r'C:\reactos\res\setupapi.dll')
        for name in SHELL_DLLS:
            self.reg(r'HKCU\Software\Wine\DllOverrides', name, 'builtin')
            self.reg(r'HKCU\Software\Wine\AppDefaults\ros-explorer.exe\DllOverrides', name, 'native')
            if name != 'comctl32':
                self.reg(r'HKCU\Software\Wine\AppDefaults\ros-rundll32.exe\DllOverrides', name, 'native')
        # ReactOS's Display Properties over Wine's applet of the name, wherever
        # it is loaded (the Control Panel's folder, control.exe, rundll32).
        self.reg(r'HKCU\Software\Wine\DllOverrides', 'desk.cpl', 'native,builtin')
        # ReactOS's explorer becomes the shell only when Winlogon names it (explorer.cpp).
        for view in (32, 64):
            self.reg(r'HKLM\Software\Microsoft\Windows NT\CurrentVersion\Winlogon', 'Shell', 'ros-explorer.exe',
                     view=view)
        # ReactOS's own registrations (class objects, icons, folders), written
        # by its DLLs into the 32-bit view. Their manifests lead to the Common
        # Controls 6 assembly, which is Wine's (see place_files).
        key = r'HKCU\Software\Wine\AppDefaults\regsvr32.exe\DllOverrides'
        for name in SHELL_DLLS:
            if name != 'comctl32':
                self.reg(key, name, 'native')
        try:
            for name in ('shell32', 'browseui', 'shdocvw'):
                self.run(r'C:\windows\syswow64\regsvr32.exe', '/s', f'C:\\windows\\system32\\{name}.dll')
            # The taskbar's volume and power icons (stobject.dll, a shell
            # service object that the taskbar loads), from the settings.
            if (self.system / 'stobject.dll').is_file():
                self.run(r'C:\windows\syswow64\regsvr32.exe', '/s', r'C:\windows\system32\stobject.dll')
        finally:
            self.run('reg', 'delete', r'HKCU\Software\Wine\AppDefaults\regsvr32.exe', '/f', check=False)
        # Folders open in ReactOS's explorer (boot/bootdata/hivecls.inf); a new
        # process hands the window to the running shell.
        self.reg(r'HKCR\Folder\shell\open\command', None, r'C:\ros\ros-explorer.exe "%1"')
        self.reg(r'HKCR\Folder\shell\explore\command', None, r'C:\ros\ros-explorer.exe /e,"%1"')
        # Wine's ShellExecute runs executables itself; ReactOS's needs their
        # association, or a shortcut to a program opens its first menu item.
        for extension in ('.exe', '.com'):
            self.reg('HKCR\\' + extension, None, 'exefile')
        # Wine has no help viewer for Help and Support.
        self.reg(r'HKCU\Software\Microsoft\Windows\CurrentVersion\Policies\Explorer', 'NoSMHelp', 1, 'REG_DWORD')
        self.menu_folders()
        # Wine rewrites the system links for the prefix's locale.
        if self.lang == 'ja':
            for face in LINKED_FONTS:
                for view in (32, 64):
                    self.reg(r'HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink', face,
                             'DroidSansFallback.ttf,Droid Sans Fallback', 'REG_MULTI_SZ', view=view)

    def menu_folders(self):
        """Give the Start menu folders ReactOS's names in the prefix's language.

        Wine reads their paths from User Shell Folders, so it keeps using them."""
        names = MENU_FOLDER_NAMES.get(self.lang)
        if not names:
            return
        user = pwd.getpwuid(os.getuid()).pw_name
        roots = ((f'users/{user}/AppData/Roaming', r'%USERPROFILE%\AppData\Roaming', 'HKCU', False),
                 ('ProgramData', '%ProgramData%', 'HKLM', True))
        for (english, common), name in zip(MENU_FOLDERS, names):
            for root, variable, hive, is_common in roots:
                programs = self.path / 'drive_c' / root / 'Microsoft/Windows/Start Menu/Programs'
                if (programs / english).is_dir() and not (programs / name).exists():
                    (programs / english).rename(programs / name)
                relative = '\\Microsoft\\Windows\\Start Menu\\Programs\\' + name
                key = hive + r'\Software\Microsoft\Windows\CurrentVersion\Explorer'
                value_name = common if is_common else english
                self.reg(key + r'\User Shell Folders', value_name, variable + relative, 'REG_EXPAND_SZ')
                self.reg(key + r'\Shell Folders', value_name,
                         'C:\\' + root.replace('/', '\\') + relative)

    def apps(self, assets):
        """ReactOS's own accessories and games (ASSETS/apps) in a folder of
        their own (C:\\reactos\\apps: Wine has a WordPad of its own in the
        system directory), and, once (the user may remove them), their Start
        menu items as ReactOS's setup makes them (shortcuts.inf), in the
        prefix's language. Assets extracted before they were wanted have none.
        True when it ran Wine."""
        source = Path(assets) / 'apps'
        inf = Path(assets) / 'inf/shortcuts.inf'
        if not source.is_dir() or not inf.is_file():
            return False
        folder = self.path / APPS_FOLDER
        for path in source.iterdir():
            self.place(path, folder / path.name)
        marker = self.path / '.ros-apps'
        if marker.is_file():
            return False
        text = inf.read_bytes().decode('utf-16')
        strings = inf_section(text, 'strings')
        if self.lang in INF_LANGUAGES:
            strings.update(inf_section(text, 'strings.' + INF_LANGUAGES[self.lang]))
        strings.update(APP_FOLDER_NAMES.get(self.lang, {}))
        names = {path.name.lower() for path in source.iterdir()}
        lines = []
        for section, parts in APP_SECTIONS.items():
            menu = '\\'.join(strings[part] for part in parts)
            for line in inf_lines(text, section):
                fields = [field.strip() for field in line.split(',')]
                program = fields[0].rsplit('\\', 1)[-1].lower()
                if program not in names or len(fields) < 3:
                    continue
                title, description = (strings.get(field.strip('%'), field) for field in fields[1:3])
                target = 'C:\\reactos\\apps\\' + program
                lines.append('\t'.join((r'C:\ProgramData\Microsoft\Windows\Start Menu\Programs' + '\\' + menu +
                                        '\\' + title + '.lnk', target, '', '', target + '|0', description)))
        env = dict(self.env, WINEDLLOVERRIDES=self.env.get('WINEDLLOVERRIDES', '') + ';winemenubuilder.exe=d')
        result = subprocess.run([str(self.wine), str(ROOT / '.local/bridge/linux-links.exe')], env=env,
                                input='\n'.join(lines) + '\n', capture_output=True, text=True, encoding='utf-8',
                                timeout=120, check=False)
        for line in result.stdout.splitlines():
            if line.startswith('fail '):
                print('* Start menu item not made:', line[5:], flush=True)
        marker.write_text('1\n')
        return True

    def theme(self, name):
        """Turn visual styles off (classic) or apply one of ReactOS's."""
        helper = ROOT / '.local/bridge/theme-settings.exe'
        if not helper.is_file():
            raise SystemExit('Run bridge-wm/build.sh first: missing self-built theme settings helper')
        if name == 'classic':
            args = ['classic']
        else:
            directory, color, size = THEMES[name]
            path = f'C:\\windows\\Resources\\Themes\\{directory}\\{directory.lower()}.msstyles'
            if not (self.path / 'drive_c/windows/Resources/Themes' / directory / f'{directory.lower()}.msstyles').is_file():
                raise SystemExit(f'Missing the {directory} theme: extract the ReactOS files again')
            args = ['msstyles', path, color, size]
        subprocess.run([str(self.wine), str(helper), *args], env=dict(self.env, WIN4WINE_EXTERNAL_SHELL='1'),
                       check=True, stdout=subprocess.DEVNULL, timeout=300)

    def appearance(self, theme='classic'):
        """ReactOS's classic look, as a new ReactOS user gets it with the Classic theme.

        Only a new prefix gets it; the user may change these settings later."""
        # The classic colors and metrics are the base under any visual style too.
        self.theme('classic')
        for name, (r, g, b) in COLORS:
            self.reg(r'HKCU\Control Panel\Colors', name, f'{r} {g} {b}')
        metrics = r'HKCU\Control Panel\Desktop\WindowMetrics'
        for name, value in METRICS:
            self.reg(metrics, name, value)
        for name, weight in FONTS:
            self.reg(metrics, name, logfont(-11, weight), 'REG_BINARY')
        desktop = r'HKCU\Control Panel\Desktop'
        self.reg(desktop, 'Wallpaper', r'C:\windows\Web\Wallpaper\Nebula.bmp')
        self.reg(desktop, 'WallpaperStyle', '10')
        self.reg(desktop, 'TileWallpaper', '0')
        self.reg(desktop, 'FontSmoothing', '0')
        explorer = r'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer'
        for name, value in (('StartMenuLogoff', 1), ('HideFileExt', 0), ('ListviewShadow', 1)):
            self.reg(explorer + r'\Advanced', name, value, 'REG_DWORD')
        self.reg(explorer, 'Logon User Name', pwd.getpwuid(os.getuid()).pw_name)
        for clsid in HIDDEN_DESKTOP_ITEMS:
            self.reg(explorer + r'\HideDesktopIcons\ClassicStartMenu', clsid, 1, 'REG_DWORD')
        if theme != 'classic':
            self.wait()
            self.theme(theme)


def inf_section(text, name):
    """The KEY=VALUE lines of section NAME (lowercase) of an INF's TEXT."""
    values, section = {}, None
    for raw in text.splitlines():
        line = raw.strip()
        if line.startswith('['):
            section = line[1:].split(']')[0].strip().lower()
        elif section == name and '=' in line and not line.startswith(';'):
            key, value = line.split('=', 1)
            values[key.strip()] = value.strip().strip('"')
    return values


def inf_lines(text, name):
    """The lines of section NAME (lowercase) of an INF's TEXT, without comments."""
    lines, section = [], None
    for raw in text.splitlines():
        line = raw.strip()
        if line.startswith('['):
            section = line[1:].split(']')[0].strip().lower()
        elif section == name and line and not line.startswith(';'):
            lines.append(line)
    return lines


def quick_launch(dest):
    """The Quick Launch folder, as ReactOS's setup makes it (media/inf/shortcuts.inf).

    Without it the taskbar's Toolbars menu cannot create the Quick Launch
    toolbar ("Cannot create toolbar"). ReactOS 0.4.16's explorer does not keep
    its toolbars: the toolbar is added again in each session."""
    user = pwd.getpwuid(os.getuid()).pw_name
    folder = dest / f'drive_c/users/{user}/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch'
    if not folder.exists() and not folder.is_symlink():
        folder.mkdir(parents=True)


def fix_dlls(native):
    """Apply FIXES to the DLLs in NATIVE (C:\\ros\\native)."""
    for name, (original, changes, fixed) in FIXES.items():
        path = native / f'{name}.dll'
        try:
            data = bytearray(path.read_bytes())
        except OSError:
            continue
        if hashlib.sha256(data).hexdigest() != original:
            continue
        for offset, old, new in changes:
            if data[offset:offset + len(old)] != old:
                raise SystemExit(f'Unexpected bytes in {path} at {offset:#x}')
            data[offset:offset + len(new)] = new
        if hashlib.sha256(data).hexdigest() != fixed:
            raise SystemExit(f'Unexpected result fixing {path}')
        temp = path.with_name(path.name + '.tmp')
        temp.write_bytes(data)
        temp.replace(path)


def copy_themes(assets, dest):
    """ReactOS's visual styles from the extracted files, where Windows keeps themes."""
    for directory, _, _ in THEMES.values():
        source = Path(assets) / 'themes' / directory / f'{directory.lower()}.msstyles'
        if source.is_file():
            target = dest / 'drive_c/windows/Resources/Themes' / directory
            target.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target / source.name)


def create(assets, dest, home, wine, lang, theme='classic'):
    assets, dest, home = assets.resolve(strict=True), dest.resolve(), home.resolve(strict=True)
    if dest.exists():
        raise SystemExit(f'Refusing existing prefix: {dest}')
    manifest = json.loads((assets / 'manifest.json').read_text())
    prefix = Prefix(dest, wine, lang)
    dest.parent.mkdir(parents=True, exist_ok=True)
    prefix.run('wineboot', '-u', timeout=900, env=dict(prefix.env, WINEARCH='win64'))
    # A new prefix's own first update may still be writing the 32-bit system directory.
    prefix.wait()
    if not prefix.system.is_dir():
        raise SystemExit('Expected a 64-bit prefix: use the WoW64 build of the patched Wine')
    ros = dest / 'drive_c/ros'
    native = ros / 'native'
    (native / 'sxs').mkdir(parents=True)
    shutil.copyfile(assets / 'shell/ros-explorer.exe', ros / 'ros-explorer.exe')
    for name in SHELL_DLLS + EXTRA_DLLS:
        shutil.copyfile(assets / f'system32/{name}.dll', native / f'{name}.dll')
    shutil.copyfile(assets / 'sxs/comctl32.dll', native / 'sxs/comctl32.dll')
    fonts = dest / 'drive_c/windows/Fonts'
    for name in ('tahoma.ttf', 'tahomabd.ttf', 'DroidSansFallback.ttf'):
        shutil.copyfile(assets / 'fonts' / name, fonts / name)
    # Wine has a Marlett of its own; ReactOS's has the glyphs its menus use.
    shutil.copyfile(assets / 'fonts/Marlett.ttf', fonts / 'ros-marlett.ttf')
    copy_themes(assets, dest)
    quick_launch(dest)
    wallpaper = dest / 'drive_c/windows/Web/Wallpaper'
    wallpaper.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(assets / 'wallpaper/Nebula.bmp', wallpaper / 'Nebula.bmp')
    (dest / 'dosdevices/h:').symlink_to(home)
    try:
        prefix.reg(r'HKCU\Software\Wine', 'Version', 'win2003')
        for suffix in ('Shell Folders', 'User Shell Folders'):
            prefix.reg('HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\' + suffix, 'Personal', 'H:\\')
        prefix.reg(r'HKCU\Software\Wine\X11 Driver', 'Managed', 'Y')
        prefix.reg(r'HKCU\Software\Wine\X11 Driver', 'Decorated', 'N')
        prefix.reg(r'HKCU\Control Panel\Desktop', 'LogPixels', 96, 'REG_DWORD')
        prefix.wait()
        prefix.place_files()
        prefix.place_settings(assets)
        prefix.registrations()
        prefix.power_schemes(assets)
        prefix.pointer_schemes(assets)
        prefix.folder_options(assets)
        prefix.network(assets)
        prefix.volume_lines()
        prefix.appearance(theme)
    finally:
        prefix.stop()
    update = (dest / '.update-timestamp').read_text().strip()
    (dest / '.ros-registry-version').write_text(f'{VERSION} {update}\n')
    (dest / MARKER).write_text(json.dumps({'assets': str(assets), 'home': str(home), 'wine': str(prefix.wine),
                                           'lang': lang, 'reactos': manifest['reactos']}, indent=2) + '\n')
    print(f'Prefix ready: {dest}')


def registry_values(path, key):
    """The values of KEY (as a .reg section names it) in a prefix's registry file."""
    values, section = {}, False
    try:
        lines = path.read_text(encoding='utf-8', errors='replace').splitlines()
    except OSError:
        return values
    for line in lines:
        if line.startswith('['):
            section = line.startswith(f'[{key}]')
        elif section and line.startswith('"') and '"=' in line:
            name, value = line[1:].split('"=', 1)
            values[name] = value
    return values


def locale_current(dest, lang):
    """Whether Wine's fonts are still set up for the prefix's language.

    Wine rewrites the font links (Tahoma's among them) when the prefix starts
    under other code pages, its record of which is HKCU\\Software\\Wine\\Fonts
    "Codepages". The next start in the prefix's own locale rewrites them again
    to Wine's, so the links themselves are checked too."""
    fonts = registry_values(dest / 'user.reg', r'Software\\Wine\\Fonts')
    if fonts.get('Codepages') != f'"{CODEPAGES[lang]}"':
        return False
    if lang == 'ja':
        links = registry_values(dest / 'system.reg',
                                r'Software\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink')
        return all('DroidSansFallback' in links.get(face, '') for face in LINKED_FONTS)
    return True


def stage(dest, wine=None):
    config = json.loads((dest / MARKER).read_text())
    prefix = Prefix(dest, wine or config['wine'], config.get('lang', 'en'))
    inf = prefix.wine.parent.parent / 'share/wine/wine.inf'
    timestamp = dest / '.update-timestamp'
    version = dest / '.ros-registry-version'
    current = timestamp.read_text().strip() if timestamp.is_file() else ''
    wine_current = inf.is_file() and current == str(int(inf.stat().st_mtime))
    applied = version.read_text().split() if version.is_file() else []
    lang = config.get('lang', 'en')
    quick_launch(dest)
    if wine_current and applied == [str(VERSION), current] and locale_current(dest, lang):
        # Nothing changed, but a first wineboot or an update may have replaced files.
        prefix.place_files()
        prefix.place_settings(config['assets'])
        if prefix.apps(config['assets']):
            prefix.stop()
        return
    print('Updating the ReactOS shell prefix', flush=True)
    try:
        if not wine_current:
            prefix.run('wineboot', '-u', timeout=900)
            prefix.wait()
        prefix.place_files()
        prefix.place_settings(config['assets'])
        prefix.registrations()
        prefix.power_schemes(config['assets'])
        prefix.pointer_schemes(config['assets'])
        prefix.folder_options(config['assets'])
        prefix.network(config['assets'])
        prefix.volume_lines()
        prefix.apps(config['assets'])
        current = timestamp.read_text().strip() if timestamp.is_file() else ''
        temp = version.with_suffix('.tmp')
        temp.write_text(f'{VERSION} {current}\n')
        temp.replace(version)
    finally:
        prefix.stop()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('create')
    p.add_argument('assets', type=Path)
    p.add_argument('prefix', type=Path)
    p.add_argument('--home', type=Path, default=Path.home())
    p.add_argument('--wine', default=os.environ.get('WINE', 'wine'))
    p.add_argument('--lang', choices=sorted(LOCALES), default='en')
    p.add_argument('--theme', choices=['classic', *sorted(THEMES)], default='classic')
    p = commands.add_parser('stage')
    p.add_argument('prefix', type=Path)
    p.add_argument('--wine')
    p = commands.add_parser('theme')
    p.add_argument('prefix', type=Path)
    p.add_argument('name', choices=['classic', *sorted(THEMES)])
    p.add_argument('--wine')
    args = parser.parse_args()
    if args.command == 'create':
        create(args.assets, args.prefix, args.home, args.wine, args.lang, args.theme)
    else:
        path = args.prefix.resolve(strict=True)
        if not (path / MARKER).is_file():
            raise SystemExit('Not a ReactOS shell prefix')
        if args.command == 'stage':
            stage(path, args.wine)
        else:
            config = json.loads((path / MARKER).read_text())
            copy_themes(config['assets'], path)
            prefix = Prefix(path, args.wine or config['wine'], config.get('lang', 'en'))
            try:
                prefix.theme(args.name)
            finally:
                prefix.stop()
