#!/usr/bin/env python3
"""Create the Wine prefix that runs XP's explorer.exe in a Wine virtual desktop.

Trimmed from win4wine's prefix/create.py, prefix/registry.py and prefix/stage.py
(LGPL-2.1-or-later) for a stock, unpatched Wine: no session, no greeter, no
Japanese profile. Usage: prefix.py ASSETS PREFIX
"""
import argparse
import json
import os
from pathlib import Path
import pwd
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parent))
import media
sys.path.insert(1, str(Path(__file__).resolve().parents[2] / 'prefix'))
from samefile import same

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / '.local/bin'
USER = pwd.getpwuid(os.getuid()).pw_name

# XP's shell DLLs, loaded native by XP Explorer only; every other program keeps Wine's.
# XP's Display Properties, native in rundll32 (which XP's shell32 starts from
# C:\windows) and in XP Explorer.
# Internet Explorer 6's engine (assets/ie), beside its iexplore.exe.
IE_NATIVE = ('mshtml', 'mshtmled', 'jscript', 'vbscript', 'urlmon', 'wininet', 'mlang', 'msls31', 'iepeers',
             'imgutil', 'pngfilt', 'msrating', 'dxtrans', 'dxtmsft', 'iedkcs32')
IE_REGISTER = ('urlmon.dll', 'mshtml.dll', 'jscript.dll', 'vbscript.dll', 'mlang.dll', 'iepeers.dll',
               'imgutil.dll', 'pngfilt.dll', 'mshtmled.dll', 'dxtrans.dll', 'dxtmsft.dll')
CPL = ('desk.cpl', 'themeui.dll', 'deskadp.dll', 'deskmon.dll', 'logon.scr',
       # Image thumbnails and previews (shell group of the assets).
       'shimgvw.dll')
NATIVE = ('shell32', 'shdocvw', 'browseui', 'shlwapi', 'comctl32', 'linkinfo', 'browselc', 'shdoclc',
          'msgina', 'mydocs', 'duser')

# COM servers XP Explorer needs that Wine's prefix does not register (from win4wine's registry.py).
SERVERS = [(c, 'browseui.dll') for c in (
    '{DD313E04-FEFF-11D1-8ECD-0000F87A470C}', '{0BE35200-8F91-11CE-9DE3-00AA004BB851}',
    '{00BB2765-6A77-11D0-A535-00C04FD7D062}', '{01E04581-4EEE-11D0-BFE9-00AA005B4383}',
    '{A08C11D2-A228-11D0-825B-00AA005B4383}', '{F61FFEC1-754F-11D0-80CA-00AA005B4383}',
    '{ECD4FC4D-521C-11D0-B792-00A0C90312E1}', '{ECD4FC4E-521C-11D0-B792-00A0C90312E1}',
    '{ECD4FC4F-521C-11D0-B792-00A0C90312E1}', '{E13EF4E4-D2F2-11D0-9816-00C04FD91972}',
    '{22BF0C20-6DA7-11D0-B373-00A0C9034938}', '{AF604EFE-8897-11D1-B944-00A0C90312E1}',
    '{EF8AD2D1-AE36-11D1-B2D2-006097DF8C11}', '{5E6AB780-7743-11CF-A12B-00AA004AE837}',
    '{AF4F6510-F982-11D0-8595-00AA004CD6D8}',
    '{603D3800-BD81-11D0-A3A5-00C04FD706EC}', '{603D3801-BD81-11D0-A3A5-00C04FD706EC}')] + [
    ('{A5E46E3A-8849-11D1-9D8C-00C04FC99D61}', 'shdocvw.dll'),
    ('{42AEDC87-2188-41FD-B9A3-0C966FEABEC1}', 'shdocvw.dll'),
    ('{EFA24E64-B078-11D0-89E4-00C04FC9E26E}', 'shdocvw.dll'),
    # MruLongList, which shell32's SHAddToRecentDocs creates; XP's shdocvw serves it (Wine's own
    # registration points at shell32, whose native file has no such class).
    ('{53BD6B4E-3780-4693-AFC3-7161C2F3EE9C}', 'shdocvw.dll'),
] + [(c, 'shell32.dll') for c in (
    '{26FDC864-BE88-46E7-9235-032D8EA5162E}', '{7EB5FBE4-2100-49E6-8593-17E130122F91}',
    '{5B4DAE26-B807-11D0-9815-00C04FD91972}', '{4622AD11-FF23-11D0-8D34-00A0C90F2719}',
    '{A2A9545D-A0C2-42B4-9708-A0B2BADD77C8}',  # Start menu pins (left column)
    '{7849596A-48EA-486E-8937-A2A3009F31A9}', '{D912F8CF-0396-4915-884E-FB425D32943B}',
    '{3F6953F0-5359-47FC-BD99-9F2CB95A62FD}', '{6D5313C0-8C62-11D1-B2CD-006097DF8C11}',
    '{1EBDCF80-A200-11D0-A3A4-00C04FD706EC}', '{3FC0B520-68A9-11D0-8D77-00C04FD70822}',
    '{7487CD30-F71A-11D0-9EA7-00805F714772}')] + [
    # Found with DllGetClassObject on the XP DLLs, as win4wine does: the folder
    # task pane (browseui) and Display Properties' pages (themeui).
    ('{3F4EEF80-BFE8-11D0-A3A5-00C04FD706EC}', 'browseui.dll')] + [(c, 'themeui.dll') for c in (
    '{8B4A02DB-97BB-4C1B-BE75-8827A7358CD0}', '{B12AE898-D056-4378-A844-6D393FE37956}',
    '{DD522ACC-F821-461A-A407-50B198B896DC}', '{4C892621-6757-4FE0-AD8C-A6301BE7FBA2}',
    '{ADB9F5A4-E73E-49B8-99B6-2FA317EF9DBC}', '{B7BBD408-F09C-4AA8-B65E-A00B8FE0F0B9}')]

SHELL32 = r'@%SystemRoot%\system32\SHELL32.dll,'
NAMESPACE_STRINGS = (
    ('{20D04FE0-3AEA-1069-A2D8-08002B30309D}', SHELL32 + '-9216', SHELL32 + '-22913'),
    ('{208D2C60-3AEA-1069-A2D7-08002B30309D}', SHELL32 + '-9217', SHELL32 + '-22912'),
    ('{645FF040-5081-101B-9F08-00AA002F954E}', SHELL32 + '-8964', SHELL32 + '-22915'),
    ('{450D8FBA-AD25-11D0-98A8-0800361B1103}', SHELL32 + '-9227', SHELL32 + '-22914'),
    ('{2227A280-3AEA-1069-A2DE-08002B30309D}', SHELL32 + '-9319', SHELL32 + '-12696'),
    ('{21EC2020-3AEA-1069-A2DD-08002B30309D}', SHELL32 + '-4161', SHELL32 + '-31361'),
)


