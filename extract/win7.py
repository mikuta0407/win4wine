#!/usr/bin/env python3
"""Extract the files of Windows 7's shell from a user supplied Windows 7 SP1 x64 ISO.

  win7.py ISO OUTPUT

The ISO's sources/install.wim holds one image per edition; the shell's files
are the same in all of them, and the Professional image is used when there is
one (else the last). Only the files that the Windows 7 shell prefix uses are
kept (prefix/win7.py), with the MUI files of the image's language, and the
registry entries of their components (extract/manifests.py). Nothing is
downloaded; the ISO and the extracted files stay on this machine.
"""
import argparse
import hashlib
import html
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys
import tempfile
sys.path.insert(0, str(Path(__file__).resolve().parent))
import hive  # noqa: E402
import manifests  # noqa: E402
import media  # noqa: E402

RT_GROUP_ICON = 14

# Bump when the extracted files change; setup.sh then extracts again.
EXTRACT_VERSION = 35
# The image's language -> our language (the session's and the prefix's).
LANGUAGES = {'ja-JP': 'ja', 'en-US': 'en'}
# Windows 7's shell and the DLLs it uses from Windows 7 (prefix/win7.py says which
# are loaded only by the shell and which only for their resources).
SYSTEM32 = ('explorerframe.dll', 'shell32.dll', 'shlwapi.dll', 'propsys.dll', 'shdocvw.dll',
            'dui70.dll', 'duser.dll', 'profapi.dll', 'sndvolsso.dll', 'winbrand.dll', 'shacct.dll',
            'thumbcache.dll', 'authui.dll', 'linkinfo.dll', 'actxprxy.dll',
            'imageres.dll', 'sud.dll', 'DeviceCenter.dll', 'printui.dll', 'compstui.dll',
            # The shell's views in Windows Classic (Aero's shellstyle.dll is in its theme)
            'shellstyle.dll')
# Their 32-bit copies (SysWOW64): every program of the session uses Windows 7's
# shell DLLs for its file dialogs (prefix/win7.py).
SYSWOW64 = ('explorerframe.dll', 'shell32.dll', 'shlwapi.dll', 'propsys.dll', 'shdocvw.dll', 'dui70.dll',
            'duser.dll', 'profapi.dll', 'sndvolsso.dll', 'winbrand.dll', 'shacct.dll', 'thumbcache.dll',
            'authui.dll', 'linkinfo.dll', 'actxprxy.dll', 'imageres.dll', 'shellstyle.dll')
# Devices and Printers (DeviceCenter.dll): Function Discovery and its providers
# of devices (PnP) and printers, the provider process of the device display
# objects with the device metadata it reads, Windows Search's query parser for
# the view's filter, and the printers folder (prnfldr.dll) with its cache of
# the print queues and printui's helper (puiapi.dll). None of them has a Wine
# counterpart: placed in system32.
DEVICES = ('fundisc.dll', 'fdProxy.dll', 'DDOIProxy.dll', 'DeviceDisplayObjectProvider.exe',
           'DeviceDisplayStatusManager.dll', 'DDORes.dll', 'fdPnp.dll', 'fdprint.dll', 'PNPXAssoc.dll',
           'PNPXAssocPrx.dll', 'DeviceMetadataParsers.dll', 'dmrc.dll', 'devobj.dll', 'devrtl.dll',
           'StructuredQuery.dll', 'prncache.dll', 'prnfldr.dll', 'puiapi.dll')
# Their components: the prefix imports their registry entries (registry-devices.reg).
DEVICE_COMPONENTS = ('fundisc', 'fdproxy', 'microsoft-windows-ddoiproxy', 'microsoft-windows-fdddo',
                     'microsoft-windows-d..isplaystatusmanager', 'microsoft-windows-ddores',
                     'microsoft-windows-fdpnp', 'microsoft-windows-printing-fdprint', 'pnpxassoc', 'pnpxassocprx',
                     'microsoft-windows-devicemetadataparsers', 'microsoft-windows-mrc',
                     'windowssearchengine-structuredquery', 'microsoft-windows-printing-printcache',
                     'microsoft-windows-p..randprintui-prnfldr')
