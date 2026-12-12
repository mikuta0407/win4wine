#!/usr/bin/env python3
"""Add XP Explorer's additions (xp-explorer/) to the XP shell session's prefix.

XP Explorer runs the same XP shell in a Wine virtual desktop and added to it:
the notification area's network, battery and volume icons with XP's own
flyouts and its Safely Remove Hardware icon (xptray.exe), AutoPlay (autoplay.exe), Network Connections, the folder task pane (DirectUser),
XP's Display Properties, image thumbnails and the picture viewer, XP's sound
scheme and Explorer defaults, XP's icons for file types, Internet Explorer 6,
Windows Media Player 9, and the Start menu's full left column (Internet, E-mail and the most used
programs); XP's proxies for the shell's COM interfaces, which Taskbar
Properties' Customize Notifications needs; Linux permissions, owner, group and
path as columns and in the task pane's Details section of folder windows, and
"Open in Linux Terminal" on folders, drives and folder windows' backgrounds
(linuxcols.dll, linux-launch.exe); "Mount" on .iso files, which makes a disc
image a CD drive (linux-launch.exe, iso-mount); network drives over SMB, with
XP's Map Network Drive and Disconnect dialogs and a network provider of ours
(linuxnp.dll, smb-connect); XP's Sharing tab, which shares folders through
Samba (ntshrui.dll, linuxshare.dll, smb-share); Control Panel's User
Accounts, which opens XP's accounts dialog (our nusrmgr.cpl); and XP's Regional
and Language Options, whose input languages the session's keyboard layout follows
(session/keyboard.c); and XP's database components, ADO and the Jet 4.0 engine,
for programs with an Access database; XP's accessories and games (Paint,
Calculator, WordPad, Solitaire, Pinball ...) from the INFs of XP's optional
components, and the New menu's items (prefix/xp_components.py). This applies them to a prefix made by prefix/create.py, with
xp-explorer/scripts/prefix.py's own code, and again when they change.

  extras.py PREFIX --wine WINE      apply (scripts/setup.sh runs it)
  extras.py PREFIX --check WINE     exit 1 when they need applying again
  extras.py PREFIX --stage          put XP's files back after a Wine update
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

from samefile import same
import xp_components
import xp_network
import xp_schemes

ROOT = Path(__file__).resolve().parents[1]
BRIDGE = ROOT / '.local/bridge'
# Bumped when apply() changes; setup.sh applies it again on existing prefixes.
VERSION = '54'
MARKER = '.xp-extras'
# What goes from .local/bridge to C:\xp\bin.
HELPERS = ('xptray.exe', 'autoplay.exe', 'startmenu.exe', 'iexplore.exe', 'linux-links.exe', 'linux-launch.exe',
           'linuxcols.dll', 'iso-mount', 'iso-disc.ico', 'linuxnp.dll', 'smb-connect', 'linuxshare.dll',
           'smb-share', 'linuxaccounts.dll', 'account', 'swsynth.dll')
# The Python helpers that C programs took over, taken out of C:\xp\bin.
OLD_HELPERS = ('iso_mount.py', 'smb_connect.py', 'smb_share.py', 'posix_acl.py', 'wine_dacl.py',
               'account.py')
# What goes from .local/bridge to the system directory: our nusrmgr.cpl
# (xp-explorer/helpers/linuxusers.c), Control Panel's User Accounts, which
# opens XP's dialog in netplwiz.dll in place of XP's HTML panel; and our
# systray.exe (xp-explorer/helpers/systray.c), which Sounds and Audio Devices
# runs to show the volume icon.
SYSTEM_HELPERS = ('nusrmgr.cpl', 'systray.exe')
# Stand-ins for XP programs the prefix lacks (xp-explorer/helpers/notimpl.c):
# "Not implemented yet". They go into the system directory only where no other
# file of the name is, and are updated while the file there is still ours (it
# holds NOT_IMPLEMENTED). Set up a home or small office network (hnetwiz.dll)
# and Set up a wireless network (wzcdlg.dll).
STAND_INS = ('hnetwiz.dll', 'wzcdlg.dll')
MAIL_RECIPIENT = '{9E56BE60-C50F-11CF-9A2C-00A0C90A90CE}'
PHOTO_PRINTING = '{60FD46DE-F830-4894-A628-6FA81BC0190D}'
# IE6's engine (assets/ie) for XP's wizards that show HTML:
# Add a network place (netplwiz.dll, started through rundll32) and Print
# pictures (photowiz.dll, in XP Explorer's own process). COM loads mshtml.dll
# by its path in IE's folder, where its imports are found. urlmon, wininet and
# mlang stay Wine's (builtin) here: IE's are not on these programs' search path
# (XP's shlwapi delay-loads mlang, and a native-only mlang ends XP Explorer),
# and COM would load IE's urlmon by its registered path, which lacks CreateUri
# that Wine's own DLLs call (native,builtin ends XP Explorer too).
IE_ENGINE_HOSTS = ('rundll32.exe', 'xp-explorer.exe')
IE_SHARED = ('urlmon', 'wininet', 'mlang')
# XP's Photo Printing Wizard (assets/shell), in syswow64, and the class of
# netplwiz's Add Network Place Wizard ("Shell Publishing Wizard Object"), which
# netplwiz registers in its REGINST only (Wine's regsvr32 does not apply it).
PHOTO_WIZARD = 'photowiz.dll'
PUBLISHING_WIZARD = '{6B33163C-76A5-4B6C-BF21-45DE9CD503A1}'
NOT_IMPLEMENTED = 'Not implemented yet.'.encode('utf-16-le')
# linuxcols.dll's column handler (xp-explorer/helpers/linuxcols.c), and the
# property set of its columns.
LINUX_COLUMNS = '{48E91554-B8E3-45CE-A5C9-E7E65E654FF0}'
LINUX_PROPERTIES = '{9EFE7827-D3D3-4E38-BE40-BBFF8B12F657}'
# Its context menu handler, "Open in Linux Terminal", and the classes that ask
# it: folders, drives and the background of a folder window or the desktop.
LINUX_TERMINAL = '{8524E83F-A4B4-4B25-8120-520029CC6172}'
TERMINAL_CLASSES = ('Directory', 'Drive', r'Directory\Background')
# The static verbs of version 11, which would show the item a second time.
OLD_VERBS = ('Directory', 'Drive')
# The task pane's Details section for files and folders: XP's own lines, and
# between them the handler's hidden columns with a name in their values (IDs 6
# to 9). XP reads a property ID after a space; after a comma it takes 0.
LINUX_DETAILS = 'prop:Name;Type;' + ''.join(f'{LINUX_PROPERTIES} {n};' for n in range(6, 10)) + 'Write;Size'
# XP's Regional and Language Options and what it loads (assets/intl), native
# in rundll32 and in XP Explorer, whose Control Panel lists it.
INTL = ('intl.cpl', 'input.dll', 'syssetup.dll', 'sfcfiles.dll')
INTL_NATIVE = ('intl.cpl', 'input', 'syssetup', 'sfcfiles')
# XP's own settings dialogs (assets/settings), in the 32-bit system directory
# where XP's Control Panel finds them: Date and Time, Mouse and Keyboard (with
# the Device Manager pages of their Hardware tabs), Power Options, Sounds and
# Audio Devices with Volume Control, which Wine patch 0253 gives the system's
# volume; System Properties with its Computer Name tab (netid.dll), which Wine
# patch 0255 lets rename the Linux system. Wine has none of its own.
SETTINGS = ('timedate.cpl', 'main.cpl', 'devmgr.dll', 'powercfg.cpl', 'batmeter.dll', 'mmsys.cpl', 'mmdriver.inf',
            'sndvol32.exe', 'sysdm.cpl', 'netid.dll')
# The INFs of the mouse and keyboard devices that Wine patch 0318 makes of the
# Linux ones, out of Wine's own driver search (input.inf is Wine's name too).
DEVICE_INFS = ('msmouse.inf', 'keyboard.inf', 'input.inf')
# XP's actxprxy.dll (assets/com): the proxies with which a COM call crosses
# apartments, native in XP Explorer only. It covers every interface of Wine's
# actxprxy and has the same class ID. Wine's lacks ITrayNotify and
# INotificationCB, which Customize Notifications and the notification area use
# to talk to each other.
COM = ('actxprxy.dll',)
COM_PROXY = '{B8DA6310-E19B-11D0-933C-00A0C90DCAA9}'
TRAY_INTERFACES = (('{FB852B2C-6BAD-4605-9551-F15F87830935}', 'ITrayNotify'),
                   ('{D782CCBA-AFB0-43F1-94DB-FDA3779EACCB}', 'INotificationCB'))
# The class of .iso files, whose "Mount" starts linux-launch.exe --mount-iso.
ISO_CLASS = 'win4wine.isoimage'
LAYOUTS_KEY = r'System\CurrentControlSet\Control\Keyboard Layouts'
# XP's connect and disconnect dialogs (assets/network): mprui.dll, which
# Wine's mpr.dll calls (patch 0223), netplwiz.dll, which holds them, and the
# LAN Manager libraries mprui loads. Wine has none of these.
NETWORK = ('mprui.dll', 'netplwiz.dll', 'netui0.dll', 'netui1.dll', 'netui2.dll', 'netrap.dll')
# XP's Sharing tab, "Sharing and Security..." and the hand on a shared folder's
# icon (assets/network): ntshrui.dll, native in XP Explorer only, and its
# classes for sharing and for a shared folder that is moved or deleted.
SHARING = 'ntshrui.dll'
# XP's printer windows (assets/print), native in XP Explorer only: shell32's
# Printers and Faxes calls printui.dll, whose functions are stubs in Wine, and
# printui needs XP's compstui.dll for a printer's Properties.
PRINT = ('printui.dll', 'compstui.dll')
SHARING_PAGE = '{f81e9010-6ea4-11ce-a7ff-00aa003ca9f6}'
SHARING_COPY_HOOK = '{40dd6e20-7c17-11ce-a804-00aa003ca9f6}'
# shgina.dll's Shell.LocalMachine, which ntshrui asks whether guests may come
# in: linuxshare.dll's.
LOCAL_MACHINE = '{60664caf-af0d-0005-a300-5c7d25ff22a0}'
# The access of a new share (LanmanServer's DefaultSecurity), a self-relative
# security descriptor: Everyone may read (FILE_GENERIC_READ and
# FILE_GENERIC_EXECUTE). ntshrui's own default names generic rights, which it
# then takes for a share that may be changed, and ticks "Allow network users to
# change my files".
READ_ONLY_SHARE = (struct.pack('<BBHIIII', 1, 0, 0x8004, 0, 0, 0, 20)       # the descriptor: a DACL
                   + struct.pack('<BBHHH', 2, 0, 28, 1, 0)                  # the list: one entry
                   + struct.pack('<BBHI', 0, 0, 20, 0x001200a9)             # allow
                   + struct.pack('<BB6sI', 1, 1, bytes((0, 0, 0, 0, 0, 1)), 0))  # S-1-1-0, Everyone
# XP's Network Connections folder, in the 32-bit system directory: netshell.dll
# and netcfgx.dll (assets/tray), and the wired and wireless authentication DLLs
# netshell.dll loads (assets/connections). Wine's own netcfgx.dll and
# wzcsapi.dll stay everywhere but in XP Explorer. Wine's netman.dll serves the
# connections in the process (Wine patches 0272 and 0273), as XP's Network
# Connections service does: its managers, a LAN connection and the group
# policies, which XP's folder asks whether the user may change connections.
# XP's Explorer loads the folder's object in the notification area
# (ShellServiceObjectDelayLoad), which shows the connections' icons and
# their Status windows.
CONNECTIONS = ('netshell.dll', 'netcfgx.dll', 'dot3api.dll', 'dot3dlg.dll', 'onex.dll', 'eappcfg.dll',
               'eappprxy.dll', 'wzcsapi.dll')
CONNECTIONS_NATIVE = ('netcfgx', 'wzcsapi')
NETMAN_CLASSES = ('{BA126AD1-2166-11D1-B1D0-00805FC1270E}', '{BA126AE5-2166-11D1-B1D0-00805FC1270E}',
                  '{BA126ADB-2166-11D1-B1D0-00805FC1270E}', '{BA126AD8-2166-11D1-B1D0-00805FC1270E}')
CONNECTION_TRAY = '{7007ACCF-3202-11D1-AAD2-00805FC1270E}'
# XP's SP2 strings (assets/tray), in the system directory where XP's shell32
# looks for them: a network drive's name, "share on 'server'", among them.
SP2_STRINGS = 'xpsp2res.dll'
# XP's database components (assets/data): ADO, OLE DB, DAO and the
# Jet 4.0 engine, which database programs of XP's time expect. Wine has no Jet,
# and little of ADO. Where XP's MDAC.INF puts them, below Common Files; every
# other file of the group goes into the system directory.
DATA_FOLDERS = {
    'System/ADO': ('msado15.dll', 'msader15.dll', 'msador15.dll', 'msadomd.dll', 'msadox.dll', 'msadrh15.dll',
                   'msjro.dll', 'msado20.tlb', 'msado21.tlb', 'msado25.tlb', 'msado26.tlb', 'msado27.tlb'),
    'System/msadc': ('msadce.dll', 'msadcer.dll', 'msadcf.dll', 'msadcfr.dll', 'msadco.dll', 'msadcor.dll'),
    'System/OLE DB': ('oledb32.dll', 'oledb32r.dll', 'msdadc.dll', 'msdaenum.dll', 'msdaer.dll', 'msdaosp.dll',
                      'msdaps.dll', 'msdasc.dll', 'msdasql.dll', 'msdasqlr.dll', 'msdatt.dll', 'msdaurl.dll',
                      'msxactps.dll', 'msdatl3.dll'),
    'Microsoft Shared/DAO': ('dao360.dll',),
}
# What XP's setup registers (the RegisterDlls of MDAC.INF and SYSSETUP.INF), as
# far as it was extracted.
DATA_REGISTER = ('msado15.dll', 'msador15.dll', 'msadrh15.dll', 'msjro.dll', 'msadox.dll', 'msadomd.dll',
                 'msdadc.dll', 'msdaenum.dll', 'msdaer.dll', 'msdaps.dll', 'msdasc.dll', 'msdasql.dll',
                 'msdatt.dll', 'msdaurl.dll', 'msxactps.dll', 'oledb32.dll', 'oledb32r.dll', 'msdaosp.dll',
                 'msadce.dll', 'msadcf.dll', 'msadco.dll', 'msjet40.dll', 'msjtes40.dll', 'msrd3x40.dll',
                 'msjetoledb40.dll', 'msexch40.dll', 'msexcl40.dll', 'msltus40.dll', 'mspbde40.dll',
                 'msrd2x40.dll', 'mstext40.dll', 'msxbde40.dll', 'dao360.dll')
# Those that Wine has too: XP's, where they are (32-bit); 64-bit programs find
# only Wine's.
DATA_OVERRIDES = ('msado15', 'oledb32', 'msdaps', 'msdasql')
# Our network provider (xp-explorer/helpers/linuxnp.c): its service key, and
# the name XP's ntlanman.dll has, which XP's shell shows.
NETWORK_PROVIDER = 'linuxnp'
# File types that take XP's class, name and icon from its HIVECLS.INF: Wine
# registers some without an icon and others (.dll, .txt) not at all.
# .bfc, .doc and .wav: the New menu lists Briefcase, WordPad Document and Wave
# Sound only with a named class.
FILE_TYPES = ('.ani', '.bat', '.bfc', '.cmd', '.cur', '.dll', '.doc', '.drv', '.fon', '.hlp', '.ico', '.inf', '.ini',
              '.log', '.otf', '.pnf', '.reg', '.scr', '.sys', '.ttc', '.ttf', '.txt', '.wav')
# Where XP has an icon handler that this prefix lacks: shell32's TrueType icon
# for fontext.dll's, and a screen saver's own icon, as a program's.
TRUETYPE_ICON = r'%SystemRoot%\system32\shell32.dll,-156'
FILE_TYPE_ICONS = {'ttffile': TRUETYPE_ICON, 'ttcfile': TRUETYPE_ICON, 'otffile': TRUETYPE_ICON, 'scrfile': '%1'}
# The kinds of files (PerceivedType, as XP's shell32.dll registers them) whose
# extensions then take the kind's icon in SystemFileAssociations: Media
# Player's for audio and video (wmp.inf), XP's text page for text.
PERCEIVED_TYPES = ('audio', 'video', 'text')
# The security zones' policies for ShellExecute of high, moderate and low risk
# items (1806 to 1808), as XP's urlmon.dll registers them: 0 allow, 1 ask,
# 3 refuse, for My Computer, intranet, trusted, Internet and restricted sites.
ZONES_KEY = r'HKLM\Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones'
SHELL_ZONES = ((0, 0, 0), (0, 0, 0), (0, 0, 0), (1, 1, 0), (3, 1, 0))


def xp_explorer():
    """xp-explorer/scripts/prefix.py, with its helpers taken from .local/bridge."""
    spec = importlib.util.spec_from_file_location('xp_explorer_prefix', ROOT / 'xp-explorer/scripts/prefix.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.BIN = BRIDGE
    return module


# win4wine's own words in the registry, which XP has not: the prefix's
# language (xp-shell.json), English when it has none of these.
WORDS = {
    'ja': {'Open in Linux Terminal': 'Linux の端末で開く', 'Disc Image File': 'ディスク イメージ ファイル',
           '&Mount': 'マウント(&M)'},
}


def registry(xpx, language='en'):
    """What XP Explorer's registry profile adds to the session's (prefix/registry.py)."""
    words = WORDS.get(language, {})

    def word(text):
        return words.get(text, text)
    r = xpx.Reg()
    cu = 'HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\'
    # "Publish this folder to the Web" and "Order prints online" lead to
    # Microsoft's online services, which are gone.
    for name in ('NoPublishingWizard', 'NoOnlinePrintsWizard'):
        r.add(cu + r'Policies\Explorer', name, '1', 'REG_DWORD')
    advanced = cu + r'Explorer\Advanced'
    # XP's Internet Explorer 6 (and the Linux browser stand-in, also named
    # iexplore.exe); IE6's engine is native in it only.
    xpx.ie_registry(r)
    # DirectUser (the folder task pane), mydocs and XP's Display Properties,
    # native in XP Explorer and in rundll32, which XP's shell32 starts
    # Control Panel items with.
    cpl = tuple(c.rsplit('.', 1)[0] if c.endswith('.dll') else c for c in xpx.CPL)
    for dll in ('duser', 'mydocs') + cpl:
        r.add(r'HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides', dll, 'native')
    for dll in xpx.NATIVE + cpl + INTL_NATIVE:
        r.add(r'HKCU\Software\Wine\AppDefaults\rundll32.exe\DllOverrides', dll, 'native,builtin')
    for dll in INTL_NATIVE:
        r.add(r'HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides', dll, 'native')
    # Everywhere else Wine's own proxies, though XP's file is in syswow64. An
    # extraction without it leaves XP Explorer with Wine's too.
    r.add(r'HKCU\Software\Wine\DllOverrides', 'actxprxy', 'builtin')
    # The device classes' icons (their Icon, -id) are XP's setupapi.dll's (Wine
    # patch 0318; extras() places it).
    r.add(r'HKLM\Software\Wine\Setupapi', 'ClassIcons', r'C:\xp\res\setupapi.dll')
    r.add(r'HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides', 'actxprxy', 'native,builtin')
    for iid, name in TRAY_INTERFACES:
        r.add('HKCR\\Interface\\' + iid, None, name)
        r.add('HKCR\\Interface\\' + iid + '\\ProxyStubClsid32', None, COM_PROXY)
    # startmenu.exe drives XP's own Start panel settings and pins.
    # network-links.exe writes My Network Places' shortcuts
    # (session/network-shortcuts.c): one to \\HOST opens only if XP's shell32
    # made it.
    for program in ('startmenu.exe', 'network-links.exe'):
        for dll in ('shell32', 'shlwapi', 'comctl32', 'linkinfo', 'shdocvw', 'browseui'):
            r.add(rf'HKCU\Software\Wine\AppDefaults\{program}\DllOverrides', dll, 'native')
    # Wine's zones lack these, and its urlmon fails the check without them. XP's
    # shell32 asks before it opens a file system item such as the desktop's My
    # Documents, and drops the click and the context menu without a word. HKCU,
    # where Internet Options writes, still comes first.
    for zone, policies in enumerate(SHELL_ZONES):
        for action, policy in zip(('1806', '1807', '1808'), policies):
            r.add(f'{ZONES_KEY}\\{zone}', action, str(policy), 'REG_DWORD')
    # XP's task pane on the left of folder windows ("Use common tasks in folders").
    r.add(advanced, 'WebView', '1', 'REG_DWORD')
    r.add(advanced, 'Start_ShowRun', '1', 'REG_DWORD')
    r.add(advanced, 'Start_ShowNetPlaces', '1', 'REG_DWORD')
    # XP's shell32 adds a document to My Recent Documents (SHAddToRecentDocs) only
    # when this is 1; XP's setup writes it and this prefix did not.
    r.add(advanced, 'Start_TrackDocs', '1', 'REG_DWORD')
    # XP's own list of most used programs stays empty under Wine; the pins of
    # startmenu.exe recent stand in for it, without empty rows. StartMenuInit:
    # XP's first logon would clear the usage data and the pins.
    r.add(advanced, 'Start_MinMFU', '0', 'REG_DWORD')
    r.add(advanced, 'StartMenuInit', '2', 'REG_DWORD')
    # The notification area's icons start with the shell, as XP's systray.exe did.
    r.add(cu + 'Run', 'XPTray', r'C:\xp\bin\xptray.exe')
    # XP's shell32 registers this key itself (Open With's lists); the Start menu reads it too.
    associations = r'HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\FileAssociation'
    r.add(associations, 'KillList', '%1;explorer.exe;dvdplay.exe;mplay32.exe;msohtmed.exe;quikview.exe;'
          'rundll.exe;rundll32.exe;taskman.exe;bck32api.dll;')
    r.add(associations, 'CutList', ['Application File', 'MFC Application'], 'REG_MULTI_SZ')
    # A Control Panel item opened by its file (Run's desk.cpl, a shortcut) runs
    # where XP's Control Panel and desktop run it: C:\windows\rundll32.exe,
    # beside XP's common controls 6 (Wine patch 0153). system32's had version
    # 5 and gave Display Properties a second, Windows 95-style Settings page.
    r.add(r'HKCR\cplfile\shell\cplopen\command', None,
          r'C:\windows\rundll32.exe shell32.dll,Control_RunDLL "%1",%*')
    # XP's .theme files name their visual style with %ResourceDir%.
    r.add(r'HKLM\System\CurrentControlSet\Control\Session Manager\Environment', 'ResourceDir',
          r'%SystemRoot%\resources', 'REG_EXPAND_SZ')
    # The folder task pane, Display Properties' pages and the Start menu's
    # other classes (xp-explorer/scripts/prefix.py SERVERS).
    for clsid, dll in xpx.SERVERS:
        r.add('HKCR\\CLSID\\' + clsid + '\\InprocServer32', None, dll)
        r.add('HKCR\\CLSID\\' + clsid + '\\InprocServer32', 'ThreadingModel', 'Apartment')
    # "E-mail this file" drops the files on XP's Mail Recipient (sendmail.dll, not here):
    # the stand-in answers with "Not implemented yet."
    mail = 'HKCR\\CLSID\\' + MAIL_RECIPIENT
    r.add(mail, None, 'Mail Recipient')
    r.add(mail + '\\InprocServer32', None, r'C:\windows\syswow64\wzcdlg.dll')
    r.add(mail + '\\InprocServer32', 'ThreadingModel', 'Apartment')
    # "Print pictures" drops the pictures on XP's Photo Printing Wizard (photowiz.dll). Without
    # it in the extraction, the same helper answers with "Not implemented yet.";
    # wizards() registers XP's over it.
    photos = 'HKCR\\CLSID\\' + PHOTO_PRINTING
    r.add(photos, None, 'DropTarget Object for Photo Printing Wizard')
    r.add(photos + '\\InprocServer32', None, r'C:\windows\syswow64\wzcdlg.dll')
    r.add(photos + '\\InprocServer32', 'ThreadingModel', 'Apartment')
    # Linux permissions, owner, group and path in folder windows' Details view.
    linux_columns = 'HKCR\\CLSID\\' + LINUX_COLUMNS
    r.add(linux_columns, None, 'Linux columns')
    r.add(linux_columns + '\\InprocServer32', None, r'C:\xp\bin\linuxcols.dll')
    r.add(linux_columns + '\\InprocServer32', 'ThreadingModel', 'Apartment')
    r.add('HKCR\\Folder\\shellex\\ColumnHandlers\\' + LINUX_COLUMNS, None, 'Linux columns')
    # Where XP lists its own extensions (checked with EnforceShellExtensionSecurity).
    r.add(r'HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved', LINUX_COLUMNS,
          'Linux columns')
    # XP's setup gives these keys no Details list in this prefix, and a file
    # type's own list comes first.
    for key in ('*', 'Directory'):
        r.add('HKCR\\' + key, 'Details', LINUX_DETAILS)
    # "Open in Linux Terminal" (linuxcols.dll's second class), which starts
    # linux-launch.exe (session/linux-launch.c).
    linux_terminal = 'HKCR\\CLSID\\' + LINUX_TERMINAL
    r.add(linux_terminal, None, word('Open in Linux Terminal'))
    r.add(linux_terminal + '\\InprocServer32', None, r'C:\xp\bin\linuxcols.dll')
    r.add(linux_terminal + '\\InprocServer32', 'ThreadingModel', 'Apartment')
    for key in TERMINAL_CLASSES:
        r.add('HKCR\\' + key + '\\shellex\\ContextMenuHandlers\\LinuxTerminal', None, LINUX_TERMINAL)
    r.add(r'HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved', LINUX_TERMINAL,
          word('Open in Linux Terminal'))
    iso = 'HKCR\\' + ISO_CLASS
    r.add(iso, None, word('Disc Image File'))
    r.add(iso + '\\DefaultIcon', None, r'C:\xp\bin\iso-disc.ico')
    r.add(iso + '\\shell', None, 'mount')
    r.add(iso + '\\shell\\mount', None, word('&Mount'))
    r.add(iso + '\\shell\\mount\\command', None, r'"C:\xp\bin\linux-launch.exe" --mount-iso "%1"')
    # Network drives: Wine's mpr.dll loads the providers of this list.
    service = 'HKLM\\System\\CurrentControlSet\\Services\\' + NETWORK_PROVIDER
    r.add(service + '\\NetworkProvider', 'Name', 'Microsoft Windows Network')
    r.add(service + '\\NetworkProvider', 'ProviderPath', r'C:\xp\bin\linuxnp.dll')
    r.add(r'HKLM\System\CurrentControlSet\Control\NetworkProvider\Order', 'ProviderOrder', NETWORK_PROVIDER)
    if language == 'ja':
        # Japanese text in a font without it (Notepad's FixedSys): Windows
        # takes the characters from MS Gothic; Wine's Uniscribe, which edit
        # controls draw with, from SimSun, which the prefix lacks (Wine 0185
        # puts the text on the line's baseline). The scripts' tags: hani, kana.
        for tag in ('696e6168', '616e616b'):
            r.add(r'HKCU\Software\Wine\Uniscribe\Fallback', tag, 'MS Gothic')
    return r


def connection_file(assets, name):
    """Where the extraction has one of CONNECTIONS: the tray group or its own."""
    for group in ('tray', 'connections'):
        if (assets / group / name).is_file():
            return assets / group / name
    return None


def has_connections(assets):
    """Whether XP's Network Connections folder can be set up: all its files and
    the network INFs (prefix/xp_network.py)."""
    return all(connection_file(assets, name) for name in CONNECTIONS) and bool(xp_network.registry(assets / 'tray'))


def connections_registry(xpx):
    r = xpx.Reg()
    for dll in CONNECTIONS_NATIVE:
        r.add(r'HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides', dll, 'native')
    for clsid in NETMAN_CLASSES:
        key = 'HKCR\\CLSID\\' + clsid + '\\InprocServer32'
        r.add(key, None, 'netman.dll')
        r.add(key, 'ThreadingModel', 'Both')
        r.add(key, 'LocalServerInProcess', '')
    r.add(r'HKLM\Software\Microsoft\Windows\CurrentVersion\ShellServiceObjectDelayLoad', 'Network.ConnectionTray',
          CONNECTION_TRAY)
    # The New Connection Wizard makes Remote Access (dial-up, VPN, PPPoE)
    # connections, which have nothing under them here (Wine's rasapi32): XP's
    # own policy leaves it out of the folder, for administrators too (as
    # measured on XP SP3).
    policies = r'HKCU\Software\Policies\Microsoft\Windows\Network Connections'
    r.add(policies, 'NC_NewConnectionWizard', '0', 'REG_DWORD')
    r.add(policies, 'NC_EnableAdminProhibits', '1', 'REG_DWORD')
    return r


def connections(assets, prefix, wine, xpx):
    """XP's Network Connections folder: netshell.dll's and netcfgx.dll's own
    registrations, the classes and overrides of connections_registry, and XP's network components
    (prefix/xp_network.py), with the files already in syswow64 (stage)."""
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all')
    env.pop('WINEARCH', None)
    subprocess.run([wine, r'C:\windows\syswow64\regsvr32.exe', '/s', r'C:\windows\syswow64\netshell.dll'],
                   env=env, check=False)
    # XP's netcfgx.dll registers the components' notify objects, TCP/IP's
    # (its Properties) among them; Wine's own registers none.
    subprocess.run([wine, r'C:\windows\syswow64\regsvr32.exe', '/s', r'C:\windows\syswow64\netcfgx.dll'],
                   env=dict(env, WINEDLLOVERRIDES='netcfgx=n'), check=False)
    regedit(wine, prefix, connections_registry(xpx).text())
    regedit(wine, prefix, xp_network.registry(assets / 'tray'))


def wizards(assets, xpx):
    """IE6's engine in rundll32 and XP Explorer, and the classes of XP's wizards
    that use it (IE_ENGINE_HOSTS), as .reg text."""
    import xpreg
    r = xpx.Reg()
    for program in IE_ENGINE_HOSTS:
        for dll in xpx.IE_NATIVE:
            r.add(rf'HKCU\Software\Wine\AppDefaults\{program}\DllOverrides', dll,
                  'builtin' if dll in IE_SHARED else 'native')
    texts = [r.text()]

    def module(name):
        path = rf'%SystemRoot%\system32\{name}'
        return {'_SYS_MOD_PATH': path, '_MOD_PATH': path}
    netplwiz = assets / 'network/netplwiz.dll'
    if netplwiz.is_file():
        texts.append(xpreg.hive_entries(xpreg.reginst(netplwiz), 'HKCR', ('CLSID\\' + PUBLISHING_WIZARD,),
                                        extra=module('netplwiz.dll')))
    photowiz = assets / 'shell' / PHOTO_WIZARD
    if photowiz.is_file():
        text = xpreg.reginst(photowiz)
        texts += [xpreg.hive_entries(text, root, ('',), extra=module(PHOTO_WIZARD)) for root in ('HKCR', 'HKLM')]
    return texts


def has_print(assets):
    """Whether both of XP's printer DLLs were extracted: one alone is of no use."""
    return all((assets / 'print' / name).is_file() for name in PRINT)