class Reg:
    """Collects values and imports them in one regedit run per registry view."""
    def __init__(self):
        self.keys = {}

    def add(self, key, name, value, kind='REG_SZ'):
        self.keys.setdefault(key, []).append((name, value, kind))

    def text(self):
        def esc(s):
            return s.replace('\\', '\\\\').replace('"', '\\"')
        roots = {'HKCU': 'HKEY_CURRENT_USER', 'HKLM': 'HKEY_LOCAL_MACHINE', 'HKCR': 'HKEY_CLASSES_ROOT'}
        out = ['Windows Registry Editor Version 5.00', '']
        for key, values in self.keys.items():
            root, _, rest = key.partition('\\')
            out.append(f'[{roots[root]}\\{rest}]')
            for name, value, kind in values:
                lhs = '@' if name is None else f'"{esc(name)}"'
                if kind == 'REG_DWORD':
                    out.append(f'{lhs}=dword:{int(value):08x}')
                elif kind == 'REG_EXPAND_SZ':
                    data = (value + '\0').encode('utf-16le')
                    out.append(f'{lhs}=hex(2):' + ','.join(f'{b:02x}' for b in data))
                elif kind == 'REG_BINARY':
                    out.append(f'{lhs}=hex:' + ','.join(f'{b:02x}' for b in bytes.fromhex(value)))
                elif kind == 'REG_MULTI_SZ':
                    data = ''.join(v + '\0' for v in value).encode('utf-16le') + b'\0\0'
                    out.append(f'{lhs}=hex(7):' + ','.join(f'{b:02x}' for b in data))
                else:
                    out.append(f'{lhs}="{esc(value)}"')
            out.append('')
        return '\r\n'.join(out) + '\r\n'


# XP's Start menu folders of these items, in the media's language: the names
# XP's setup gives them (COMMUNIC.INF's and MULTIMED.INF's ProfileItems, which
# prefix/xp_components.py follows for the accessories). Prefixes made before
# had them in English folders on Japanese XP too, beside XP's own.
PROGRAMS = r'C:\ProgramData\Microsoft\Windows\Start Menu\Programs'
ACCESSORY_FOLDERS = {
    'ja': {'communications': 'アクセサリ\\通信', 'entertainment': 'アクセサリ\\エンターテイメント'},
    'en': {'communications': 'Accessories\\Communications', 'entertainment': 'Accessories\\Entertainment'},
}
OLD_ACCESSORY_LINKS = ('Accessories/Communications/Network Connections.lnk',
                       'Accessories/Communications/Wireless Network Connection.lnk',
                       'Accessories/Entertainment/Windows Media Player.lnk')


def accessory_link(assets, prefix, kind, name):
    """The path of the Start menu item NAME in XP's folder KIND
    (ACCESSORY_FOLDERS); the item's old English one goes where XP's is another."""
    folder = ACCESSORY_FOLDERS[media.language(assets)][kind]
    if not folder.startswith('Accessories'):
        programs = prefix / 'drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs'
        for old in OLD_ACCESSORY_LINKS:
            if old.endswith('/' + name):
                (programs / old).unlink(missing_ok=True)
                for parent in ((programs / old).parent, (programs / old).parent.parent):
                    try:
                        parent.rmdir()
                    except OSError:
                        pass
    return PROGRAMS + '\\' + folder + '\\' + name


def save_shortcut(wine, prefix, env, link, target, arguments='', directory='', icon='', description=''):
    """Create an XP Start menu link with the Shell Link API."""
    helper = BIN / 'linux-links.exe'
    overrides = env.get('WINEDLLOVERRIDES', '')
    link_env = dict(env, WINEDLLOVERRIDES=(overrides + ';' if overrides else '') + 'winemenubuilder.exe=d',
                    WINEPREFIX=str(prefix))
    line = '\t'.join((link, target, arguments, directory, icon, description)) + '\n'
    result = subprocess.run([wine, str(helper)], env=link_env, input=line, capture_output=True, text=True,
                            encoding='utf-8', timeout=60)
    if result.returncode or any(item.startswith('fail ') for item in result.stdout.splitlines()):
        raise RuntimeError(f'Could not create {link}: {result.stdout.strip()} {result.stderr.strip()}')


def ie_registry(r):
    r.add(r'HKCU\Software\Wine\DllOverrides', 'iexplore.exe', 'native')
    for dll in NATIVE + IE_NATIVE:
        r.add(r'HKCU\Software\Wine\AppDefaults\iexplore.exe\DllOverrides', dll, 'native')
    # IE6's engine registers itself with regsvr32 (install_ie); an environment
    # override would also reach Wine's 64-bit helpers, which have no native DLLs.
    for dll in IE_NATIVE:
        r.add(r'HKCU\Software\Wine\AppDefaults\regsvr32.exe\DllOverrides', dll, 'native,builtin')
    main = r'HKCU\Software\Microsoft\Internet Explorer\Main'
    # IE6 cannot open today's HTTPS sites: start on a blank page, and do not
    # ask to become the default browser (the Linux browser opens web links).
    r.add(main, 'Start Page', 'about:blank')
    r.add(main, 'Check_Associations', 'no')
    # XP's setup turns off IE's update check (HIVEDEF.INF); without this a
    # start without an address goes to microsoft.com's page of 2001.
    r.add(main, 'NoUpdateCheck', '1', 'REG_DWORD')
    # No first-run or "update finished" page (it needs microsoft.com of 2008).
    r.add(main, 'RunOnceHasShown', '1', 'REG_DWORD')
    r.add(main, 'RunOnceComplete', '1', 'REG_DWORD')
    r.add(main, 'DisableFirstRunCustomize', '1', 'REG_DWORD')
    # Wine registers its own IE's version (11); IE6's About box and pages read it.
    r.add(r'HKLM\Software\Microsoft\Internet Explorer', 'Version', '6.0.2900.5512')
    r.add(r'HKLM\Software\Microsoft\Internet Explorer', 'Build', '62900.5512')
    # Its icon on the desktop, which XP's Start menu setting hides by default.
    r.add(r'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel',
          '{871C5380-42A0-1069-A2EA-08002B30309D}', '0', 'REG_DWORD')
    # IE opens its windows in its own process, where its engine is native
    # (XP's default hands them to the shell's process).
    r.add(r'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\BrowseNewProcess', 'BrowseNewProcess', 'yes')
    return r