# The notification area's system icons (stobject.dll: volume and power, with
# batmeter.dll's battery meter), the endpoints' icons (mmres.dll) and the
# volume flyout and mixer (SndVol.exe), which the volume icon opens. Placed in
# system32 as DEVICES.
TRAY = ('stobject.dll', 'batmeter.dll', 'mmres.dll', 'SndVol.exe')
# Their registrations (registry-tray.reg): the system tray object, and the power
# settings and schemes that its power icon and the Power Options read.
TRAY_COMPONENTS = ('microsoft-windows-stobject', 'microsoft-windows-p..-policy-definitions')
# Windows 7's own settings dialogs that work in the session: Date and Time
# (its changes reach the Linux system through Wine patches 0249 and 0258;
# its classes give the clock's calendar flyout) and Sound (the volume icon's
# Playback and Recording devices; Wine patches 0264 and 0175 give its device
# list and its tiles) and Power Options (its page in the Control Panel window,
# powercpl.dll, and its advanced settings, powercfg.cpl; Wine patches 0304 and
# 0177 give the plans and the saving, 0178 the advanced settings from the page)
# and System Properties' Computer Name
# (SystemPropertiesComputerName.exe with sysdm.cpl and netid.dll: the new
# name goes to the Linux host name, Wine patch 0255; 0306 to 0308 give what
# netid.dll needs) and Display's pages in the Control Panel window
# (Display.dll: text size, screen resolution; shgina.dll's local machine object
# {60664caf-...}, without which Display.dll opens no window; Wine patches 0167, 0180 to 0182 and 0310 give
# the Control Panel's pictures, its page navigation, the resolution change and the
# text size) and System (systemcpl.dll, the Computer's Properties; its edition
# and logo from the branding DLLs below, its links to System Properties' tabs)
# and Display's ClearType Text Tuner (cttune.exe; it sets the smoothing for
# the user, its elevated server for all users is left out) and Mouse and
# Keyboard (main.cpl: their changes reach the Linux input through Wine patch
# 0251; devmgr.dll for their Hardware tabs, Wine patches 0315 and 0309, whose
# devices Wine patch 0318 makes of the Linux mice and keyboards) and
# Personalization (themecpl.dll, Display's "Change color scheme") with its
# Window Color and Appearance (desk.cpl over Wine's own, themeui.dll; Wine
# patches 0186 to 0188 and 0320 to 0322 give what they need; its changes are not applied yet)
# and User Accounts (usercpl.dll, over the Linux users through the account
# provider, prefix/win7.py, and Wine patches 0189 and 0345 to 0351; shpafact.dll, the
# elevation factory its administrator pages ask for) with User Account
# Control Settings (UserAccountControlSettings.exe and .dll; nothing in the
# session asks for them). The rest of the User Accounts and Family Safety
# category: Parental Controls (wpccpl.dll, Wpc.dll; Wine's wpc.dll prefers
# the native one), Windows CardSpace (infocardcpl.cpl with infocardapi.dll,
# icardres.dll for its name and icon; its service is not there, and it says
# so as Windows 7 does) and Credential Manager (Vault.dll; Wine patch 0352's
# vaultcli.dll has no vaults, as without the vault service). Region and
# Language (intl.cpl; Wine patch 0324 gives what it asks of kernel32) with its
# Text Services and Input Languages (input.dll; the session's keyboard layout
# follows its input languages, session/keyboard.c), and the
# Fonts folder (fontext.dll, with fms.dll that lists the fonts; 0191 gives
# the font files as Windows does), and the pictures' thumbnail provider
# (PhotoMetadataHandler.dll; Personalization shows the themes' backgrounds with
# it, from Wine's surrogate as Windows 7 does: Wine patch 0200 passes the
# bitmaps on), the country theme's name (mctres.dll) and the search folder
# that the Desktop Background page lists a location's pictures with
# (SearchFolder.dll; without it the page stayed at the solid colors), and
# the screen savers that its Screen Saver Settings list and the session runs
# (session/screen.c).
# Placed in system32 as DEVICES.
SETTINGS = ('timedate.cpl', 'mmsys.cpl', 'powercfg.cpl', 'powercpl.dll', 'sysdm.cpl', 'netid.dll',
            'SystemPropertiesComputerName.exe', 'SystemPropertiesAdvanced.exe', 'SystemPropertiesRemote.exe',
            'SystemPropertiesProtection.exe', 'Display.dll', 'shgina.dll', 'systemcpl.dll', 'cttune.exe',
            'main.cpl', 'devmgr.dll', 'themecpl.dll', 'themeui.dll', 'desk.cpl',
            'usercpl.dll', 'shpafact.dll', 'UserAccountControlSettings.exe', 'UserAccountControlSettings.dll',
            'wpccpl.dll', 'Wpc.dll', 'infocardcpl.cpl', 'infocardapi.dll', 'icardres.dll', 'Vault.dll',
            'intl.cpl', 'fontext.dll', 'fms.dll', 'input.dll', 'PhotoMetadataHandler.dll', 'mctres.dll',
            'SearchFolder.dll', 'Bubbles.scr', 'Mystify.scr', 'PhotoScreensaver.scr', 'Ribbons.scr',
            'scrnsave.scr', 'ssText3d.scr')
# Their registrations (registry-settings.reg).
SETTINGS_COMPONENTS = ('microsoft-windows-timedate', 'microsoft-windows-mmsys', 'microsoft-windows-display',
                       'microsoft-windows-shgina', 'microsoft-windows-systemcpl',
                       # Power Options' page and its plan object (powercpl.dll); powercfg.cpl
                       # left out of Control Panel's items ("don't load"), as on Windows 7
                       'microsoft-windows-powercpl', 'microsoft-windows-powercfg',
                       # Personalization, its Window Color and Appearance and desk.cpl
                       'microsoft-windows-themecpl', 'microsoft-windows-themeui', 'microsoft-windows-desk',
                       'microsoft-windows-personalization',
                       # User Accounts, its elevation factory and User Account Control Settings
                       'microsoft-windows-usercpl', 'microsoft-windows-shpafact',
                       'microsoft-windows-u..ountcontrolsettings',
                       # Parental Controls, Windows CardSpace and Credential Manager
                       'microsoft-windows-parentalcontrolspanel', 'microsoft-windows-p..talcontrolssettings',
                       'wcf-infocardcpl_cpl', 'microsoft-windows-security-vault-cpl',
                       # Region and Language, the Fonts folder, and Mouse and Keyboard's
                       # items (the Hardware and Sound category's Mouse link)
                       'microsoft-windows-intl', 'microsoft-windows-fontext', 'microsoft-windows-main',
                       # The pictures' thumbnails (Personalization's themes, Explorer's views)
                       # and the search folder (the Desktop Background page's pictures)
                       'microsoft-windows-photometadatahandler', 'microsoft-windows-searchfolder')
# Windows 7's Network Connections (ncpa.cpl opens the folder, netshell.dll,
# which loads nlaapi.dll and wlanutil.dll), a connection's properties
# (netcfgx.dll: the network components and their bindings) and the TCP/IP
# properties (tcpipcfg.dll): Wine patches 0269 and 0271 to 0277 give the connections
# (the Linux interfaces, setupapi and netman), the components' strings and
# icons and the settings, which go to NetworkManager. The Network and Sharing
# Center (netcenter.dll, with qutil.dll), the Control Panel's way to the
# connections ("Change adapter settings"), with its network map and its
# networks from Wine patch 0289's Network List Manager; the notification
# area's network icon (pnidui.dll, netshell's component registers it) with its
# flyout (VAN.dll, View Available Networks; it closes unless a media manager
# such as RASMM.dll is registered). Placed in system32 as DEVICES,
# netcfgx.dll over Wine's own.
NETWORK = ('ncpa.cpl', 'netshell.dll', 'nlaapi.dll', 'wlanutil.dll', 'netcfgx.dll', 'tcpipcfg.dll',
           'netcenter.dll', 'qutil.dll', 'pnidui.dll', 'VAN.dll', 'RASMM.dll',
           # the device classes' names (their keys' ClassDesc, SysClass.dll's strings)
           'SysClass.dll')