def print_registry(xpx):
    """XP's printer windows in XP Explorer. Its Add Printer wizard installs
    Windows drivers, which cannot print here, so the policy turns it off."""
    r = xpx.Reg()
    for name in PRINT:
        dll = name.removesuffix('.dll')
        r.add(r'HKCU\Software\Wine\DllOverrides', dll, 'builtin')
        r.add(r'HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides', dll, 'native')
    r.add(r'HKCU\Software\Microsoft\Windows\CurrentVersion\Policies\Explorer', 'NoAddPrinter', '1', 'REG_DWORD')
    return r


def sharing_registry(xpx):
    """What XP's setup registers for ntshrui.dll (HIVECLS.INF, HIVESFT.INF),
    and what it needs to show anything."""
    r = xpx.Reg()
    r.add(r'HKCU\Software\Wine\DllOverrides', 'ntshrui', 'builtin')
    r.add(r'HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides', 'ntshrui', 'native')
    approved = r'HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved'
    for clsid in (SHARING_PAGE, SHARING_COPY_HOOK):
        key = 'HKCR\\CLSID\\' + clsid
        r.add(key, None, 'Shell extensions for sharing')
        r.add(key + '\\InprocServer32', None, SHARING)
        r.add(key + '\\InprocServer32', 'ThreadingModel', 'Apartment')
        r.add(approved, clsid, 'Shell extensions for sharing')
    for item in ('Directory', 'Drive'):
        for handlers in ('ContextMenuHandlers', 'PropertySheetHandlers'):
            r.add(f'HKCR\\{item}\\shellex\\{handlers}\\Sharing', None, SHARING_PAGE)
    r.add(r'HKCR\Directory\shellex\CopyHookHandlers\Sharing', None, SHARING_COPY_HOOK)
    key = 'HKCR\\CLSID\\' + LOCAL_MACHINE
    r.add(key, None, 'Shell Local Machine')
    r.add(key + '\\InprocServer32', None, r'C:\xp\bin\linuxshare.dll')
    r.add(key + '\\InprocServer32', 'ThreadingModel', 'Apartment')
    # The shell asks it whether a folder is shared.
    r.add(r'HKCR\Network\SharingHandler', None, SHARING)
    # Simple File Sharing is XP's own way on a computer outside a domain:
    # "Share this folder on the network". The Server service (Wine's
    # LanmanServer) need not run for it.
    r.add(r'HKLM\System\CurrentControlSet\Control\Lsa', 'ForceGuest', '1', 'REG_DWORD')
    r.add(r'HKLM\System\CurrentControlSet\Services\LanmanServer\DefaultSecurity', 'SrvsvcDefaultShareInfo',
          READ_ONLY_SHARE.hex(), 'REG_BINARY')
    # Wine's netapi32 passes the shares to ours (patch 0226).
    r.add(r'HKLM\Software\win4wine', 'ShareProvider', r'C:\xp\bin\linuxshare.dll')
    return r