def registry():
    """The 32-bit view registry profile: XP Explorer is a 32-bit process."""
    r = Reg()
    cu = 'HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\'
    advanced = cu + r'Explorer\Advanced'
    r.add(r'HKCU\Software\Wine', 'Version', 'winxp')
    r.add(r'HKCU\Software\Wine\Drivers', 'Graphics', 'x11')
    r.add(r'HKCU\Software\Wine\DllOverrides', 'win4wine-controls', 'builtin')
    for dll in ('mscoree', 'mshtml'):
        r.add(r'HKCU\Software\Wine\DllOverrides', dll, '')
    # XP's Internet Explorer 6 (and our Linux browser stand-in, helpers/iexplore.c,
    # also named iexplore.exe) instead of Wine's; IE6's engine is native in it only.
    ie_registry(r)
    for dll in NATIVE:
        r.add(r'HKCU\Software\Wine\DllOverrides', dll, 'builtin')
        r.add(r'HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides', dll, 'native')
    for dll in NATIVE + tuple(c.rsplit('.', 1)[0] if c.endswith('.dll') else c for c in CPL):
        r.add(r'HKCU\Software\Wine\AppDefaults\rundll32.exe\DllOverrides', dll, 'native,builtin')
    for cpl in CPL:
        name = cpl.rsplit('.', 1)[0] if cpl.endswith('.dll') else cpl
        r.add(r'HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides', name, 'native')
    # Our Start menu helper drives XP's own Start panel settings and pins.
    for dll in ('shell32', 'shlwapi', 'comctl32', 'linkinfo', 'shdocvw', 'browseui'):
        r.add(r'HKCU\Software\Wine\AppDefaults\startmenu.exe\DllOverrides', dll, 'native')
    r.add(advanced, 'ListviewShadow', '1', 'REG_DWORD')
    r.add(advanced, 'TaskbarSizeMove', '0', 'REG_DWORD')
    # XP's task pane on the left of folder windows ("Use common tasks in folders").
    r.add(advanced, 'WebView', '1', 'REG_DWORD')
    r.add(advanced, 'Start_ShowRun', '1', 'REG_DWORD')
    r.add(advanced, 'Start_ShowNetPlaces', '1', 'REG_DWORD')
    # XP's own list of most used programs stays empty under Wine; the pins of
    # startmenu.exe recent stand in for it (scripts/pins.py), without empty rows.
    # StartMenuInit: XP's first logon would clear the usage data and the pins.
    r.add(advanced, 'Start_MinMFU', '0', 'REG_DWORD')
    r.add(advanced, 'StartMenuInit', '2', 'REG_DWORD')
    r.add(cu + r'Policies\Explorer', 'NoSimpleStartMenu', '0', 'REG_DWORD')
    r.add(cu + 'Explorer', 'Logon User Name', USER)
    r.add(r'HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon', 'LogonType', '1', 'REG_DWORD')
    r.add(r'HKCU\Control Panel\Desktop', 'UserPreferencesMask', 'be3e0780', 'REG_BINARY')
    # XP's shell32 registers this key itself (Open With's lists); XP Explorer's
    # Start menu reads it too, and its AddRemoveApps/AddRemoveNames values.
    associations = r'HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\FileAssociation'
    r.add(associations, 'KillList', '%1;explorer.exe;dvdplay.exe;mplay32.exe;msohtmed.exe;quikview.exe;'
          'rundll.exe;rundll32.exe;taskman.exe;bck32api.dll;')
    r.add(associations, 'CutList', ['Application File', 'MFC Application'], 'REG_MULTI_SZ')
    # XP's .theme files name their visual style with %ResourceDir%.
    r.add(r'HKLM\System\CurrentControlSet\Control\Session Manager\Environment', 'ResourceDir',
          r'%SystemRoot%\resources', 'REG_EXPAND_SZ')
    r.add(r'HKCU\Control Panel\Desktop', 'LogPixels', '96', 'REG_DWORD')
    r.add(r'HKCU\Control Panel\Desktop', 'Wallpaper', rf'C:\users\{USER}\AppData\Local\Microsoft\Wallpaper1.bmp')
    r.add(r'HKCU\Control Panel\Desktop', 'WallpaperStyle', '2')
    r.add(r'HKCU\Control Panel\Desktop', 'TileWallpaper', '0')
    for suffix in ('Shell Folders', 'User Shell Folders'):
        r.add(cu + 'Explorer\\' + suffix, 'Personal', 'H:\\')
    # Our notification area icons start with the shell, as XP's systray.exe did.
    r.add(cu + 'Run', 'XPTray', r'C:\xp\bin\xptray.exe')
    for clsid, name, tip in NAMESPACE_STRINGS:
        r.add('HKCR\\CLSID\\' + clsid, 'LocalizedString', name, 'REG_EXPAND_SZ')
        r.add('HKCR\\CLSID\\' + clsid, 'InfoTip', tip, 'REG_EXPAND_SZ')
    r.add(r'HKCR\CLSID\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\DefaultIcon', None, r'C:\xp\xp-explorer.exe,0')
    r.add(r'HKCR\CLSID\{450D8FBA-AD25-11D0-98A8-0800361B1103}\DefaultIcon', None,
          r'%SystemRoot%\system32\mydocs.dll,0', 'REG_EXPAND_SZ')
    for file_type in ('exefile', 'lnkfile'):
        r.add('HKCR\\' + file_type + r'\shellex\ContextMenuHandlers\StartMenuPin', None,
              '{A2A9545D-A0C2-42B4-9708-A0B2BADD77C8}')
    for clsid, dll in SERVERS:
        r.add('HKCR\\CLSID\\' + clsid + '\\InprocServer32', None, dll)
        r.add('HKCR\\CLSID\\' + clsid + '\\InprocServer32', 'ThreadingModel', 'Apartment')
    r.add(r'HKCR\CLSID\{D969A300-E7FF-11d0-A93B-00A0C90F2719}', 'flags', '0', 'REG_DWORD')
    r.add(r'HKCR\Folder\shell\open\command', None, r'C:\xp\xp-explorer.exe /idlist,%I,%L')
    r.add(r'HKCR\Folder\shell\explore\command', None, r'C:\xp\xp-explorer.exe /e,/idlist,%I,%L')
    explore = r'HKCR\Folder\shell\explore'
    r.add(explore, 'BrowserFlags', '34', 'REG_DWORD')
    r.add(explore, 'ExplorerFlags', '33', 'REG_DWORD')
    r.add(explore + r'\ddeexec', None, '[ExploreFolder("%l", %I, %S)]')
    r.add(explore + r'\ddeexec', 'NoActivateHandler', '')
    r.add(explore + r'\ddeexec\application', None, 'Folders')
    r.add(explore + r'\ddeexec\topic', None, 'AppProperties')
    for extension in ('.exe', '.com'):
        r.add('HKCR\\' + extension, None, 'exefile')
    return r


def wine_lib(wine):
    return Path(shutil.which(wine) or wine).resolve().parent.parent / 'lib/wine'


def patched(wine):
    """A Wine built with win4wine's patches (wine/build.sh) brings its themed controls module."""
    return (wine_lib(wine) / 'i386-windows/win4wine-controls.dll').is_file()


# Classes taken from XP's own self-registration (scripts/xpreg.py): the Start
# menu's Internet and E-mail items (shdocvw) and their icon extractor.
XP_CLASSES = {
    # The Start menu's Internet, E-mail, Search, Help and Support and Run items.
    'shell32.dll': ('{2559a1f4-21d7-11d4-bdaf-00c04f60b9f0}', '{2559a1f5-21d7-11d4-bdaf-00c04f60b9f0}',
                    '{2559a1f0-21d7-11d4-bdaf-00c04f60b9f0}', '{2559a1f1-21d7-11d4-bdaf-00c04f60b9f0}',
                    '{2559a1f3-21d7-11d4-bdaf-00c04f60b9f0}',
                    '{25585dc7-4da0-438d-ad04-e42c8d2d64b9}',
                    # ShellTreeWalker, which folder windows ask for, and the history of
                    # a folder view, saved when a window navigates back or closes.
                    '{95ce8412-7027-11d1-b879-006008059382}', '{7febaf7c-18cf-11d2-993f-00a0c91f3880}'),
    # The desktop's Internet icon (it opens Internet Explorer 6) and ShellWindows,
    # which IE6 asks for; Wine registers both to its own ieframe.dll.
    'shdocvw.dll': ('{871c5380-42a0-1069-a2ea-08002b30309d}', '{9ba05972-f6a8-11cf-a442-00a0c90a8f39}'),
}