# Their registrations (registry-network.reg), with the network components'
# keys from the image's SYSTEM hive (network_registry).
NETWORK_COMPONENTS = ('microsoft-windows-netshell', 'microsoft-windows-networkcenter', 'microsoft-windows-van',
                      'microsoft-windows-rasmm')
# The network components' classes, their keys in the SYSTEM hive.
NETWORK_CLASSES = ('{4D36E973-E325-11CE-BFC1-08002BE10318}', '{4D36E974-E325-11CE-BFC1-08002BE10318}',
                   '{4D36E975-E325-11CE-BFC1-08002BE10318}')
NET_CLASS = '{4D36E972-E325-11CE-BFC1-08002BE10318}'
# The mouse and keyboard classes, whose devices Wine patch 0318 makes of the
# Linux ones with these INFs (in the prefix's inf\win4wine) and their
# strings' translations.
DEVICE_CLASSES = ('{4D36E96F-E325-11CE-BFC1-08002BE10318}', '{4D36E96B-E325-11CE-BFC1-08002BE10318}')
DEVICE_INFS = ('msmouse', 'keyboard', 'input')
# Where the prefix keeps Windows 7's setupapi.dll, read for the device
# classes' icons (the class keys' IconPath) only.
CLASS_ICONS = r'C:\w7\res\setupapi.dll'
# The components of these files, whose registry entries the prefix gets.
COMPONENTS = ('microsoft-windows-explorer', 'microsoft-windows-explorerframe', 'microsoft-windows-shell32',
              'microsoft-windows-shlwapi', 'microsoft-windows-propsys', 'microsoft-windows-shdocvw',
              'microsoft-windows-dui70', 'microsoft-windows-duser', 'microsoft-windows-profapi',
              'microsoft-windows-audio-volumecontrol', 'microsoft-windows-branding-engine',
              'microsoft-windows-shacct', 'microsoft-windows-thumbnailcache',
              'microsoft-windows-authentication-authui', 'microsoft-windows-linkinfo',
              'microsoft-windows-activexproxy', 'microsoft-windows-imageres', 'microsoft-windows-sud',
              'microsoft-windows-devicecenter',
              # The shell's settings (Explorer\Advanced) and the Network folder's registration.
              'microsoft-windows-shell-client', 'microsoft-windows-networkexplorer',
              # Text files' type, icon and verbs (Wine's Notepad opens them).
              'microsoft-windows-notepad')
# Fonts: Segoe UI, Tahoma and Microsoft Sans Serif (MS Shell Dlg 2, MS Shell Dlg),
# and Meiryo and MS UI Gothic (msgothic.ttc) for Japanese. Marlett: its hinted
# glyphs are the Windows Classic caption buttons' and the Start menu's arrows
# (Wine's own Marlett has no hinting, and crosses for those arrows).
FONTS = {'ja': r'(segoeui\w*\.ttf|tahoma\w*\.ttf|micross\.ttf|meiryo\w*\.ttc|msgothic\.ttc|marlett\.ttf)$',
         'en': r'(segoeui\w*\.ttf|tahoma\w*\.ttf|micross\.ttf|marlett\.ttf)$'}
# The components of those fonts: only their names in the registry's Fonts key
# are read (fonts.json), for the Fonts folder (prefix/win7.py). Their other
# values (font substitutes, the console's font) are left out.
FONT_COMPONENTS = ('microsoft-windows-font-truetype-segoeui', 'microsoft-windows-font-truetype-tahoma',
                   'microsoft-windows-f..-microsoftsansserif', 'microsoft-windows-font-truetype-meiryo',
                   'microsoft-windows-f..truetype-meiryobold', 'microsoft-windows-font-truetype-msgothic')
# The localized names of the Start menu's folders.
START_MENU = ('Start Menu', 'Start Menu/Programs', 'Start Menu/Programs/Startup',
              'Start Menu/Programs/Administrative Tools')
# The default user's Quick Launch folder: Show Desktop, Window Switcher and
# their localized names.
QUICK_LAUNCH = ('Shows Desktop.lnk', 'Window Switcher.lnk', 'desktop.ini')
# Windows 7's own programs, which prefix/win7.py installs as Windows 7's setup
# does: the components (WinSxS) that hold these files, each with the component
# of its strings in the language (FILE.mui). A component's manifest says where
# its files go, its Start menu shortcuts and its registry entries.
# accessories: Calculator, Character Map, Paint, WordPad, Sound Recorder,
# Snipping Tool, Sticky Notes, Private Character Editor (and the help pane's
# proxy, which it creates at startup and stops without), the ribbon of Paint and WordPad, the Briefcase,
# MFC (WordPad).
# games: those that need no network. data: Jet 4.0, DAO and the 32-bit data
# access components (ADO, OLE DB), for programs with a database (Windows 7
# has no 64-bit Jet). "wow64" is the 32-bit component (wow64_ or x86_).
APPS = {
    'accessories': tuple(('amd64', name) for name in (
        'calc.exe', 'charmap.exe', 'mspaint.exe', 'wordpad.exe', 'SoundRecorder.exe', 'SnippingTool.exe',
        'StikyNot.exe', 'eudcedit.exe', 'helppaneproxy.dll', 'UIRibbon.dll', 'syncui.dll', 'mfc42u.dll')) + (('wow64', 'UIRibbon.dll'), ('wow64', 'syncui.dll')),
    'games': tuple(('amd64', name) for name in (
        'Solitaire.exe', 'SpiderSolitaire.exe', 'FreeCell.exe', 'Hearts.exe', 'MineSweeper.exe', 'PurblePlace.exe',
        'Mahjong.exe', 'Chess.exe', 'CardGames.dll')),
    'data': tuple(('wow64', name) for name in (
        'msado15.dll', 'msader15.dll', 'msadox.dll', 'msadomd.dll', 'msadrh15.dll', 'msjro.dll', 'msado27.tlb',
        'msadce.dll', 'msadco.dll', 'oledb32.dll', 'oledb32r.dll', 'msdadc.dll', 'msdaenum.dll', 'msdaer.dll',
        'msdaps.dll', 'msdasc.dll', 'msdasql.dll', 'msdatl3.dll', 'msdart.dll', 'dao360.dll', 'msjet40.dll',
        'msjetoledb40.dll', 'msjint40.dll', 'msjter40.dll', 'msjtes40.dll', 'mswstr10.dll', 'mswdat10.dll',
        'msrd2x40.dll', 'msrd3x40.dll', 'msrepl40.dll', 'msexch40.dll', 'msexcl40.dll', 'msltus40.dll',
        'mspbde40.dll', 'mstext40.dll', 'msxbde40.dll', 'expsrv.dll', 'vbajet32.dll')),
}
# Files of these components that are not installed: their licenses.
APP_SKIP = ('.xrm-ms',)
# Where a 32-bit component's files go on 64-bit Windows 7.
WOW64_RUNTIME = dict(manifests.RUNTIME, **{
    'runtime.system32': r'C:\windows\syswow64', 'runtime.programFiles': r'C:\Program Files (x86)',
    'runtime.commonFiles': r'C:\Program Files (x86)\Common Files'})