def accounts_registry(xpx):
    """Wine's netapi32 passes XP's User Accounts over the Linux users to ours (patch 0229):
    linuxaccounts.dll, which the account helper of session/account.c serves."""
    r = xpx.Reg()
    r.add(r'HKLM\Software\win4wine', 'AccountProvider', r'C:\xp\bin\linuxaccounts.dll')
    return r


def has_data(assets):
    """Whether XP's database components were extracted."""
    return all((assets / 'data' / name).is_file() for name in ('msado15.dll', 'oledb32.dll', 'msjet40.dll'))


def data_registry(xpx):
    r = xpx.Reg()
    for dll in DATA_OVERRIDES:
        r.add(r'HKCU\Software\Wine\DllOverrides', dll, 'native,builtin')
    # The version of the data access components, as programs check for it (HIVESFT.INF).
    for name in ('Version', 'FullInstallVer'):
        r.add(r'HKLM\Software\Microsoft\DataAccess', name, '2.81.1132.0')
    return r


def data_targets(prefix):
    """(file of the data group, where it goes in the prefix)."""
    drive = prefix / 'drive_c'
    common = drive / 'Program Files (x86)/Common Files'

    def folder(path):
        # Wine's folders may differ in case from XP's; Linux tells them apart.
        target = common
        for part in path.split('/'):
            found = [p for p in target.glob('*') if p.name.lower() == part.lower()]
            target = found[0] if found else target / part
        return target

    placed = {name: folder(path) for path, names in DATA_FOLDERS.items() for name in names}
    system = drive / 'windows/syswow64'
    for source in sorted((prefix / 'drive_c/xp/data').glob('*')):
        yield source, placed.get(source.name, system) / source.name