def xp_registrations(assets):
    """XP's own registry entries for XP_CLASSES, as .reg text."""
    import xpreg
    lines = ['Windows Registry Editor Version 5.00', '']
    for dll, classes in XP_CLASSES.items():
        # XP Explorer is C:\xp\xp-explorer.exe here; Wine's explorer.exe has no such resources.
        renames = ((r'C:\windows\explorer.exe', r'C:\xp\xp-explorer.exe'), ('@explorer.exe,', r'@C:\xp\xp-explorer.exe,'),
                   # XP's setup defines this string as IE's command line.
                   ('%MSIEXPLORE%', r'"%ProgramFiles%\Internet Explorer\iexplore.exe"'))
        for key, values in xpreg.convert(xpreg.reginst(assets / 'system32' / dll), dll, classes, renames).items():
            lines += [f'[{key}]', *values, '']
    # The association element behind them, which XP's shell32 registers itself.
    lines += [r'[HKEY_CLASSES_ROOT\CLSID\{3c81e7fa-1f3b-464a-a350-114a25beb2a2}\InProcServer32]',
              '@="shell32.dll"', '"ThreadingModel"="Apartment"', '']
    return '\r\n'.join(lines) + '\r\n'


def stage(prefix):
    """Put XP's shell DLLs back in syswow64. Wine may restore its own files
    there when it updates the prefix; run this with the wineserver stopped,
    since the next wineserver maps these files as KnownDlls."""
    system = prefix / 'drive_c/windows/syswow64'
    for name in NATIVE:
        source = prefix / f'drive_c/xp/native/{name}.dll'
        target = system / f'{name}.dll'
        if source.is_file() and not same(source, target):
            temp = target.with_name(f'.{name}.xp')
            shutil.copyfile(source, temp)
            temp.replace(target)
    # XP's Internet Explorer 6 where the shell starts it, with its engine and
    # XP's common controls beside it (see install_ie); without it, our stand-in
    # (helpers/iexplore.c), which opens the Linux browser.
    ie = prefix / 'drive_c/xp/ie'
    sources = sorted(ie.iterdir()) if (ie / 'iexplore.exe').is_file() else \
        [p for p in (prefix / 'drive_c/xp/bin/iexplore.exe',) if p.is_file()]
    for folder in ('Program Files', 'Program Files (x86)'):
        target = prefix / 'drive_c' / folder / 'Internet Explorer'
        if not target.is_dir():
            continue
        for source in sources:
            if not same(source, target / source.name):
                shutil.copyfile(source, target / source.name)
    # XP's shell32 runs Control Panel items with C:\windows\rundll32.exe.
    windows = prefix / 'drive_c/windows'
    if (system / 'rundll32.exe').is_file() and not (windows / 'rundll32.exe').is_file():
        shutil.copyfile(system / 'rundll32.exe', windows / 'rundll32.exe')
    # ... and with XP's common controls 6 beside it, which Wine patch 0153 lets
    # shell processes load from their own folder: Luna tabs and buttons.
    xp_controls = prefix / 'drive_c/xp/comctl32.dll'
    if xp_controls.is_file() and (prefix / '.patched-wine').is_file():
        target = windows / 'comctl32.dll'
        if not same(xp_controls, target):
            shutil.copyfile(xp_controls, target)
    # XP's Display Properties and the shell style of the task pane (classic theme).
    for name in CPL + ('shellstyle.dll',):
        source = prefix / 'drive_c/xp/native' / name
        target = system / name
        if source.is_file() and not same(source, target):
            temp = target.with_name(f'.{name}.xp')
            shutil.copyfile(source, temp)
            temp.replace(target)
    if (prefix / '.patched-wine').is_file():
        return
    # Wine's x86 common controls 6 assembly can be loaded only as native in
    # XP Explorer (where comctl32 is native) and fails there; without it the
    # shell's modules fall back to XP's v6 in syswow64. 32-bit Wine programs
    # still get Wine's builtin comctl32 (load order "b").
    winsxs = prefix / 'drive_c/windows/winsxs'
    for path in list(winsxs.glob('x86_microsoft.windows.common-controls_*_6.0.*')) + \
                list(winsxs.glob('manifests/x86_microsoft.windows.common-controls_*_6.0.*')):
        shutil.rmtree(path) if path.is_dir() else path.unlink()


# Bumped when xp_defaults() changes; xp.sh runs it again on existing prefixes.
DEFAULTS_VERSION = '13'
EXPLORER = r'SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer'
# HIVESFT.INF's item of My Network Places whose class nothing here registers: it
# showed without a name, with a generic icon.
BLANK_NETWORK_ITEM = EXPLORER + r'\NetworkNeighborhood\NameSpace\{3c5c43a3-9ce9-4a9b-9699-2ac0cf6cc4bf}'
# Wine's Unix root folder ("/"), a desktop item of Wine's shell namespace
UNIX_ROOT = '{9D20AAE8-0625-44B0-9CA7-71889C2254D9}'
IMAGES = ('.bmp', '.dib', '.gif', '.jpg', '.jpeg', '.jpe', '.jfif', '.png', '.tif', '.tiff', '.ico', '.emf', '.wmf')
IMAGE_PROGIDS = ('Paint.Picture', 'giffile', 'jpegfile', 'pjpegfile', 'pngfile', 'TIFImage.Document',
                 'emffile', 'wmffile')
WMP_EXTENSIONS = ('.aif', '.aifc', '.aiff', '.asf', '.asx', '.avi', '.cda', '.dvr-ms', '.ivf', '.m1v',
                  '.m3u', '.mid', '.midi', '.mp2', '.mp2v', '.mp3', '.mpa', '.mpe', '.mpeg', '.mpg', '.mpv2',
                  '.rmi', '.snd', '.wav', '.wax', '.wm', '.wma', '.wmd', '.wmp', '.wms', '.wmv', '.wmx', '.wmz',
                  '.wvx')
# Folder customizations as XP's setup writes them (desktop.ini); names and icons
# from XP's shell32.dll (strings 21779, 21790; icon 237, 21) and mydocs.dll (101).
FOLDER_INIS = {
    'Pictures': ('@%SystemRoot%\\system32\\shell32.dll,-21779', r'%SystemRoot%\system32\mydocs.dll', -101),
    'Music': ('@%SystemRoot%\\system32\\shell32.dll,-21790', r'%SystemRoot%\system32\shell32.dll', -237),
    'AppData/Roaming/Microsoft/Windows/Recent': (None, r'%SystemRoot%\system32\shell32.dll', -21),
    # The public folders (in the prefix), with XP's names for them.
    '../Public/Documents': ('@%SystemRoot%\\system32\\shell32.dll,-21785', None, None),
    '../Public/Music': ('@%SystemRoot%\\system32\\shell32.dll,-28995', r'%SystemRoot%\system32\shell32.dll', -237),
    '../Public/Pictures': ('@%SystemRoot%\\system32\\shell32.dll,-28997', r'%SystemRoot%\system32\mydocs.dll', -101),
}