def run(*args, **kwargs):
    return subprocess.run(args, check=True, **kwargs)


def version(name):
    m = re.search(r'_(\d+)\.(\d+)\.(\d+)\.(\d+)_', name)
    return tuple(int(x) for x in m.groups()) if m else (0,)


# 7z shows a WIM that holds one image (the media of a single edition, such as
# Enterprise) without the image's number in its paths and without [1].xml,
# unless it is told to show the number.
WIM = '-mis=on'


def images(wim, temp):
    """[(index, edition, default language)] of install.wim."""
    run('7z', 'x', '-y', WIM, f'-o{temp}', str(wim), '[1].xml', stdout=subprocess.DEVNULL)
    root = __import__('xml.etree.ElementTree', fromlist=['ET']).fromstring(
        (Path(temp) / '[1].xml').read_bytes().decode('utf-16'))
    found = []
    for image in root.iter('IMAGE'):
        arch = image.findtext('WINDOWS/ARCH')
        if arch != '9':
            continue
        found.append((image.get('INDEX'), image.findtext('WINDOWS/EDITIONID') or '',
                      image.findtext('WINDOWS/LANGUAGES/DEFAULT') or ''))
    return found


def listing(wim, index):
    """The paths of image INDEX in install.wim, keyed by their lower case path."""
    out = run('7z', 'l', '-ba', '-slt', WIM, str(wim), stdout=subprocess.PIPE).stdout.decode('utf-8', 'replace')
    prefix = f'{index}/'
    paths = {}
    for line in out.splitlines():
        if line.startswith('Path = ') and line[7:].startswith(prefix):
            path = line[7:][len(prefix):]
            paths[path.lower()] = path
    return paths


def app_components(paths, lang_dir):
    """{(group, arch, component): its manifest's image path} of APPS: for each
    file, the newest component that holds it and the newest of its strings."""
    folders = {}
    for path in paths:
        m = re.match(r'windows/winsxs/((amd64|wow64|x86)_[^/]+)/([^/]+)$', path)
        if m:
            folders.setdefault(m[3], []).append((m[2], m[1]))
    manifest_dir = {}
    for path in paths:
        m = re.match(r'windows/winsxs/manifests/(.+)\.manifest$', path)
        if m:
            manifest_dir[m[1]] = path
    found = {}
    for group, files in APPS.items():
        for arch, name in files:
            prefixes = ('amd64',) if arch == 'amd64' else ('wow64', 'x86')
            for file, strings in ((name.lower(), False), (name.lower() + '.mui', True)):
                stems = sorted((stem for prefix, stem in folders.get(file, ()) if prefix in prefixes and
                                (f'_{lang_dir.lower()}_' in stem) == strings and stem in manifest_dir), key=version)
                if stems:
                    found[group, arch, stems[-1]] = paths[manifest_dir[stems[-1]]]
                elif not strings:
                    raise SystemExit(f'Not in this Windows 7 image: the component of {name} ({arch})')
    return found