def stage_data(prefix):
    for source, target in data_targets(prefix):
        if not same(source, target):
            target.parent.mkdir(parents=True, exist_ok=True)
            temporary = target.with_name(f'.{target.name}.xp')
            shutil.copyfile(source, temporary)
            temporary.replace(target)


def install_data(prefix, wine):
    """XP's database components register themselves, as XP's setup has them do.
    After wineboot, which registers Wine's own ADO and OLE DB over them."""
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=')
    env.pop('WINEARCH', None)
    targets = {source.name: target for source, target in data_targets(prefix)}
    for name in DATA_REGISTER:
        if name not in targets:
            continue
        # By its path on C:, which the library writes into the registry.
        path = 'C:\\' + str(targets[name].relative_to(prefix / 'drive_c')).replace('/', '\\')
        code = subprocess.run([wine, r'C:\windows\syswow64\regsvr32.exe', '/s', path], env=env, check=False).returncode
        if code:
            print(f'* {name} did not register (regsvr32 returned {code})', flush=True)


def iso_class(wine, prefix):
    """Make .iso files ISO_CLASS's, unless a program has given them a class of its own."""
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=')
    env.pop('WINEARCH', None)
    query = subprocess.run([wine, 'reg', 'query', r'HKCR\.iso', '/ve'], env=env, capture_output=True,
                           text=True, errors='replace', check=False)
    value = re.search(r'REG_(?:EXPAND_)?SZ[ \t]+(.*)', query.stdout) if not query.returncode else None
    # "(value not set)": a key without a default value.
    if not value or value[1].strip() in ('', '(value not set)', ISO_CLASS):
        regedit(wine, prefix, 'Windows Registry Editor Version 5.00\r\n\r\n'
                f'[HKEY_CLASSES_ROOT\\.iso]\r\n@="{ISO_CLASS}"\r\n')