def folder_ini(name, icon_file, icon_index):
    """XP's own desktop.ini: XP reads IconFile and IconIndex (IconResource is
    for later Windows)."""
    lines = ['[.ShellClassInfo]']
    if name:
        lines.append(f'LocalizedResourceName={name}')
    if icon_file:
        lines += [f'IconResource={icon_file},{icon_index}', f'IconFile={icon_file}', f'IconIndex={icon_index}']
    return '\r\n'.join(lines) + '\r\n'


def set_dos_attributes(path, attributes):
    """Wine keeps DOS attributes in the user.DOSATTRIB extended attribute."""
    try:
        os.setxattr(path, 'user.DOSATTRIB', f'0x{attributes:x}'.encode())
    except OSError:
        pass


def xp_defaults(assets, prefix, wine, folders=True):
    """XP's own defaults for the shell, from the user's files: its sounds
    (Windows\\Media and HIVEDEF.INF's sound scheme), HIVESFT.INF's Explorer
    settings, shimgvw.dll's image handlers and XP's folder icons (FOLDERS:
    win4wine's session marks its own folders, never the user's Linux ones)."""
    import xpreg
    media = assets / 'media'
    if media.is_dir():
        target = prefix / 'drive_c/windows/Media'
        target.mkdir(exist_ok=True)
        for wav in media.iterdir():
            shutil.copyfile(wav, target / wav.name)
    # Every class XP's shell32 registers itself (its REGINST: Namespace Walker for
    # the picture viewer, ...), then XP_CLASSES from the other DLLs over them.
    shell32 = assets / 'system32/shell32.dll'
    module = {'_SYS_MOD_PATH': r'%SystemRoot%\system32\shell32.dll', '_MOD_PATH': r'%SystemRoot%\system32\shell32.dll'}
    texts = [xpreg.hive_entries(xpreg.reginst(shell32), 'HKCR', ('CLSID',), extra=module,
                                renames=((r'C:\windows\explorer.exe', r'C:\xp\xp-explorer.exe'),
                                         ('%MSIEXPLORE%', r'"%ProgramFiles%\Internet Explorer\iexplore.exe"'))),
             xp_registrations(assets)]
    inf = assets / 'inf'
    if (inf / 'hivedef.inf').is_file():
        hivedef = xpreg.read_inf(inf / 'hivedef.inf')
        # Not "User Shell Folders": the user's folders are their Linux ones.
        texts.append(xpreg.hive_entries(hivedef, 'HKCU', ('AppEvents', r'Control Panel\Sound',
                                                           EXPLORER.replace('SOFTWARE', 'Software')),
                                        (EXPLORER.replace('SOFTWARE', 'Software') + r'\User Shell Folders',)))
    # Folder Options' Advanced settings, Performance Options' visual effects
    # and the classic Start menu's options list what shell32 registers under
    # these keys (its REGINST, in the code page of XP's language), with their
    # defaults: XP's My Computer leaves out Control Panel unless the option
    # is checked (HideMyComputerIcons).
    import media
    encoding = 'cp932' if media.language(assets) == 'ja' else 'cp1252'
    texts.append(xpreg.hive_entries(xpreg.reginst(shell32, encoding), 'HKLM',
                                    tuple(EXPLORER + '\\' + key for key in
                                          ('Advanced', 'VisualEffects', 'StartMenu', 'HideMyComputerIcons')),
                                    extra=module))
    if (inf / 'hivesft.inf').is_file():
        hivesft = xpreg.read_inf(inf / 'hivesft.inf')
        # Controls Folder\Desk: with its page handler, XP's Display Properties
        # applies visual styles and color schemes (themeui's ApplyPressed).
        texts.append(xpreg.hive_entries(hivesft, 'HKLM', (EXPLORER, r'SOFTWARE\Microsoft\Windows\CurrentVersion\Shell Extensions',
                                                          r'SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\Desk'),
                                        (EXPLORER + r'\Shell Folders', EXPLORER + r'\User Shell Folders',
                                         BLANK_NETWORK_ITEM)))
    # Prefixes made before it was left out have it.
    texts.append(f'Windows Registry Editor Version 5.00\r\n\r\n[-HKEY_LOCAL_MACHINE\\{BLANK_NETWORK_ITEM}]\r\n')
    # Prefixes made before these shell classes were included need them too.
    # In particular, XP's Start menu Run item is registered as a shell class;
    # without it, clicking Run... tries to create a shortcut instead.
    texts.append(xp_registrations(assets))
    shimgvw = assets / 'shell/shimgvw.dll'
    if shimgvw.is_file():
        native = prefix / 'drive_c/xp/native'
        shutil.copyfile(shimgvw, native / 'shimgvw.dll')
        module = {'_SYS_MOD_PATH': r'%SystemRoot%\system32\shimgvw.dll', '_MOD_PATH': r'%SystemRoot%\system32\shimgvw.dll'}
        text = xpreg.reginst(shimgvw)
        texts += [xpreg.hive_entries(text, root, ('',), extra=module) for root in ('HKCR', 'HKLM')]
        r = Reg()
        # XP's image handlers apply to files whose type is perceived as an image.
        for extension in IMAGES:
            r.add('HKCR\\' + extension, 'PerceivedType', 'image')
        for program in ('xp-explorer.exe', 'rundll32.exe', 'regsvr32.exe'):
            r.add(rf'HKCU\Software\Wine\AppDefaults\{program}\DllOverrides', 'shimgvw', 'native,builtin')
        texts.append(r.text())
        shutil.copyfile(shimgvw, prefix / 'drive_c/windows/syswow64/shimgvw.dll')
    # Wine's Unix root folder is not one of XP's desktop items; XP's Explorer
    # reads these keys for its two Start menu styles (as win4wine's prefix).
    r = Reg()
    for style in ('NewStartPanel', 'ClassicStartMenu'):
        r.add(r'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons' + '\\' + style,
              UNIX_ROOT, '1', 'REG_DWORD')
    texts.append(r.text())
    # XP's system icons (IDI_APPLICATION and the message box icons) are read
    # from XP's user32.dll as data (win4wine patch 0145), under a name that is
    # not taken for the loaded user32.
    user32 = assets / 'resources/user32.dll'
    if user32.is_file():
        (prefix / 'drive_c/xp/res').mkdir(parents=True, exist_ok=True)
        shutil.copyfile(user32, prefix / 'drive_c/xp/res/user32-xp.dll')
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all')
    with tempfile.TemporaryDirectory() as temp:
        reg = Path(temp) / 'defaults.reg'
        for text in texts:
            reg.write_text(text, encoding='utf-16')
            subprocess.run([wine, r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(reg).replace('/', '\\')],
                           env=env, check=True)
    # shimgvw's image preview control ("Preview Class") is in its ATL registry
    # script, which only its DllRegisterServer applies, as XP's setup ran it.
    if shimgvw.is_file():
        # It writes a printto command only where there is none, and Wine before
        # patch 0164 stored half of it: those go first.
        with tempfile.TemporaryDirectory() as temp:
            reg = Path(temp) / 'image-printto.reg'
            reg.write_text('Windows Registry Editor Version 5.00\r\n\r\n' +
                           ''.join(f'[-HKEY_CLASSES_ROOT\\{progid}\\shell\\printto]\r\n\r\n' for progid in IMAGE_PROGIDS),
                           encoding='utf-16')
            subprocess.run([wine, r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(reg).replace('/', '\\')],
                           env=env, check=True)
        subprocess.run([wine, r'C:\windows\syswow64\regsvr32.exe', '/s', r'C:\windows\system32\shimgvw.dll'], env=env)
    # XP's names and icons for My Pictures, My Music and My Recent Documents:
    # a desktop.ini (hidden, system) in a folder marked system. An existing
    # desktop.ini is left alone.
    home = prefix / f'drive_c/users/{USER}'
    for folder, (name, icon_file, icon_index) in FOLDER_INIS.items() if folders else ():
        path = (home / folder).resolve()
        if not path.is_dir():
            continue
        ini = path / 'desktop.ini'
        text = folder_ini(name, icon_file, icon_index)
        # Ours from an earlier version is updated; the user's own is left alone.
        old = ini.read_bytes() if ini.exists() else b''
        if not old or old.startswith((b'[.ShellClassInfo]\r\nLocalizedResourceName=@%SystemRoot%',
                                      b'[.ShellClassInfo]\r\nIconResource=%SystemRoot%')):
            ini.write_text(text, encoding='latin-1')
        set_dos_attributes(ini, 0x6)
        set_dos_attributes(path, 0x4)
    # XP's icon cache keeps the folders' old icons: it is rebuilt.
    (home / 'AppData/Local/IconCache.db').unlink(missing_ok=True)
    save_shortcut(wine, prefix, env, accessory_link(assets, prefix, 'communications', 'Network Connections.lnk'),
                  r'C:\xp\bin\xptray.exe', 'connections', r'C:\xp\bin', r'C:\xp\tray\netshell.dll',
                  'View and manage network connections')
    save_shortcut(wine, prefix, env, accessory_link(assets, prefix, 'communications', 'Wireless Network Connection.lnk'),
                  r'C:\xp\bin\xptray.exe', 'wireless', r'C:\xp\bin', r'C:\xp\tray\netshell.dll',
                  'Choose an available wireless network')
    (prefix / '.xp-defaults').write_text(DEFAULTS_VERSION + '\n')