def select(paths, lang_dir, lang):
    """Image path -> output path of the files to extract."""
    wanted = {}

    def want(path, target, required=True):
        real = paths.get(path.lower())
        if real:
            wanted[real] = target
        elif required:
            raise SystemExit(f'Not in this Windows 7 image: {path}')

    def controls_mui(arch, system):
        """Common Controls 6's own MUI file: the newest resources assembly of the
        language. The one in System32 (SYSTEM, used when the image has no such
        assembly) is that of Common Controls 5.82 and lacks version 6's strings,
        among them the word break characters (4193, 4194): without them
        the Start menu's shut down button has no text and the user picture is
        placed at the top of the screen (seen with English media)."""
        found = sorted((p for p in paths if re.match(
            rf'windows/winsxs/{arch}_microsoft\.windows\.c\.\.-controls\.resources_6595b64144ccf1df_6\.0\.[\d.]+_'
            rf'{re.escape(lang_dir.lower())}_[0-9a-f]+/comctl32\.dll\.mui$', p)), key=version)
        return paths[found[-1]] if found else system

    want('Windows/explorer.exe', 'shell/explorer.exe')
    # Only their strings: the Welcome, log-off and shut-down lines (greeter/w7-splash.c)
    for name in ('winlogon.exe', 'wininit.exe'):
        want(f'Windows/System32/{lang_dir}/{name}.mui', f'system32/{lang_dir}/{name}.mui', required=False)
    want(f'Windows/{lang_dir}/explorer.exe.mui', f'shell/{lang_dir}/explorer.exe.mui')
    for name in SYSTEM32:
        want(f'Windows/System32/{name}', f'system32/{name}')
        want(f'Windows/System32/{lang_dir}/{name}.mui', f'system32/{lang_dir}/{name}.mui', required=False)
    # Common Controls 6: the newest amd64 assembly.
    sxs = sorted((p for p in paths if re.match(
        r'windows/winsxs/amd64_microsoft\.windows\.common-controls_6595b64144ccf1df_6\.0\.[\d.]+_none_[0-9a-f]+/comctl32\.dll$', p)),
        key=version)
    if not sxs:
        raise SystemExit('Not in this Windows 7 image: Common Controls 6 (amd64)')
    want(sxs[-1], 'sxs/comctl32.dll')
    want(controls_mui('amd64', f'Windows/System32/{lang_dir}/comctl32.dll.mui'), f'sxs/{lang_dir}/comctl32.dll.mui')
    # The 32-bit Common Controls 6, for the 32-bit copies of the shell DLLs
    sxs = sorted((p for p in paths if re.match(
        r'windows/winsxs/x86_microsoft\.windows\.common-controls_6595b64144ccf1df_6\.0\.[\d.]+_none_[0-9a-f]+/comctl32\.dll$', p)),
        key=version)
    if not sxs:
        raise SystemExit('Not in this Windows 7 image: Common Controls 6 (x86)')
    want(sxs[-1], 'sxs/wow64/comctl32.dll')
    want(controls_mui('x86', f'Windows/SysWOW64/{lang_dir}/comctl32.dll.mui'),
         f'sxs/wow64/{lang_dir}/comctl32.dll.mui')
    for path, real in paths.items():
        name = PurePosixPath(path).name
        if path.startswith('windows/fonts/') and re.match(FONTS[lang], name):
            wanted[real] = f'fonts/{PurePosixPath(real).name}'
        elif path.startswith('windows/resources/themes/aero/') and not path.endswith('/'):
            wanted[real] = 'themes/' + real[len('Windows/Resources/Themes/'):]
        elif re.match(r'windows/resources/themes/[^/]+\.theme$', path):
            # Personalization's themes (Aero's, with their wallpapers below)
            wanted[real] = 'themes/' + PurePosixPath(real).name
        elif path.startswith('windows/resources/ease of access themes/') and not path.endswith('/'):
            # Its basic and high contrast themes
            wanted[real] = 'ease-themes/' + PurePosixPath(real).name
        elif path.startswith('windows/web/wallpaper/') and not path.endswith('/'):
            # The desktop backgrounds, by theme
            wanted[real] = 'web/wallpaper/' + real[len('Windows/Web/Wallpaper/'):]
        elif re.match(r'windows/globalization/mct/mct-[a-z]+/', path) and not path.endswith('/'):
            # The country's theme of the edition's language (the Japanese
            # media's "Japan"), which Windows 7 installs at the first logon
            wanted[real] = 'mct/' + real[len('Windows/Globalization/MCT/'):]
        elif re.match(r'windows/cursors/[^/]+\.(cur|ani)$', path):
            # The cursors of the pointer schemes (Windows\Cursors); the Aero
            # scheme's normal size makes the session's X cursor theme
            wanted[real] = 'cursors/' + PurePosixPath(real).name
        elif path.startswith('programdata/microsoft/user account pictures/'):
            wanted[real] = 'pictures/' + real[len('ProgramData/Microsoft/User Account Pictures/'):]
        elif path.startswith('windows/media/') and not path.endswith('/'):
            # The sounds of the sound schemes (Windows\Media and its schemes' folders)
            wanted[real] = 'media/' + real[len('Windows/Media/'):]
    # The SYSTEM hive, for the network components' keys (not kept)
    want('Windows/System32/config/SYSTEM', 'hive/SYSTEM')
    # The default user's hive, for the sound schemes (registry-sounds.reg; not kept)
    want('Users/Default/NTUSER.DAT', 'hive/NTUSER.DAT')
    # The software hive, for the pointer schemes (registry-cursors.reg; not kept)
    want('Windows/System32/config/SOFTWARE', 'hive/SOFTWARE')
    # Read for the device classes' icons only (prefix/win7.py)
    want('Windows/System32/setupapi.dll', 'res/setupapi.dll')
    # Read for Internet Options' name, description and icon in the Control
    # Panel only (Wine's inetcpl.cpl opens; prefix/win7.py)
    want('Windows/System32/inetcpl.cpl', 'res/inetcpl.cpl')
    want(f'Windows/System32/{lang_dir}/inetcpl.cpl.mui', f'res/{lang_dir}/inetcpl.cpl.mui', required=False)
    # Read for the security zones' names and descriptions only (media.json;
    # Wine's urlmon has English ones, which Internet Options lists)
    want(f'Windows/System32/{lang_dir}/urlmon.dll.mui', 'strings/urlmon.dll.mui', required=False)
    # The translations of the network components' INF strings (their names),
    # which Wine's setupapi reads from DriverStore\<language> as Windows 7 does
    for path in paths:
        m = re.match(rf'windows/system32/driverstore/{re.escape(lang_dir.lower())}/([^/]*\.inf_loc)$', path)
        if m:
            wanted[paths[path]] = f'network/DriverStore/{lang_dir}/{PurePosixPath(paths[path]).name}'
    for name in DEVICE_INFS:
        want(f'Windows/inf/{name}.inf', f'network/inf/{name}.inf')
    for names, folder in ((DEVICES, 'devices'), (TRAY, 'tray'), (SETTINGS, 'settings'), (NETWORK, 'network')):
        for name in names:
            want(f'Windows/System32/{name}', f'{folder}/{name}')
            want(f'Windows/System32/{lang_dir}/{name}.mui', f'{folder}/{lang_dir}/{name}.mui', required=False)
    # Only the strings of powrprof.dll, which Wine's powrprof.dll loads (the
    # power settings' units: "10 分", not "600 秒")
    want(f'Windows/System32/{lang_dir}/powrprof.dll.mui', f'settings/{lang_dir}/powrprof.dll.mui', required=False)
    for name in SYSWOW64:
        want(f'Windows/SysWOW64/{name}', f'syswow64/{name}')
        want(f'Windows/SysWOW64/{lang_dir}/{name}.mui', f'syswow64/{lang_dir}/{name}.mui', required=False)
    # The edition's name on the logon screen (greeter/w7logon.c), and with its
    # strings and the logo (shellbrd.dll) on the System page (prefix/win7.py)
    want('Windows/Branding/Basebrd/basebrd.dll', 'branding/basebrd.dll')
    want(f'Windows/Branding/Basebrd/{lang_dir}/basebrd.dll.mui', f'branding/{lang_dir}/basebrd.dll.mui',
         required=False)
    want('Windows/Branding/ShellBrd/shellbrd.dll', 'branding/shellbrd.dll', required=False)
    # Read for its I-beam and crosshair cursors only (greeter/cursors.c --win7)
    want('Windows/System32/user32.dll', 'cursors/user32.dll')
    # Read for the text file's type names only ("Text Document", prefix/win7.py)
    want(f'Windows/System32/{lang_dir}/notepad.exe.mui', f'res/{lang_dir}/notepad.exe.mui', required=False)
    # DirectMusic's GM collection, for MIDI through the session's software synth
    # (prefix/win7.py midi)
    want('Windows/System32/drivers/gm.dls', 'midi/gm.dls')
    # Only read: the names of the games' Start menu items (apps)
    want(f'Windows/System32/{lang_dir}/gameux.dll.mui', f'strings/{lang_dir}/gameux.dll.mui', required=False)
    want('Windows/Web/Wallpaper/Windows/img0.jpg', 'web/img0.jpg')
    for folder in START_MENU:
        want(f'ProgramData/Microsoft/Windows/{folder}/desktop.ini', f'startmenu/{folder}/desktop.ini',
             required=False)
    for name in QUICK_LAUNCH:
        want(f'Users/Default/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch/{name}',
             f'quicklaunch/{name}', required=False)
    # Component manifests, for the registry (not kept).
    # The 32-bit view of a component is in a manifest of its own: wow64_ for
    # components with 64-bit counterparts, x86_ for the others.
    # Windows 7's own programs (APPS): each component's files and its manifest
    for (group, arch, stem), manifest in app_components(paths, lang_dir).items():
        wanted[manifest] = f'manifests/apps/{group}/{arch}/{stem}.manifest'
        for path, real in paths.items():
            if path.startswith(f'windows/winsxs/{stem}/') and not path.endswith(APP_SKIP):
                wanted[real] = f'apps/{group}/{arch}/{stem}/{PurePosixPath(real).name}'
    for components, folder in ((DEVICE_COMPONENTS, 'devices'), (TRAY_COMPONENTS, 'tray'),
                               (SETTINGS_COMPONENTS, 'settings'), (NETWORK_COMPONENTS, 'network')):
        for component in components:
            found = sorted((p for p in paths if re.match(
                rf'windows/winsxs/manifests/amd64_{re.escape(component)}_31bf3856ad364e35_[\d.]+_[a-z-]+_[0-9a-f]+\.manifest$', p)),
                key=version)
            if not found:
                raise SystemExit(f'Not in this Windows 7 image: the manifest of {component}')
            wanted[paths[found[-1]]] = f'manifests/{folder}/{component}.manifest'
    # The keyboard layouts (HKLM's Keyboard Layouts, their names in input.dll),
    # which Text Services and Input Languages lists; their files are not
    # needed, the keys follow the session's XKB layout (session/keyboard.c).
    layouts = {}
    for path in paths:
        m = re.match(r'windows/winsxs/manifests/amd64_(microsoft-windows-i\.\.l-keyboard-[0-9a-f]{8})_'
                     r'31bf3856ad364e35_[\d.]+_none_[0-9a-f]+\.manifest$', path)
        if m and (m[1] not in layouts or version(path) > version(layouts[m[1]])):
            layouts[m[1]] = path
    for component, path in layouts.items():
        wanted[paths[path]] = f'manifests/settings/{component}.manifest'
    for component in FONT_COMPONENTS:
        found = sorted((p for p in paths if re.match(
            rf'windows/winsxs/manifests/amd64_{re.escape(component)}_31bf3856ad364e35_[\d.]+_[a-z-]+_[0-9a-f]+\.manifest$', p)),
            key=version)
        if found:
            wanted[paths[found[-1]]] = f'manifests/fonts/{component}.manifest'
    for arch, prefixes in (('amd64', ('amd64',)), ('wow64', ('wow64', 'x86'))):
        for component in COMPONENTS:
            for prefix in prefixes:
                found = sorted((p for p in paths if re.match(
                    rf'windows/winsxs/manifests/{prefix}_{re.escape(component)}_31bf3856ad364e35_[\d.]+_[a-z-]+_[0-9a-f]+\.manifest$', p)),
                    key=version)
                if found:
                    wanted[paths[found[-1]]] = f'manifests/{arch}/{component}.manifest'
                    break
            else:
                if arch == 'amd64':
                    raise SystemExit(f'Not in this Windows 7 image: the manifest of {component}')
    return wanted