def reg_values(text):
    """The keys of .reg TEXT: {key in lower case: (key, {value name in lower
    case, None the default: its line})}. Continuation lines are left out."""
    keys, values = {}, None
    for line in text.splitlines():
        if line.startswith('[') and not line.startswith('[-'):
            key = line[1:line.rindex(']')]
            values = keys.setdefault(key.lower(), (key, {}))[1]
        elif values is not None and (match := re.match(r'(@|"(?:[^"\\]|\\.)*")=', line)):
            values[None if match[1] == '@' else match[1][1:-1].lower()] = line
    return keys


def file_types(hivecls, shell32, present):
    """The .reg text that gives FILE_TYPES what XP's setup registers for them
    (HIVECLS, its INF's text): the extension's class, the class's name,
    AlwaysShowExt and icon; and the extensions of PERCEIVED_TYPES their kind
    (SHELL32, its REGINST's text). Only values missing from PRESENT (an export
    of HKCR) are added, and an extension that has another class keeps it."""
    import xpreg
    present = reg_values(present)
    root = 'HKEY_CLASSES_ROOT\\'
    added = {}

    def default(keys, key):
        line = keys.get((root + key).lower(), (None, {}))[1].get(None, '')
        return line[3:-1] if line.startswith('@="') else ''

    def add(key, name, line):
        old = present.get((root + key).lower(), (None, {}))[1].get(name and name.lower())
        if old is None or old == '@=""':
            added.setdefault(root + key, {})[name] = line

    extensions = reg_values(xpreg.hive_entries(hivecls, 'HKCR', FILE_TYPES))
    classes = {extension: default(extensions, extension) for extension in FILE_TYPES}
    xp = reg_values(xpreg.hive_entries(hivecls, 'HKCR', tuple(sorted(set(filter(None, classes.values()))))))
    for extension, name in classes.items():
        if not name or default(present, extension) not in ('', name):
            continue
        add(extension, None, f'@="{name}"')
        for key, value in ((name, None), (name, 'AlwaysShowExt'), (name + '\\DefaultIcon', None)):
            line = xp.get((root + key).lower(), (None, {}))[1].get(value and value.lower())
            if line:
                add(key, value, line)
        if name in FILE_TYPE_ICONS:
            icon = (FILE_TYPE_ICONS[name] + '\0').encode('utf-16le')
            add(name + '\\DefaultIcon', None, '@=hex(2):' + ','.join(f'{b:02x}' for b in icon))
    for key, values in reg_values(xpreg.hive_entries(shell32, 'HKCR', ('',))).values():
        extension, line = key[len(root):], values.get('perceivedtype', '')
        if extension.startswith('.') and '\\' not in extension and line.partition('=')[2].strip('"') in PERCEIVED_TYPES:
            add(extension, 'PerceivedType', line)
    # XP's setup gives text files' icon; wmp.inf has given audio's and video's.
    text = r'SystemFileAssociations\text\DefaultIcon'
    line = reg_values(xpreg.hive_entries(hivecls, 'HKCR', (text,))).get((root + text).lower(), (None, {}))[1].get(None)
    if line:
        add(text, None, line)
    lines = ['Windows Registry Editor Version 5.00', '']
    for key, values in added.items():
        lines += [f'[{key}]', *values.values(), '']
    return '\r\n'.join(lines) + '\r\n'


def add_file_types(assets, prefix, wine):
    """XP's icons for file types, as far as the prefix has none (file_types)."""
    import xpreg
    inf = assets / 'inf/hivecls.inf'
    if not inf.is_file():
        return
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all')
    env.pop('WINEARCH', None)
    with tempfile.TemporaryDirectory() as temp:
        export = Path(temp) / 'classes.reg'
        subprocess.run([wine, r'C:\windows\syswow64\regedit.exe', '/E', 'Z:' + str(export).replace('/', '\\'),
                        'HKEY_CLASSES_ROOT'], env=env, check=True)
        present = xpreg.read_inf(export)
    shell32 = xpreg.reginst(assets / 'system32/shell32.dll')
    regedit(wine, prefix, file_types(xpreg.read_inf(inf), shell32, present))


def shell_new(assets):
    """The New menu's items that XP's HIVECLS.INF registers (Text Document,
    Rich Text Document, Wave Sound, Shortcut, Briefcase): its ShellNew keys, as
    .reg text. The components' AddReg then changes some of them, as on XP."""
    import xpreg
    text = xpreg.read_inf(assets / 'inf/hivecls.inf')
    keys = sorted({xpreg.fields(line)[1] for line in text.splitlines()
                   if line.upper().startswith('HKCR,') and 'shellnew' in line.lower()})
    return xpreg.hive_entries(text, 'HKCR', tuple(k for k in keys if k.lower().endswith('shellnew')))