def install_ie(assets, prefix, wine):
    """XP's Internet Explorer 6 for the desktop's Internet icon: its files go
    to C:\\xp\\ie (stage() puts them beside the shell's iexplore.exe) and its
    engine registers itself, as XP's setup does (regsvr32)."""
    source = assets / 'ie'
    if not (source / 'iexplore.exe').is_file():
        return
    ie = prefix / 'drive_c/xp/ie'
    ie.mkdir(parents=True, exist_ok=True)
    for path in source.iterdir():
        shutil.copyfile(path, ie / path.name)
    controls = prefix / 'drive_c/xp/comctl32.dll'
    if controls.is_file():
        shutil.copyfile(controls, ie / 'comctl32.dll')
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree=')
    # Bring the prefix up to date with this Wine first.
    subprocess.run([wine, 'wineboot', '-u'], env=env)
    wineserver = str(Path(shutil.which(wine) or wine).resolve().with_name('wineserver'))
    # Then with the wineserver stopped (KnownDlls), XP's files go in place.
    subprocess.run([wineserver, '-k'], env=env)
    subprocess.run([wineserver, '-w'], env=env)
    stage(prefix)
    folder = r'C:\Program Files\Internet Explorer'
    with tempfile.TemporaryDirectory() as temp:
        reg = Path(temp) / 'ie.reg'
        for text in (ie_registry(Reg()).text(), xp_registrations(assets)):
            reg.write_text(text, encoding='utf-16')
            subprocess.run([wine, r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(reg).replace('/', '\\')],
                           env=env, check=True)
    for dll in IE_REGISTER:
        subprocess.run([wine, r'C:\windows\syswow64\regsvr32.exe', '/s', f'{folder}\\{dll}'], env=env)
    install_wmp(assets, prefix, wine, env)
    # Wine's updates (wineboot) register Wine's own mshtml and wmp again: xp.sh
    # runs this again when the Wine build differs from the one recorded here.
    (prefix / '.ie-installed').write_text(wine_build(wine) + '\n')


WMP_REGISTER = ('wmp.dll', 'wmpdxm.dll', 'wmpshell.dll', 'wmpasf.dll', 'mpvis.dll', 'wmpcore.dll',
                'qasf.dll', 'wmvcore.dll')