def resolve(text, runtime, strings=None):
    """TEXT with the manifest's variables ($(runtime.system32)) resolved, or None."""
    lower = {k.lower(): v for k, v in runtime.items()}
    try:
        return re.sub(r'\$\(([^)]+)\)', lambda m: lower[m[1].lower()] if m[1].lower() in lower
                      else (strings or {})[m[1]], text)
    except KeyError:
        return None


def apps(output, found, icons, muis):
    """For each group of APPS: apps/GROUP.json, where its files go (from the
    component's folder to a path on C:) and its Start menu shortcuts, and
    registry-apps-GROUP.reg and registry-apps-GROUP-wow64.reg, the 64-bit and
    32-bit views of their registry. A shortcut's name and description are
    resources ("@file,-id"): its 'name' and 'text' are their strings in the
    media's language, from the .mui files extracted (MUIS: more of them, by
    name), as the prefix has no such files for some (gameux.dll)."""
    for path in [*output.glob('system32/*/*.mui'), *output.glob('apps/*/amd64/*/*.mui')]:
        muis.setdefault(path.name.lower(), path)
    tables = {}

    def resource_string(reference):
        file, _, number = reference.lstrip('@').rpartition(',')
        name = file.replace('/', '\\').rsplit('\\', 1)[-1].lower() + '.mui'
        if not number.lstrip('-').isdigit() or name not in muis:
            return ''
        if name not in tables:
            tables[name] = media.string_table(muis[name])
        return tables[name].get(abs(int(number)), '')

    groups = {}
    for target, path in sorted(found):
        _, _, group, arch, name = target.split('/')
        groups.setdefault(group, []).append((arch, name.removesuffix('.manifest'), path))
    for group, components in groups.items():
        files, shortcuts, views = [], [], {'amd64': [], 'wow64': []}
        for arch, stem, path in components:
            runtime = manifests.RUNTIME if arch == 'amd64' else WOW64_RUNTIME
            root = __import__('xml.etree.ElementTree', fromlist=['ET']).parse(path).getroot()
            strings = {'string.' + e.get('id', ''): e.get('value', '') for e in root.iter(manifests.NS + 'string')}
            folder_files = {p.name.lower(): p.name for p in (output / 'apps' / group / arch / stem).glob('*')}
            for element in root.iter(manifests.NS + 'file'):
                name, folder = element.get('name', ''), resolve(element.get('destinationPath', ''), runtime, strings)
                source = folder_files.get(name.lower())
                if not folder or not source:
                    continue
                files.append({'source': f'apps/{group}/{arch}/{stem}/{source}',
                              'target': folder.rstrip('\\') + '\\' + name})
            for element in root.iter(manifests.NS + 'shortCut'):
                item = {key: resolve(element.get(key, ''), runtime, strings) for key in
                        ('destinationPath', 'destinationName', 'targetPath', 'arguments', 'iconPath',
                         'description', 'displayResource')}
                if all(item[key] for key in ('destinationPath', 'destinationName', 'targetPath')):
                    item['name'] = resource_string(item['displayResource'])
                    item['text'] = resource_string(item['description'])
                    shortcuts.append(item)
            views[arch].append(path)
        (output / 'apps' / f'{group}.json').write_text(
            json.dumps({'files': files, 'shortcuts': shortcuts}, indent=2, ensure_ascii=False) + '\n')
        for arch, suffix in (('amd64', ''), ('wow64', '-wow64')):
            text, missing = manifests.convert(views[arch], icons,
                                              runtime=manifests.RUNTIME if arch == 'amd64' else WOW64_RUNTIME)
            (output / f'registry-apps-{group}{suffix}.reg').write_text(text, encoding='utf-16')
            for item in missing:
                print(f'Registry entry left out ({group}, {arch}):', item, file=sys.stderr)