def install_components(assets, prefix, wine):
    """XP's accessories and games, and the New menu (xp_components)."""
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all')
    env.pop('WINEARCH', None)
    if (assets / 'inf/hivecls.inf').is_file():
        import xpreg
        regedit(wine, prefix, shell_new(assets))
        regedit(wine, prefix, xpreg.hive_entries(xpreg.read_inf(assets / 'inf/hivecls.inf'), 'HKCR',
                                                 xp_components.CLASSES))

    def links(text):
        link_env = dict(env, WINEDLLOVERRIDES='winemenubuilder.exe=d')
        result = subprocess.run([wine, str(prefix / 'drive_c/xp/bin/linux-links.exe')], env=link_env, input=text,
                                capture_output=True, text=True, encoding='utf-8', timeout=120)
        failed = [line for line in result.stdout.splitlines() if not line.startswith('ok ')]
        if result.returncode or failed:
            print(f'* Start menu items failed: {failed or result.stderr[-500:]}', flush=True)

    def register(path):
        subprocess.run([wine, r'C:\windows\syswow64\regsvr32.exe', '/s', path], env=env, check=False)

    # XP's Wave Sound class (SoundRec, for .wav) has only Record; on XP, Windows
    # Media Player's unregmp2.exe adds Play and Open in code. The same verbs as
    # xp-explorer's install_wmp gives the other media types.
    player = r'"%ProgramFiles%\Windows Media Player\wmplayer.exe"'
    verbs = xp_explorer().Reg()
    verbs.add(r'HKCR\SoundRec\shell', None, 'play')
    for verb, option in (('open', '/Open'), ('play', '/Play')):
        verbs.add(rf'HKCR\SoundRec\shell\{verb}\command', None, f'{player} {option} "%1"', 'REG_EXPAND_SZ')
    # The same for MIDI Sequence (MIDFile, .mid and .rmi), but with Media Player
    # 5.1's command (HIVECLS.INF's for MPlayer): Windows Media Player 9 does
    # not start here (BUGS.md), and Media Player 5.1 plays MIDI through the
    # synth (swsynth.dll) and closes at the end.
    verbs.add(r'HKCR\MIDFile\shell', None, 'play')
    verbs.add(r'HKCR\MIDFile\shell\play', None, '&Play')
    verbs.add(r'HKCR\MIDFile\shell\play\command', None, 'mplay32.exe /play /close "%L"')
    verbs.add(r'HKCR\MIDFile\shell\open', None, '&Open')
    verbs.add(r'HKCR\MIDFile\shell\open\command', None, 'mplay32.exe "%L"')
    # The EUDC registration XP carries, as prefix/win2k.py plants it: the
    # code ranges under Nls\Codepage (without them eudcedit.exe exits at
    # startup) and the default EUDC font of each Far East code page (where
    # the editor saves and from which text draws the user's characters).
    eudc_range = r'HKLM\SYSTEM\CurrentControlSet\Control\Nls\Codepage\EUDCCodeRange'
    for codepage, ranges in (('932', 'F040-F9FC'), ('936', 'AAA1-AFFE,F8A1-FEFE,A140-A7A0'),
                             ('949', 'C9A1-C9FE,FEA1-FEFE'), ('950', 'FA40-FEFE,8E40-A0FE,8140-8DFE,C6A1-C8FE'),
                             ('Unicode', 'E000-F8FF')):
        verbs.add(eudc_range, codepage, ranges)
    for codepage in ('932', '936', '949', '950'):
        verbs.add(rf'HKCU\EUDC\{codepage}', 'SystemDefaultEUDCFont', r'C:\windows\fonts\EUDC.TTE')
    regedit(wine, prefix, verbs.text())
    copies, items = xp_components.install(assets, prefix, user(prefix), lambda text: regedit(wine, prefix, text),
                                          links, register)
    print(f'* {len(copies)} files, {sum(1 for i in items if i["file"])} Start menu items', flush=True)
    # XP's shell keeps the New menu's list here and would not show the new items.
    regedit(wine, prefix, 'Windows Registry Editor Version 5.00\r\n\r\n[-HKEY_CURRENT_USER\\Software\\Microsoft'
            '\\Windows\\CurrentVersion\\Explorer\\Discardable\\PostSetup\\ShellNew]\r\n\r\n')


def user(prefix):
    """The user's profile folder name in the prefix."""
    names = [p.name for p in (prefix / 'drive_c/users').iterdir()
             if p.is_dir() and not p.is_symlink() and p.name.lower() not in ('public', 'default')]
    return os.environ.get('USER') if os.environ.get('USER') in names else (names[0] if names else 'Public')


def removals():
    """The keys of earlier versions that are in the way (Reg only adds)."""
    keys = ''.join(f'[-HKEY_CLASSES_ROOT\\{key}\\shell\\linuxterminal]\r\n\r\n' for key in OLD_VERBS)
    return 'Windows Registry Editor Version 5.00\r\n\r\n' + keys


def keyboard_layouts(assets):
    """XP's keyboard layouts (HKLM's Keyboard Layouts), as XP's setup
    registers them: HIVESYS.INF's US layouts and INTL.INF's language groups.
    input.dll lists them; without the key it reports an incompatible
    keyboard driver. Input methods (IME) are left out: they need their own
    files."""
    import xpreg
    intl = assets / 'intl'
    texts = [xpreg.hive_entries(xpreg.read_inf(intl / 'hivesys.inf'), 'HKLM', (LAYOUTS_KEY,))]
    raw = (intl / 'intl.inf').read_bytes()
    text = raw.decode('utf-16') if raw[:2] in (b'\xff\xfe', b'\xfe\xff') else raw.decode('latin-1')
    # Its strings and the sections that add the layouts of each language
    # group, named [AddReg] for xpreg (not the ones that remove them).
    lines, section = [], None
    for line in text.splitlines():
        if line.strip().startswith('['):
            section = line.strip().strip('[]').lower()
            if section == 'strings' or section.startswith('kbd.lgreg.install.'):
                lines.append('[Strings]' if section == 'strings' else '[AddReg]')
        elif section == 'strings' or (section or '').startswith('kbd.lgreg.install.'):
            lines.append(line)
    texts.append(xpreg.hive_entries('\n'.join(lines), 'HKLM', (LAYOUTS_KEY,)))
    return texts


def regedit(wine, prefix, text, programs=(r'C:\windows\syswow64\regedit.exe',)):
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all')
    env.pop('WINEARCH', None)
    with tempfile.TemporaryDirectory() as temp:
        reg = Path(temp) / 'extras.reg'
        reg.write_text(text, encoding='utf-16')
        # The 32-bit regedit writes the view that the 32-bit XP shell reads.
        for program in programs:
            subprocess.run([wine, program, '/S', 'Z:' + str(reg).replace('/', '\\')], env=env, check=True)


# Wine's languages of the prefix languages, for tz-names.exe.
LOCALES = {'ja': 'ja_JP.UTF-8', 'de': 'de_DE.UTF-8'}


def time_zones(assets, prefix, wine, language):
    """XP's Date and Time Properties with Wine's time zones: their names in the
    prefix's language and XP's MapID (the world map's regions of a zone), from
    the user's HIVESFT.INF (prefix/tz-names.c)."""
    import xpreg
    helper = BRIDGE / 'tz-names.exe'
    hivesft = assets / 'inf/hivesft.inf'
    if not helper.is_file():
        print('* Left out: time zone names, tz-names.exe is not built (bridge-wm/build.sh)', flush=True)
        return
    if hivesft.is_file():
        zones = re.findall(r'Time Zones\\([^"]+)","MapID",0x00000002,"([^"]*)"', xpreg.read_inf(hivesft))
        key = r'HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Time Zones'
        text = 'Windows Registry Editor Version 5.00\n\n' + ''.join(
            f'[{key}\\{name}]\n"MapID"="{value}"\n\n' for name, value in zones)
        # Both registry views (C:\windows\regedit.exe is the 64-bit one).
        regedit(wine, prefix, text, programs=(r'C:\windows\syswow64\regedit.exe', r'C:\windows\regedit.exe'))
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all')
    env.pop('WINEARCH', None)
    locale = LOCALES.get(language, 'en_US.UTF-8')
    env.update(LANG=locale, LC_ALL=locale)
    subprocess.run([wine, str(helper)], env=env, check=False)


def power_schemes(assets, prefix, wine):
    """Power Options' schemes as XP sets them up, from the user's HIVEDEF.INF
    (the user's part: names, monitor and standby times, the active scheme) and
    HIVESFT.INF (the machine's): Wine has none. Wine patch 0252 reads and
    writes them where XP keeps them; the session (session/screen.c) follows
    the active one. A prefix that has them already keeps the user's choices."""
    import xpreg
    hivedef, hivesft = assets / 'inf/hivedef.inf', assets / 'inf/hivesft.inf'
    if not (hivedef.is_file() and hivesft.is_file()):
        return
    if re.search(r'^\[Control Panel\\\\PowerCfg\]', (prefix / 'user.reg').read_text(errors='replace'), re.MULTILINE):
        return
    user = xpreg.hive_entries(xpreg.read_inf(hivedef), 'HKCU', (r'Control Panel\PowerCfg',))
    machine = xpreg.hive_entries(xpreg.read_inf(hivesft), 'HKLM',
                                 (r'SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\PowerCfg',))
    regedit(wine, prefix, user)
    # The machine's part where the 32-bit Power Options reads it.
    regedit(wine, prefix, machine)