def install_wmp(assets, prefix, wine, env):
    """Windows Media Player 9 from the user's ISO, beside its wmplayer.exe, with
    what XP's setup did: wmp.inf's registry (InstallWMP7 and the per user
    PerUserStub), its DLLs' self-registration, Open With and Play verbs, and a
    Start menu shortcut. Wine's own DirectShow (quartz, with GStreamer) plays
    the media."""
    import xpreg
    source = assets / 'wmp'
    if not (source / 'wmplayer.exe').is_file():
        return
    for folder in ('Program Files', 'Program Files (x86)'):
        target = prefix / 'drive_c' / folder / 'Windows Media Player'
        target.mkdir(parents=True, exist_ok=True)
        for path in source.iterdir():
            shutil.copyfile(path, target / path.name)
    # wmplayer.exe looks for setup_wm.exe in the current directory and the system
    # directories (XP's setup puts it in system32), not beside itself, and quits
    # silently when it is not there. The 32-bit player's system directory is syswow64.
    shutil.copyfile(source / 'setup_wm.exe', prefix / 'drive_c/windows/syswow64/setup_wm.exe')
    r = Reg()
    natives = [p.stem for p in source.glob('*.dll')]
    r.add(r'HKCU\Software\Wine\DllOverrides', 'wmplayer.exe', 'native')
    for program in ('wmplayer.exe', 'setup_wm.exe', 'unregmp2.exe', 'mplayer2.exe', 'regsvr32.exe'):
        for dll in natives:
            r.add(rf'HKCU\Software\Wine\AppDefaults\{program}\DllOverrides', dll,
                  'native,builtin' if program == 'regsvr32.exe' else 'native')
    # Its window is HTML: it needs IE6's engine, as iexplore.exe does (without it
    # the player starts, finds no mshtml and ends without a window).
    # urlmon and wininet also load for wmvcore.dll, beside the player and not in
    # IE's folder: Wine's own serve it there.
    for dll in IE_NATIVE:
        r.add(r'HKCU\Software\Wine\AppDefaults\wmplayer.exe\DllOverrides', dll,
              'native,builtin' if dll in ('urlmon', 'wininet') else 'native')
    texts = [r.text()]
    inf = xpreg.read_inf(source / 'wmp.inf')
    folder = r'%ProgramFiles%\Windows Media Player'
    # wmp.inf's system32 files are beside wmplayer.exe here.
    dirs = {'11': folder, '16422': '%ProgramFiles%', '49001': '%ProgramFiles%', '49301': folder,
            '24': 'C:', '10': '%SystemRoot%'}
    runonce = (r'Software\Microsoft\Windows\CurrentVersion\RunOnce',)
    for root in ('HKLM', 'HKCR', 'HKCU'):
        texts.append(xpreg.hive_entries(inf, root, ('',), runonce, extra=dirs, install=('InstallWMP7', 'PerUserStub')))
    with tempfile.TemporaryDirectory() as temp:
        reg = Path(temp) / 'wmp.reg'
        for text in texts:
            reg.write_text(text, encoding='utf-16')
            subprocess.run([wine, r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(reg).replace('/', '\\')],
                           env=env, check=True)
    for dll in WMP_REGISTER:
        subprocess.run([wine, r'C:\windows\syswow64\regsvr32.exe', '/s',
                        rf'C:\Program Files (x86)\Windows Media Player\{dll}'], env=env)
    r = Reg()
    # No first-run wizard: XP set this up on the first logon. After wmp.inf's
    # PerUserStub, which writes AcceptedPrivacyStatement 0 and so starts setup_wm.
    preferences = r'HKCU\Software\Microsoft\MediaPlayer\Preferences'
    r.add(preferences, 'AcceptedPrivacyStatement', '1', 'REG_DWORD')
    r.add(preferences, 'FirstTime', '1', 'REG_DWORD')
    player = r'"%ProgramFiles%\Windows Media Player\wmplayer.exe"'
    r.add(r'HKCR\Applications\wmplayer.exe\shell\open\command', None, player + r' /Open "%1"',
          'REG_EXPAND_SZ')
    r.add(r'HKCR\Applications\wmplayer.exe\shell\play\command', None, player + r' /Play "%1"',
          'REG_EXPAND_SZ')
    for media_type in ('audio', 'video'):
        verb = rf'HKCR\SystemFileAssociations\{media_type}\shell\play'
        r.add(verb, 'MUIVerb', 'Play with Windows Media Player')
        r.add(verb + r'\command', None, player + r' /Play "%1"', 'REG_EXPAND_SZ')
    # wmp.inf's media icon, expandable: XP's setup writes the folder's path
    # there, and the shell does not expand %ProgramFiles% in a REG_SZ.
    for key in (r'SystemFileAssociations\audio', r'SystemFileAssociations\video', r'Applications\wmplayer.exe'):
        r.add(rf'HKCR\{key}\DefaultIcon', None, r'%ProgramFiles%\Windows Media Player\wmplayer.exe,-120',
              'REG_EXPAND_SZ')
    for extension in WMP_EXTENSIONS:
        r.add(rf'HKCR\{extension}\OpenWithList\wmplayer.exe', None, '')
    with tempfile.TemporaryDirectory() as temp:
        reg = Path(temp) / 'wmp-shell.reg'
        reg.write_text(r.text(), encoding='utf-16')
        subprocess.run([wine, r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(reg).replace('/', '\\')],
                       env=env, check=True)
    player_path = r'C:\Program Files\Windows Media Player'
    save_shortcut(wine, prefix, env, accessory_link(assets, prefix, 'entertainment', 'Windows Media Player.lnk'),
                  player_path + r'\wmplayer.exe', directory=player_path, icon=player_path + r'\wmplayer.exe',
                  description='Windows Media Player')


def wine_build(wine):
    """An identifier of the Wine build: win4wine's patch digest, or the version."""
    install = Path(shutil.which(wine) or wine).resolve().parents[1]
    # "+media3": IE6, Windows Media Player 9 and its Start menu integration.
    if (install / 'win4wine-patches').is_file():
        return (install / 'win4wine-patches').read_text().strip() + '+media3'
    return subprocess.run([wine, '--version'], capture_output=True, text=True).stdout.strip() + '+media3'


def wallpaper(assets, prefix, size=None):
    """XP converts its JPEG wallpaper to Wallpaper1.bmp; do the same with GdkPixbuf.
    Wine's desktop only centres the bitmap, so it is stretched here to SIZE."""
    source = assets / 'web/wallpaper/bliss.jpg'
    target = prefix / f'drive_c/users/{USER}/AppData/Local/Microsoft/Wallpaper1.bmp'
    if not source.is_file():
        return
    import gi
    gi.require_version('GdkPixbuf', '2.0')
    from gi.repository import GdkPixbuf
    target.parent.mkdir(parents=True, exist_ok=True)
    image = GdkPixbuf.Pixbuf.new_from_file(str(source))
    if size:
        image = image.scale_simple(size[0], size[1], GdkPixbuf.InterpType.BILINEAR)
    image.savev(str(target), 'bmp', [], [])
    bliss = prefix / 'drive_c/windows/Web/Wallpaper/Bliss.jpg'
    bliss.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, bliss)
    # XP's "Windows XP" theme (Luna.theme) names %WinDir%web\wallpaper\Bliss.bmp.
    if not bliss.with_suffix('.bmp').is_file():
        GdkPixbuf.Pixbuf.new_from_file(str(source)).savev(str(bliss.with_suffix('.bmp')), 'bmp', [], [])