def network_infs(path):
    """The INF files of the network components that the SYSTEM hive at PATH
    has (their names lower case, without .inf): only their strings'
    translations are kept."""
    system = hive.Hive(path)
    names = set()

    def walk(key):
        for value, kind, data in system.values(key):
            if value.lower() == 'infpath' and kind == 1:
                names.add(data.decode('utf-16-le').split('\0')[0].lower().removesuffix('.inf'))
        for _, sub in system.subkeys(key):
            walk(sub)

    for name in NETWORK_CLASSES:
        key = system.open(f'ControlSet001\\Control\\Network\\{name}')
        if key:
            walk(key)
    return names


def network_registry(path):
    """The .reg text of the network components (the clients, services and
    protocols: their classes' keys and Control\\Network's) and of the network
    adapters' class key itself, from the SYSTEM hive at PATH, as Windows 7's
    setup leaves them. Control\\Network's Config, the components' bindings, is
    left out: netcfgx.dll builds it for the components and the session's
    adapters. The classes' icons are those of Windows 7's setupapi.dll, which
    the prefix keeps as CLASS_ICONS."""
    system = hive.Hive(path)
    select = system.open('Select')
    current = next((int.from_bytes(data[:4], 'little') for name, _, data in system.values(select)
                    if name == 'Current'), 1) if select else 1
    source = f'ControlSet{current:03d}'
    target = r'HKEY_LOCAL_MACHINE\System\CurrentControlSet'

    def icons(key, name, kind, data):
        if name.lower() == 'iconpath':
            text = data.decode('utf-16-le').split('\0')[0]
            m = re.match(r'%systemroot%\\system32\\setupapi\.dll,(-?\d+)$', text, re.I)
            if m:
                return 1, (f'{CLASS_ICONS},{m.group(1)}\0').encode('utf-16-le')
        return kind, data

    lines = []
    hive.export(system, f'{source}\\Control\\Network', f'{target}\\Control\\Network', lines,
                skip_keys=(NET_CLASS.lower(),), skip_values=('config',))
    for name in NETWORK_CLASSES:
        hive.export(system, f'{source}\\Control\\Class\\{name}', f'{target}\\Control\\Class\\{name}', lines,
                    value=icons)
    hive.export(system, f'{source}\\Control\\Class\\{NET_CLASS}', f'{target}\\Control\\Class\\{NET_CLASS}',
                lines, recurse=False, value=icons)
    for name in DEVICE_CLASSES:
        hive.export(system, f'{source}\\Control\\Class\\{name}', f'{target}\\Control\\Class\\{name}',
                    lines, recurse=False, value=icons)
    return '\n'.join(lines) + '\n'


def cursors_registry(path):
    """The .reg text of the mouse pointer schemes (Control Panel\\Cursors:
    the schemes the Mouse dialog lists and its default), from the software
    hive at PATH."""
    software = hive.Hive(path)
    lines = ['Windows Registry Editor Version 5.00', '']
    key = r'Microsoft\Windows\CurrentVersion\Control Panel\Cursors'
    hive.export(software, key, f'HKEY_LOCAL_MACHINE\\Software\\{key}', lines)
    return '\n'.join(lines) + '\n'


def sounds_registry(path):
    """The .reg text of the sound schemes (AppEvents: the events, their
    labels and each scheme's sounds) and of Control Panel\\Sound, as Windows 7
    gives a new user, from the default user's hive at PATH."""
    user = hive.Hive(path)
    lines = ['Windows Registry Editor Version 5.00', '']
    for key in ('AppEvents', r'Control Panel\Sound'):
        hive.export(user, key, f'HKEY_CURRENT_USER\\{key}', lines)
    # The image was made with Windows on D:, and its schemes name their
    # sounds as "D:\Windows\Media\..."; Setup gives a user them on C:
    # (the reference machine: "C:\Windows\Media\Calligraphy\Windows Ding.wav").
    return re.sub(r'(?<=")(@?)D:\\\\Windows\\\\', r'\1C:\\\\Windows\\\\', '\n'.join(lines) + '\n')