def notepad_defaults(assets, prefix, wine):
    """Notepad's font as XP sets it up, from the user's HIVEDEF.INF (FixedSys,
    9 points); Wine's own default is System. A font the user chose stays."""
    import xpreg
    hivedef = assets / 'inf/hivedef.inf'
    if not hivedef.is_file():
        return
    match = re.search(r'^\[Software\\\\Microsoft\\\\Notepad\][^\[]*?^"lfFaceName"="([^"]*)"',
                      (prefix / 'user.reg').read_text(errors='replace'), re.MULTILINE | re.DOTALL)
    if match and match.group(1) != 'System':
        return
    regedit(wine, prefix, xpreg.hive_entries(xpreg.read_inf(hivedef), 'HKCU', (r'Software\Microsoft\Notepad',)))


# urlmon.dll's names of the security zones 0 to 4 (its REGINST's strings).
ZONE_NAMES = ('local', 'intranet', 'trusted', 'internet', 'untrusted')


def zone_names(assets, prefix, wine, language):
    """The security zones' names and descriptions as XP's urlmon.dll registers
    them (folder windows show the zone in the status bar; Internet Options
    lists them); Wine's are English."""
    import xpreg
    urlmon = assets / 'ie/urlmon.dll'
    if not urlmon.is_file():
        return
    strings = {}
    for line in xpreg.reginst(urlmon, 'cp932' if language == 'ja' else 'cp1252').splitlines():
        key, sep, value = line.partition('=')
        if sep:
            strings[key.strip().lower()] = value.strip().strip('"')
    zones = r'Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones'
    lines = ['Windows Registry Editor Version 5.00', '']
    for zone, name in enumerate(ZONE_NAMES):
        values = [f'"{value}"="{strings[key]}"' for value, key in (('DisplayName', 'name_' + name),
                                                                   ('Description', 'desc_' + name))
                  if strings.get(key)]
        if values:
            for root in ('HKEY_CURRENT_USER', 'HKEY_LOCAL_MACHINE'):
                lines += [f'[{root}\\{zones}\\{zone}]', *values, '']
    # Both registry views (C:\windows\regedit.exe is the 64-bit one).
    regedit(wine, prefix, '\r\n'.join(lines) + '\r\n',
            programs=(r'C:\windows\syswow64\regedit.exe', r'C:\windows\regedit.exe'))


def screen_saver_mapping(wine, prefix):
    """Display Properties writes the chosen screen saver to system.ini's [boot]
    and reads it from the registry: Windows keeps that entry in the registry
    (IniFileMapping), which Wine follows once it is set up."""
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=')
    env.pop('WINEARCH', None)
    # Wine reads the mapping from the 64-bit view only.
    subprocess.run([wine, 'reg', 'add',
                    r'HKLM\Software\Microsoft\Windows NT\CurrentVersion\IniFileMapping\system.ini\boot',
                    '/v', 'SCRNSAVE.EXE', '/d', r'USR:Control Panel\Desktop', '/f', '/reg:64'], env=env, check=True)


def stop(wine, prefix):
    env = dict(os.environ, WINEPREFIX=str(prefix))
    server = str(Path(shutil.which(wine) or wine).resolve().with_name('wineserver'))
    subprocess.run([server, '-k'], env=env, check=False, timeout=30)
    subprocess.run([server, '-w'], env=env, check=False, timeout=120)


def copy_files(assets, prefix):
    xp = prefix / 'drive_c/xp'
    (xp / 'bin').mkdir(parents=True, exist_ok=True)
    for helper in HELPERS:
        shutil.copy(BRIDGE / helper, xp / 'bin' / helper)
    for old in OLD_HELPERS:
        (xp / 'bin' / old).unlink(missing_ok=True)
    if (assets / 'tray').is_dir():
        shutil.copytree(assets / 'tray', xp / 'tray', dirs_exist_ok=True)
    native = xp / 'native'
    for path in [assets / 'system32/duser.dll', *(assets / 'cpl').glob('*'), *(assets / 'shell').glob('*')]:
        if path.is_file():
            shutil.copyfile(path, native / path.name)
    # XP's screen savers where the Screen Saver tab looks for them: the 32-bit
    # system directory (syswow64), with logon.scr ("Windows XP") from the cpl group.
    system = prefix / 'drive_c/windows/syswow64'
    for path in [assets / 'cpl/logon.scr', *(assets / 'screensavers').glob('*.scr')]:
        if path.is_file() and system.is_dir():
            shutil.copyfile(path, system / path.name)
    # XP's Windows Classic theme for Display Properties. A prefix has both
    # Wine's windows/resources/themes and win4wine's Resources/Themes; on
    # Linux they are two folders, and Display Properties lists one of them.
    windows = prefix / 'drive_c/windows'
    for name in ('Resources/Themes', 'resources/themes'):
        if (assets / 'themes').is_dir() and (windows / name).is_dir():
            shutil.copytree(assets / 'themes', windows / name, dirs_exist_ok=True)
    for name in COM:
        if (assets / 'com' / name).is_file():
            shutil.copyfile(assets / 'com' / name, native / name)
    if (assets / 'network/netplwiz.dll').is_file():
        for name in NETWORK:
            shutil.copyfile(assets / 'network' / name, native / name)
    if (assets / 'network' / SHARING).is_file():
        shutil.copyfile(assets / 'network' / SHARING, native / SHARING)
    if has_print(assets):
        for name in PRINT:
            shutil.copyfile(assets / 'print' / name, native / name)
    if (assets / 'tray' / SP2_STRINGS).is_file():
        shutil.copyfile(assets / 'tray' / SP2_STRINGS, native / SP2_STRINGS)
    if has_connections(assets):
        for name in CONNECTIONS:
            shutil.copyfile(connection_file(assets, name), native / name)
    for name in SETTINGS:
        # Power Options and its battery meter come with the tray (stobject.dll).
        for group in ('settings', 'tray'):
            if (assets / group / name).is_file():
                shutil.copyfile(assets / group / name, native / name)
                break
    write_infs(windows)
    for name in DEVICE_INFS:
        if (assets / 'settings' / name).is_file():
            (windows / 'inf/win4wine').mkdir(parents=True, exist_ok=True)
            shutil.copyfile(assets / 'settings' / name, windows / 'inf/win4wine' / name)
    # XP's setupapi.dll, for the device classes' icons only (registry()).
    if (assets / 'settings/setupapi.dll').is_file():
        (windows.parent / 'xp/res').mkdir(parents=True, exist_ok=True)
        shutil.copyfile(assets / 'settings/setupapi.dll', windows.parent / 'xp/res/setupapi.dll')
    if (assets / 'intl/input.dll').is_file():
        for name in INTL:
            shutil.copyfile(assets / 'intl' / name, native / name)
        (windows / 'inf').mkdir(exist_ok=True)
        shutil.copyfile(assets / 'intl/intl.inf', windows / 'inf/intl.inf')
    if has_data(assets):
        shutil.copytree(assets / 'data', xp / 'data', dirs_exist_ok=True)
    # Ours, so that XP Explorer's stage() keeps the common controls 6 assembly
    # in winsxs and puts XP's comctl32 beside rundll32 (Wine patch 0153).
    (prefix / '.patched-wine').write_text('1\n')


# Display Properties' DPI setting (Settings, Advanced) lists the sizes of
# C:\windows\inf\font.inf's [Font Sizes] and installs its section
# Font.CP<OEM code page>.<DPI>, with the source disks of its LayoutFile.
# Ours have neither files nor disks: Wine chooses its system fonts by the DPI
# itself. Display Properties keeps the DPI where XP does (HKLM's hardware
# profile, Wine's fallback); the section drops the user's own value, which
# Wine and session/dpi.c would read first.
FONT_SIZES = (96, 120)
CODE_PAGES = (437, 720, 737, 775, 850, 852, 855, 857, 860, 861, 862, 863, 864, 865, 866, 869, 874, 932, 936, 949,
              950, 1250, 1251, 1252, 1253, 1254, 1255, 1256, 1257, 1258)


def font_inf():
    lines = ['[Version]', 'Signature="$Windows NT$"', 'LayoutFile=layout.inf', '',
             '[Font Sizes]', 'Normal=96', 'Large=120', '',
             '[UserDPI]', 'HKCU,"Control Panel\\Desktop","LogPixels"', '']
    for code_page in CODE_PAGES:
        for dpi in FONT_SIZES:
            lines += [f'[Font.CP{code_page}.{dpi}]', 'DelReg=UserDPI', '']
    return '\r\n'.join(lines)