def create(assets, prefix, wine):
    assets, prefix = assets.resolve(strict=True), prefix.resolve()
    if prefix.exists():
        raise SystemExit(f'Refusing existing prefix: {prefix} (./xp.sh reset to start over)')
    if not (assets / 'windows/explorer.exe').is_file():
        raise SystemExit('Incomplete XP assets: run the extraction first')
    for helper in ('theme-settings.exe', 'startmenu.exe', 'xptray.exe', 'linux-launch.exe', 'linux-links.exe'):
        if not (BIN / helper).is_file():
            raise SystemExit(f'Missing {helper}: run helpers/build.sh first')
    language = media.language(assets)
    win4wine = patched(wine)
    locale = media.LOCALES[language]
    wineserver = str(Path(shutil.which(wine) or wine).resolve().with_name('wineserver'))
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEARCH='win64', LANG=locale, LC_ALL=locale,
               WINEDLLOVERRIDES='mscoree,mshtml=;winemenubuilder.exe=d', WINEDEBUG='-all')

    def wine_run(*args, extra=None):
        subprocess.run([wine, *args], env=dict(env, **(extra or {})), check=True)

    print('* Initialising the Wine prefix (a minute or two)...', flush=True)
    wine_run('wineboot', '-u')
    subprocess.run([wineserver, '-w'], env=env, check=True)
    windows = prefix / 'drive_c/windows'
    system = windows / 'syswow64'
    if not system.is_dir():
        raise SystemExit('Expected a 64-bit (WoW64) prefix')

    print('* Copying the XP shell files...', flush=True)
    xp = prefix / 'drive_c/xp'
    (xp / 'native').mkdir(parents=True)
    shutil.copytree(BIN, xp / 'bin')
    shutil.copyfile(assets / 'windows/explorer.exe', xp / 'xp-explorer.exe')
    if (assets / 'tray').is_dir():
        shutil.copytree(assets / 'tray', xp / 'tray')
    for dll in list((assets / 'system32').glob('*.dll')) + list((assets / 'cpl').glob('*')) + \
            list((assets / 'shell').glob('*')):
        shutil.copyfile(dll, xp / 'native' / dll.name)
    for font in (assets / 'fonts').glob('*'):
        shutil.copyfile(font, windows / 'Fonts' / font.name)
    if (assets / 'themes').exists():
        # Into Wine's own folder (windows/resources/themes, lower case): on Linux
        # a second "Resources/Themes" folder would hide one of the two from
        # XP's Display Properties, which list the folder.
        themes = windows / 'resources/themes'
        if not themes.is_dir() and (windows / 'Resources/Themes').is_dir():
            themes = windows / 'Resources/Themes'
        shutil.copytree(assets / 'themes', themes, dirs_exist_ok=True)
    # XP's common controls 6 (SP3's 6.0.2600.5512): XP's taskbar and toolbars need it.
    # With win4wine's Wine (patch 0153) XP Explorer takes it from beside itself and
    # the assembly goes in winsxs as win4wine does; with a stock Wine, XP's v6
    # replaces comctl32 in syswow64 for XP Explorer (stage() drops Wine's x86 v6).
    for manifest in (assets / 'sxs').rglob('controls.man'):
        identity = ET.parse(manifest).getroot().find('{urn:schemas-microsoft-com:asm.v1}assemblyIdentity')
        dll = manifest.with_name('comctl32.dll')
        if identity is None or not dll.is_file():
            continue
        attrs = identity.attrib
        if (attrs.get('processorArchitecture') != 'x86' or attrs.get('version') != '6.0.2600.5512'
                or attrs.get('name') != 'Microsoft.Windows.Common-Controls'):
            continue
        shutil.copyfile(dll, xp / 'comctl32.dll')
        if win4wine:
            name = 'x86_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.5512_none_deadbeef'
            (windows / 'winsxs' / name).mkdir(parents=True, exist_ok=True)
            shutil.copyfile(dll, windows / 'winsxs' / name / 'comctl32.dll')
            (windows / 'winsxs/manifests').mkdir(exist_ok=True)
            shutil.copyfile(manifest, windows / 'winsxs/manifests' / (name + '.manifest'))
        else:
            shutil.copyfile(dll, xp / 'native/comctl32.dll')
    if win4wine:
        (prefix / '.patched-wine').write_text('1\n')
        lib = wine_lib(wine)
        shutil.copyfile(lib / 'x86_64-windows/win4wine-controls.dll', windows / 'system32/win4wine-controls.dll')
        shutil.copyfile(lib / 'i386-windows/win4wine-controls.dll', system / 'win4wine-controls.dll')
    home = prefix / 'dosdevices/h:'
    if not home.exists():
        home.symlink_to(Path.home())
    pictures = prefix / 'drive_c/ProgramData/Microsoft/User Account Pictures'
    picture = assets / 'pictures/chess.bmp'
    if picture.is_file():
        pictures.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(picture, pictures / f'{USER}.bmp')
    wallpaper(assets, prefix)

    print('* Writing the registry profile...', flush=True)
    with tempfile.TemporaryDirectory() as temp:
        reg = Path(temp) / 'xp.reg'
        reg.write_text(registry().text(), encoding='utf-16')
        windows_reg = 'Z:' + str(reg).replace('/', '\\')
        # The 32-bit regedit writes the view that the 32-bit XP shell reads.
        wine_run(r'C:\windows\syswow64\regedit.exe', '/S', windows_reg)
        reg.write_text(xp_registrations(assets), encoding='utf-16')
        wine_run(r'C:\windows\syswow64\regedit.exe', '/S', windows_reg)
        if language != 'ja':
            fonts = Reg()
            fonts.add(r'HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes',
                      'MS Shell Dlg', 'Microsoft Sans Serif')
            reg.write_text(fonts.text(), encoding='utf-16')
            wine_run('regedit', '/S', windows_reg)
    subprocess.run([wineserver, '-w'], env=env, check=True)

    print('* Applying the Luna theme and the XP Start menu...', flush=True)
    wine_run(r'C:\xp\bin\theme-settings.exe', 'luna',
             extra={'WINEDLLOVERRIDES': 'uxtheme=b;mscoree,mshtml=', 'WIN4WINE_EXTERNAL_SHELL': '1'})
    # The running wineserver keeps Wine's shell32 mapped; restart it so XP's is used.
    subprocess.run([wineserver, '-k'], env=env)
    # Then with the wineserver stopped (KnownDlls), XP's files go in place.
    subprocess.run([wineserver, '-k'], env=env)
    subprocess.run([wineserver, '-w'], env=env)
    stage(prefix)
    wine_run(r'C:\xp\bin\startmenu.exe', 'panel')
    wine_run(r'C:\xp\bin\startmenu.exe', 'webview')
    (prefix / 'xp-shell.json').write_text(json.dumps({'assets': str(assets), 'wine': wine,
                                                      'language': language}, indent=2) + '\n')

    print("* XP's sounds, Explorer settings and image previews...", flush=True)
    xp_defaults(assets, prefix, wine)

    print('* Installing Internet Explorer 6...', flush=True)
    install_ie(assets, prefix, wine)

    print('* Adding the Linux applications to All Programs...', flush=True)
    subprocess.run([sys.executable, str(ROOT / 'scripts/linux_apps.py'), str(prefix), '--wine', wine],
                   env=env, check=True)
    subprocess.run([sys.executable, str(ROOT / 'scripts/pins.py'), str(prefix), '--wine', wine], env=env, check=True)
    subprocess.run([wineserver, '-w'], env=env)
    print(f'Prefix ready: {prefix}')


if __name__ == '__main__':
    if sys.argv[1:2] == ['--defaults-version']:
        print(DEFAULTS_VERSION)
        raise SystemExit
    if sys.argv[1:2] == ['--defaults']:
        # --defaults PREFIX [--wine WINE]: XP's shell defaults on an existing prefix
        prefix = Path(sys.argv[2]).resolve(strict=True)
        info = json.loads((prefix / 'xp-shell.json').read_text())
        xp_defaults(Path(info['assets']), prefix, sys.argv[4] if sys.argv[3:4] == ['--wine'] else info['wine'])
        raise SystemExit
    if sys.argv[1:2] == ['--wine-build']:
        print(wine_build(sys.argv[2]))
        raise SystemExit
    if sys.argv[1:2] == ['--ie']:
        # --ie PREFIX [--wine WINE]: add Internet Explorer 6 to an existing prefix
        prefix = Path(sys.argv[2]).resolve(strict=True)
        info = json.loads((prefix / 'xp-shell.json').read_text())
        wine = sys.argv[4] if sys.argv[3:4] == ['--wine'] else info['wine']
        install_ie(Path(info['assets']), prefix, wine)
        raise SystemExit
    if sys.argv[1:2] == ['--stage']:
        # --stage PREFIX [WxH]: before each start of the desktop
        prefix = Path(sys.argv[2]).resolve(strict=True)
        stage(prefix)
        if len(sys.argv) > 3:
            info = json.loads((prefix / 'xp-shell.json').read_text())
            wallpaper(Path(info['assets']), prefix, tuple(int(v) for v in sys.argv[3].split('x')))
        raise SystemExit
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('assets', type=Path)
    parser.add_argument('prefix', type=Path)
    parser.add_argument('--wine', default=os.environ.get('WINE', 'wine'))
    args = parser.parse_args()
    create(args.assets, args.prefix, args.wine)