def font_names(paths, fonts):
    """The registry's names of the extracted fonts ({file: name}), from their components."""
    names = {}
    files = {p.name.lower() for p in fonts.iterdir()} if fonts.is_dir() else set()
    for path in paths:
        text = path.read_text(encoding='utf-8', errors='replace')
        for key, body in re.findall(r'<registryKey keyName="([^"]*)"[^>]*>(.*?)</registryKey>', text, re.S):
            if not key.rstrip('\\').lower().endswith('\\currentversion\\fonts'):
                continue
            for name, value in re.findall(r'<registryValue name="([^"]*)"[^>]*value="([^"]*)"', body):
                if value.lower() in files:
                    names[value.lower()] = html.unescape(name)
    return dict(sorted(names.items()))


# urlmon.dll's strings of the security zones 0 to 4, as Windows 7 registers
# them (its REGINST's NAME_*_LH and DESC_*, which its .mui translates).
ZONE_STRINGS = ((4126, 4131), (4127, 4132), (4128, 4133), (4129, 4134), (4130, 4135))


def zone_names(mui):
    """The security zones' [name, description], from urlmon.dll.mui."""
    if not mui or not mui.is_file():
        return []
    table = media.string_table(mui)
    return [[table.get(name, ''), table.get(description, '')] for name, description in ZONE_STRINGS]


def extract(iso, output):
    iso, output = iso.resolve(strict=True), output.resolve()
    if output.exists():
        raise SystemExit(f'Refusing existing destination: {output}')
    with tempfile.TemporaryDirectory(prefix='win7-extract-') as temp:
        temp = Path(temp)
        run('7z', 'x', '-y', f'-o{temp}', str(iso), 'sources/install.wim', stdout=subprocess.DEVNULL)
        wim = temp / 'sources/install.wim'
        if not wim.is_file():
            raise SystemExit(f'{iso}: no sources/install.wim (not Windows 7 installation media)')
        found = images(wim, temp)
        if not found:
            raise SystemExit(f'{iso}: no x64 image (only Windows 7 x64 is supported)')
        index, edition, lang_dir = next((i for i in found if i[1] == 'Professional'), found[-1])
        lang = LANGUAGES.get(lang_dir)
        if not lang:
            print(f'Warning: this Windows 7 is neither Japanese nor English ({lang_dir}). It is set up as '
                  'English Windows 7 with its own MUI files; it has not been tested at all.', file=sys.stderr)
            lang = 'en'
        paths = listing(wim, index)
        wanted = select(paths, lang_dir, lang)
        files = temp / 'image'
        listfile = temp / 'list.txt'
        listfile.write_text(''.join(f'{index}/{p}\n' for p in wanted), encoding='utf-8')
        run('7z', 'x', '-y', WIM, f'-o{files}', str(wim), f'@{listfile}', stdout=subprocess.DEVNULL)
        output.mkdir(parents=True)
        manifest = []
        manifest_paths = {'amd64': [], 'wow64': [], 'devices': [], 'tray': [], 'settings': [], 'network': [],
                          'fonts': []}
        system_hive = next(files / index / source for source, target in wanted.items() if target == 'hive/SYSTEM')
        user_hive = next(files / index / source for source, target in wanted.items() if target == 'hive/NTUSER.DAT')
        software_hive = next(files / index / source for source, target in wanted.items()
                             if target == 'hive/SOFTWARE')
        components = network_infs(system_hive)
        app_manifests = []
        for source, target in sorted(wanted.items(), key=lambda item: item[1]):
            if (files / index / source).is_dir():
                continue
            if (target.lower().endswith('.inf_loc') and PurePosixPath(target).stem.lower() not in components
                    and PurePosixPath(target).stem.lower().removesuffix('.inf') not in DEVICE_INFS):
                continue
            data = (files / index / source).read_bytes()
            if target.startswith('manifests/apps/'):
                app_manifests.append((target, files / index / source))
                continue
            if target.startswith('manifests/'):
                manifest_paths[target.split('/')[1]].append(files / index / source)
                continue
            if target.startswith(('hive/', 'strings/')):
                continue
            dest = output / target
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
            manifest.append({'name': target, 'source': f'{index}/{source}',
                             'sha256': hashlib.sha256(data).hexdigest()})
        icons = {'shell32.dll': media.resource_ids(output / 'system32/shell32.dll', RT_GROUP_ICON)}
        # registry.reg: the 64-bit view; registry-wow64.reg: the 32-bit view
        for arch, name in (('amd64', 'registry.reg'), ('wow64', 'registry-wow64.reg'),
                           ('devices', 'registry-devices.reg'), ('tray', 'registry-tray.reg'),
                           ('settings', 'registry-settings.reg'), ('network', 'registry-network.reg')):
            text, missing = manifests.convert(manifest_paths[arch], icons)
            if arch == 'network':
                text += network_registry(system_hive)
            (output / name).write_text(text, encoding='utf-16')
            for item in missing:
                print(f'Registry entry left out ({arch}):', item, file=sys.stderr)
        (output / 'registry-sounds.reg').write_text(sounds_registry(user_hive), encoding='utf-16')
        (output / 'registry-cursors.reg').write_text(cursors_registry(software_hive), encoding='utf-16')
        muis = {PurePosixPath(target).name.lower(): files / index / source for source, target in wanted.items()
                if target.startswith('strings/')}
        apps(output, app_manifests, icons, muis)
        (output / 'fonts.json').write_text(json.dumps(font_names(manifest_paths['fonts'], output / 'fonts'),
                                                      indent=2, ensure_ascii=False) + '\n')
        (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
        (output / 'media.json').write_text(json.dumps(
            {'lang': lang, 'ui_language': lang_dir, 'image': int(index), 'edition': edition,
             'zones': zone_names(muis.get('urlmon.dll.mui')),
             'extract_version': EXTRACT_VERSION}, indent=2, ensure_ascii=False) + '\n')
        print(f'Extracted {len(manifest)} files of Windows 7 {edition} ({lang_dir}) to {output}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('iso', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    extract(args.iso, args.output)