LAYOUT_INF = '[Version]\r\nSignature="$Windows NT$"\r\n\r\n[SourceDisksNames]\r\n1=win4wine\r\n'


def write_infs(windows):
    inf = windows / 'inf'
    inf.mkdir(exist_ok=True)
    for name, text in (('font.inf', font_inf()), ('layout.inf', LAYOUT_INF)):
        (inf / name).write_text(text, encoding='ascii', newline='')


def themes(assets, prefix, wine):
    """Display Properties' Windows XP and Windows Classic themes."""
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all', WINEDLLOVERRIDES='themeui=n')
    env.pop('WINEARCH', None)
    # The Windows XP theme's Bliss.bmp: stage.py's stage_media, at each start.
    # themeui's own registration: Theme.Manager, the visual style folders,
    # .theme and .msstyles files.
    subprocess.run([wine, r'C:\windows\syswow64\regsvr32.exe', '/s', r'C:\windows\system32\themeui.dll'],
                   env=env, check=False)
    # The Windows Classic style's color schemes and the themes' visual style
    # settings, which XP's themeui writes at first logon and Wine's does not:
    # made from the user's HIVEDEF.INF and themeui.dll (prefix/xp_schemes.py).
    hivedef, themeui = assets / 'inf/hivedef.inf', assets / 'cpl/themeui.dll'
    if hivedef.is_file() and themeui.is_file():
        regedit(wine, prefix, xp_schemes.registry(xp_schemes.xpreg.read_inf(hivedef), themeui))


def stage(prefix, xpx=None):
    """XP's files back in syswow64 after Wine updates the prefix: XP
    Explorer's, the COM proxies over Wine's, the Regional and Language
    Options over Wine's intl.cpl, the network dialogs, XP's settings dialogs and
    the SP2 strings."""
    (xpx or xp_explorer()).stage(prefix)
    # The helpers as bridge-wm/build.sh last built them.
    system = prefix / 'drive_c/windows/syswow64'
    for helper, folder in [(h, prefix / 'drive_c/xp/bin') for h in HELPERS] + [(h, system) for h in SYSTEM_HELPERS]:
        source, target = BRIDGE / helper, folder / helper
        if source.is_file() and target.parent.is_dir() and not same(source, target):
            temporary = target.with_name(f'.{helper}.new')
            # With its mode: the Linux helpers are programs.
            shutil.copy(source, temporary)
            temporary.replace(target)
    for name in STAND_INS:
        source, target = BRIDGE / name, system / name
        if not source.is_file() or not system.is_dir():
            continue
        if target.exists() and NOT_IMPLEMENTED not in target.read_bytes():
            print(f'* {name} is there already ({target}): left alone', flush=True)
        elif not same(source, target):
            temporary = target.with_name(f'.{name}.new')
            shutil.copyfile(source, temporary)
            temporary.replace(target)
    for name in INTL + COM + NETWORK + PRINT + SETTINGS + CONNECTIONS + (SHARING, SP2_STRINGS, PHOTO_WIZARD):
        source, target = prefix / 'drive_c/xp/native' / name, system / name
        if source.is_file() and not same(source, target):
            temporary = target.with_name(f'.{name}.xp')
            shutil.copyfile(source, temporary)
            temporary.replace(target)
    stage_data(prefix)


def state(prefix):
    try:
        return (prefix / MARKER).read_text().strip()
    except OSError:
        return ''


def wanted(xpx, wine):
    # IE6 and Windows Media Player register again after each Wine build:
    # wineboot registers Wine's own mshtml and wmp over them.
    return f'{VERSION} {xpx.wine_build(wine)}'


def apply(prefix, wine):
    config = json.loads((prefix / 'xp-shell.json').read_text())
    assets = Path(config['assets'])
    missing = [h for h in HELPERS + SYSTEM_HELPERS + STAND_INS if not (BRIDGE / h).is_file()]
    if missing:
        raise SystemExit(f'Missing {", ".join(missing)}: run bridge-wm/build.sh first')
    xpx = xp_explorer()
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=')
    env.pop('WINEARCH', None)
    print('* XP Explorer additions: files', flush=True)
    stop(wine, prefix)
    copy_files(assets, prefix)
    print('* XP Explorer additions: registry', flush=True)
    regedit(wine, prefix, removals())
    regedit(wine, prefix, registry(xpx, config.get('language', 'en')).text())
    regedit(wine, prefix, xpx.xp_registrations(assets))
    if (assets / 'network' / SHARING).is_file():
        regedit(wine, prefix, sharing_registry(xpx).text())
    if has_print(assets):
        regedit(wine, prefix, print_registry(xpx).text())
    else:
        print(f'* Left out: {" and ".join(PRINT)}, which Printers and Faxes needs, were not both extracted', flush=True)
    regedit(wine, prefix, accounts_registry(xpx).text())
    for text in wizards(assets, xpx):
        regedit(wine, prefix, text)
    if has_data(assets):
        regedit(wine, prefix, data_registry(xpx).text())
    else:
        print("* Left out: XP's database components (Jet, ADO), which were not extracted", flush=True)
    iso_class(wine, prefix)
    screen_saver_mapping(wine, prefix)
    time_zones(assets, prefix, wine, config.get('language', 'en'))
    power_schemes(assets, prefix, wine)
    notepad_defaults(assets, prefix, wine)
    zone_names(assets, prefix, wine, config.get('language', 'en'))
    if (assets / 'intl/input.dll').is_file():
        for text in keyboard_layouts(assets):
            regedit(wine, prefix, text)
    # The Linux system's layout becomes XP's input language, once.
    subprocess.run([str(ROOT / '.local/bridge/keyboard'), 'seed', str(prefix), '--wine', wine], check=False)
    # With the wineserver stopped (KnownDlls), XP's files go in place.
    stop(wine, prefix)
    stage(prefix, xpx)
    # SHGetSetSettings writes the task pane setting where XP's shell32 reads it.
    subprocess.run([wine, r'C:\xp\bin\startmenu.exe', 'webview'], env=env, check=False)
    print("* XP's sounds, Explorer settings, image previews and Network Connections", flush=True)
    xpx.xp_defaults(assets, prefix, wine, folders=False)
    stop(wine, prefix)
    print("* XP's Windows XP and Windows Classic themes", flush=True)
    themes(assets, prefix, wine)
    stop(wine, prefix)
    print('* Internet Explorer 6 and Windows Media Player 9', flush=True)
    xpx.install_ie(assets, prefix, wine)
    # Its wineboot registers XP's shell32 again, whose My Computer icon is
    # %SystemRoot%\Explorer.exe,0: Wine's explorer.exe, a blank page. Ours is
    # XP's explorer under its own name (prefix/registry.py).
    regedit(wine, prefix, 'Windows Registry Editor Version 5.00\r\n\r\n'
            '[HKEY_CLASSES_ROOT\\CLSID\\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\DefaultIcon]\r\n'
            '@="C:\\\\xp\\\\xp-explorer.exe,0"\r\n')
    if has_data(assets):
        print("* XP's database components (ADO, OLE DB, Jet 4.0)", flush=True)
        stage(prefix, xpx)
        install_data(prefix, wine)
        stop(wine, prefix)
    if (assets / 'accessories/accessor.inf').is_file():
        print("* XP's accessories and games, and the New menu", flush=True)
        install_components(assets, prefix, wine)
        stop(wine, prefix)
    else:
        print("* Left out: XP's accessories and games, which were not extracted", flush=True)
    # After everything that registers file types of its own.
    print("* XP's file types and their icons", flush=True)
    add_file_types(assets, prefix, wine)
    stop(wine, prefix)
    stage(prefix, xpx)
    if has_connections(assets):
        print("* XP's Network Connections", flush=True)
        connections(assets, prefix, wine, xpx)
        stop(wine, prefix)
    else:
        print('* Left out: XP\'s Network Connections folder, whose files were not all extracted', flush=True)
    (prefix / MARKER).write_text(wanted(xpx, wine) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('prefix', type=Path)
    parser.add_argument('--wine')
    parser.add_argument('--check', metavar='WINE')
    parser.add_argument('--stage', action='store_true')
    args = parser.parse_args()
    prefix = args.prefix.resolve(strict=True)
    if not (prefix / 'xp-shell.json').is_file():
        raise SystemExit('Not a dedicated XP prefix')
    if args.check:
        sys.exit(state(prefix) != wanted(xp_explorer(), args.check))
    if args.stage:
        if state(prefix):
            stage(prefix)
        raise SystemExit
    apply(prefix, args.wine or json.loads((prefix / 'xp-shell.json').read_text())['wine'])
