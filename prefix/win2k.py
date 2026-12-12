#!/usr/bin/env python3
"""Create or stage a dedicated 64-bit (WoW64) prefix for Windows 2000's shell.

  win2k.py create ASSETS PREFIX [--home DIR] [--wine WINE] [--lang ja|en]
  win2k.py stage PREFIX [--wine WINE]

ASSETS comes from extract/win2k.py. Windows 2000's explorer runs as
C:\\win2k\\w2k-explorer.exe, a 32-bit process; it loads Windows 2000's shell
DLLs, which are placed in syswow64 (several are KnownDlls, so the explorer's
own directory is not searched). The prefix keeps Wine's DLLs for every other
program (DllOverrides builtin) and gives w2k-explorer.exe the native ones
(AppDefaults), as prefix/create.py does for XP's explorer and prefix/reactos.py
for ReactOS's. Windows 2000 has no visual styles and no side-by-side
assemblies: its Common Controls are version 5.81, in syswow64 like the rest
of the shell family. The session runs "stage" before each start: a Wine
update of the prefix replaces the DLLs and the shell's registrations, and
Wine rewrites the font links when the prefix starts under another locale.
"""
import argparse
import filecmp
import hashlib
import json
import os
from pathlib import Path
import pwd
import re
import shutil
import struct
import subprocess
import tempfile

import win2k_defaults
import xp_network

ROOT = Path(__file__).resolve().parents[1]
MARKER = 'win2k-shell.json'
WEBVIEW_DLLS = ('urlmon', 'wininet', 'mshtmled', 'jscript', 'vbscript', 'msls31', 'mlang')
# Bump when the registry settings below change; stage then applies them again.
VERSION = 80
# Loaded natively by w2k-explorer.exe only; Wine has builtin modules of these names.
SHELL_DLLS = ('shell32', 'browseui', 'shdocvw', 'shlwapi', 'comctl32', 'shdoclc')
# Windows 2000-only modules (no Wine builtin of the name): the shell loads them by name.
EXTRA_DLLS = ('msgina', 'webvw', 'mydocs', 'linkinfo', 'browselc')
# The control panel applets of a default Windows 2000 Professional
# install (extract/win2k.py's 'cpl' group, without the extension).
# They are hosted by name -- control.exe, rundll32's Control_RunDLL or
# the shell's own enumeration -- and Wine has builtins of some of the
# same names, which the loader prefers over the staged files unless an
# override says native (measured: control.exe loads the builtin
# desk.cpl and shows Wine's display settings, never the genuine one).
CPLS = ('access', 'appwiz', 'desk', 'hdwwiz', 'inetcpl', 'intl',
        'irprops', 'joy', 'main', 'mmsys', 'ncpa', 'odbccp32',
        'powercfg', 'sticpl', 'sysdm', 'telephon', 'timedate', 'wuaucpl')
# Applets Wine's builtin serves instead of the staged genuine file
# (H60). The genuine appwiz.cpl renders nothing without an HTA host
# (Wine's mshta.exe is a stub; the host is an unimplemented
# subsystem, kept open), and the genuine joy.cpl stops at its
# missing support files, while Wine's joy.cpl is the controller
# settings surface itself (device lists for DirectInput, XInput
# and Windows.Gaming.Input, enable/disable, the SDL and hidraw
# switches). Wine's builtin dialog completes the operations in
# both cases -- install, list, modify and remove for appwiz --
# and both render in Japanese. The genuine files stay staged
# (they are what the folder enumerates by name); the loader
# override below selects the builtin. Direction given by the
# user, 2026-11-17: complete in the Windows 2000 UI where
# possible, and where not, surface Wine's own UI.
WINE_CPLS = ('appwiz', 'joy')
# DLLs the applets import, staged beside them: intl needs syssetup
# (which itself needs sfcfiles), main and mmsys need devmgr, powercfg
# needs batmeter (and powrprof: Wine's builtin, with Wine patch 0252).
# inetcplc is inetcpl's MUI satellite (its dialog templates live
# there), gcdef and vjoy are joy's support files; the applets load
# all three by name from the system directory.
# sysdm loads sigtab by name for the Driver Signing dialog.
CPL_DLLS = ('syssetup', 'devmgr', 'dmocx', 'netid', 'batmeter', 'sfcfiles', 'mfc42u',
            'odbccp32', 'odbcint', 'inetcplc', 'gcdef', 'vjoy', 'sigtab')
# Plain files an applet reads from the system directory when it
# opens: mmsys's drivers page is built from mmdriver.inf and the
# applet reports the file missing when it is not there.
CPL_FILES = ('mmdriver.inf',)
# A pure resource DLL the Start menu's Set Program Access and Defaults
# shortcut takes its icon from (see SHORTCUT_DEFS); it is read as data
# only, so like CPL_FILES it is staged straight from the assets.
MENU_RESOURCE_DLLS = ('sp3res.dll',)

# The genuine install's full font set (extract/win2k.py's 'fonts'
# group): every file its Fonts registry key names, plus marlett.ttf
# and app932.fon, which the system loads by file name. Staged into
# the Fonts folder by stage_components(); a face the shell or an
# application names that is missing renders in a host substitute
# with different glyphs.
FONT_FILES = ('app932.fon', 'arial.ttf', 'arialbd.ttf', 'arialbi.ttf',
              'ariali.ttf', 'ariblk.ttf', 'comic.ttf', 'comicbd.ttf',
              'cour.ttf', 'courbd.ttf', 'courbi.ttf', 'coure.fon',
              'couri.ttf', 'georgia.ttf', 'georgiab.ttf', 'georgiai.ttf',
              'georgiaz.ttf', 'impact.ttf', 'jsmalle.fon', 'l_10646.ttf',
              'lucon.ttf', 'marlett.ttf', 'micross.ttf', 'modern.fon',
              'msgothic.ttc', 'msmincho.ttc', 'pala.ttf', 'palab.ttf',
              'palabi.ttf', 'palai.ttf', 'roman.fon', 'script.fon',
              'serife.fon', 'sserife.fon', 'symbol.ttf', 'symbole.fon',
              'tahoma.ttf', 'tahomabd.ttf', 'times.ttf', 'timesbd.ttf',
              'timesbi.ttf', 'timesi.ttf', 'trebuc.ttf', 'trebucbd.ttf',
              'trebucbi.ttf', 'trebucit.ttf', 'verdana.ttf', 'verdanab.ttf',
              'verdanai.ttf', 'verdanaz.ttf', 'webdings.ttf',
              'wingding.ttf')
JAPANESE_FONTS = {'app932.fon', 'msgothic.ttc', 'msmincho.ttc'}
# The programs the Start menu names that live in the system
# directory (extract/win2k.py's 'system32' group), with the card
# library the two card games share and the management console's
# snap-in libraries.
APP_FILES = ('accwiz.exe', 'calc.exe', 'cards.dll', 'cdplayer.exe',
             'charmap.exe', 'cleanmgr.exe', 'cmd.exe', 'compmgmt.msc',
             'devmgmt.msc',
             'dfrg.msc', 'DfrgRes.dll', 'dfrgsnap.dll', 'dfrgui.dll',
             'dfrgfat.exe', 'dfrgntfs.exe', 'els.dll',
             'eudcedit.exe', 'eventvwr.msc', 'filemgmt.dll',
             'freecell.exe', 'magnify.exe', 'mmc.exe', 'mmcbase.dll', 'mmcndmgr.dll',
             'mobsync.exe', 'mspaint.exe', 'mycomput.dll', 'notepad.exe',
             'ntbackup.exe', 'odbcad32.exe', 'osk.exe', 'perfmon.msc',
             'secpol.msc', 'services.msc', 'sndrec32.exe', 'sndvol32.exe',
             'sol.exe', 'sysmon.ocx', 'tlntadmn.exe', 'utilman.exe',
             'winmine.exe', 'wsecedit.dll', 'wupdmgr.exe',
             # The group policy snap-in's family and console, the
             # Component Services snap-in's COM+ family, and
             # Outlook Express's mail engine (registrations()
             # plants the registration msoe.dll loads it through,
             # and a native override, as Wine's builtin inetcomm
             # otherwise shadows the genuine file).
             'gpedit.dll', 'gptext.dll', 'fdeploy.dll', 'appmgmts.dll',
             'scesrv.dll', 'gpedit.msc',
             'catsrv.dll', 'catsrvut.dll', 'catsrvps.dll', 'mfcsubs.dll', 'comsnap.dll',
             'clbcatq.dll', 'clbcatex.dll', 'colbact.dll', 'comrepl.dll',
             'mtxex.dll', 'mtxlegih.dll', 'comuid.dll', 'mtxclu.dll',
             'msdtcui.dll', 'msdtclog.dll', 'msdtcprx.dll', 'mfc42.dll',
             'inetcomm.dll',
             'msident.dll', 'msidntld.dll', 'icfgnt5.dll',
             # Disk Cleanup's handlers (see CLEANMGR_REGISTER):
             # cleanmgr.exe CoCreates them out of the VolumeCaches
             # registrations, so no staged binary imports them.
             'dataclen.dll', 'occache.dll',
             # The tray's residents (see TRAY_REGISTER): the input
             # indicator and its icon library, and the two
             # delay-loaded service objects staged beside the
             # already-staged netshell.dll. No staged binary
             # imports them; the shell and the user's Run key start
             # them by name and by registration.
             'internat.exe', 'indicdll.dll', 'stobject.dll',
             'webcheck.dll')
# Windows Media Player 6.4's system side (extract/win2k.py's
# 'system32' group): the player executable in Program Files imports
# msdxm.ocx from the system directory directly, so without these
# files it does not start at all (measured: loader status
# c0000135). WMP_REGISTER is the subset registrations() hands to
# regsvr32, as the component's setup does.
WMP_FILES = ('msdxm.ocx', 'dxmasf.dll', 'strmdll.dll', 'asfsipc.dll',
             'drmclien.dll', 'drmstor.dll', 'dxmrtp.dll', 'msdxmlc.dll',
             'winstrm.dll', 'l3codecx.ax', 'mpg4ds32.ax')
WMP_REGISTER = ('msdxm.ocx', 'dxmasf.dll',
                'l3codecx.ax', 'mpg4ds32.ax')
# strmdll.dll is staged (WMP_FILES) but not registered: the
# genuine file exports no DllRegisterServer, so regsvr32 can
# never succeed on it. It sat in this list failing silently
# until registrations learned to fail the stage (H48).
# The management console's node manager and snap-in libraries are
# COM servers: without their registration mmc.exe starts but every
# console fails (first "Mmcndmgr.dll is not registered", then "the
# snap-in could not be initialized" per console). Genuine setup
# registers them; the prefix does the same.
MMC_REGISTER = ('mmcndmgr.dll', 'els.dll', 'filemgmt.dll', 'dfrgsnap.dll',
                'devmgr.dll', 'dmocx.dll',
                'dfrgui.dll',
                'wsecedit.dll', 'mycomput.dll', 'sysmon.ocx',
                'gpedit.dll', 'catsrvut.dll', 'comsnap.dll', 'clbcatq.dll',
                'comuid.dll', 'msdtcui.dll', 'catsrv.dll')
# Outlook Express's COM servers self-register the same way: the
# identity manager (msident.dll, which also needs its satellite
# msidntld.dll beside it to load at all), the mail/news engine's
# font cache and friends (inetcomm.dll), and the message store's
# database session (directdb.dll, in Common Files\System). Without
# them msimn.exe stops in turn on each: identity logon, then the
# store open (0x80040154), then the font cache. Measured 2026-11-16.
OE_REGISTER = (r'C:\windows\system32\msident.dll',
               r'C:\windows\system32\inetcomm.dll',
               r'C:\Program Files\Common Files\System\directdb.dll')
# The system information console's snap-in lives in msinfo32.dll
# (CLSID {45AC8C63-...}: unregistered, MMC reports the snap-in
# could not be initialized), and its Internet Explorer tool in
# ieinfo5.ocx; both are staged beside msinfo32.exe and register
# the same way.
MSINFO_REGISTER = (
    r'C:\Program Files\Common Files\Microsoft Shared\MSInfo\msinfo32.dll',
    r'C:\Program Files\Common Files\Microsoft Shared\MSInfo\ieinfo5.ocx')
# Disk Cleanup's handlers self-register: dataclen.dll writes its
# cleaner classes (the data-driven cleaner, the Compress old files
# cleaner, the Content Indexer cleaner and the property bags) and
# four of the VolumeCaches entries, occache.dll the Downloaded
# Program Files cleaner class. registrations() plants the
# remaining VolumeCaches entries and the handler classes no
# self-registration writes (measured 2026-11-17 from the reference
# system's registry exports).
CLEANMGR_REGISTER = ('dataclen.dll', 'occache.dll')
# The tray's delay-loaded service objects self-register:
# stobject.dll writes the SysTray class (the safe-removal object
# the shell hosts in the tray), webcheck.dll the WebCheck class,
# and the staged netshell.dll the Network Connections Tray class.
# registrations() plants the ShellServiceObjectDelayLoad entries
# that name them, and the keyboard layout table the input
# indicator (internat.exe, in the user's Run key) reads its
# session layout from.
TRAY_REGISTER = ('stobject.dll', 'webcheck.dll')
# Companions the staged programs import from the system directory
# (extract/win2k.py's 'system32' group; found by an import sweep
# over every staged binary -- without them the loader refuses the
# program, as it refused charmap.exe over getuname.dll).
COMPANION_FILES = ('getuname.dll', 'msvcp50.dll', 'msswch.dll',
                   'mag_hook.dll', 'ntmsapi.dll', 'mobsync.dll',
                   'scecli.dll', 'hypertrm.dll', 'inetcfg.dll',
                   'msoeacct.dll', 'msoert2.dll', 'oieng400.dll',
                   'imgcmn.dll', 'profmap.dll',
                   # Resource libraries loaded by name at run time:
                   # the account manager's and the mail engine's.
                   'acctres.dll', 'inetres.dll',
                   # desk.cpl's extensions (DISPLAY_PAGES).
                   'plustab.dll', 'deskadp.dll', 'deskmon.dll', 'deskperf.dll')
# The Program Files applications the Start menu names, each with its
# whole folder as a genuine install has it (extract/win2k.py's
# 'program-files' groups, keyed by the folder below Program Files).
PF_FILES = {
    'Windows Media Player': ('laprxy.dll', 'logagent.exe', 'mplayer2.exe',
                             'npds.zip', 'npdsplay.dll', 'npwmsdrm.dll'),
    'Windows NT': ('dialer.exe', 'htrn_jis.dll', 'hypertrm.exe'),
    'Windows NT/Accessories': ('wordpad.exe',),
    'Windows NT/Accessories/ImageVue': ('kodakimg.exe', 'kodakprv.exe'),
    'Windows NT/Pinball': ('FONT.DAT', 'PINBALL.DAT', 'PINBALL.EXE',
                           'PINBALL.MID', 'PINBALL2.MID', 'SOUND1.WAV',
                           'SOUND104.WAV', 'SOUND105.WAV', 'SOUND108.WAV',
                           'SOUND111.WAV', 'SOUND112.WAV', 'SOUND12.WAV',
                           'SOUND13.WAV', 'SOUND131.WAV', 'SOUND136.WAV',
                           'SOUND14.WAV', 'SOUND16.WAV', 'SOUND17.WAV',
                           'SOUND18.WAV', 'SOUND181.WAV', 'SOUND19.WAV',
                           'SOUND20.WAV', 'SOUND21.WAV', 'SOUND22.WAV',
                           'SOUND24.WAV', 'SOUND240.WAV', 'SOUND243.WAV',
                           'SOUND25.WAV', 'SOUND26.WAV', 'SOUND27.WAV',
                           'SOUND28.WAV', 'SOUND29.WAV', 'SOUND3.WAV',
                           'SOUND30.WAV', 'SOUND34.WAV', 'SOUND35.WAV',
                           'SOUND36.WAV', 'SOUND38.WAV', 'SOUND39.WAV',
                           'SOUND4.WAV', 'SOUND42.WAV', 'SOUND43.WAV',
                           'SOUND45.WAV', 'SOUND49.WAV', 'SOUND49D.WAV',
                           'SOUND5.WAV', 'SOUND50.WAV', 'SOUND528.WAV',
                           'SOUND53.WAV', 'SOUND54.WAV', 'SOUND55.WAV',
                           'SOUND560.WAV', 'SOUND563.WAV', 'SOUND57.WAV',
                           'SOUND58.WAV', 'SOUND6.WAV', 'SOUND65.WAV',
                           'SOUND68.WAV', 'SOUND7.WAV', 'SOUND713.WAV',
                           'SOUND735.WAV', 'SOUND8.WAV', 'SOUND827.WAV',
                           'SOUND9.WAV', 'SOUND999.WAV', 'table.bmp',
                           'wavemix.inf'),
    'Common Files/Microsoft Shared/MSInfo': ('IEFILES5.INF', 'IEINFO5.MOF',
                                             'IEINFO5.OCX', 'msinfo32.dll',
                                             'msinfo32.exe', 'msinfo32.msc'),
    'Common Files/System': ('directdb.dll', 'wab32.dll', 'wab32res.dll'),
    'Internet Explorer/Connection Wizard': (
        'icwconn.dll', 'icwconn1.exe', 'icwconn2.exe', 'icwdl.dll',
        'icwhelp.dll', 'icwip.dun', 'icwres.dll', 'icwrmind.exe',
        'icwtutor.exe', 'icwutil.dll', 'icwx25a.dun', 'icwx25b.dun',
        'icwx25c.dun', 'inetwiz.exe', 'isignup.exe', 'msicw.isp',
        'msn.isp', 'phone.icw', 'phone.ver', 'state.icw', 'support.icw',
        'trialoc.dll'),
    'NetMeeting': ('Blip.wav', 'callcont.dll', 'cb32.exe', 'conf.exe',
                   'confmrsl.dll', 'dcap32.dll', 'h323cc.dll', 'MST120.DLL',
                   'MST123.DLL', 'nac.dll', 'netmeet.htm', 'nmas.dll',
                   'nmasnt.dll', 'nmchat.dll', 'nmcom.dll', 'nmft.dll',
                   'nmoldwb.dll', 'nmwb.dll', 'rrcm.dll', 'TestSnd.wav',
                   'wb32.exe'),
    'Outlook Express': ('csapi3t1.dll', 'msimn.exe', 'msoe.dll',
                        'msoe.txt', 'msoeres.dll', 'oeimport.dll',
                        'oemig50.exe', 'oemiglib.dll', 'setup50.exe',
                        'wab.exe', 'wabfind.dll', 'wabimp.dll',
                        'wabmig.exe'),
}
# The servers of the control panel's namespace items (see PANEL_ITEMS):
# the Scheduled Tasks folder (mstask), Network and Dial-up Connections
# (netshell, see network_connections()), the Fonts folder (fontext) and
# Users and Passwords (netplwiz, launched through rundll32; only its icon
# is read from the DLL by the shell). A default Windows 2000 install has
# all four in system32, and Wine has builtins of the names, which the
# loader prefers over the staged files unless an override says native.
PANEL_DLLS = ('mstask', 'fontext', 'netplwiz', 'netshell')
# The Printers folder's support DLLs: the genuine shell32 delay-loads
# printui.dll's folder API (hFolderRegister, bFolderEnumPrinters,
# bFolderRefresh, bFolderGetPrinter, the print-notification pair) and
# printui in turn drives ntprint.dll. Wine's modules of these names
# export the entry points as stubs that abort the calling process,
# and the shell calls them during ordinary folder operation, so the
# genuine files are staged and loaded natively like the panel's.
PRINTER_DLLS = ('printui', 'ntprint')
# The device setup classes' support modules (extract/win2k.py's
# 'system32' group): the class keys' Installer32 and
# EnumPropPages32 values name them, and the class image list
# resolves a non-negative Icon value through the Installer32
# module. Wine has no builtin of any of these names, so they
# are staged as files and need no DllOverride. storprop.dll
# (the storage property pages, named by the CD-ROM, disk and
# volume class keys) is not among them: it lives only in the
# medium's DRIVER.CAB, which the extractor does not open.
CLASS_DLLS = ('batt', 'mdminst', 'netcfgx', 'sti_ci', 'msports')
# Network drives and sharing (extract/win2k.py since EXTRACT_VERSION 43):
# mprui.dll's Map Network Drive and Disconnect dialogs, which Wine's mpr.dll
# shows (patch 0223), the LAN Manager libraries they load, and the Sharing
# tab (ntshrui.dll). Optional: older extractions lack them.
NETWORK_DLLS = ('mprui', 'netui0', 'netui1', 'netui2', 'netrap', 'ntshrui')
# The screen savers a Windows 2000 Professional setup installs besides
# logon.scr (its LAYOUT.INF; extract/win2k.py's screensavers group), in
# the system directory, where the Screen Saver tab looks for them.
SCREEN_SAVERS = ('scrnsave.scr', 'ss3dfo.scr', 'ssbezier.scr', 'ssflwbox.scr', 'ssmarque.scr',
                 'ssmaze.scr', 'ssmyst.scr', 'sspipes.scr', 'ssstars.scr', 'sstext3d.scr')
# The device setup classes (GUID, Icon, Installer32,
# EnumPropPages32), as the reference install holds them under
# HKLM\SYSTEM\CurrentControlSet\Control\Class; None where the
# genuine key carries no such value. Order is the reference
# export's. See Prefix.class_keys for what is planted and why.
CLASS_KEYS = [
    ('{36FC9E60-C465-11CF-8056-444553540000}', '-20', None, None),
    ('{4D36E965-E325-11CE-BFC1-08002BE10318}', '-51', 'storprop.dll,DvdClassInstaller', 'MmSys.Cpl,MediaPropPageProvider'),
    ('{4D36E966-E325-11CE-BFC1-08002BE10318}', '-27', None, None),
    ('{4D36E967-E325-11CE-BFC1-08002BE10318}', '-53', None, 'StorProp.Dll,DiskPropPageProvider'),
    ('{4D36E968-E325-11CE-BFC1-08002BE10318}', '-1', 'Desk.Cpl,DisplayClassInstaller', None),
    ('{4D36E969-E325-11CE-BFC1-08002BE10318}', '-9', None, None),
    ('{4D36E96A-E325-11CE-BFC1-08002BE10318}', '-9', 'SysSetup.Dll,HdcClassInstaller', None),
    ('{4D36E96B-E325-11CE-BFC1-08002BE10318}', '-3', 'SysSetup.Dll,KeyboardClassInstaller', None),
    ('{4D36E96C-E325-11CE-BFC1-08002BE10318}', '3004', 'MmSys.Cpl,MediaClassInstaller', 'MmSys.Cpl,MediaPropPageProvider'),
    ('{4D36E96D-E325-11CE-BFC1-08002BE10318}', '0', 'mdminst.dll,ClassInstall32', None),
    ('{4D36E96E-E325-11CE-BFC1-08002BE10318}', '-1', 'Desk.Cpl,MonitorClassInstaller', None),
    ('{4D36E96F-E325-11CE-BFC1-08002BE10318}', '-2', 'SysSetup.Dll,MouseClassInstaller', None),
    ('{4D36E970-E325-11CE-BFC1-08002BE10318}', '-11', None, None),
    ('{4D36E971-E325-11CE-BFC1-08002BE10318}', None, None, None),
    ('{4D36E972-E325-11CE-BFC1-08002BE10318}', '-5', 'NetCfgx.dll,NetClassInstaller', 'NetCfgx.dll,NetPropPageProvider'),
    ('{4D36E973-E325-11CE-BFC1-08002BE10318}', '-7', 'NetCfgx.Dll,NetClassInstaller', None),
    ('{4D36E974-E325-11CE-BFC1-08002BE10318}', '-8', 'NetCfgx.Dll,NetClassInstaller', None),
    ('{4D36E975-E325-11CE-BFC1-08002BE10318}', '-6', 'NetCfgx.Dll,NetClassInstaller', None),
    ('{4D36E977-E325-11CE-BFC1-08002BE10318}', '-11', None, None),
    ('{4D36E978-E325-11CE-BFC1-08002BE10318}', '-23', 'MsPorts.Dll,PortsClassInstaller', None),
    ('{4D36E979-E325-11CE-BFC1-08002BE10318}', '-4', 'ntprint.dll,ClassInstall32', 'printui.dll,PrinterPropPageProvider'),
    ('{4D36E97B-E325-11CE-BFC1-08002BE10318}', '-10', 'SysSetup.Dll,ScsiClassInstaller', None),
    ('{4D36E97D-E325-11CE-BFC1-08002BE10318}', '-27', None, None),
    ('{4D36E97E-E325-11CE-BFC1-08002BE10318}', '-18', None, None),
    ('{4D36E980-E325-11CE-BFC1-08002BE10318}', '102', None, 'SysSetup.Dll,DiskPropPageProvider'),
    ('{50906CB8-BA12-11D1-BF5D-0000F805F530}', '-26', None, None),
    ('{50DD5230-BA8A-11D1-BF5D-0000F805F530}', '-25', None, None),
    ('{6BDD1FC1-810F-11D0-BEC7-08002BE2092F}', '-21', None, None),
    ('{6BDD1FC5-810F-11D0-BEC7-08002BE2092F}', '1401', 'NetCfgx.dll,NetClassInstaller', 'NetCfgx.dll,NetPropPageProvider'),
    ('{6BDD1FC6-810F-11D0-BEC7-08002BE2092F}', '0', 'sti_ci.dll,ClassInstall', None),
    ('{6D807884-7D21-11CF-801C-08002BE10318}', '91', 'SysSetup.Dll,TapeClassInstaller', 'SysSetup.Dll,TapePropPageProvider'),
    ('{71A27CDD-812A-11D0-BEC7-08002BE2092F}', '-53', 'syssetup.dll,VolumeClassInstaller', 'StorProp.Dll,VolumePropPageProvider'),
    ('{72631E54-78A4-11D0-BCF7-00AA00B7B32A}', '2', 'Batt.dll,BatteryClassInstall', None),
    ('{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}', '-24', None, None),
    ('{8ECC055D-047F-11D1-A537-0000F8753ED1}', '-19', None, 'SysSetup.Dll,LegacyDriverPropPageProvider'),
    ('{CE5939AE-EBDE-11D0-B181-0000F8753EC4}', None, None, None),
    ('{D45B1C18-C8FA-11D1-9F77-0000F805F530}', None, 'SysSetup.Dll,NtApmClassInstaller', None),
]
# The genuine class names of the two classes that carry no Icon,
# Installer32 or EnumPropPages32 at all (MultiFunction,
# MediumChanger). A key with no value to plant would never be
# created, and the class image list enumerates keys -- a class
# with no key is not listed at all -- so class_keys() plants the
# genuine Class value for exactly these two, so the key exists.
# Their genuine keys also carry @ (the display name) and
# NoInstallClass; @ stays Wine's layer and NoInstallClass is
# installer metadata, a separate concern (see class_keys()).
CLASS_NAMES = {
    '{4D36E971-E325-11CE-BFC1-08002BE10318}': 'MultiFunction',
    '{CE5939AE-EBDE-11D0-B181-0000F8753EC4}': 'MediumChanger',
}
# The control panel's namespace items, as a genuine Windows 2000
# registers them (measured on a reference install of the same medium:
# HKLM\...\Explorer\ControlPanel\NameSpace names the items, and each
# class's own registration is in HKCR\CLSID). The panel folder shows an
# item for every NameSpace subkey whose class resolves; the name it
# displays is the class's, the NameSpace value being only a fallback
# label. The Japanese literals are the reference install's own; the
# English ones are the same install media's English names. InfoTips
# were only measured on the Japanese install, so other languages get
# none rather than an invented text.
PANEL_NAMESPACE = (
    # (CLSID, fallback label by language)
    ('{7A9D77BD-5403-11d2-8785-2E0420524153}', {'*': '{7A9D77BD-5403-11d2-8785-2E0420524153}'}),
    ('{D20EA4E1-3957-11d2-A40B-0C5020524152}', {'ja': 'フォント', 'en': 'Fonts'}),
    ('{D20EA4E1-3957-11d2-A40B-0C5020524153}', {'ja': '管理ツール', 'en': 'Administrative Tools'}),
    ('{D6277990-4C6A-11CF-8D87-00AA0060F5BF}', {'ja': 'タスク', 'en': 'Scheduled Tasks'}),
)
PANEL_CLASS_NAMES = (
    # (CLSID, name by language, InfoTip by language)
    ('{0AFACED1-E828-11D1-9187-B532F1E9575D}',
     {'ja': 'フォルダのショートカット', 'en': 'Folder Shortcut'}, {}),
    ('{D6277990-4C6A-11CF-8D87-00AA0060F5BF}',
     {'ja': 'タスク', 'en': 'Scheduled Tasks'}, {}),
    ('{BD84B380-8CA2-1069-AB1D-08000948F534}',
     {'ja': 'フォント', 'en': 'Fonts'}, {}),
    ('{D20EA4E1-3957-11d2-A40B-0C5020524152}',
     {'ja': 'フォント', 'en': 'Fonts'}, {}),
    ('{D20EA4E1-3957-11d2-A40B-0C5020524153}',
     {'ja': '管理ツール', 'en': 'Administrative Tools'}, {}),
    ('{7A9D77BD-5403-11d2-8785-2E0420524153}',
     {'ja': 'ユーザーとパスワード', 'en': 'Users and Passwords'}, {}),
)
# The shell namespace's display names as references into the genuine
# shell32's string table. Wine's own registration of these classes points
# LocalizedString at Wine's string numbers (-21, -46, -22), which the
# genuine DLL does not carry, so the reference fails and the English
# default value is what the shell shows. The numbers below are the
# genuine Windows 2000 shell32's own, read from the extracted Japanese
# DLL's string table; the texts they select are the names Windows 2000's
# setup writes as literals in HIVECLS.INF (マイ コンピュータ,
# マイ ネットワーク, マイ ドキュメント, ごみ箱, コントロール パネル,
# プリンタ). Five of the six numbers are the ones XP's table in
# prefix/registry.py uses for the same classes; Printers differs
# (9301 here, XP's 9319 is a different string in 2000's shell32).
NAMESPACE_STRINGS = (
    ('{20D04FE0-3AEA-1069-A2D8-08002B30309D}', -9216),  # My Computer
    ('{208D2C60-3AEA-1069-A2D7-08002B30309D}', -9217),  # My Network Places
    ('{450D8FBA-AD25-11D0-98A8-0800361B1103}', -9227),  # My Documents
    ('{645FF040-5081-101B-9F08-00AA002F954E}', -8964),  # Recycle Bin
    ('{21EC2020-3AEA-1069-A2DD-08002B30309D}', -4161),  # Control Panel
    ('{2227A280-3AEA-1069-A2DE-08002B30309D}', -9301),  # Printers
)
# The namespace icons as Windows 2000's own setup writes them (HIVECLS.INF
# on the installation medium): Wine's registrations name none of them, so
# the shell falls back to each class server's first icon -- a generic
# document for My Computer. The indexes and resource ids are the genuine
# shell32's own, and the values are REG_EXPAND_SZ as setup writes them.
# My Computer's icon is Explorer's first icon group; the genuine binary is
# staged under its session name here (the prefix's explorer.exe is Wine's,
# whose first icon is the Wine glass), so the value names the staged path
# as a plain string, the way the XP prefix names its own explorer.
# My Documents is not in this table: its class, icon included, is
# registered by mydocs.dll's own DllRegisterServer (see registrations()).
NAMESPACE_ICONS = (
    ('{20D04FE0-3AEA-1069-A2D8-08002B30309D}', r'C:\win2k\w2k-explorer.exe,0', 'REG_SZ'),  # My Computer
    ('{208D2C60-3AEA-1069-A2D7-08002B30309D}', r'%SystemRoot%\system32\shell32.dll,17', 'REG_EXPAND_SZ'),  # My Network Places
    ('{21EC2020-3AEA-1069-A2DD-08002B30309D}', r'%SystemRoot%\system32\shell32.dll,-137', 'REG_EXPAND_SZ'),  # Control Panel
    ('{2227A280-3AEA-1069-A2DE-08002B30309D}', r'%SystemRoot%\system32\shell32.dll,-138', 'REG_EXPAND_SZ'),  # Printers
    ('{645FF040-5081-101B-9F08-00AA002F954E}', r'%SystemRoot%\system32\shell32.dll,31', 'REG_EXPAND_SZ'),  # Recycle Bin
)
# The Recycle Bin's full state; its empty state is the default icon above.
RECYCLE_BIN_FULL_ICON = r'%SystemRoot%\system32\shell32.dll,32'
# The shortcuts a Windows 2000 setup plants outside the Programs
# folder: Windows Update and Set Program Access and Defaults in the
# common Start Menu's root, and the Internet Connection Wizard's on
# the user's desktop. Measured on the reference machine (the .lnk
# files copied off it): targets, arguments, working directories,
# and icons are compatibility settings. Tooltips come from the media. The
# prefix's windows directory is C:\windows, not C:\WINNT, so the
# targets and relative paths name it; the relative paths keep the
# genuine three-level form, which the prefix's folders (ProgramData's
# Start Menu root, the user's Desktop) share. wupdmgr.exe and
# icwconn1.exe are not staged in the prefix, so those two shortcuts'
# targets are absent, as appwiz.cpl's HTA host is; the shortcuts
# themselves are part of the installed shell's state. The English
# descriptions were not measured, so the English entries plant none.
# The last two entries ('common': 'ql') are the Quick Launch items a
# genuine profile starts with, measured in the reference install's
# own Quick Launch folder: the Internet Explorer shortcut (target's
# icon, working directory %HOMEDRIVE%%HOMEPATH%) and the Outlook
# Express one (icon the target's at index -2, no description or
# working directory -- its genuine flags carry neither). Outlook
# Express itself is not staged in the prefix, so the second target
# is absent like wupdmgr's. The folder also holds the Show Desktop
# command file, planted by shortcuts() from SHOW_DESKTOP_SCF.
# Network and Dial-up Connections, as Explorer opens it: inside the
# control panel, inside My Computer.
NETWORK_CONNECTIONS_PATH = (r'::{20D04FE0-3AEA-1069-A2D8-08002B30309D}'
                            r'\::{21EC2020-3AEA-1069-A2DD-08002B30309D}'
                            r'\::{7007ACC7-3202-11D1-AAD2-00805FC1270E}')
# Wine's netman.dll serves the connections in the process (Wine patches
# 0272, 0273 and 0280), as Windows 2000's Network Connections service
# does: the connection manager, its LAN class manager, the LAN
# connection and the group policies.
NETMAN_CLASSES = ('{BA126AD1-2166-11D1-B1D0-00805FC1270E}', '{BA126AE5-2166-11D1-B1D0-00805FC1270E}',
                  '{BA126ADB-2166-11D1-B1D0-00805FC1270E}', '{BA126AD8-2166-11D1-B1D0-00805FC1270E}')
# The network INFs Windows 2000's setup installs the default components
# from (extract/win2k.py's 'setup' group; prefix/xp_network.py).
NETWORK_INFS = ('nettcpip.inf', 'netmscli.inf', 'netserv.inf')
# The account provider and its helper (.local/bridge, bridge-wm/build.sh).
ACCOUNT_HELPERS = (('linuxaccounts.dll', 'linuxaccounts.dll'), ('account', 'account'))
# Network drives, as in the XP shell: Wine's mpr.dll passes the connections
# to this network provider (xp-explorer/helpers/linuxnp.c), which asks
# smb-connect beside it to mount the share (session/smb-connect.c).
NETWORK_HELPERS = (('linuxnp.dll', 'linuxnp.dll'), ('smb-connect', 'smb-connect'),
                   # Shared folders: Wine's netapi32 passes the shares to
                   # this provider (patch 0226), which asks smb-share
                   # beside it.
                   ('linuxshare.dll', 'linuxshare.dll'), ('smb-share', 'smb-share'),
                   # Windows 2000's AutoRun of the CDs that arrive: the
                   # session runs "autoplay.exe --watch".
                   ('autoplay.exe', 'autoplay.exe'))
# ntshrui.dll's Sharing tab and its copy hook, as Windows 2000's setup registers them.
SHARING_PAGE = '{f81e9010-6ea4-11ce-a7ff-00aa003ca9f6}'
SHARING_COPY_HOOK = '{40dd6e20-7c17-11ce-a804-00aa003ca9f6}'
NETWORK_PROVIDER = 'linuxnp'
ACCOUNT_PROVIDER = r'C:\win2k\bin\linuxaccounts.dll'
# The INFs that Wine (patch 0318) matches the Linux mice and keyboards
# against for the Mouse and Keyboard applets' Hardware tab.
INPUT_INFS = ('msmouse.inf', 'keyboard.inf', 'input.inf')
SHORTCUT_DEFS = (
    {'common': True,
     'target': r'C:\windows\system32\wupdmgr.exe', 'args': None,
     'workdir': '%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\windows\system32\wupdmgr.exe',
     'names': {'ja': ('Windows Update.lnk', 'windowsupdate_infotip'),
               'en': ('Windows Update.lnk', None)}},
    {'common': True,
     'target': r'C:\windows\system32\control.exe', 'args': 'appwiz.cpl @0,3',
     'workdir': '%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\sp3res.dll',
     'icon_index': -1505,
     'relpath': r'..\..\..\..\windows\system32\control.exe',
     'names': {'ja': ('プログラムのアクセスと既定の設定.lnk', 'configureprograms_infotip'),
               'en': ('Set Program Access and Defaults.lnk', None)}},
    {'common': False,
     'target': r'C:\Program Files\Internet Explorer\Connection Wizard\icwconn1.exe',
     'args': '/icon',
     'workdir': r'C:\Program Files\Internet Explorer\Connection Wizard',
     'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\Program Files\Internet Explorer\Connection Wizard\icwconn1.exe',
     'names': {'ja': ('インターネットに接続.LNK', None),
               'en': ('Connect to the Internet.lnk', None)}},
    {'common': 'ql',
     'target': r'C:\Program Files\Internet Explorer\iexplore.exe', 'args': None,
     'workdir': '%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\Program Files\Internet Explorer\iexplore.exe',
     'names': {'ja': ('Internet Explorer ブラウザの起動.lnk', 'browser_infotip'),
               'en': ('Launch Internet Explorer Browser.lnk', None)}},
    {'common': 'ql',
     'target': r'C:\Program Files\Outlook Express\msimn.exe', 'args': None,
     'workdir': None, 'icon': r'C:\Program Files\Outlook Express\msimn.exe',
     'icon_index': -2,
     'relpath': r'..\..\..\..\..\..\..\Program Files\Outlook Express\msimn.exe',
     'names': {'ja': ('Outlook Express の起動.lnk', None),
               'en': ('Launch Outlook Express.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\エンターテイメント', 'en': r'Programs\Accessories\Entertainment'},
     'target': r'C:\windows\system32\cdplayer.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\cdplayer.exe',
     'names': {'ja': ('CD プレーヤー.lnk', None),
               'en': ('CD Player.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\エンターテイメント', 'en': r'Programs\Accessories\Entertainment'},
     'target': r'C:\Program Files\Windows Media Player\mplayer2.exe', 'args': None,
     'workdir': None, 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\Program Files\Windows Media Player\mplayer2.exe',
     'names': {'ja': ('Windows Media Player.lnk', None),
               'en': ('Windows Media Player.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\エンターテイメント', 'en': r'Programs\Accessories\Entertainment'},
     'target': r'C:\windows\system32\sndrec32.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\sndrec32.exe',
     'names': {'ja': ('サウンド レコーダー.lnk', None),
               'en': ('Sound Recorder.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\エンターテイメント', 'en': r'Programs\Accessories\Entertainment'},
     'target': r'C:\windows\system32\sndvol32.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\sndvol32.exe',
     'names': {'ja': ('ボリューム コントロール.lnk', None),
               'en': ('Volume Control.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\ゲーム', 'en': r'Programs\Accessories\Games'},
     'target': r'C:\windows\system32\sol.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\sol.exe',
     'names': {'ja': ('ソリティア.lnk', None),
               'en': ('Solitaire.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\ゲーム', 'en': r'Programs\Accessories\Games'},
     'target': r'C:\Program Files\Windows NT\Pinball\PINBALL.EXE', 'args': None,
     'workdir': r'C:\Program Files\Windows NT\Pinball', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\Program Files\Windows NT\Pinball\PINBALL.EXE',
     'names': {'ja': ('ピンボール.lnk', None),
               'en': ('Pinball.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\ゲーム', 'en': r'Programs\Accessories\Games'},
     'target': r'C:\windows\system32\freecell.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\freecell.exe',
     'names': {'ja': ('フリーセル.lnk', None),
               'en': ('FreeCell.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\ゲーム', 'en': r'Programs\Accessories\Games'},
     'target': r'C:\windows\system32\winmine.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\winmine.exe',
     'names': {'ja': ('マインスイーパ.lnk', None),
               'en': ('Minesweeper.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\システム ツール', 'en': r'Programs\Accessories\System Tools'},
     'target': r'C:\Program Files\Common Files\Microsoft Shared\MSInfo\msinfo32.exe', 'args': None,
     'workdir': r'C:\Program Files\Common Files\Microsoft Shared\MSInfo', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\Program Files\Common Files\Microsoft Shared\MSInfo\msinfo32.exe',
     'names': {'ja': ('システム情報.lnk', None),
               'en': ('System Information.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\システム ツール', 'en': r'Programs\Accessories\System Tools'},
     'target': r'C:\windows\system32\dfrg.msc', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': r'%SystemRoot%\system32\DfrgRes.dll', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\dfrg.msc',
     'names': {'ja': ('ディスク デフラグ.lnk', None),
               'en': ('Disk Defragmenter.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\システム ツール', 'en': r'Programs\Accessories\System Tools'},
     'target': r'C:\windows\system32\ntbackup.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\ntbackup.exe',
     'names': {'ja': ('バックアップ.lnk', None),
               'en': ('Backup.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\システム ツール', 'en': r'Programs\Accessories\System Tools'},
     'target': r'C:\windows\system32\charmap.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\charmap.exe',
     'names': {'ja': ('文字コード表.lnk', None),
               'en': ('Character Map.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\windows\system32\mspaint.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\mspaint.exe',
     'names': {'ja': ('ペイント.lnk', None),
               'en': ('Paint.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\ユーザー補助', 'en': r'Programs\Accessories\Accessibility'},
     'target': r'C:\windows\system32\accwiz.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\windows\system32\accwiz.exe',
     'names': {'ja': ('ユーザー補助の設定ウィザード.lnk', None),
               'en': ('Accessibility Wizard.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\Program Files\Windows NT\Accessories\wordpad.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\Program Files\Windows NT\Accessories\wordpad.exe',
     'names': {'ja': ('ワードパッド.lnk', None),
               'en': ('WordPad.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\通信', 'en': r'Programs\Accessories\Communications'},
     'target': r'C:\Program Files\NetMeeting\conf.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\Program Files\NetMeeting\conf.exe',
     'names': {'ja': ('NetMeeting.lnk', None),
               'en': ('NetMeeting.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\通信', 'en': r'Programs\Accessories\Communications'},
     'target': r'C:\Program Files\Internet Explorer\Connection Wizard\icwconn1.exe', 'args': None,
     'workdir': r'C:\Program Files\Internet Explorer\Connection Wizard', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\Program Files\Internet Explorer\Connection Wizard\icwconn1.exe',
     'names': {'ja': ('インターネット接続ウィザード.lnk', None),
               'en': ('Internet Connection Wizard.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\通信', 'en': r'Programs\Accessories\Communications'},
     'target': r'C:\Program Files\Windows NT\dialer.exe', 'args': None,
     'workdir': r'C:\Program Files\Windows NT', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\Program Files\Windows NT\dialer.exe',
     'names': {'ja': ('ダイヤラ.lnk', None),
               'en': ('Phone Dialer.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\通信', 'en': r'Programs\Accessories\Communications'},
     'target': r'C:\win2k\w2k-explorer.exe', 'args': NETWORK_CONNECTIONS_PATH,
     'workdir': r'C:\win2k', 'icon': r'%SystemRoot%\system32\netshell.dll', 'icon_index': 0, 'relpath': None,
     # Prefixes before version 70 opened xptray.exe's connections
     # window here; such a link is replaced (see shortcuts()).
     'replaces': 'xptray.exe',
     'names': {'ja': ('ネットワークとダイヤルアップ接続.lnk', None),
               'en': ('Network and Dial-up Connections.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ\通信', 'en': r'Programs\Accessories\Communications'},
     'target': r'C:\Program Files\Windows NT\hypertrm.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\Program Files\Windows NT\hypertrm.exe',
     'names': {'ja': ('ハイパーターミナル.lnk', None),
               'en': ('HyperTerminal.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\windows\system32\calc.exe', 'args': None,
     'workdir': r'C:\windows\system32', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\calc.exe',
     'names': {'ja': ('電卓.lnk', None),
               'en': ('Calculator.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\管理ツール', 'en': r'Programs\Administrative Tools'},
     'target': r'C:\windows\system32\tlntadmn.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\telnet.exe', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\tlntadmn.exe',
     'names': {'ja': ('Telnet サーバー管理ツール.lnk', None),
               'en': ('Telnet Server Administration.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\管理ツール', 'en': r'Programs\Administrative Tools'},
     'target': r'C:\windows\system32\eventvwr.msc', 'args': r'/s',
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\els.dll', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\eventvwr.msc',
     'names': {'ja': ('イベント ビューア.lnk', None),
               'en': ('Event Viewer.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\管理ツール', 'en': r'Programs\Administrative Tools'},
     'target': r'C:\windows\system32\compmgmt.msc', 'args': r'/s',
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\mycomput.dll', 'icon_index': 2,
     'relpath': r'..\..\..\..\..\..\windows\system32\compmgmt.msc',
     'names': {'ja': ('コンピュータの管理.lnk', None),
               'en': ('Computer Management.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\管理ツール', 'en': r'Programs\Administrative Tools'},
     'target': r'C:\windows\system32\Com\comexp.msc', 'args': None,
     'workdir': None, 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\Com\comexp.msc',
     'names': {'ja': ('コンポーネント サービス.lnk', None),
               'en': ('Component Services.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\管理ツール', 'en': r'Programs\Administrative Tools'},
     'target': r'C:\windows\system32\services.msc', 'args': r'/s',
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\filemgmt.dll', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\services.msc',
     'names': {'ja': ('サービス.lnk', None),
               'en': ('Services.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\管理ツール', 'en': r'Programs\Administrative Tools'},
     'target': r'C:\windows\system32\odbcad32.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\odbcad32.exe', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\odbcad32.exe',
     'names': {'ja': ('データ ソース (ODBC).lnk', None),
               'en': ('Data Sources (ODBC).lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\管理ツール', 'en': r'Programs\Administrative Tools'},
     'target': r'C:\windows\system32\perfmon.msc', 'args': r'/s',
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\sysmon.ocx', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\perfmon.msc',
     'names': {'ja': ('パフォーマンス.lnk', None),
               'en': ('Performance.lnk', None)}},
    {'common': 'smc',
     'sub': {'ja': r'プログラム\管理ツール', 'en': r'Programs\Administrative Tools'},
     'target': r'C:\windows\system32\secpol.msc', 'args': r'/s',
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\wsecedit.dll', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\windows\system32\secpol.msc',
     'names': {'ja': ('ローカル セキュリティ ポリシー.lnk', None),
               'en': ('Local Security Policy.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム', 'en': r'Programs'},
     'target': r'C:\Program Files\Internet Explorer\IEXPLORE.EXE', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\Program Files\Internet Explorer\IEXPLORE.EXE',
     'names': {'ja': ('Internet Explorer.lnk', None),
               'en': ('Internet Explorer.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム', 'en': r'Programs'},
     'target': r'C:\Program Files\Outlook Express\msimn.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\Program Files\Outlook Express\msimn.exe',
     'names': {'ja': ('Outlook Express.lnk', None),
               'en': ('Outlook Express.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\Program Files\Outlook Express\wab.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\Program Files\Outlook Express\wab.exe',
     'names': {'ja': ('アドレス帳.lnk', None),
               'en': ('Address Book.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\Program Files\Windows NT\Accessories\ImageVue\kodakimg.exe', 'args': None,
     'workdir': None, 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\Program Files\Windows NT\Accessories\ImageVue\kodakimg.exe',
     'names': {'ja': ('イメージング.lnk', None),
               'en': ('Imaging.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\win2k\w2k-explorer.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'C:\win2k\w2k-explorer.exe', 'icon_index': 1,
     'relpath': r'..\..\..\..\..\..\..\..\..\win2k\w2k-explorer.exe',
     'names': {'ja': ('エクスプローラ.lnk', None),
               'en': ('Windows Explorer.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\windows\system32\cmd.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\cmd.exe', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\windows\system32\cmd.exe',
     'names': {'ja': ('コマンド プロンプト.lnk', None),
               'en': ('Command Prompt.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ\システム ツール', 'en': r'Programs\Accessories\System Tools'},
     'target': r'C:\windows\welcome.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\..\windows\welcome.exe',
     'names': {'ja': ('はじめに.lnk', None),
               'en': ('Getting Started.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ\システム ツール', 'en': r'Programs\Accessories\System Tools'},
     'target': r'C:\win2k\w2k-explorer.exe', 'args': r'::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\::{21EC2020-3AEA-1069-A2DD-08002B30309D}\::{D6277990-4C6A-11CF-8D87-00AA0060F5BF}',
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': r'%SystemRoot%\system32\mstask.dll', 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\..\win2k\w2k-explorer.exe',
     'names': {'ja': ('タスク.lnk', None),
               'en': ('Scheduled Tasks.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ\システム ツール', 'en': r'Programs\Accessories\System Tools'},
     'target': r'C:\windows\system32\cleanmgr.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\..\windows\system32\cleanmgr.exe',
     'names': {'ja': ('ディスク クリーンアップ.lnk', None),
               'en': ('Disk Cleanup.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\windows\system32\notepad.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\windows\system32\notepad.exe',
     'names': {'ja': ('メモ帳.lnk', None),
               'en': ('Notepad.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ\ユーザー補助', 'en': r'Programs\Accessories\Accessibility'},
     'target': r'C:\windows\system32\osk.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\..\windows\system32\osk.exe',
     'names': {'ja': ('スクリーン キーボード.lnk', None),
               'en': ('On-Screen Keyboard.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ\ユーザー補助', 'en': r'Programs\Accessories\Accessibility'},
     'target': r'C:\windows\system32\utilman.exe', 'args': r'/start',
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\..\windows\system32\utilman.exe',
     'names': {'ja': ('ユーティリティ マネージャ.lnk', None),
               'en': ('Utility Manager.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ\ユーザー補助', 'en': r'Programs\Accessories\Accessibility'},
     'target': r'C:\windows\system32\magnify.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\..\windows\system32\magnify.exe',
     'names': {'ja': ('拡大鏡.lnk', None),
               'en': ('Magnifier.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\windows\system32\mobsync.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\windows\system32\mobsync.exe',
     'names': {'ja': ('同期.lnk', None),
               'en': ('Synchronize.lnk', None)}},
    {'common': 'smu',
     'sub': {'ja': r'プログラム\アクセサリ', 'en': r'Programs\Accessories'},
     'target': r'C:\windows\system32\eudcedit.exe', 'args': None,
     'workdir': r'%HOMEDRIVE%%HOMEPATH%', 'icon': None, 'icon_index': 0,
     'relpath': r'..\..\..\..\..\..\..\..\..\windows\system32\eudcedit.exe',
     'names': {'ja': ('外字エディタ.lnk', None),
               'en': ('Private Character Editor.lnk', None)}},
)

# Show the desktop using Explorer's .scf shell command format.
SHOW_DESKTOP_SCF = (b'[Shell]\r\nCommand=2\r\nIconFile=explorer.exe,3\r\n'
                    b'[Taskbar]\r\nCommand=ToggleDesktop\r\n')
SHOW_DESKTOP_NAMES = {'ja': 'デスクトップの表示.scf', 'en': 'Show Desktop.scf'}


def _shortcut_alias(name):
    """The 8.3 alias a shortcut item carries for a long name."""
    return ''.join(c for c in name if c != ' ').upper()[:6] + '~1'


def _shortcut_item(kind, name, attributes):
    """One folder (0x31) or file (0x32) item of a shortcut's IDList,
    in the form Windows 2000's own shortcuts use: the ANSI name, plus
    the 8.3 alias after it when the name is not itself 8.3 (an empty
    second string when it is)."""
    raw = name.encode('cp932')
    stem, dot, ext = name.rpartition('.')
    if ' ' in name or len(stem if dot else name) > 8 or (dot and len(ext) > 3):
        names = raw + b'\0' + _shortcut_alias(name).encode('ascii') + b'\0'
    else:
        names = raw + b'\0\0'
    body = bytes((kind, 0)) + b'\0' * 8 + struct.pack('<H', attributes) + names
    return struct.pack('<H', len(body) + 2) + body


def _shortcut_idlist(target, directory=False):
    """The target IDList of a shortcut: the My Computer root item, a
    drive item, one folder item per directory and a file item."""
    parts = target.split('\\')
    items = [b'\x14\x00\x1f\x50\xe0\x4f\xd0\x20\xea\x3a\x69\x10'
             b'\xa2\xd8\x08\x00\x2b\x30\x30\x9d',
             b'\x19\x00\x23' + (parts[0] + '\\').encode('cp932') + b'\0' * 17 + b'\x31\x5f']
    items += [_shortcut_item(0x31, folder, 0x10) for folder in parts[1:-1]]
    items.append(_shortcut_item(0x31 if directory else 0x32, parts[-1], 0x10 if directory else 0x20))
    return b''.join(items) + b'\0\0'


def shortcut_bytes(spec, description, directory=False):
    """A .lnk file for one of SHORTCUT_DEFS, laid out the way Windows
    2000's own shortcuts are: header, target IDList, LinkInfo with the
    local base path, and the counted Unicode string data."""
    target = spec['target']
    base = target.encode('cp932') + b'\0'
    volume = struct.pack('<IIII', 17, 3, 0, 16) + b'\0'
    linkinfo = struct.pack('<IIIIIII', 28 + len(volume) + len(base) + 1,
                           28, 1, 28, 28 + len(volume), 0,
                           28 + len(volume) + len(base)) \
        + volume + base + b'\0'
    flags = 0x01 | 0x02 | 0x80  # IDList, LinkInfo, Unicode
    strings = b''

    def add(text, bit):
        nonlocal flags, strings
        if text is None:
            return
        flags |= bit
        raw = text.encode('utf-16le')
        strings += struct.pack('<H', len(raw) // 2) + raw

    add(description, 0x04)
    add(spec['relpath'], 0x08)
    add(spec['workdir'], 0x10)
    add(spec['args'], 0x20)
    add(spec['icon'], 0x40)
    idlist = _shortcut_idlist(target, directory)
    header = struct.pack('<I16sIIQQQIiIHHII', 0x4C,
                         bytes.fromhex('0114020000000000c000000000000046'),
                         flags, 0x10 if directory else 0x20, 0, 0, 0, 0, spec['icon_index'], 1, 0, 0, 0, 0)
    return header + struct.pack('<H', len(idlist)) + idlist + linkinfo \
        + strings + b'\0\0\0\0'
# COM classes of the shell DLLs that Windows 2000's setup registers but the
# DLLs' own DllRegisterServer does not write under Wine (the same gap
# prefix/registry.py covers for XP: its log note names BandSite {ECD4FC4D}
# and ShellBrowser {AF604EFE}, without which the shell's start fails).
# The providers are the genuine Windows 2000 DLLs' own factories, verified
# with prefix/class-probe.c (DllGetClassObject) against the extracted
# DLLs, the way registry.py's XP table was verified. Where XP's table and
# 2000's factories differ this table follows 2000: {5B4DAE26} and the
# taskbar bands {D82BE2B0} and {0E5CBF21} are browseui's before XP (XP's
# are shell32's and shdocvw's; registering {0E5CBF21} to shell32 made the
# genuine factory refuse it and folder windows failed to open).
# The Explorer bars are the media's Internet Explorer 6 shdocvw.dll's,
# whose registration data names them: Folders {EFA24E64}, Favorites
# {EFA24E61}, History {EFA24E62} and Search {30D02401}, and the History
# and Temporary Internet Files folders ({FF393560}, {7BD29E00}) the
# profile's desktop.ini files name. browseui's factory answers for
# {EFA24E64} too, but a folder window's Folders bar stayed empty with it;
# with shdocvw's it shows the tree, and History shows "Today" instead of
# the bare History.IE5 folder. Eight further entries XP's table names
# ({0BE35200}, {26FDC864}, {3F6953F0}, {7849596A}, {7EB5FBE4}, {A2A9545D},
# {D912F8CF}, {42AEDC87}) are not in this table: no genuine shell DLL's
# factory provides them and their GUIDs appear in none of the genuine
# binaries, so they are XP's classes, not Windows 2000's.
CLASS_SERVERS = (
    ('{01E04581-4EEE-11D0-BFE9-00AA005B4383}', 'browseui.dll'),
    ('{00BB2765-6A77-11D0-A535-00C04FD7D062}', 'browseui.dll'),
    ('{22BF0C20-6DA7-11D0-B373-00A0C9034938}', 'browseui.dll'),
    ('{3F4EEF80-BFE8-11D0-A3A5-00C04FD706EC}', 'browseui.dll'),
    ('{5B4DAE26-B807-11D0-9815-00C04FD91972}', 'browseui.dll'),
    ('{5E6AB780-7743-11CF-A12B-00AA004AE837}', 'browseui.dll'),
    ('{603D3800-BD81-11D0-A3A5-00C04FD706EC}', 'browseui.dll'),
    ('{603D3801-BD81-11D0-A3A5-00C04FD706EC}', 'browseui.dll'),
    ('{6413BA2C-B461-11D1-A18A-080036B11A03}', 'browseui.dll'),
    ('{A08C11D2-A228-11D0-825B-00AA005B4383}', 'browseui.dll'),
    ('{AF4F6510-F982-11D0-8595-00AA004CD6D8}', 'browseui.dll'),
    ('{AF604EFE-8897-11D1-B944-00A0C90312E1}', 'browseui.dll'),
    ('{0E5CBF21-D15F-11D0-8301-00AA005B4383}', 'browseui.dll'),
    ('{D82BE2B0-5764-11D0-A96E-00C04FD705A2}', 'browseui.dll'),
    ('{DD313E04-FEFF-11D1-8ECD-0000F87A470C}', 'browseui.dll'),
    ('{E13EF4E4-D2F2-11D0-9816-00C04FD91972}', 'browseui.dll'),
    ('{ECD4FC4D-521C-11D0-B792-00A0C90312E1}', 'browseui.dll'),
    ('{ECD4FC4E-521C-11D0-B792-00A0C90312E1}', 'browseui.dll'),
    ('{ECD4FC4F-521C-11D0-B792-00A0C90312E1}', 'browseui.dll'),
    ('{EF8AD2D1-AE36-11D1-B2D2-006097DF8C11}', 'browseui.dll'),
    ('{F61FFEC1-754F-11D0-80CA-00AA005B4383}', 'browseui.dll'),
    ('{4622AD11-FF23-11D0-8D34-00A0C90F2719}', 'shell32.dll'),
    ('{57651662-CE3E-11D0-8D77-00C04FC99D61}', 'shell32.dll'),
    ('{6D5313C0-8C62-11D1-B2CD-006097DF8C11}', 'shell32.dll'),
    ('{DDB008FE-048D-11D1-B9CD-00C04FC2C1D2}', 'shell32.dll'),
    ('{E7D3DB4E-199C-11D1-9828-00C04FD91972}', 'shell32.dll'),
    ('{A5E46E3A-8849-11D1-9D8C-00C04FC99D61}', 'shdocvw.dll'),
    ('{EFA24E64-B078-11D0-89E4-00C04FC9E26E}', 'shdocvw.dll'),
    ('{EFA24E61-B078-11D0-89E4-00C04FC9E26E}', 'shdocvw.dll'),
    ('{EFA24E62-B078-11D0-89E4-00C04FC9E26E}', 'shdocvw.dll'),
    ('{30D02401-6A81-11D0-8274-00C04FD5AE38}', 'shdocvw.dll'),
    ('{FF393560-C2A7-11CF-BFF4-444553540000}', 'shdocvw.dll'),
    ('{7BD29E00-76C1-11CF-9DD0-00A0C9034933}', 'shdocvw.dll'),
    # Display Properties' extensions (DISPLAY_PAGES).
    ('{41E300E0-78B6-11CE-849B-444553540000}', 'plustab.dll'),
    ('{42071712-76D4-11D1-8B24-00A0C9068FF3}', 'deskadp.dll'),
    ('{42071713-76D4-11D1-8B24-00A0C9068FF3}', 'deskmon.dll'),
    ('{F92E8C40-3D33-11D2-B1AA-080036A75B03}', 'deskperf.dll'),
)
# desk.cpl's property sheet extensions as hivesft.inf registers them:
# the Effects tab of Display Properties ("Desk") and the Adapter, Monitor
# and Troubleshooting pages of its Advanced dialog ("Device"). hivesft.inf
# also names shell32's DeskHtmlExt under "Desk" (the Web tab); with it
# desk.cpl leaves out its own Background tab, and shell32's page added Web
# but no Background, so it is not registered (no Web tab, as noted in
# docs/win2k.md). The Panning page {42071714} and ICM's monitor page have
# no file on the medium's i386 folder outside DRIVER.CAB.
DISPLAY_PAGES = (
    ('Desk', 'PlusPack CPL Extension', '{41E300E0-78B6-11ce-849B-444553540000}'),
    ('Device', 'Display Adapter CPL Extension', '{42071712-76d4-11d1-8b24-00a0c9068ff3}'),
    ('Device', 'Display Monitor CPL Extension', '{42071713-76d4-11d1-8b24-00a0c9068ff3}'),
    ('Device', 'Display TroubleShoot CPL Extension', '{f92e8c40-3d33-11d2-b1aa-080036a75b03}'),
)
# The desktop classes' default values, which HIVECLS.INF writes as
# literals. The shell shows LocalizedString (NAMESPACE_STRINGS), but the
# Effects tab's desktop icon list reads the default value, which was
# Wine's English name ("My Computer", "Trash").
NAMESPACE_NAMES = (
    ('{20D04FE0-3AEA-1069-A2D8-08002B30309D}', {'ja': 'マイ コンピュータ', 'en': 'My Computer'}),
    ('{450D8FBA-AD25-11D0-98A8-0800361B1103}', {'ja': 'マイ ドキュメント', 'en': 'My Documents'}),
    ('{208D2C60-3AEA-1069-A2D7-08002B30309D}', {'ja': 'マイ ネットワーク', 'en': 'My Network Places'}),
    ('{645FF040-5081-101B-9F08-00AA002F954E}', {'ja': 'ごみ箱', 'en': 'Recycle Bin'}),
)
LOCALES = {'ja': 'ja_JP.UTF-8', 'en': 'en_US.UTF-8'}
# The code pages Wine records for each language (locale_current)
CODEPAGES = {'ja': '932,932', 'en': '1252,437'}
# The user interface font of each language's Windows 2000: MS UI Gothic on
# Japanese Windows 2000, Tahoma on English.
UI_FONTS = {'ja': 'MS UI Gothic', 'en': 'Tahoma'}

# Windows 2000's default color scheme ("Windows Standard"), by their registry
# names. The same values are in ReactOS's stockobj.c (prefix/reactos.py),
# which took them from Windows 2000; they are checked against the Windows
# 2000 media's own defaults when the shell is brought up.
# HotTrackingColor is the one entry where the value below is the LIVE system
# color rather than the stored scheme value: a genuine install stores
# "0 0 128" in both HKCU and HKEY_USERS\.DEFAULT, yet GetSysColor(
# COLOR_HOTLIGHT) returns (0,0,255) there -- the stored scheme is only
# applied to the live table when a scheme is applied. Wine applies this
# table to the live colors, so the plant carries the live value (measured
# 2026-11-17: full 0..28 syscolor table compared, index 26 the only
# divergence; it is the Link Window link color in shell32).
COLORS = (
    ('Scrollbar', (212, 208, 200)), ('Background', (58, 110, 165)), ('ActiveTitle', (10, 36, 106)),
    ('InactiveTitle', (128, 128, 128)), ('Menu', (212, 208, 200)), ('Window', (255, 255, 255)),
    ('WindowFrame', (0, 0, 0)), ('MenuText', (0, 0, 0)), ('WindowText', (0, 0, 0)),
    ('TitleText', (255, 255, 255)), ('ActiveBorder', (212, 208, 200)), ('InactiveBorder', (212, 208, 200)),
    ('AppWorkSpace', (128, 128, 128)), ('Hilight', (10, 36, 106)), ('HilightText', (255, 255, 255)),
    ('ButtonFace', (212, 208, 200)), ('ButtonShadow', (128, 128, 128)), ('GrayText', (128, 128, 128)),
    ('ButtonText', (0, 0, 0)), ('InactiveTitleText', (212, 208, 200)), ('ButtonHilight', (255, 255, 255)),
    ('ButtonDkShadow', (64, 64, 64)), ('ButtonLight', (212, 208, 200)), ('InfoText', (0, 0, 0)),
    ('InfoWindow', (255, 255, 225)), ('ButtonAlternateFace', (181, 181, 181)), ('HotTrackingColor', (0, 0, 255)),
    ('GradientActiveTitle', (166, 202, 240)), ('GradientInactiveTitle', (192, 192, 192)),
    # Windows 2000 has no menu bar colour of its own (indexes 29 and 30 are
    # XP's): its menu bars are drawn in the menu colour.
    ('MenuHilight', (49, 106, 197)), ('MenuBar', (212, 208, 200)),
)
# Windows 2000's visual effects as its setup writes them (hivedef.inf's
# UserPreferencesMask, %USER_PREF_MASK_0%=be,3e,00,80): menu, combo box and
# tooltip animations, gradient captions, keyboard cues and hot tracking, and
# no flat menus (bit 0x20000, XP's), which Windows 2000 has no setting for.
USER_PREFERENCES = 'be3e0080'
FLAT_MENU = 0x20000
# Windows 2000's default window metrics, in the form a genuine install's
# registry stores them (measured from the reference system's default user
# hive): negative values are twips (pixels = -value / 15 at 96 dpi), and
# the horizontal icon spacing is the one value stored as plain pixels.
# Wine's loader applies the same convention (negative = twips, positive =
# pixels), so these give 18-pixel captions and menus, 12-pixel small
# captions, 16-pixel scroll bars, a 1-pixel border and 78x75 icon spacing.
# The same key also carries the shell's icon image selection: without
# Shell Icon BPP the shell picks the 256-colour icon images and every
# desktop icon renders in palette colours instead of the genuine
# artwork (measured pixel by pixel against the reference system).
METRICS = (('CaptionWidth', '-270'), ('CaptionHeight', '-270'), ('SmCaptionWidth', '-180'),
           ('SmCaptionHeight', '-180'), ('MenuWidth', '-270'), ('MenuHeight', '-270'),
           ('ScrollWidth', '-240'), ('ScrollHeight', '-240'), ('BorderWidth', '-15'),
           ('IconSpacing', '78'), ('IconVerticalspacing', '-1125'),
           ('Shell Icon BPP', '16'), ('Shell Icon Size', '32'))
# A genuine install's window-metric fonts are all regular weight (400);
# the caption font is not bold.
FONTS = (('CaptionFont', 400), ('SmCaptionFont', 400), ('MenuFont', 400), ('StatusFont', 400),
         ('MessageFont', 400), ('IconFont', 400))
# The user interface fonts that the Japanese font is linked to.
LINKED_FONTS = ('Tahoma', 'MS Shell Dlg', 'MS Shell Dlg 2')
HIDDEN_DESKTOP_ITEMS = ('{871C5380-42A0-1069-A2EA-08002B30309D}', '{9D20AAE8-0625-44B0-9CA7-71889C2254D9}')
# The profile folder names a Windows 2000 install localizes on disk, in
# the install language (measured on the Japanese reference install).
# Only these are localized: the Desktop, the Start Menu and its
# Programs, Startup and Administrative Tools folders, the Accessories
# groups, and the Media folder of Favorites. Application Data, Local
# Settings, My Documents and the rest keep their English names in
# every language, and an English install localizes nothing.
PROFILE_FOLDER_NAMES = {'ja': {'Desktop': 'デスクトップ',
                               'Start Menu': 'スタート メニュー',
                               'Programs': 'プログラム',
                               'Startup': 'スタートアップ',
                               'Administrative Tools': '管理ツール',
                               'Accessories': 'アクセサリ',
                               'Entertainment': 'エンターテイメント',
                               'Games': 'ゲーム',
                               'System Tools': 'システム ツール',
                               'Accessibility': 'ユーザー補助',
                               'Communications': '通信',
                               'Media': 'メディア'}}
def ini_bytes(sections):
    """Serialize shell settings in the INI format expected by Explorer."""
    lines = []
    for section, values in sections.items():
        lines.append(f'[{section}]')
        lines.extend(f'{key}={value}' for key, value in values.items())
    return ('\r\n'.join(lines) + '\r\n').encode('ascii')


def install_default_ini(path, body):
    try:
        with path.open('xb') as stream:
            stream.write(body)
    except FileExistsError:
        pass


def pictures_ini(*, web_view=True):
    thumbnails = '{8BEBB290-52D0-11D0-B7F4-00C04FD706EC}'
    web = '{5984FFE0-28D4-11CF-AE66-08002B2E1262}'
    views = {'Default': thumbnails, thumbnails: thumbnails}
    sections = {'ExtShellFolderViews': views}
    if web_view:
        views[web] = web
        sections[web] = {'WebViewTemplate.NT5': r'%WebDir%\ImgView.htt'}
    sections['.ShellClassInfo'] = {
        'IconFile': r'%SystemRoot%\system32\mydocs.dll', 'IconIndex': -101, 'ConfirmFileOp': 0,
    }
    return ini_bytes(sections)


def shell_class_info(**values):
    return ini_bytes({'.ShellClassInfo': values})


IE_FOLDER_UI = '{7BD29E00-76C1-11CF-9DD0-00A0C9034933}'
PROFILE_INI_HISTORY = shell_class_info(UICLSID=IE_FOLDER_UI, CLSID='{FF393560-C2A7-11CF-BFF4-444553540000}')
PROFILE_INI_TIF = shell_class_info(UICLSID=IE_FOLDER_UI)
PROFILE_INI_FAVORITES = shell_class_info(CLSID2='{1A9BA3A0-143A-11CF-8350-444553540000}', ConfirmFileOp=0)
PROFILE_INI_RECENT = shell_class_info(IconFile=r'%SystemRoot%\system32\shdocvw.dll',
                                      IconIndex=-20785, ConfirmFileOp=0)
ACTIVEX_CACHE_FOLDER = '{88C6C381-2E85-11d0-94DE-444553540000}'


def logfont(height, weight, face):
    return struct.pack('<5l8B64s', height, 0, 0, 0, weight, 0, 0, 0, 1, 0, 0, 0, 0,
                       face.encode('utf-16le').ljust(64, b'\0')).hex()


class Prefix:
    def __init__(self, path, wine, lang):
        self.path = path
        self.wine = Path(shutil.which(str(wine)) or wine).resolve(strict=True)
        self.lang = lang
        locale = LOCALES[lang]
        self.env = dict(os.environ, WINEPREFIX=str(path), WINEDEBUG=os.environ.get('WINEDEBUG', '-all'),
                        WINEDLLOVERRIDES='mscoree,mshtml=', LANG=locale, LC_ALL=locale,
                        WIN4WINE_EXTERNAL_SHELL='1', WIN4WINE_SHELL='win2k')
        # Every Wine process setup runs -- wineboot included -- must
        # already run under the external shell's semantics: wineboot
        # builds the session environment from the shell folders it
        # resolves, and an ungated boot writes the Vista layout's
        # values (a LOCALAPPDATA variable, a HOMEPATH below the
        # drive) into the volatile key, where later sessions keep
        # reading them. Installers run during setup also depend on
        # the profile Wine uses to expand TEMP.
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

    def reg_value_present(self, key, name, view=None):
        """Whether the named value exists in the live registry.

        Read through Wine's reg tool rather than the prefix's
        registry files, so a stage pass sees the state as the
        last session left it even before the server has flushed
        anything. Used to plant first-run state without putting
        a lived-in prefix's own settings back (see screen_saver)."""
        args = ['reg', 'query', key, *(('/ve',) if name is None else ('/v', name))]
        if view:
            args.append(f'/reg:{view}')
        result = subprocess.run([str(self.wine), *args], env=self.env,
                                check=False, timeout=60,
                                stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        return result.returncode == 0

    def wait(self, timeout=120):
        server = str(self.wine.with_name('wineserver'))
        subprocess.run([server, '-w'], env=self.env, check=False, timeout=timeout)

    def stop(self):
        server = str(self.wine.with_name('wineserver'))
        subprocess.run([server, '-k'], env=self.env, check=False, timeout=15)
        self.wait()

    def seed_quick_launch(self):
        """Save the initial taskbar through the shell in a private setup display."""
        streams = r'Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Streams\\Desktop'
        registry = self.path / 'user.reg'
        if 'Taskbar' in registry_values(registry, streams):
            return
        helper = ROOT / '.local/bridge/win2k-defaults.exe'
        env = dict(self.env, WINEDLLOVERRIDES='explorer=b;w2k-explorer=n;mscoree,mshtml=;uxtheme=b')
        env.pop('WIN4WINE_SESSION_REQUEST', None)
        try:
            subprocess.run(['xvfb-run', '-a', '-s', '-screen 0 1280x800x24',
                            'sh', '-ec', '"$1" "$2" --quick-launch; "$1" wineboot -e -s',
                            'win4wine-quick-launch', str(self.wine), str(helper)],
                           env=env, timeout=60, check=True)
        finally:
            self.stop()
        if 'Taskbar' not in registry_values(registry, streams):
            raise RuntimeError('Windows 2000 did not save the initial taskbar layout.')

    @staticmethod
    def place(source, target):
        """Copy SOURCE over TARGET unless equal, without truncating a mapped image."""
        if target.is_file() and filecmp.cmp(source, target, shallow=False):
            return
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=target.parent, prefix='.w2k-stage-', delete=False) as temp:
            path = Path(temp.name)
        try:
            shutil.copyfile(source, path)
            os.replace(path, target)
        finally:
            path.unlink(missing_ok=True)

    def place_files(self):
        win2k = self.path / 'drive_c/win2k'
        bridge = Path(__file__).resolve().parents[1] / '.local/bridge'
        if (bridge / 'xptray.exe').is_file():
            self.place(bridge / 'xptray.exe', win2k / 'xptray.exe')
        # Users and Passwords over the Linux users, as XP's User Accounts:
        # Wine's netapi32 passes them to the provider (Wine patch 0229),
        # which asks the "account" helper beside it. The applet runs in
        # the 32-bit rundll32, so the provider is the 32-bit build.
        for source, name in ACCOUNT_HELPERS + NETWORK_HELPERS:
            if (bridge / source).is_file():
                self.place(bridge / source, win2k / 'bin' / name)
        for name in ('account', 'smb-connect', 'smb-share'):
            if (win2k / 'bin' / name).is_file():
                (win2k / 'bin' / name).chmod(0o755)
        # Not hosted on its own any more: rundll32 runs the applets in
        # win2k-rundll32.exe (Wine patch 0313).
        (win2k / 'win2k-system.exe').unlink(missing_ok=True)
        rundll = self.system / 'rundll32.exe'
        if rundll.is_file():
            self.place(rundll, win2k / 'win2k-rundll32.exe')
        native = win2k / 'native'
        for name in SHELL_DLLS + EXTRA_DLLS:
            self.place(native / f'{name}.dll', self.system / f'{name}.dll')
        # The applets and the screen saver ride the same stash, but a
        # prefix created before they were added has none of them; its
        # stage must not fail for their absence (it did once, and the
        # session died with it).
        for name in [stem + '.cpl' for stem in CPLS] + ['logon.scr', *SCREEN_SAVERS]:
            if (native / name).is_file():
                self.place(native / name, self.system / name)
        for name in CPL_DLLS + PANEL_DLLS + PRINTER_DLLS + CLASS_DLLS + NETWORK_DLLS:
            if (native / f'{name}.dll').is_file():
                self.place(native / f'{name}.dll', self.system / f'{name}.dll')

    def deactivate_theme(self, check):
        """Windows 2000 has no visual styles. In an external shell Wine's
        uxtheme renderer paints every window's frame, and wineboot leaves
        Wine's own Light style active in a new prefix, which would paint
        the frames in that style. Apply no theme, as the XP prefix's
        creation does for its classic look; the renderer then paints the
        classic frame from the system colours and metrics above. The
        helper is setup's bridge build (prefix/theme-settings.c).

        Deactivating a theme makes uxtheme restore the unthemed
        snapshot it saved when a theme was first applied to the
        prefix (ThemeManager's NonClientMetrics, IconTitleFont,
        GradientCaption, FlatMenu and colors, holding Wine's
        defaults from before the genuine metrics were planted)
        over the live metrics. A Windows 2000 prefix never applies
        a theme, so that snapshot has no legitimate content; it is
        deleted first, and with no snapshot the deactivation
        restores nothing and the live metrics stand -- the genuine
        ones at creation, the user's own after they change them
        (H50)."""
        manager = (r'HKCU\Software\Microsoft\Windows\CurrentVersion'
                   r'\ThemeManager')
        for name in ('NonClientMetrics', 'IconTitleFont',
                     'GradientCaption', 'FlatMenu'):
            self.run('reg', 'delete', manager, '/v', name, '/f',
                     check=False)
        self.run('reg', 'delete', manager + r'\Control Panel\Colors',
                 '/f', check=False)
        helper = Path(__file__).resolve().parents[1] / '.local/bridge/theme-settings.exe'
        if not helper.is_file():
            if check:
                raise SystemExit(f'Missing {helper}: run the bridge build first')
            return
        self.run(str(helper), 'classic', env=dict(self.env, WIN4WINE_EXTERNAL_SHELL='1'), check=check)

    def window_metrics(self, overwrite=True):
        """The genuine window metrics and metric fonts.

        At creation (overwrite) they replace Wine's defaults. On a
        registrations() pass they are planted only where absent:
        the theme deactivation no longer restores the stale
        snapshot over them (see deactivate_theme), so a value the
        user changed in the appearance settings is theirs to keep,
        under the same discipline as the power and sound settings
        (H50)."""
        metrics = r'HKCU\Control Panel\Desktop\WindowMetrics'
        for name, value in METRICS:
            if overwrite or not self.reg_value_present(metrics, name):
                self.reg(metrics, name, value)
        face = UI_FONTS[self.lang]
        for name, weight in FONTS:
            if overwrite or not self.reg_value_present(metrics, name):
                self.reg(metrics, name, logfont(-12 if self.lang == 'ja' else -11, weight, face), 'REG_BINARY')

    def scheme_fonts(self):
        """The Japanese color schemes' fonts in the prefix's default font.

        Japanese HIVEDEF.INF's last AddReg section sets the window
        metrics fonts to MS UI Gothic -12 (window_metrics), but its
        schemes still name Tahoma with the Shift JIS character set at
        -11 ("Windows スタンダード" included). Wine draws that with a
        smaller fallback face, so picking the default scheme in Display
        Properties shrank every menu, caption and icon title. Rewrite
        those fonts to MS UI Gothic, -11 to -12, leaving the larger
        sizes of the large-font schemes and the weights as they are.
        Idempotent: a rewritten font no longer names Tahoma."""
        if self.lang != 'ja':
            return
        key = r'HKCU\Control Panel\Appearance\Schemes'
        # reg writes to a pipe in the console code page; the names are Japanese.
        result = subprocess.run([str(self.wine), 'reg', 'query', key], env=self.env, check=False, timeout=60,
                                capture_output=True, encoding='cp932', errors='replace')
        tahoma = 'Tahoma'.encode('utf-16le') + b'\0\0'
        face = UI_FONTS['ja'].encode('utf-16le').ljust(64, b'\0')
        for line in result.stdout.splitlines():
            match = re.match(r'\s+(.+?)\s+REG_BINARY\s+([0-9A-Fa-f]+)\s*$', line)
            if not match:
                continue
            name, data = match.group(1), bytearray.fromhex(match.group(2))
            changed = False
            at = data.find(tahoma)
            while at >= 28:
                font = at - 28
                if data[font + 23] == 128:  # SHIFTJIS_CHARSET
                    if int.from_bytes(data[font:font + 4], 'little', signed=True) == -11:
                        data[font:font + 4] = (-12).to_bytes(4, 'little', signed=True)
                    data[at:at + 64] = face
                    changed = True
                at = data.find(tahoma, at + 2)
            if changed:
                self.reg(key, name, data.hex(), 'REG_BINARY')

    def reg_binary(self, key, name):
        """The bytes of a REG_BINARY value in the live registry, or None."""
        result = subprocess.run([str(self.wine), 'reg', 'query', key, '/v', name], env=self.env,
                                check=False, timeout=60, capture_output=True, text=True, errors='replace')
        match = re.search(r'REG_BINARY\s+([0-9A-Fa-f]*)', result.stdout)
        return bytes.fromhex(match.group(1)) if result.returncode == 0 and match else None

    def visual_effects(self, overwrite=True):
        """Windows 2000's visual effects (USER_PREFERENCES).

        At creation they replace Wine's defaults. On a registrations()
        pass only a mask with XP's flat menus is replaced: Windows 2000
        cannot set that bit, so the mask is not the user's, and with it
        Wine draws menu bars flat in XP's colour."""
        desktop = r'HKCU\Control Panel\Desktop'
        if not overwrite:
            mask = self.reg_binary(desktop, 'UserPreferencesMask')
            if mask is not None and not int.from_bytes(mask[:4].ljust(4, b'\0'), 'little') & FLAT_MENU:
                return
        self.reg(desktop, 'UserPreferencesMask', USER_PREFERENCES, 'REG_BINARY')

    def screen_saver(self):
        """The screen saver configuration, as a genuine install
        carries it.

        Wine plants no screen saver values at all. The reference
        install's user hive enables the machinery with no saver
        named, and its .DEFAULT hive -- the logon desktop --
        names the logon screen saver, logon.scr, which the
        prefix stages as a genuine file beside the applets.
        Measured on the reference guest (regedit exports of the
        user and .DEFAULT Desktop keys, 2026-11-17).
        """
        desktop = r'Control Panel\Desktop'
        # First-run state, planted only where missing: the
        # timeout and the security flag are the user's own
        # settings in the user hive (the Desktop properties page
        # writes them), and a stage pass must not put a changed
        # value back to the install default.
        for root in ('HKCU', r'HKEY_USERS\.DEFAULT'):
            key = root + '\\' + desktop
            for name, value in (('ScreenSaveActive', '1'),
                                ('ScreenSaverIsSecure', '0'),
                                ('ScreenSaveTimeOut', '900')):
                if not self.reg_value_present(key, name):
                    self.reg(key, name, value)
        key = r'HKEY_USERS\.DEFAULT' + '\\' + desktop
        if not self.reg_value_present(key, 'SCRNSAVE.EXE'):
            self.reg(key, 'SCRNSAVE.EXE', 'logon.scr')

    def windows_skeleton(self):
        """Drop the empty Windows directories Wine's prefix
        creation adds and a genuine install does not have.

        Wine creates globalization, logs, performance, resources
        and twain_64 under the Windows directory (Vista-era and
        64-bit machinery); the reference install's Windows
        directory has none of them (its top-level directory
        listing, measured 2026-11-17) and they are empty here.
        winsxs stays: it holds the manifests Wine's loader
        consults for its own builtin components, structural to
        a WoW64 prefix like syswow64, which the genuine install
        likewise does not have. The directories return at the
        next Wine prefix update, which is why this runs with
        the registrations, after the update has run.

        Only an empty directory is removed: if anything has
        written into one of them, its content is not the
        product's to destroy, and the directory stays.
        """
        windows = self.path / 'drive_c/windows'
        for name in ('globalization', 'logs', 'performance',
                     'resources', 'twain_64'):
            target = windows / name
            if target.is_dir() and not any(target.iterdir()):
                target.rmdir()

    def class_keys(self):
        """The device setup classes' Icon, Installer32 and
        EnumPropPages32 values, as a genuine Windows 2000
        install holds them under HKLM\\SYSTEM\\CurrentControlSet\\
        Control\\Class.

        Wine's prefix creation writes the class keys with only
        their Class name and display name, and no Icon value at
        all (measured on the verification prefix: the DiskDrive
        key carries @ and Class and nothing else). The class
        image list (SetupDiGetClassImageList, patch 0206) reads
        exactly these values to pick each class's icon -- a
        negative Icon is a setupapi.dll resource, a non-negative
        one is resolved through the Installer32 module (Q6) --
        so without them every class falls back to the stock
        icon and the device manager's band is wrong. Measured
        on the reference guest (regedit export of Control\\Class,
        astra-bitmap1201-pkg/guest-classkey.decoded.txt, 37 class
        keys): 34 carry an Icon value, three do not
        (MultiFunction, MediumChanger, NtApm -- genuinely
        absent, not an omission).

        Only the class-level values are planted. The display
        name (@) stays Wine's own device-stack layer, the
        installer metadata (NoInstallClass, NoDisplayClass,
        SilentInstall, TroubleShooter-0, UpperFilters) is a
        separate setup concern, and the \\0000 device-instance
        subkeys are the reference machine's own hardware
        (QBochs display, RTL8139, Cirrus) and are never planted.
        One exception: the two classes that carry no Icon,
        Installer32 or EnumPropPages32 at all (MultiFunction,
        MediumChanger) get their genuine Class value planted,
        so the key exists at all -- the image list enumerates
        keys, and a class with no key is not listed (measured
        on a fresh prefix built with the first form of this
        method: 35 keys, those two absent). Values are planted
        only where absent, under the same discipline as the
        power and sound settings: a value already there -- the
        user's, or setup's own -- is never put back. The two
        storprop.dll values name a module the extractor cannot
        yet supply (DRIVER.CAB only); the values are planted
        anyway, as the genuine system holds them, and the
        missing module is a named gap, not a reason to leave
        the keys short.
        """
        base = (r'HKLM\SYSTEM\CurrentControlSet\Control\Class')
        for guid, icon, installer, pages in CLASS_KEYS:
            key = base + '\\' + guid
            if icon is not None and not self.reg_value_present(key, 'Icon'):
                self.reg(key, 'Icon', icon)
            if installer is not None and not self.reg_value_present(key, 'Installer32'):
                self.reg(key, 'Installer32', installer)
            if pages is not None and not self.reg_value_present(key, 'EnumPropPages32'):
                self.reg(key, 'EnumPropPages32', pages)
            if icon is None and installer is None and pages is None \
                    and not self.reg_value_present(key, 'Class'):
                self.reg(key, 'Class', CLASS_NAMES[guid])

    def font_keys(self):
        if self.lang == 'ja':
            link = (r'HKLM\Software\Microsoft\Windows NT\CurrentVersion'
                    r'\FontLink\SystemLink')
            for face in ('MS Shell Dlg', 'MS Shell Dlg 2'):
                for view in (32, 64):
                    self.reg(link, face, 'MSGOTHIC.TTC,MS Gothic', 'REG_MULTI_SZ', view=view)
            # Japanese text in a font without it (the folder windows' address
            # bar): Wine's Uniscribe, which edit controls draw with, takes the
            # characters from SimSun, which the prefix lacks, and they showed
            # as boxes. Take them from the user interface font, as the rest
            # of the window. The scripts' tags: hani, kana (as prefix/extras.py).
            for tag in ('696e6168', '616e616b'):
                self.reg(r'HKCU\Software\Wine\Uniscribe\Fallback', tag, UI_FONTS['ja'])

    def webview(self, assets, *, fresh=False, refresh=False):
        """Install the media's HTML engine beside the 32-bit Explorer executable."""
        assets = Path(assets)
        files = [assets / 'resources/mshtml.dll', assets / 'webview/mshtml.tlb']
        files += [assets / 'webview' / f'{name}.dll' for name in WEBVIEW_DLLS]
        if not all(source.is_file() for source in files):
            return
        templates = json.loads((assets / 'media.json').read_text()).get('webview_templates')
        if not isinstance(templates, dict) or not templates or any(
                not re.fullmatch(r'[0-9]{4,40}', name) or type(size) is not int or not 0 < size <= 0xffffffff
                for name, size in templates.items()):
            raise ValueError('Missing or invalid Web View template registry. Extract the Windows 2000 media again.')

        folder = self.path / 'drive_c/win2k'
        stamp = folder / '.webview-installed'
        pending = folder / '.webview-pending'
        installed = stamp.is_file()
        changed = any(not (folder / source.name).is_file() or
                      not filecmp.cmp(source, folder / source.name, shallow=False) for source in files)
        if installed and not (changed or refresh or pending.is_file()):
            return

        pending.touch()
        for source in files:
            self.place(source, folder / source.name)
        # The COM registration belongs to this dedicated prefix. Only the
        # Explorer process can load its native HTML engine by default.
        options = r'HKCU\Software\Wine\DllOverrides'
        app = r'HKCU\Software\Wine\AppDefaults\w2k-explorer.exe\DllOverrides'
        modules = ('mshtml', *WEBVIEW_DLLS)
        for name in modules:
            # Other Win4Wine helpers live beside Explorer, so their DLL
            # search would see these files before the system directory.
            if not self.reg_value_present(options, name):
                self.reg(options, name, '' if name == 'mshtml' else 'builtin')
            self.reg(app, name, 'native,builtin')
        tray = r'HKCU\Software\Wine\AppDefaults\xptray.exe\DllOverrides'
        if not self.reg_value_present(tray, 'shdocvw'):
            self.reg(tray, 'shdocvw', 'native,builtin')
        env = dict(self.env, WINEDLLOVERRIDES=f'mscoree=;{",".join(modules)}=n,b')
        for name in ('urlmon', 'mshtml', 'mshtmled', 'jscript', 'vbscript'):
            self.run(r'C:\windows\syswow64\regsvr32.exe', '/s', f'C:/win2k/{name}.dll', env=env)
        self.run(r'C:\windows\syswow64\regsvr32.exe', '/s', r'C:\windows\system32\webvw.dll')
        key = r'HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\TemplateRegistry'
        for digest, size in templates.items():
            self.reg(key, digest, size, 'REG_DWORD', view=32)
        # Register the native filter that supplies a folder's name and path
        # to its .htt template before the HTML engine reads the document.
        filter_id = '{733AC4CB-F1A4-11D0-B951-00A0C90312E1}'
        key = r'HKCR\CLSID' + '\\' + filter_id
        self.reg(key, None, 'WebView MIME Filter', view=32)
        self.reg(key + r'\InprocServer32', None, r'%SystemRoot%\system32\shell32.dll',
                 'REG_EXPAND_SZ', view=32)
        self.reg(key + r'\InprocServer32', 'ThreadingModel', 'Apartment', view=32)
        key = r'HKCR\PROTOCOLS\Filter\text/webviewhtml'
        self.reg(key, None, 'WebView MIME Filter', view=32)
        self.reg(key, 'CLSID', filter_id, view=32)
        key = r'HKCR\MIME\Database\Content Type\text/html'
        self.reg(key, 'CLSID', '{25336920-03F9-11CF-8FD0-00AA00686F13}', view=32)
        self.reg(key, 'Extension', '.htm', view=32)
        self.reg(r'HKCR\.htt', None, 'HTTfile', view=32)
        self.reg(r'HKCR\.htt', 'Content Type', 'text/webviewhtml', view=32)
        self.reg(r'HKCR\.htt\PersistentHandler', None,
                 '{EEC97550-47A9-11CF-B952-00AA0051FE20}', view=32)
        self.reg(r'HKCR\HTTfile', None, 'HyperText テンプレート' if self.lang == 'ja' else 'HyperText Template',
                 view=32)
        self.reg(r'HKCR\HTTfile', 'EditFlags', 0x00010000, 'REG_DWORD', view=32)
        self.reg(r'HKCR\HTTfile\DefaultIcon', None,
                 r'%SystemRoot%\system32\shell32.dll,-178', 'REG_EXPAND_SZ', view=32)
        # Restore the image preview template only in the desktop.ini files
        # generated by the previous integration candidate.
        without_webview = pictures_ini(web_view=False)
        profiles = self.path / 'drive_c/Documents and Settings'
        for ini in profiles.glob('*/My Documents/My Pictures/desktop.ini'):
            if ini.is_file() and not ini.is_symlink() and ini.read_bytes() == without_webview:
                ini.write_bytes(pictures_ini())
        if not installed:
            # The previous stage wrote Advanced\WebView=0. The native
            # shell's saved ShellState still records the user's choice.
            self.run(str(ROOT / '.local/bridge/win2k-defaults.exe'),
                     '--web-view' if fresh else '--restore-web-view',
                     env=dict(self.env, WINEDLLOVERRIDES='mscoree,mshtml=;shell32,shlwapi=n,b'))
        stamp.touch()
        pending.unlink(missing_ok=True)

    def registrations(self, assets):
        """What a Wine update of the prefix rewrites or a locale change resets."""
        self.deactivate_theme(check=False)
        self.window_metrics(overwrite=False)
        self.visual_effects(overwrite=False)
        win2k_defaults.install(self, assets)
        self.scheme_fonts()
        self.screen_saver()
        self.class_keys()
        for name in SHELL_DLLS:
            self.reg(r'HKCU\Software\Wine\DllOverrides', name, 'builtin')
            for executable in ('w2k-explorer.exe', 'win2k-rundll32.exe',
                               'osk.exe', 'magnify.exe', 'accwiz.exe'):
                self.reg(fr'HKCU\Software\Wine\AppDefaults\{executable}\DllOverrides', name, 'native')
        # Disk Cleanup runs against the genuine shell DLLs too: it
        # CoCreates three of its cleanup handlers (the Recycle Bin,
        # Internet Cache and Offline Pages cleaners) out of
        # shell32.dll and shdocvw.dll, whose Wine builtins do not
        # serve those classes -- with the builtins the CoCreate
        # fails and the handlers silently never reach its list
        # (measured 2026-11-17 against the reference system, whose
        # manager lists them).
        for name in SHELL_DLLS:
            self.reg(r'HKCU\Software\Wine\AppDefaults\cleanmgr.exe\DllOverrides', name, 'native')
        # The control panel applets, prefix-wide: their hosts vary
        # (control.exe, rundll32, the shell), and Wine's loader prefers
        # its same-named builtins over the staged genuine files. The
        # override's value name keeps the extension -- for a .cpl the
        # loader looks the full file name up, and a bare 'desk' entry
        # is ignored (both measured with +loaddll).
        for stem in CPLS:
            self.reg(r'HKCU\Software\Wine\DllOverrides', stem + '.cpl',
                     'builtin' if stem in WINE_CPLS else 'native')
            # An earlier form of this registration used the bare stem,
            # which the loader ignores for a .cpl; drop those entries.
            self.run('reg', 'delete', r'HKCU\Software\Wine\DllOverrides',
                     '/v', stem, '/f', check=False)
        # The ODBC driver manager is loaded by name by its applet and
        # must be the genuine file, not Wine's builtin. The fallback
        # matters: the genuine file is 32-bit only, and a pure native
        # override makes every 64-bit import fail outright -- the
        # 64-bit msi.dll imports odbccp32, so the 64-bit msiexec
        # could not start at all (measured: loader status c0000135).
        # With native,builtin the 32-bit applet still gets the
        # genuine file and 64-bit processes get Wine's.
        self.reg(r'HKCU\Software\Wine\DllOverrides', 'odbccp32', 'native,builtin')
        # The card library is loaded by name by Solitaire and
        # FreeCell. Wine's builtin draws its own deck (its card
        # backs and faces differ from Microsoft's), so the staged
        # genuine file must win prefix-wide (measured with
        # +loaddll: sol.exe loaded the builtin and dealt a blue
        # dotted back where the genuine game shows the plaid one).
        # native,builtin for the same reason as odbccp32 above:
        # the genuine file is 32-bit only.
        self.reg(r'HKCU\Software\Wine\DllOverrides', 'cards', 'native,builtin')
        # Outlook Express's mail engine is loaded through its
        # registration (below) by msoe.dll; Wine's builtin inetcomm
        # otherwise shadows the staged genuine file the same way.
        # The identity manager is the same case (Wine's is a stub).
        self.reg(r'HKCU\Software\Wine\DllOverrides', 'inetcomm', 'native')
        self.reg(r'HKCU\Software\Wine\DllOverrides', 'msident', 'native')
        # The control panel's namespace servers, likewise by name.
        for name in PANEL_DLLS:
            self.reg(r'HKCU\Software\Wine\DllOverrides', name, 'native')
        # The Printers folder's support DLLs, likewise by name.
        for name in PRINTER_DLLS:
            self.reg(r'HKCU\Software\Wine\DllOverrides', name, 'native')
        # Wine's wine.inf plants a SharedDir value under the Setup key,
        # holding the Windows directory. A genuine Windows 2000 has no
        # such value (measured on a reference install: the key carries
        # seven values, SharedDir not among them), and the genuine
        # shell32's applet launcher reads it: it runs the rundll32 it
        # finds in that directory and reports the file missing when
        # there is none, instead of searching for the bare name as it
        # does when the value is absent. With Wine's value present,
        # every control panel applet failed to open; with it deleted,
        # the launcher searches and finds the system directory's
        # rundll32, as on the genuine system. wineboot re-plants the
        # value on a prefix update, so delete it on every registration
        # pass, in both views.
        for view in ('32', '64'):
            self.run('reg', 'delete',
                     r'HKLM\Software\Microsoft\Windows\CurrentVersion\Setup',
                     '/v', 'SharedDir', '/f', f'/reg:{view}', check=False)
        # Windows 2000's explorer becomes the shell only when Winlogon names it.
        for view in (32, 64):
            self.reg(r'HKLM\Software\Microsoft\Windows NT\CurrentVersion\Winlogon', 'Shell', 'w2k-explorer.exe',
                     view=view)
        # Prefer the local account when no registered owner is set.
        def current_value(key, name, view):
            args = ['reg', 'query', key, '/v', name, f'/reg:{view}']
            result = subprocess.run([str(self.wine), *args], env=self.env,
                                    check=False, timeout=60,
                                    stdout=subprocess.PIPE,
                                    stderr=subprocess.DEVNULL)
            if result.returncode != 0:
                return None
            for line in result.stdout.decode('utf-8', 'replace').splitlines():
                parts = line.split('REG_SZ', 1)
                if len(parts) == 2 and parts[0].strip() == name:
                    return parts[1].strip()
            return None

        cv_key = r'HKLM\Software\Microsoft\Windows NT\CurrentVersion'
        owner = pwd.getpwuid(os.getuid()).pw_name
        for view in (32, 64):
            if current_value(cv_key, 'RegisteredOwner', view) in (None, ''):
                self.reg(cv_key, 'RegisteredOwner', owner, view=view)

        # Windows 2000's own registrations (class objects, icons, folders),
        # written by its DLLs into the 32-bit view.
        key = r'HKCU\Software\Wine\AppDefaults\regsvr32.exe\DllOverrides'
        for name in SHELL_DLLS:
            if name != 'comctl32':
                self.reg(key, name, 'native')
        try:
            for name in ('shell32', 'browseui', 'shdocvw', 'mydocs'):
                self.run(r'C:\windows\syswow64\regsvr32.exe', '/s', f'C:\\windows\\system32\\{name}.dll')
        finally:
            self.run('reg', 'delete', r'HKCU\Software\Wine\AppDefaults\regsvr32.exe', '/f', check=False)
        # The remaining components' self-registrations run
        # through a helper that holds them to the standard the
        # shell DLLs above meet. A component whose file is staged
        # in the prefix is adopted: its registration failing
        # fails this pass, so the stage is not recorded as
        # applied and the next stage retries it (these loops
        # used to discard the failure and stamp the version
        # anyway, leaving a component unregistered for good).
        # A file that is not staged belongs to a component this
        # prefix does not carry, and is skipped.
        def regsvr(path):
            parts = path[3:].replace('\\', '/').split('/')
            # A 32-bit regsvr32 resolves C:\windows\system32 to
            # the syswow64 copies, so that is the file whose
            # presence adopts the component.
            if [p.lower() for p in parts[:2]] == ['windows', 'system32']:
                parts[1] = 'syswow64'
            # The media's file names are not always in the case
            # the lists use (IEINFO5.OCX), and the host file
            # system is case-sensitive where Wine is not, so
            # resolve each component case-insensitively.
            local = self.path / 'drive_c'
            for part in parts:
                if not local.is_dir():
                    break
                entries = {e.name.lower(): e.name
                           for e in local.iterdir()}
                local = local / entries.get(part.lower(), part)
            if local.is_file():
                self.run(r'C:\windows\syswow64\regsvr32.exe', '/s', path)

        # Windows Media Player 6.4's self-registration, as its
        # component setup performs it: the player control and the
        # ASF/DirectShow runtime and codec filters register
        # themselves. Without msdxm.ocx's registration the player
        # executable's own window class is not available either.
        for name in WMP_REGISTER:
            regsvr(f'C:\\windows\\system32\\{name}')
        # The management console's node manager and snap-ins
        # self-register the same way (see MMC_REGISTER).
        for name in MMC_REGISTER:
            regsvr(f'C:\\windows\\system32\\{name}')
        # Outlook Express's servers (see OE_REGISTER).
        for path in OE_REGISTER:
            regsvr(path)
        # The system information snap-in (see MSINFO_REGISTER).
        for path in MSINFO_REGISTER:
            regsvr(path)
        # Disk Cleanup's handlers (see CLEANMGR_REGISTER).
        for name in CLEANMGR_REGISTER:
            regsvr(f'C:\\windows\\system32\\{name}')
        # The tray's service objects (see TRAY_REGISTER).
        for name in TRAY_REGISTER:
            regsvr(f'C:\\windows\\system32\\{name}')
        # The staged applications' setup registrations, measured
        # from a genuine install (registry exports of the reference
        # system, 2026-11-16). The files alone do not start these
        # programs: msoe.dll loads and then unloads itself when its
        # registration is absent (its "MSOE.DLL not found" message
        # names the wrong cause), the connection wizard's settings
        # library is system32's icfgnt5.dll (whose internal name is
        # ICFGNT.dll -- no file of that name exists on a genuine
        # system either), and the system information launcher
        # finds its console through its Path value.
        oe = r'HKLM\SOFTWARE\Microsoft\Outlook Express'
        self.reg(oe, 'MediaVer', '5,50,4807,1700', view=32)
        self.reg(oe, 'Media', 'NT', view=32)
        self.reg(oe, 'InstallRoot', r'%ProgramFiles%\Outlook Express',
                 'REG_EXPAND_SZ', view=32)
        self.reg(oe, 'HTTP Mail Enabled', 0x00000001, 'REG_DWORD', view=32)
        self.reg(oe + r'\Inetcomm', 'DllPath',
                 r'%SystemRoot%\system32\inetcomm.dll', 'REG_EXPAND_SZ',
                 view=32)
        self.reg(oe + r'\Inetcomm', 'Version', '5,50,4927,1200', view=32)
        reader = oe + r'\Outlook NewsReader'
        self.reg(reader, None, 'Microsoft Outlook', view=32)
        for proto, label in (('news', 'URL : News プロトコル'),
                             ('nntp', 'URL : NNTP プロトコル'),
                             ('snews', 'URL : Snews プロトコル')):
            pkey = reader + '\\Protocols\\' + proto
            self.reg(pkey, None, label, view=32)
            self.reg(pkey, 'EditFlags', '02000000', 'REG_BINARY', view=32)
            self.reg(pkey, 'URL Protocol', '', view=32)
            self.reg(pkey + r'\DefaultIcon', None,
                     r'%ProgramFiles%\Outlook Express\msimn.exe,-3',
                     'REG_EXPAND_SZ', view=32)
            self.reg(pkey + r'\shell\open\command', None,
                     r'"%ProgramFiles%\Outlook Express\msimn.exe"'
                     ' /outnews /newsurl:%1', 'REG_EXPAND_SZ', view=32)
        self.reg(reader + r'\shell\open\command', None,
                 r'"%ProgramFiles%\Outlook Express\msimn.exe" /outnews',
                 'REG_EXPAND_SZ', view=32)
        self.reg(oe + r'\Version Info', 'Previous', '0,00,0000,0', view=32)
        self.reg(oe + r'\Version Info', 'Current', '5,50,4807,1700', view=32)
        # The address book's registration, measured the same way:
        # the account manager finds wab32.dll through the DLLPath
        # value, and the import/export providers through their
        # entries (their DLL is the one in the Outlook Express
        # folder, wabimp.dll).
        wab = r'HKLM\SOFTWARE\Microsoft\WAB'
        self.reg(wab + r'\DLLPath', None,
                 r'C:\Program Files\Common Files\System\wab32.dll', view=32)
        # Interface names are enough to display the import/export choices.
        wab_providers = (
            ('Export', 'CSV', 'CSVExport'), ('Export', 'PAB', 'PABExport'),
            ('Import', 'Athena16', 'Athena16Import'), ('Import', 'CSV', 'CSVImport'),
            ('Import', 'Eudora', 'EudoraImport'), ('Import', 'LDIF', 'LDIFImport'),
            ('Import', 'Netscape', 'NetscapeImport'), ('Import', 'PAB', 'PABImport'),
            ('Import', 'NAB', 'MessengerImport'),
        )
        for kind, name, entry in wab_providers:
            pkey = wab + '\\' + kind + '\\' + name
            self.reg(pkey, None, '', view=32)
            self.reg(pkey, 'DLL', r'C:\Program Files\Outlook Express\wabimp.dll', view=32)
            self.reg(pkey, 'Entry', entry, view=32)
            self.reg(pkey, 'Description', name, view=32)
        wab4 = '{0D45D530-764B-11d0-A1CA-00AA00C16E65}'
        self.reg(wab + r'\WAB4\ExtContext', wab4, '', view=32)
        self.reg(wab + r'\WAB4\ExtDisplay\DistList', wab4, '', view=32)
        self.reg(wab + r'\WAB4\ExtDisplay\MailUser', wab4, '', view=32)
        self.reg(wab + r'\WAB4\ExtDisplay\MailUser', None, '', view=32)
        self.reg(wab + r'\WAB4\ExtDisplay\MailUser',
                 '{233A9694-667E-11d1-9DFB-006097D50408}', '1', view=32)
        icw = r'HKLM\SOFTWARE\Microsoft\Internet Connection Wizard'
        self.reg(icw, 'Version', '5.00', view=32)
        self.reg(icw, 'InstallationDirectory',
                 r'"%ProgramFiles%\Internet Explorer\Connection Wizard"',
                 'REG_EXPAND_SZ', view=32)
        self.reg(icw, 'CanInstallISPKit5', 'yes', view=32)
        self.reg(icw, 'Release Product', 'NT', view=32)
        self.reg(icw, 'Release Product Version', '5.0', view=32)
        self.reg(icw, 'Default Product Code', 'NT5', view=32)
        msinfo = r'HKLM\SOFTWARE\Microsoft\Shared Tools\MSInfo'
        msinfo_dir = (r'C:\Program Files\Common Files\Microsoft Shared'
                      r'\MSInfo')
        self.reg(msinfo, 'Path', msinfo_dir + r'\MSInfo32.exe', view=32)
        self.reg(msinfo + r'\Templates\ieinfo5', None,
                 msinfo_dir + r'\ieinfo5.ocx', view=32)
        toolsets = msinfo + r'\ToolSets\MSInfo'
        self.reg(toolsets, None, 'Windows (&W)', view=32)
        tools = (
            ('cleanmgr', 'ディスク クリーンアップ',
             r'C:\windows\system32\cleanmgr.exe', ''),
            ('drwtsn32', 'ワトソン博士',
             r'C:\windows\system32\drwtsn32.exe', ''),
            ('dxdiag', 'DirectX 診断ツール',
             r'C:\windows\system32\dxdiag.exe', ''),
            ('hdwwiz', 'ハードウェア ウィザード',
             r'C:\windows\system32\rundll32.exe',
             r'shell32,Control_RunDLL C:\windows\system32\hdwwiz.cpl'),
            ('ncpa', 'ネットワーク接続',
             r'C:\windows\system32\rundll32.exe',
             r'shell32,Control_RunDLL C:\windows\system32\ncpa.cpl'),
            ('netmon', 'ネットワーク モニタ',
             r'C:\windows\system32\netmon\netmon.exe', ''),
            ('ntbackup', 'バックアップ',
             r'C:\windows\system32\ntbackup.exe', ''),
            ('scandisk', 'スキャン ディスク',
             r'C:\windows\system32\scandisk.exe', ''),
            ('sigverif', 'ファイルの署名の確認ユーティリティ',
             r'C:\windows\system32\sigverif.exe', ''),
            ('sysmon', 'システム モニタ',
             r'C:\windows\system32\mmc.exe',
             r'C:\windows\system32\sysmon.msc'),
            ('upwizun', '更新ファイルのアンインストール',
             r'C:\windows\upwizun.exe', ''),
            ('wbemperm', 'WBEM アクセス許可エディタ',
             r'C:\windows\system32\wbem\wbemperm.exe', ''),
            ('winrep', 'Windows 障害報告ツール',
             r'C:\windows\winrep.exe', ''),
        )
        for stem, label, command, param in tools:
            tkey = toolsets + '\\' + stem
            self.reg(tkey, None, label, view=32)
            self.reg(tkey, 'command', command, view=32)
            self.reg(tkey, 'param', param, view=32)
        # Disk Cleanup's handlers use the strings from their own registration resources.
        labels = json.loads((Path(assets) / 'media.json').read_text()).get('shell_labels', {})
        # The security zones' names and descriptions as urlmon.dll's
        # registration writes them (Wine's are English): folder windows show
        # the zone in the status bar, Internet Options lists them.
        zones = r'Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones'
        for zone, name in enumerate(('local', 'intranet', 'trusted', 'internet', 'untrusted')):
            for root, view in (('HKCU', None), ('HKLM', 32), ('HKLM', 64)):
                for value, label in (('DisplayName', labels.get('name_' + name)),
                                     ('Description', labels.get('desc_' + name))):
                    if label:
                        self.reg(f'{root}\\{zones}\\{zone}', value, label, view=view)
        vc = (r'HKLM\Software\Microsoft\Windows\CurrentVersion'
              r'\Explorer\VolumeCaches')
        vc_plants = (
            ('Active Setup Temp Folders', (
                (None, '{C0E13E61-0CC6-11d1-BBB6-0060978B2AE6}', 'REG_SZ'),
                ('Display', labels.get('dc_display'), 'REG_SZ'),
                ('Description', labels.get('dc_description'), 'REG_SZ'),
                ('LastAccess', '02000000', 'REG_BINARY'),
                ('Folder', r'C:\windows\msdownld.tmp|?:\msdownld.tmp',
                 'REG_SZ'),
                ('FileList', '*.tmp', 'REG_SZ'),
                ('Priority', '64000000', 'REG_BINARY'),
                ('Flags', '7c000000', 'REG_BINARY'))),
            ('Downloaded Program Files', (
                (None, '{8369AB20-56C9-11D0-94E8-00AA0059CE02}', 'REG_SZ'),
                ('Display', labels.get('str_evc_display'), 'REG_SZ'),
                ('Description', labels.get('str_evc_description'), 'REG_SZ'),
                ('Priority', '64000000', 'REG_BINARY'),
                ('AdvancedButtonText', labels.get('str_evc_viewfiles'), 'REG_SZ'))),
            ('Internet Cache Files', (
                (None, '{9B0EFD60-F7B0-11D0-BAEF-00C04FC308C9}', 'REG_SZ'),
                ('Display', labels.get('desc_cachefiles'), 'REG_SZ'),
                ('Description', labels.get('desc_removecachefiles'), 'REG_SZ'),
                ('AdvancedButtonText', labels.get('desc_advbuttontext'), 'REG_SZ'),
                ('Priority', 0x00000064, 'REG_DWORD'))),
            ('Offline Files', (
                (None, '{effc2928-37b1-11d2-a3c1-00c04fb1782a}', 'REG_SZ'),
                ('Priority', 0x000000ca, 'REG_DWORD'))),
            ('Offline Pages Files', (
                (None, '{8E6E6079-0CB7-11d2-8F10-0000F87ABD16}', 'REG_SZ'),
                ('Display', labels.get('desc_ocachefiles'), 'REG_SZ'),
                ('Description', labels.get('desc_oremovecachefiles'), 'REG_SZ'),
                ('AdvancedButtonText', labels.get('desc_oadvbuttontext'), 'REG_SZ'),
                ('Priority', 0x00000064, 'REG_DWORD'))),
            ('Recycle Bin', (
                (None, '{5ef4af3a-f726-11d0-b8a2-00c04fc309a4}', 'REG_SZ'),)),
            ('Temporary Offline Files', (
                (None, '{750fdf0f-2a26-11d1-a3ea-080036587f03}', 'REG_SZ'),
                ('Priority', 0x000000c9, 'REG_DWORD'))),
        )
        for subkey, values in vc_plants:
            for vname, data, vkind in values:
                if data is not None:
                    self.reg(vc + '\\' + subkey, vname, data, vkind, view=32)
        # The handler classes no staged DLL's self-registration
        # writes, in the reference system's CLSID exports' form
        # (2026-11-17): the Recycle Bin cleaner is shell32's, the
        # Temporary Internet Files and Offline Pages cleaners are
        # shdocvw's (their server key's spelling is the export's).
        # On the reference system these come from setup, not from
        # DllRegisterServer (the prefix's registry has no trace of
        # them after the DLLs' own registration runs).
        cleaner_classes = (
            ('{5ef4af3a-f726-11d0-b8a2-00c04fc309a4}',
             'Recycle Bin Cleaner',
             r'%SystemRoot%\system32\SHELL32.dll,-33',
             'InProcServer32', r'%SystemRoot%\system32\SHELL32.dll'),
            ('{9B0EFD60-F7B0-11D0-BAEF-00C04FC308C9}',
             'Temporary Internet Files Cleaner',
             r'%SystemRoot%\system32\inetcpl.cpl,15',
             'InprocServer32', r'%SystemRoot%\system32\shdocvw.dll'),
            ('{8E6E6079-0CB7-11d2-8F10-0000F87ABD16}',
             'Offline Pages Cleaner',
             r'%SystemRoot%\system32\webcheck.dll,0',
             'InprocServer32', r'%SystemRoot%\system32\shdocvw.dll'),
        )
        for clsid, label, icon, server_key, server in cleaner_classes:
            key = 'HKCR\\CLSID\\' + clsid
            self.reg(key, None, label, view=32)
            self.reg(key + r'\DefaultIcon', None, icon, 'REG_EXPAND_SZ',
                     view=32)
            self.reg(key + '\\' + server_key, None, server,
                     'REG_EXPAND_SZ', view=32)
            self.reg(key + '\\' + server_key, 'ThreadingModel',
                     'Apartment', view=32)
        # The ActiveX cache registration occache.dll's handler
        # opens in its Initialize (the reference system's export,
        # 2026-11-17): a single value naming the Downloaded
        # Program Files folder, which stage_components() creates
        # with its desktop.ini. Without the key the handler's
        # Initialize fails and its entry never lists. The genuine
        # value names C:\WINNT; it is planted with the port's
        # C:\windows, as the other install paths are.
        self.reg(r'HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion'
                 r'\Internet Settings\ActiveX Cache', '0',
                 r'C:\windows\Downloaded Program Files', view=32)
        # The Indexing Service's catalog registration, as the
        # reference system's ContentIndex export has it. The
        # Content Indexer cleanup handler enumerates this tree in
        # its Initialize -- and then asks the service manager for
        # the service itself, which is not staged, so the handler
        # stays unlisted until the service is; the registration is
        # a default install's own state either way. The Scopes
        # paths name the reference system's profile root and are
        # planted verbatim, as data of the catalog registration.
        ci = (r'HKLM\SYSTEM\CurrentControlSet\Control\ContentIndex'
              r'\Catalogs\System')
        self.reg(ci, 'Location', r'C:\System Volume Information')
        self.reg(ci, 'IsIndexingW3Svc', 0, 'REG_DWORD')
        self.reg(ci, 'IsIndexingNNTPSvc', 0, 'REG_DWORD')
        for path, data in (
                (r'C:\Documents and Settings', ',,5'),
                ('C:\\', ',,5'),
                (r'C:\Documents and Settings\Default User'
                 r'\Application Data\*', ',,4'),
                (r'C:\Documents and Settings\Default User'
                 r'\Local Settings\Temporary Internet Files\*', ',,4'),
                (r'C:\Documents and Settings\Default User'
                 r'\Local Settings\*', ',,4')):
            self.reg(ci + r'\Scopes', path, data)
        # The classes of CLASS_SERVERS, in the 32-bit view, as Windows
        # 2000's setup registers them: a bare DLL name and Apartment.
        for clsid, dll in CLASS_SERVERS:
            key = 'HKCR\\CLSID\\' + clsid + '\\InprocServer32'
            self.reg(key, None, dll, view=32)
            self.reg(key, 'ThreadingModel', 'Apartment', view=32)
        for folder, name, clsid in DISPLAY_PAGES:
            self.reg(r'HKLM\Software\Microsoft\Windows\CurrentVersion\Controls Folder' + '\\' + folder
                     + r'\shellex\PropertySheetHandlers' + '\\' + name, None, clsid, view=32)
            self.reg(r'HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved',
                     clsid, name, view=32)
        for clsid, names in NAMESPACE_NAMES:
            self.reg('HKCR\\CLSID\\' + clsid, None, names[self.lang], view=32)
        # The folder-view control the Web view templates host
        # (CDefViewOC), in the full form shell32's registration script
        # writes it (REGINST, [RegShellObjects]): name, expand-string
        # server path, type library and the safe-for-initializing /
        # safe-for-scripting categories. Wine's processing of that
        # script stops short of this class, and without the entry the
        # template's file list object cannot be created.
        key = r'HKCR\CLSID\{1820FED0-473E-11D0-A96C-00C04FD705A2}'
        self.reg(key, None, 'Shell DefView', view=32)
        self.reg(key + r'\InprocServer32', None, r'%SystemRoot%\system32\shell32.dll',
                 'REG_EXPAND_SZ', view=32)
        self.reg(key + r'\InprocServer32', 'ThreadingModel', 'Apartment', view=32)
        self.reg(key + r'\TypeLib', None, '{50A7E9B0-70EF-11D1-B75A-00A0C90564FE}', view=32)
        for category in ('{7DD95801-9882-11CF-9FA9-00AA006C42C4}',
                         '{7DD95802-9882-11CF-9FA9-00AA006C42C4}'):
            self.reg(key + '\\Implemented Categories\\' + category, None, '', view=32)
        self.panel_registrations()
        # The namespace names (NAMESPACE_STRINGS), in the 32-bit view the
        # shell reads. The path names the file the stage placed, so the
        # reference resolves against the genuine shell32.
        for clsid, string_id in NAMESPACE_STRINGS:
            self.reg('HKCR\\CLSID\\' + clsid, 'LocalizedString',
                     f'@C:\\windows\\syswow64\\shell32.dll,{string_id}',
                     'REG_EXPAND_SZ', view=32)
        # The namespace icons (NAMESPACE_ICONS), in the same view.
        for clsid, icon, kind in NAMESPACE_ICONS:
            self.reg('HKCR\\CLSID\\' + clsid + '\\DefaultIcon', None, icon, kind, view=32)
        bin_key = 'HKCR\\CLSID\\{645FF040-5081-101B-9F08-00AA002F954E}\\DefaultIcon'
        self.reg(bin_key, 'Empty', NAMESPACE_ICONS[-1][1], 'REG_EXPAND_SZ', view=32)
        self.reg(bin_key, 'Full', RECYCLE_BIN_FULL_ICON, 'REG_EXPAND_SZ', view=32)
        # The Recycle Bin's place in the desktop's sorted order. The
        # desktop folder takes a namespace item's pidl sort byte from
        # its class's SortOrderIndex, defaulting to 0x80 when the value
        # is absent; a genuine install registers 0x60 for the bin,
        # which sorts it between My Network (0x58) and Internet
        # Explorer (0x68). Wine's registration has no SortOrderIndex
        # for the bin (My Documents' 0x48 it does carry), so without
        # this the bin sorts last on the desktop (both measured with
        # the raw child pidls).
        self.reg(r'HKCR\CLSID\{645FF040-5081-101B-9F08-00AA002F954E}',
                 'SortOrderIndex', 0x00000060, 'REG_DWORD', view=32)
        # The Recycle Bin's global settings, in the form a genuine
        # install's setup leaves them (measured in the reference
        # machine's install-time hive and its live registry):
        # UseGlobalSettings=1, Percent=10, NukeOnDelete=0 on the
        # BitBucket key itself, with the per-drive subkeys valueless.
        # Wine registers none of them, and without the values the
        # shell's file operation treats the bin as not configured and
        # deletes permanently even with FOF_ALLOWUNDO (measured:
        # planting the three values is what makes a delete land in
        # the bin as a Dc file with an 820-byte INFO2).
        bitbucket = (r'HKLM\Software\Microsoft\Windows\CurrentVersion'
                     r'\Explorer\BitBucket')
        self.reg(bitbucket, 'UseGlobalSettings', 0x00000001, 'REG_DWORD', view=32)
        self.reg(bitbucket, 'Percent', 0x0000000a, 'REG_DWORD', view=32)
        self.reg(bitbucket, 'NukeOnDelete', 0x00000000, 'REG_DWORD', view=32)
        # Configure the desktop item's icon using the shell's DefaultIcon
        # registration and a data-only module extracted from the local media.
        ie_key = r'HKCR\CLSID\{871C5380-42A0-1069-A2EA-08002B30309D}'
        self.run('reg', 'delete', ie_key, '/ve', '/f', '/reg:32', check=False)
        icon = self.path / 'drive_c/win2k/res/mshtml-win2k.dll'
        if icon.is_file():
            self.reg(ie_key + r'\DefaultIcon', None, r'C:\win2k\res\mshtml-win2k.dll,0', view=32)
        self.run('reg', 'delete', ie_key + r'\ShellFolder', '/ve', '/f', '/reg:32', check=False)
        self.reg(ie_key + r'\InprocServer32', None, r'%SystemRoot%\system32\shdocvw.dll',
                 'REG_EXPAND_SZ', view=32)
        self.reg(ie_key + r'\InprocServer32', 'ThreadingModel', 'Apartment', view=32)
        self.reg(ie_key + r'\ShellFolder', 'Attributes', 0x00000024, 'REG_DWORD', view=32)
        self.reg(ie_key + r'\ShellFolder', 'HideAsDeletePerUser', '', view=32)
        self.reg(ie_key + r'\ShellFolder', 'HideFolderVerbs', '', view=32)
        if 'theinternet_it' in labels:
            self.reg(ie_key, 'InfoTip', labels['theinternet_it'], view=32)
        if 'menu_openhomepage' in labels:
            self.reg(ie_key + r'\shell\OpenHomePage', None, labels['menu_openhomepage'], view=32)
        self.reg(ie_key + r'\shell\OpenHomePage\Command', None,
                 r'"C:\Program Files\Internet Explorer\iexplore.exe"', 'REG_EXPAND_SZ', view=32)
        # Folders open in Windows 2000's explorer; a new process hands the
        # window to the running shell. The commands are this prefix's own
        # (as prefix/reactos.py writes them for ReactOS's shell): the shell
        # binary is C:\win2k\w2k-explorer.exe here, where an installed
        # Windows 2000's is %SystemRoot%\Explorer.exe.
        self.reg(r'HKCR\Folder\shell\open\command', None, r'C:\win2k\w2k-explorer.exe "%1"')
        self.reg(r'HKCR\Folder\shell\explore\command', None, r'C:\win2k\w2k-explorer.exe /e,"%1"')
        # The verbs' ddeexec, in the form an installed Windows 2000
        # registers it (measured from a reference system's registry).
        # Wine's own Folder registration carries only the open verb's
        # ddeexec application, with no topic and no ifexec, and nothing
        # for explore. The genuine shell executes a Folder-class item
        # (the Control Panel and Printers items of My Computer, and so
        # the Start menu's Settings entries) through that conversation:
        # with the topic missing it answers the execute with its
        # file-not-found dialog naming '(null)' and opens nothing
        # (measured in a fresh prefix: completing the set below opens
        # the folders; deleting only the topic brings the dialog back).
        for verb, message in (('open', '[ViewFolder("%l", %I, %S)]'),
                              ('explore', '[ExploreFolder("%l", %I, %S)]')):
            key = 'HKCR\\Folder\\shell\\' + verb + '\\ddeexec'
            self.reg(key, None, message)
            self.reg(key, 'NoActivateHandler', '')
            self.reg(key + r'\application', None, 'Folders')
            self.reg(key + r'\ifexec', None, '[]')
            self.reg(key + r'\topic', None, 'AppProperties')
        # Wine's ShellExecute runs executables itself; Windows 2000's shell
        # needs their association, or a shortcut to a program opens its first
        # menu item (as prefix/reactos.py found for ReactOS's shell).
        for extension in ('.exe', '.com'):
            self.reg('HKCR\\' + extension, None, 'exefile')
        # Wine puts its Unix root folder in the desktop namespace. The
        # HideDesktopIcons values written at create are an XP-era
        # mechanism Windows 2000's shell does not read (both items it
        # names stay on the desktop), and a real Windows 2000 has no
        # such item at all: take it out of the namespace the shell
        # enumerates. The class itself stays registered.
        self.run('reg', 'delete',
                 r'HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\Desktop\NameSpace'
                 r'\{9D20AAE8-0625-44B0-9CA7-71889C2254D9}', '/f', '/reg:32', check=False)
        # The EUDC (user-defined character) registration a genuine
        # install carries (both measured in the reference machine's
        # live registry): the code ranges under Nls\Codepage and the
        # per-codepage default EUDC font under HKCU\EUDC. Wine plants
        # neither, and without the EUDCCodeRange key eudcedit.exe
        # exits silently at startup -- its open of the key fails and
        # it gives up (measured with +reg/+file traces; the
        # EnableEUDC stub fixme in the same trace is not the cause,
        # the editor starts with the stub once these are planted).
        # The 932 font path names this prefix's own windows
        # directory, where a genuine install's names C:\WINNT.
        eudc_range = (r'HKLM\SYSTEM\CurrentControlSet\Control\Nls'
                      r'\Codepage\EUDCCodeRange')
        self.reg(eudc_range, '932', 'F040-F9FC')
        self.reg(eudc_range, '936', 'AAA1-AFFE,F8A1-FEFE,A140-A7A0')
        self.reg(eudc_range, '949', 'C9A1-C9FE,FEA1-FEFE')
        self.reg(eudc_range, '950', 'FA40-FEFE,8E40-A0FE,8140-8DFE,C6A1-C8FE')
        self.reg(eudc_range, 'Unicode', 'E000-F8FF')
        self.reg(r'HKCU\EUDC\932', 'SystemDefaultEUDCFont',
                 r'C:\windows\fonts\EUDC.TTE')
        for cp in ('936', '949', '950'):
            self.reg('HKCU\\EUDC\\' + cp, 'SystemDefaultEUDCFont', 'EUDC.TTE')
        # Set the applet's default language groups to match the media
        # selected for this prefix.
        lang_groups = (r'HKLM\SYSTEM\CurrentControlSet\Control\Nls'
                       r'\Language Groups')
        for gid in ('1', '2', '3', '4', '5', '6', '7', '8', '9', 'a',
                    'b', 'c', 'd', 'e', 'f', '10', '11'):
            # The applet's checkboxes write this key, so a group
            # the user enabled or disabled stays that way across
            # stages: plant only what is missing (H42).
            if not self.reg_value_present(lang_groups, gid):
                self.reg(lang_groups, gid,
                         '1' if gid == '1' or (gid == '7' and self.lang == 'ja') else '')
        # The defragmenter's own key, as a genuine install's setup
        # writes it (exported from the reference machine). dfrgsnap
        # reads ResourceDllName from here to find DfrgRes.dll and
        # loads its snap-in name and description strings from it;
        # with the key absent the lookup returns NULL and the
        # snap-in's constructor copies from a null pointer, killing
        # mmc.exe while dfrg.msc loads (wcsncpy with a NULL source,
        # measured with winedbg 2026-11-17). The result pane's
        # control (DfrgCtl, in dfrgui.dll) is registered through
        # MMC_REGISTER.
        dfrg = r'HKLM\SOFTWARE\Microsoft\Dfrg'
        self.reg(dfrg, 'FreeSpaceErrorLevel', '15', view=32)
        self.reg(dfrg, 'PathName', r'%systemroot%\system32',
                 'REG_EXPAND_SZ', view=32)
        self.reg(dfrg, 'ResourceDllName',
                 r'%systemroot%\system32\DfrgRes.dll', 'REG_EXPAND_SZ',
                 view=32)
        # The first Preload entry is the user's default input
        # locale, changeable in the Keyboard applet: plant it
        # only when absent, never restore it over a change (H42).
        if not self.reg_value_present(r'HKCU\Keyboard Layout\Preload',
                                      '1'):
            self.reg(r'HKCU\Keyboard Layout\Preload', '1', '00000411' if self.lang == 'ja' else '00000409')
        self.run('reg', 'add', r'HKCU\Keyboard Layout\Substitutes',
                 '/f', check=False)
        self.reg(r'HKCU\Software\Microsoft\Windows'
                 r'\CurrentVersion\Run', 'Internat.exe',
                 'Internat.exe')
        ssodl = (r'HKLM\Software\Microsoft\Windows\CurrentVersion'
                 r'\ShellServiceObjectDelayLoad')
        self.reg(ssodl, 'SysTray',
                 '{35CEC8A3-2BE6-11D2-8773-92E220524153}', view=32)
        self.reg(ssodl, 'WebCheck',
                 '{E6FB5E20-DE35-11CF-9C87-00AA005127ED}', view=32)
        self.network_connections(assets)
        self.input_devices(assets)
        for view in (32, 64):
            self.reg(r'HKLM\Software\win4wine', 'AccountProvider', ACCOUNT_PROVIDER, view=view)
        # Network drives: Wine's mpr.dll loads the providers of this list.
        # The name is the one Windows 2000's own provider has, which the
        # shell shows.
        service = 'HKLM\\System\\CurrentControlSet\\Services\\' + NETWORK_PROVIDER
        self.reg(service + r'\NetworkProvider', 'Name', 'Microsoft Windows Network')
        self.reg(service + r'\NetworkProvider', 'ProviderPath', r'C:\win2k\bin\linuxnp.dll')
        self.reg(r'HKLM\System\CurrentControlSet\Control\NetworkProvider\Order', 'ProviderOrder',
                 NETWORK_PROVIDER)
        # The Sharing tab of folders and drives (ntshrui.dll, native in
        # Explorer only: Wine has a builtin of the name), which shares
        # through Samba (session/smb-share.c).
        if (self.system / 'ntshrui.dll').is_file():
            self.reg(r'HKCU\Software\Wine\DllOverrides', 'ntshrui', 'builtin')
            self.reg(r'HKCU\Software\Wine\AppDefaults\w2k-explorer.exe\DllOverrides', 'ntshrui', 'native')
            approved = r'HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved'
            for clsid in (SHARING_PAGE, SHARING_COPY_HOOK):
                key = 'HKCR\\CLSID\\' + clsid
                self.reg(key, None, 'Shell extensions for sharing', view=32)
                self.reg(key + r'\InprocServer32', None, 'ntshrui.dll', view=32)
                self.reg(key + r'\InprocServer32', 'ThreadingModel', 'Apartment', view=32)
                self.reg(approved, clsid, 'Shell extensions for sharing', view=32)
            for item in ('Directory', 'Drive'):
                for handlers in ('ContextMenuHandlers', 'PropertySheetHandlers'):
                    self.reg(f'HKCR\\{item}\\shellex\\{handlers}\\Sharing', None, SHARING_PAGE, view=32)
            self.reg(r'HKCR\Directory\shellex\CopyHookHandlers\Sharing', None, SHARING_COPY_HOOK, view=32)
            # The shell asks it whether a folder is shared.
            self.reg(r'HKCR\Network\SharingHandler', None, 'ntshrui.dll', view=32)
            for view in (32, 64):
                self.reg(r'HKLM\Software\win4wine', 'ShareProvider', r'C:\win2k\bin\linuxshare.dll', view=view)
        self.profile_layout()
        self.windows_skeleton()
        self.font_keys()

    def panel_registrations(self):
        """The control panel's namespace items, in the form a genuine
        Windows 2000's registry holds (measured on a reference install
        of the same medium; paths name this prefix's system root,
        C:\\windows, where the reference names C:\\WINNT). A genuine
        panel has 23 items: the applets, Printers, the Folder Options
        item the shell adds itself, and the five namespace items
        registered here. None of the five is an applet, and none of
        their classes is covered by the DLLs' own registration under
        Wine: the folder shortcut classes are shell32 registration
        script entries Wine's processing delivers only in part, and
        the rest are setup's own registrations."""
        def pick(by_lang):
            return by_lang.get(self.lang, by_lang.get('*', by_lang.get('en')))

        for clsid, by_lang, tips in PANEL_CLASS_NAMES:
            self.reg('HKCR\\CLSID\\' + clsid, None, pick(by_lang), view=32)
            tip = tips.get(self.lang)
            if tip:
                self.reg('HKCR\\CLSID\\' + clsid, 'InfoTip', tip, view=32)
        # The folder shortcut class the Fonts and Administrative Tools
        # items are instances of; its server is shell32 itself.
        key = r'HKCR\CLSID\{0AFACED1-E828-11D1-9187-B532F1E9575D}'
        self.reg(key + r'\InprocServer32', None, r'%SystemRoot%\system32\SHELL32.dll',
                 'REG_EXPAND_SZ', view=32)
        self.reg(key + r'\InprocServer32', 'ThreadingModel', 'Apartment', view=32)
        for sub in (r'shellex\IconHandler',
                    r'shellex\{000214EE-0000-0000-C000-000000000046}',
                    r'shellex\{000214F9-0000-0000-C000-000000000046}',
                    r'shellex\{00021500-0000-0000-C000-000000000046}'):
            self.reg(key + '\\' + sub, None, '{0AFACED1-E828-11D1-9187-B532F1E9575D}', view=32)
        self.reg(key + r'\ShellFolder', 'Attributes', 0x60410137, 'REG_DWORD', view=32)
        self.reg(key + r'\ShellFolder', 'CallForAttributes', 0xf0000000, 'REG_DWORD', view=32)
        # Scheduled Tasks: mstask.dll's folder class.
        key = r'HKCR\CLSID\{D6277990-4C6A-11CF-8D87-00AA0060F5BF}'
        self.reg(key + r'\DefaultIcon', None, r'C:\windows\system32\mstask.dll,-100', view=32)
        self.reg(key + r'\InprocServer32', None, r'C:\windows\system32\mstask.dll', view=32)
        self.reg(key + r'\InprocServer32', 'ThreadingModel', 'Both', view=32)
        self.reg(key + r'\shellex\ExtShellFolderViews\{5984FFE0-28D4-11CF-AE66-08002B2E1262}',
                 'PersistMoniker', 'file://%webdir%\\schedule.htt', view=32)
        self.reg(key + r'\ShellFolder', 'Attributes', '00000021', 'REG_BINARY', view=32)
        # The Fonts folder itself; the panel's Fonts item below is a
        # shortcut instance that targets it.
        key = r'HKCR\CLSID\{BD84B380-8CA2-1069-AB1D-08000948F534}'
        self.reg(key + r'\DefaultIcon', None, r'%SystemRoot%\System32\fontext.dll,-101',
                 'REG_EXPAND_SZ', view=32)
        self.reg(key + r'\Hierarchical', None, '0', view=32)
        self.reg(key + r'\InprocServer32', None, 'fontext.dll', view=32)
        self.reg(key + r'\InprocServer32', 'ThreadingModel', 'Apartment', view=32)
        # The two folder-shortcut items; their icons are main.cpl's,
        # as the genuine registration has them.
        for clsid, icon, folder, target in (
                ('{D20EA4E1-3957-11d2-A40B-0C5020524152}', 9, '0x0024', 'Fonts'),
                ('{D20EA4E1-3957-11d2-A40B-0C5020524153}', 10, '0x002f', None)):
            key = 'HKCR\\CLSID\\' + clsid
            self.reg(key + r'\DefaultIcon', None, f'%SystemRoot%\\system32\\main.cpl,{icon}',
                     'REG_EXPAND_SZ', view=32)
            self.reg(key + r'\InprocServer32', None, r'%SystemRoot%\system32\shdocvw.dll',
                     'REG_EXPAND_SZ', view=32)
            self.reg(key + r'\InprocServer32', 'ThreadingModel', 'Apartment', view=32)
            self.reg(key + r'\Instance', 'CLSID', '{0AFACED1-E828-11D1-9187-B532F1E9575D}', view=32)
            bag = key + r'\Instance\InitPropertyBag'
            self.reg(bag, 'TargetSpecialFolder', folder, view=32)
            if target:
                self.reg(bag, 'Target', target, view=32)
            self.reg(key + r'\ShellFolder', 'Attributes',
                     0x60000000 if target else 0x60000100, 'REG_DWORD', view=32)
            self.reg(key + r'\ShellFolder', 'WantsFORPARSING', '', view=32)
        # Users and Passwords is not a folder: its Open verb runs
        # netplwiz.dll's UsersRunDll through rundll32.
        key = r'HKCR\CLSID\{7A9D77BD-5403-11d2-8785-2E0420524153}'
        self.reg(key + r'\DefaultIcon', None, r'%SystemRoot%\system32\netplwiz.dll,-102',
                 'REG_EXPAND_SZ', view=32)
        self.reg(key + r'\Shell\Open\Command', None,
                 r'C:\win2k\win2k-rundll32.exe %SystemRoot%\system32\netplwiz.dll,UsersRunDll',
                 'REG_EXPAND_SZ', view=32)
        self.reg(key + r'\ShellFolder', 'Attributes', 0, 'REG_DWORD', view=32)
        # The panel folder's own registration: the namespace items it
        # shows, and appwiz.cpl as the one in-process applet.
        base = r'HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\ControlPanel'
        self.reg(base + r'\InProcCPLs', 'appwiz.cpl', '', view=32)
        self.reg(base + r'\NameSpace\Printers', None,
                 '{2227A280-3AEA-1069-A2DE-08002B30309D}', view=32)
        for clsid, by_lang in PANEL_NAMESPACE:
            self.reg(base + '\\NameSpace\\' + clsid, None, pick(by_lang), view=32)
        # Two of the staged applets a genuine panel never shows: the
        # ODBC administrator lives under Administrative Tools there,
        # and the network applet's place is taken by the connections
        # folder above. A genuine profile says so in the per-user
        # "don't load" list its default profile is seeded with (the
        # reference install's carries exactly these two values).
        key = r"HKCU\Control Panel\don't load"
        # The list is the user's (an applet can be un-hidden):
        # seed the two genuine values only where absent (H42).
        for applet in ('ncpa.cpl', 'odbccp32.cpl'):
            if not self.reg_value_present(key, applet):
                self.reg(key, applet, 'No')

    def input_devices(self, assets):
        """The Hardware tab's mice and keyboards (Wine 0318), as in XP."""
        setup = Path(assets) / 'setup'
        for name in INPUT_INFS:
            if (setup / name).is_file():
                self.place(setup / name, self.path / 'drive_c/windows/inf/win4wine' / name)
        # The device classes' icons (their Icon, -id) are Windows 2000's
        # setupapi.dll's, which the stage puts beside the shell.
        self.reg(r'HKLM\Software\Wine\Setupapi', 'ClassIcons', r'C:\win2k\res\setupapi-win2k.dll')

    def network_connections(self, assets):
        """Windows 2000's Network and Dial-up Connections folder: the
        genuine netshell.dll's and netcfgx.dll's own registrations (the
        folder, its control panel item and the notification area's
        Network.ConnectionTray, which shows the connections' Status
        windows; the components' notify objects, TCP/IP's properties
        among them), Wine's netman.dll classes, and the default
        components from Windows 2000's INFs (prefix/xp_network.py)."""
        env = dict(self.env, WINEDLLOVERRIDES='netshell,netcfgx=n')
        for name in ('netshell', 'netcfgx'):
            self.run(r'C:\windows\syswow64\regsvr32.exe', '/s', rf'C:\windows\syswow64\{name}.dll',
                     env=env, check=False)
        for clsid in NETMAN_CLASSES:
            for view in (32, 64):
                key = 'HKCR\\CLSID\\' + clsid + '\\InprocServer32'
                self.reg(key, None, 'netman.dll', view=view)
                self.reg(key, 'ThreadingModel', 'Both', view=view)
                self.reg(key, 'LocalServerInProcess', '', view=view)
        # Windows 2000's own policies (its system.adm): connection
        # sharing has nothing under it here, nor have the dial-up, VPN
        # and direct connections the New Connection Wizard makes
        # (Wine's rasapi32), so the Sharing tab
        # (NC_ShowSharedAccessUi, machine) and the wizard
        # (NC_NewConnectionWizard, user) are left out.
        policies = r'Software\Policies\Microsoft\Windows\Network Connections'
        self.reg('HKLM\\' + policies, 'NC_ShowSharedAccessUi', 0, 'REG_DWORD')
        self.reg('HKCU\\' + policies, 'NC_NewConnectionWizard', 0, 'REG_DWORD')
        setup = Path(assets) / 'setup'
        if not all((setup / name).is_file() for name in NETWORK_INFS):
            return
        text = xp_network.registry(setup, xp_network.WIN2K_COMPONENTS)
        if not text:
            return
        # (System\CurrentControlSet is the same in both registry views.)
        with tempfile.TemporaryDirectory() as temp:
            reg = Path(temp) / 'network.reg'
            reg.write_text(text, encoding='utf-16')
            self.run(r'C:\windows\syswow64\regedit.exe', '/S', 'Z:' + str(reg).replace('/', '\\'))

    def profile_layout(self):
        """Lay the profiles out the way a Windows 2000 install does.

        Wine's prefix creation gives the user a Vista-era profile:
        C:\\users\\<name> with AppData\\Roaming and AppData\\Local,
        C:\\users\\Public and C:\\ProgramData for the common folders.
        A genuine install keeps every profile under Documents and
        Settings, with Application Data and Local Settings inside
        each profile and the common folders under All Users. This
        pass plants the shell folder values measured on the
        reference install (so the shell and the applications resolve
        the genuine paths), creates the genuine skeleton -- the
        folder set of the reference's Default User, which a new
        profile starts as a copy of, with its desktop.ini files and
        DOS attributes -- and removes the Vista trees.

        The Programs folder's name is part of this: a Japanese
        install's is プログラム, and unless the Programs values name
        it, the shell does not know the folder in the Start Menu
        roots is the Programs folder -- it lists the folder as a
        cascading item of its own in the Start menu's top section.

        Two of the variant's own choices stay untouched: Personal
        (create() points it at the user's home) and My Pictures,
        which follows it. The skeleton still carries the profile's
        own My Documents folder, as a genuine profile does.
        """
        user = pwd.getpwuid(os.getuid()).pw_name
        names = PROFILE_FOLDER_NAMES.get(self.lang, {})

        def folder(english):
            return names.get(english, english)

        drive = self.path / 'drive_c'
        profiles = drive / 'Documents and Settings'
        user_root = profiles / user
        all_users = profiles / 'All Users'
        default_user = profiles / 'Default User'
        desktop = folder('Desktop')
        start_menu = folder('Start Menu')
        programs = folder('Programs')
        prog_root = f'{start_menu}\\{programs}'
        hidden, system = 0x02, 0x04

        def plant_ini(path, body):
            path.parent.mkdir(parents=True, exist_ok=True)
            install_default_ini(path, body)
            if path.is_file() and not path.is_symlink():
                set_dos_attrib(path, hidden | system)

        def make_skeleton(root, own):
            # (relative path, DOS attributes) pairs, parents first.
            entries = [
                ('Application Data', hidden),
                ('Application Data/Microsoft', 0),
                ('Application Data/Microsoft/IME', 0),
                ('Application Data/Microsoft/Internet Explorer', 0),
                ('Cookies', system),
                ('Favorites', 0),
                ('Local Settings', hidden),
                ('Local Settings/Application Data', hidden),
                ('Local Settings/History', system),
                ('Local Settings/Temp', 0),
                ('Local Settings/Temporary Internet Files', system),
                ('Local Settings/Temporary Internet Files/Content.IE5', 0),
                ('My Documents', 0),
                ('My Documents/My Pictures', 0),
                ('NetHood', hidden),
                ('PrintHood', hidden),
                ('Recent', hidden),
                ('SendTo', hidden),
                ('Templates', hidden),
                (start_menu, 0),
                (f'{start_menu}/{programs}', 0),
                (f'{start_menu}/{programs}/{folder("Accessories")}', 0),
                (f'{start_menu}/{programs}/{folder("Accessories")}/{folder("Entertainment")}', 0),
                (f'{start_menu}/{programs}/{folder("Accessories")}/{folder("System Tools")}', 0),
                (f'{start_menu}/{programs}/{folder("Accessories")}/{folder("Accessibility")}', 0),
                (f'{start_menu}/{programs}/{folder("Startup")}', 0),
                (desktop, 0),
            ]
            if self.lang == 'ja':
                entries += [('Application Data/Microsoft/IME/IMEJP', 0),
                            (f'Favorites/{folder("Media")}', 0)]
            for relative, attrib in entries:
                target = root / relative
                target.mkdir(parents=True, exist_ok=True)
                if attrib:
                    set_dos_attrib(target, attrib)
            plant_ini(root / 'My Documents/My Pictures/desktop.ini',
                      pictures_ini())
            plant_ini(root / 'Local Settings/History/desktop.ini',
                      PROFILE_INI_HISTORY)
            plant_ini(root / 'Local Settings/Temporary Internet Files/desktop.ini',
                      PROFILE_INI_TIF)
            if own:
                # What a profile gains at first logon, beyond the
                # Default User template it starts as.
                for relative in ('Application Data/Microsoft/Internet Explorer/Quick Launch',
                                 'Local Settings/Application Data/Microsoft',
                                 'Local Settings/Application Data/Microsoft/Windows'):
                    (root / relative).mkdir(parents=True, exist_ok=True)
                plant_ini(root / 'Favorites/desktop.ini', PROFILE_INI_FAVORITES)
                plant_ini(root / 'Recent/desktop.ini', PROFILE_INI_RECENT)

        make_skeleton(default_user, own=False)
        make_skeleton(user_root, own=True)
        # The All Users skeleton (its Start Menu carries the full
        # group set, including the folders only the common profile
        # has: Games, Communications, Administrative Tools).
        common_entries = [
            ('Application Data', hidden),
            ('Application Data/Microsoft', 0),
            ('Documents', 0),
            ('Documents/DrWatson', 0),
            ('Documents/My Faxes', hidden | system),
            ('Documents/My Faxes/Common Coverpages', 0),
            ('Documents/My Faxes/Received Faxes', 0),
            ('Documents/My Faxes/Sent Faxes', 0),
            ('Favorites', 0),
            ('Templates', hidden),
            (start_menu, 0),
            (f'{start_menu}/{programs}', 0),
            (f'{start_menu}/{programs}/{folder("Accessories")}', 0),
            (f'{start_menu}/{programs}/{folder("Accessories")}/{folder("Entertainment")}', 0),
            (f'{start_menu}/{programs}/{folder("Accessories")}/{folder("Games")}', 0),
            (f'{start_menu}/{programs}/{folder("Accessories")}/{folder("System Tools")}', 0),
            (f'{start_menu}/{programs}/{folder("Accessories")}/{folder("Accessibility")}', 0),
            (f'{start_menu}/{programs}/{folder("Accessories")}/{folder("Communications")}', 0),
            (f'{start_menu}/{programs}/{folder("Startup")}', 0),
            (f'{start_menu}/{programs}/{folder("Administrative Tools")}', 0),
            (desktop, 0),
        ]
        for relative, attrib in common_entries:
            target = all_users / relative
            target.mkdir(parents=True, exist_ok=True)
            if attrib:
                set_dos_attrib(target, attrib)

        # The Vista trees Wine's prefix creation made. Their
        # content that matters to the product (Start Menu
        # shortcuts, the Quick Launch items, the desktop items)
        # is re-planted under the genuine roots by shortcuts()
        # and quick_launch() from the assets -- but on a stage
        # re-run the trees can hold more than that: anything an
        # application or the user stored under the Vista paths
        # (settings, mail, files) exists nowhere else, and
        # removing the trees wholesale would destroy it. Fold
        # each tree into its genuine counterpart instead: a file
        # only the Vista tree holds moves across, a file both
        # trees hold with the same content stays as the genuine
        # copy (the live one), and directories go once they are
        # empty. A file both trees hold with DIFFERENT content
        # is not the product's to choose between: the genuine
        # copy stays live and the Vista copy is preserved beside
        # it under a .pre-win2k name, never deleted (H57).
        def move_aside(entry, dest):
            aside = dest / (entry.name + '.pre-win2k')
            number = 2
            while aside.exists() or aside.is_symlink():
                aside = dest / f'{entry.name}.pre-win2k-{number}'
                number += 1
            aside.parent.mkdir(parents=True, exist_ok=True)
            entry.rename(aside)

        def same_file(a, b):
            try:
                return filecmp.cmp(a, b, shallow=False)
            except OSError:
                return False

        def retire(source, dest):
            if not source.is_dir():
                return
            for entry in source.iterdir():
                target = dest / entry.name
                if entry.is_dir() and not entry.is_symlink():
                    if target.is_symlink() or (target.exists()
                                               and not target.is_dir()):
                        # The genuine side holds a link or a file
                        # under the directory's name: fold nothing
                        # into it, preserve the whole directory
                        # beside it.
                        move_aside(entry, dest)
                    else:
                        retire(entry, target)
                elif not target.exists() and not target.is_symlink():
                    target.parent.mkdir(parents=True, exist_ok=True)
                    entry.rename(target)
                elif (entry.is_file() and not entry.is_symlink()
                        and target.is_file() and not target.is_symlink()
                        and same_file(entry, target)):
                    entry.unlink()
                else:
                    move_aside(entry, dest)
            if not any(source.iterdir()):
                source.rmdir()

        users_tree = drive / 'users'
        if users_tree.is_dir():
            for child in list(users_tree.iterdir()):
                dest = (all_users if child.name == 'Public'
                        else profiles / child.name)
                retire(child, dest)
            if not any(users_tree.iterdir()):
                users_tree.rmdir()
        retire(drive / 'ProgramData',
               all_users / 'Application Data')

        explorer = r'\Software\Microsoft\Windows\CurrentVersion\Explorer'
        profile_list = (r'HKLM\Software\Microsoft\Windows NT'
                        r'\CurrentVersion\ProfileList')
        # Both views: the 32-bit shell reads the machine keys through
        # the redirected ones, whose Wine defaults otherwise survive.
        for view in (32, 64):
            self.reg(profile_list, 'ProfilesDirectory',
                     r'%SystemDrive%\Documents and Settings',
                     'REG_EXPAND_SZ', view=view)
            self.reg(profile_list, 'AllUsersProfile', 'All Users',
                     view=view)
            self.reg(profile_list, 'DefaultUserProfile', 'Default User',
                     view=view)
            for stale in ('Public', 'ProgramData'):
                self.run('reg', 'delete', profile_list, '/v', stale,
                         '/f', f'/reg:{view}', check=False)
        # The user's shell folders, in the reference's own form:
        # User Shell Folders holds %USERPROFILE%-relative
        # REG_EXPAND_SZ values, Shell Folders the expanded absolutes
        # (the shell keeps the latter in sync from the former).
        user_values = [
            ('AppData', r'Application Data'),
            ('Desktop', desktop),
            ('Favorites', 'Favorites'),
            ('NetHood', 'NetHood'),
            ('PrintHood', 'PrintHood'),
            ('Programs', prog_root),
            ('Recent', 'Recent'),
            ('SendTo', 'SendTo'),
            ('Start Menu', start_menu),
            ('Startup', f'{prog_root}\\{folder("Startup")}'),
            ('Templates', 'Templates'),
            ('Local Settings', 'Local Settings'),
            ('Local AppData', r'Local Settings\Application Data'),
            ('Cache', r'Local Settings\Temporary Internet Files'),
            ('Cookies', 'Cookies'),
            ('History', r'Local Settings\History'),
        ]
        user_base = f'C:\\Documents and Settings\\{user}'
        for view in (32, 64):
            for name, relative in user_values:
                self.reg('HKCU' + explorer + r'\User Shell Folders', name,
                         '%USERPROFILE%\\' + relative, 'REG_EXPAND_SZ',
                         view=view)
                self.reg('HKCU' + explorer + r'\Shell Folders', name,
                         user_base + '\\' + relative, view=view)
            self.reg('HKCU' + explorer + r'\Shell Folders',
                     'Administrative Tools',
                     f'{user_base}\\{prog_root}\\{folder("Administrative Tools")}',
                     view=view)
            self.reg('HKCU' + explorer + r'\Shell Folders', 'Fonts',
                     r'C:\windows\Fonts', view=view)
        # The common folders likewise, under All Users.
        common_values = [
            ('Common Desktop', desktop),
            ('Common Start Menu', start_menu),
            ('Common Programs', prog_root),
            ('Common Startup', f'{prog_root}\\{folder("Startup")}'),
            ('Common AppData', 'Application Data'),
            ('Common Templates', 'Templates'),
            ('Common Favorites', 'Favorites'),
            ('Common Documents', 'Documents'),
        ]
        common_base = r'C:\Documents and Settings\All Users'
        for view in (32, 64):
            for name, relative in common_values:
                self.reg('HKLM' + explorer + r'\User Shell Folders', name,
                         '%ALLUSERSPROFILE%\\' + relative, 'REG_EXPAND_SZ',
                         view=view)
                self.reg('HKLM' + explorer + r'\Shell Folders', name,
                         common_base + '\\' + relative, view=view)
            self.reg('HKLM' + explorer + r'\Shell Folders',
                     'Common Administrative Tools',
                     f'{common_base}\\{prog_root}\\{folder("Administrative Tools")}',
                     view=view)
        # The user's TEMP/TMP, in the genuine form: Wine's prefix
        # creation plants absolute AppData paths in HKCU\Environment,
        # which the relocation deletes -- and installers then fail
        # far away from the cause (a transacted storage cannot make
        # its temporary file.
        for name in ('TEMP', 'TMP'):
            self.reg(r'HKCU\Environment', name,
                     r'%USERPROFILE%\Local Settings\Temp',
                     'REG_EXPAND_SZ')
        # The session environment, in its persisted form. wineboot
        # rewrites the Volatile Environment key at every boot from
        # the shell folders it resolves; a boot that ran before this
        # layout existed (or without the shell's semantics) leaves
        # Vista values there -- a LOCALAPPDATA variable, a HOMEPATH
        # below the drive, an ALLUSERSPROFILE naming the deleted
        # tree -- and the key is file-persisted, so later sessions
        # keep reading them. Write the values the boot itself
        # computes once this layout is in place, so the persisted
        # state is already the genuine one.
        volatile = r'HKCU\Volatile Environment'
        user_profile = 'C:\\Documents and Settings\\' + user
        self.reg(volatile, 'USERPROFILE', user_profile)
        self.reg(volatile, 'APPDATA',
                 user_profile + '\\Application Data')
        self.reg(volatile, 'ALLUSERSPROFILE',
                 r'C:\Documents and Settings\All Users')
        self.reg(volatile, 'HOMEDRIVE', 'C:')
        self.reg(volatile, 'HOMEPATH', '\\')
        self.run('reg', 'delete', volatile, '/v', 'LOCALAPPDATA',
                 '/f', check=False)
        # Wine's Vista-era values in these keys name folders a
        # genuine install does not have; remove them.
        vista_user = ('My Music', 'My Videos',
                      '{374DE290-123F-4565-9164-39C4925E467B}',
                      '{4C5C32FF-BB9D-43B0-B5B4-2D72E54EAAA4}',
                      '{56784854-C6CB-462B-8169-88E350ACB882}',
                      '{7D1D3A04-DEBB-4115-95CF-2F29DA2920DA}',
                      '{A520A1A4-1780-4FF6-BD18-167343C5AF16}',
                      '{BFB9D5E0-C6A9-404C-B2B2-AE6DB6AF4968}')
        vista_common = ('CommonMusic', 'CommonPictures', 'CommonVideo')
        # The Administrative Tools values live only in Shell Folders
        # on a genuine install. Wine plants them in User Shell
        # Folders too, with Vista paths -- and a User Shell Folders
        # hit wins over Shell Folders and is written back over it,
        # so the planted genuine absolutes would be replaced by the
        # expansion of Wine's paths. Delete the User Shell Folders
        # copies (only those; Shell Folders keeps the genuine ones).
        usf_only = (('HKCU', ('Administrative Tools',)),
                    ('HKLM', ('Common Administrative Tools',)))
        for view in (32, 64):
            for suffix in (r'\User Shell Folders', r'\Shell Folders'):
                for name in vista_user:
                    self.run('reg', 'delete', 'HKCU' + explorer + suffix,
                             '/v', name, '/f', check=False,
                             *((f'/reg:{view}',) if view else ()))
                for name in vista_common:
                    self.run('reg', 'delete', 'HKLM' + explorer + suffix,
                             '/v', name, '/f', check=False,
                             *((f'/reg:{view}',) if view else ()) )
            for hive, names in usf_only:
                for name in names:
                    self.run('reg', 'delete',
                             hive + explorer + r'\User Shell Folders',
                             '/v', name, '/f', f'/reg:{view}',
                             check=False)

    def shortcuts(self, assets):
        """The setup shortcuts outside the Programs folder (SHORTCUT_DEFS).

        A shortcut is planted when the product first seeds it and
        when a later product version adds a new one. What has been
        seeded is recorded in the prefix (.w2k-seeded-shortcuts),
        so a shortcut the user deleted is not planted again: on a
        stage pass a missing file whose name is recorded stays
        missing (H58). A prefix seeded before the record existed
        gains it on its next pass, treating files then missing as
        new -- a one-time effect of the upgrade."""
        user = pwd.getpwuid(os.getuid()).pw_name
        descriptions = json.loads((Path(assets) / 'media.json').read_text()).get('shortcut_descriptions', {})
        names = PROFILE_FOLDER_NAMES.get(self.lang, {})
        profiles = self.path / 'drive_c/Documents and Settings'
        common_menu = profiles / 'All Users' / names.get('Start Menu', 'Start Menu')
        folders = {True: common_menu,
                   False: profiles / user / names.get('Desktop', 'Desktop'),
                   'ql': profiles / user / 'Application Data/Microsoft/Internet Explorer/Quick Launch',
                   'smc': common_menu,
                   'smu': profiles / user / names.get('Start Menu', 'Start Menu')}
        jobs = []
        for spec in SHORTCUT_DEFS:
            entry = spec['names'].get(self.lang)
            if not entry:
                continue
            filename, description_key = entry
            dest = folders[spec['common']]
            sub = spec.get('sub', {}).get(self.lang)
            if sub:
                dest = dest.joinpath(*sub.split('\\'))
            jobs.append((dest / filename,
                         shortcut_bytes(spec, descriptions.get(description_key)), spec.get('replaces')))
        scf_name = SHOW_DESKTOP_NAMES.get(self.lang)
        if scf_name:
            jobs.append((folders['ql'] / scf_name, SHOW_DESKTOP_SCF, None))
        record = self.path / '.w2k-seeded-shortcuts'
        seeded = set()
        if record.is_file():
            try:
                seeded = set(record.read_text().splitlines())
            except (OSError, UnicodeDecodeError):
                # A record that exists but cannot be read is not the
                # same as no record: treating it as empty would plant
                # again the shortcuts the user deleted. Skip this pass and keep the record as it is.
                print('WARNING: the seeded-shortcuts record cannot be '
                      'read; shortcuts are left as they are')
                return
        drive = self.path / 'drive_c'
        for dest, content, replaces in jobs:
            key = str(dest.relative_to(drive))
            if dest.is_file():
                # A link an earlier version planted with a target since
                # changed is planted again; any other is the user's.
                if replaces and any(replaces.encode(codec) in dest.read_bytes()
                                    for codec in ('utf-16-le', 'ascii')):
                    dest.write_bytes(content)
                seeded.add(key)
                continue
            if key in seeded:
                continue
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(content)
            seeded.add(key)
        temp = record.with_suffix('.tmp')
        temp.write_text(''.join(f'{key}\n' for key in sorted(seeded)))
        temp.replace(record)

    def desktop_patterns(self, assets):
        record = self.path / '.w2k-desktop-defaults'
        installed = set(record.read_text().split()) if record.is_file() else set()
        updated = set(installed)
        defaults = Path(assets) / 'desktop/patterns.json'
        if 'patterns' not in installed and defaults.is_file():
            key = r'HKCU\Control Panel\Patterns'
            for name, value in json.loads(defaults.read_text(encoding='utf-8')).items():
                if not self.reg_value_present(key, name):
                    self.reg(key, name, value)
            updated.add('patterns')
        if 'wallpaper' not in installed and (Path(assets) / 'desktop/wallpaper').is_dir():
            key = r'HKLM\Software\Microsoft\Windows\CurrentVersion'
            if not self.reg_value_present(key, 'WallPaperDir', view=32):
                self.reg(key, 'WallPaperDir', r'%SystemRoot%\Web\Wallpaper',
                         'REG_EXPAND_SZ', view=32)
            updated.add('wallpaper')
        if updated != installed:
            temp = record.with_suffix('.tmp')
            temp.write_text(''.join(name + '\n' for name in sorted(updated)))
            temp.replace(record)

    def appearance(self):
        """Windows 2000's classic look, as a new Windows 2000 user gets it.

        Only a new prefix gets it; the user may change these settings later."""
        for name, (r, g, b) in COLORS:
            self.reg(r'HKCU\Control Panel\Colors', name, f'{r} {g} {b}')
        self.window_metrics()
        self.visual_effects()
        desktop = r'HKCU\Control Panel\Desktop'
        self.reg(desktop, 'Wallpaper', '')
        self.reg(desktop, 'FontSmoothing', '0')
        explorer = r'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer'
        # No StartMenuLogoff value: a genuine install does not have one,
        # and without it the Start menu shows no logoff item.
        self.reg(explorer + r'\Advanced', 'HideFileExt', 0, 'REG_DWORD')
        self.reg(explorer, 'Logon User Name', pwd.getpwuid(os.getuid()).pw_name)
        for clsid in HIDDEN_DESKTOP_ITEMS:
            self.reg(explorer + r'\HideDesktopIcons\ClassicStartMenu', clsid, 1, 'REG_DWORD')


def set_dos_attrib(path, attrib):
    """Set a path's DOS attributes the way Wine stores them: the
    user.DOSATTRIB extended attribute, from which Wine reads the
    hidden and system bits. Best effort: a filesystem without
    extended attributes simply leaves the path unmarked."""
    try:
        os.setxattr(path, 'user.DOSATTRIB', f'0x{attrib:08x}'.encode())
    except OSError:
        pass


def quick_launch(dest):
    """The Quick Launch folder, as Windows 2000's user profiles have it.

    Without it the taskbar's Toolbars menu cannot create the Quick Launch
    toolbar ("Cannot create toolbar")."""
    user = pwd.getpwuid(os.getuid()).pw_name
    folder = dest / f'drive_c/Documents and Settings/{user}/Application Data/Microsoft/Internet Explorer/Quick Launch'
    if not folder.exists() and not folder.is_symlink():
        folder.mkdir(parents=True)


def required_media_paths(assets):
    """Read the sound and desktop assets from the extract's manifest.

    The extractor records every file it produced in manifest.json, a
    list of {"name", "source", "sha256"} objects whose name is the
    asset-relative path; media.json carries only the language and
    the extract version. The media group is flat, just as
    stage_components() places it. Do not derive membership from
    directory contents: that would hide partial loss. An inventory
    without a nonempty, usable media subset is not evidence of a
    complete extract.
    """
    assets = Path(assets)
    inventory = assets / 'manifest.json'
    try:
        document = json.loads(inventory.read_text(encoding='utf-8'))
        if not isinstance(document, list):
            raise ValueError('expected a list of objects with asset-relative names')
        media, desktop = [], []
        for entry in document:
            if not isinstance(entry, dict) \
                    or not isinstance(entry.get('name'), str):
                raise ValueError(f'expected an object with a name: {entry!r}')
            name = entry['name']
            # Check the inventory's path syntax before selecting its media
            # entries, so malformed paths cannot silently hide a media member.
            if (not name or '\\' in name
                    or ':' in name or '\x00' in name
                    or any(part in ('', '.', '..') for part in name.split('/'))):
                raise ValueError(f'invalid asset-relative inventory path: {name!r}')
            parts = name.split('/')
            if parts[0].casefold() == 'media':
                if parts[0] != 'media' or len(parts) != 2:
                    raise ValueError(f'expected media/<filename>: {name!r}')
                media.append(assets / name)
            elif parts[0] == 'desktop':
                if parts[1:] != ['patterns.json'] and (
                        len(parts) != 3 or parts[1] not in ('bitmaps', 'wallpaper')):
                    raise ValueError(f'invalid desktop asset path: {name!r}')
                desktop.append(assets / name)
        if not media:
            raise ValueError('manifest contains no media/<filename> entries')
        return list(dict.fromkeys(media + desktop))
    except (OSError, UnicodeError, ValueError, RecursionError) as error:
        raise SystemExit(
            f'Required media inventory cannot be read or is invalid: {inventory}\n'
            f'  {error}\nThe extract and prefix cannot be declared complete.') from error


def required_asset_paths(assets, dest=None):
    """Every asset the product names as its own (H59): the shell and
    applet modules, the component lists the stage places, the fonts,
    the Program Files set and the media set. Optional content is
    never named in these lists, so its absence stays a plain skip
    in the heal loops; a named file's absence means the extract is
    incomplete. With dest, enumerate the corresponding installed
    locations instead; extract metadata has no installed counterpart."""
    assets = Path(assets)
    paths = [assets / 'media.json', assets / 'windows/explorer.exe',
             assets / 'resources/user32.dll',
             assets / 'windows/welcome.exe',
             assets / 'system32-com/comexp.msc']
    try:
        media = json.loads((assets / 'media.json').read_text())
        extract_version, language = media.get('extract_version', 0), media.get('lang')
    except (AttributeError, OSError, ValueError):
        extract_version, language = 0, None
    if isinstance(extract_version, int) and extract_version >= 31:
        paths.append(assets / 'resources/setupapi.dll')
    paths += [assets / 'fonts' / name for name in FONT_FILES
              if language != 'en' or name not in JAPANESE_FONTS]
    paths += [assets / 'cpl' / (stem + '.cpl') for stem in CPLS]
    paths.append(assets / 'cpl/logon.scr')
    stems = (SHELL_DLLS, EXTRA_DLLS, CPL_DLLS, PANEL_DLLS, PRINTER_DLLS, CLASS_DLLS)
    paths += [assets / 'system32' / (name + '.dll')
              for group in stems for name in group]
    paths += [assets / 'system32' / name
              for group in (APP_FILES, WMP_FILES, COMPANION_FILES)
              for name in group]
    paths += [assets / 'system32' / name
              for name in CPL_FILES + MENU_RESOURCE_DLLS]
    paths += [assets / 'system32' / name
              for name in ('mplayer2.inf', 'intl.inf', 'layout.inf')]
    paths += [assets / 'program-files' / Path(sub) / name
              for sub, names in PF_FILES.items() for name in names]
    paths += required_media_paths(assets)
    if dest is not None:
        root = Path(dest) / 'drive_c'
        installed = []
        for path in paths:
            relative = path.relative_to(assets)
            group, *parts = relative.parts
            if group == 'media.json' or relative == Path('desktop/patterns.json'):
                continue
            if relative == Path('windows/explorer.exe'):
                target = root / 'win2k/w2k-explorer.exe'
            elif relative == Path('resources/user32.dll'):
                target = root / 'win2k/res/user32-win2k.dll'
            elif relative == Path('resources/setupapi.dll'):
                target = root / 'win2k/res/setupapi-win2k.dll'
            elif relative == Path('cpl/sysdm.cpl'):
                target = root / 'win2k/native/sysdm.cpl'
            elif group == 'desktop':
                target = root / 'windows'
                if parts[0] == 'wallpaper':
                    target /= 'Web/Wallpaper'
                target /= parts[1]
            elif group == 'system32' and parts[0] in (
                    'mplayer2.inf', 'intl.inf', 'layout.inf'):
                target = root / 'windows/inf' / parts[0]
            else:
                directory = {'windows': 'windows',
                             'fonts': 'windows/Fonts',
                             'cpl': 'windows/syswow64',
                             'system32': 'windows/syswow64',
                             'system32-com': 'windows/syswow64/Com',
                             'media': 'windows/Media',
                             'program-files': 'Program Files'}[group]
                target = root / directory / Path(*parts)
            installed.append(target)
        paths = installed
    return paths


def check_assets(assets, dest=None):
    """Refuse to treat a prefix as complete when a required asset is
    absent (H59). Called where completion is declared -- the end of
    create() before its marker, and the end of stage() before its
    version record -- not inside the heal loops, which keep placing
    what the assets hold. With dest, the required files must be
    present as files at their installed locations inside the prefix."""
    assets = Path(assets)
    paths = required_asset_paths(assets, dest)
    missing = []
    for path in paths:
        try:
            present = path.is_file()
            if dest is not None:
                # A link out of the prefix is not an installed asset.
                path.resolve().relative_to(Path(dest).resolve())
        except (OSError, RuntimeError, ValueError):
            present = False
        if not present:
            missing.append(path)
    if missing:
        reason = ('Required assets are missing from the asset set; the '
                  'extract is incomplete and the prefix is not complete:'
                  if dest is None else
                  'Required assets are missing from their prefix destinations; '
                  'the prefix is not complete:')
        raise SystemExit(reason + '\n'
                         + '\n'.join(f'  {path}' for path in dict.fromkeys(missing)))


def stage_components(dest, assets):
    """Place the component files a genuine install has beyond the shell
    itself: the full font set, the programs the Start menu names in
    the system directory and in Program Files, the Getting Started
    program in the windows directory and the Component Services
    console in the system directory's Com folder. The program files
    are content-compared copies in the stage() heal pattern, so a
    prefix created before a file was added gains it on a later
    stage whenever the prefix's recorded assets hold it; the fonts
    follow the seeded-record discipline described below."""
    assets = Path(assets)
    root = dest / 'drive_c'
    # The pointer schemes' cursor files (the Accessibility component's
    # copy into the windows directory's Cursors folder); the Mouse
    # dialog lists the schemes from the registry (win2k_defaults).
    cursors = assets / 'cursors'
    if cursors.is_dir():
        (root / 'windows/Cursors').mkdir(parents=True, exist_ok=True)
        for path in sorted(cursors.iterdir()):
            target = root / 'windows/Cursors' / path.name
            if path.is_file() and not (target.is_file() and filecmp.cmp(path, target, shallow=False)):
                shutil.copyfile(path, target)
    browser = assets / 'resources/mshtml.dll'
    if browser.is_file():
        Prefix.place(browser, root / 'win2k/res/mshtml-win2k.dll')
    # Older extracts can still start the shell. An updated extract restores
    # the genuine class icons without replacing Wine's SetupAPI module.
    setupapi = assets / 'resources/setupapi.dll'
    if setupapi.is_file():
        target = root / 'win2k/res/setupapi-win2k.dll'
        if not target.is_file() or not filecmp.cmp(setupapi, target, shallow=False):
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(setupapi, target)
    # The fonts are user-managed content (the Fonts folder adds and
    # removes them), unlike the program files below, so they follow
    # the seeded-record discipline of shortcuts() (H58): a font the
    # user deleted is not placed again, and one they replaced is
    # left alone. The record (.w2k-seeded-fonts) holds each font's
    # content hash as seeded, so a font whose content the product
    # itself changes in a later extract is still updated -- but
    # only into a copy that still holds the seeded content. A font
    # file already present when the record began is marked found:
    # and treated as the user's own from then on.
    record = dest / '.w2k-seeded-fonts'
    seeded = {}
    record_broken = False
    if record.is_file():
        try:
            lines = record.read_text().splitlines()
        except (OSError, UnicodeDecodeError):
            # As with the shortcuts record: an unreadable record is
            # not an empty one. Skip the fonts this pass and keep the
            # record untouched, rather than resurrecting fonts the
            # user deleted.
            record_broken = True
            print('WARNING: the seeded-fonts record cannot be read; '
                  'fonts are left as they are')
            lines = []
        for line in lines:
            name, _, value = line.partition(' ')
            digest = value[6:] if value.startswith('found:') else value
            if (len(digest) == 32
                    and all(c in '0123456789abcdef' for c in digest)):
                seeded[name] = value
    fonts_dir = root / 'windows/Fonts'
    for name in (() if record_broken else FONT_FILES):
        source = assets / 'fonts' / name
        if not source.is_file():
            continue
        digest = hashlib.md5(source.read_bytes()).hexdigest()
        target = fonts_dir / name
        entry = seeded.get(name)
        if entry is not None and entry.startswith('found:'):
            # A file that was already there when the record began
            # is treated as the user's own: never copied over,
            # never restored. (An older prefix's fonts were healed
            # to the product content on every pass, so an existing
            # file that differs was put there by the user.)
            continue
        if entry is not None:
            if not target.is_file():
                # Seeded before and now gone: the user's deletion
                # stands, even if the product's content changed.
                continue
            if entry == digest:
                continue
            if hashlib.md5(target.read_bytes()).hexdigest() != entry:
                # The product changed the font, but the file in
                # place is not the seeded copy: the user's
                # replacement, and it stays.
                continue
        elif target.is_file():
            # Already there when the record began, whatever its
            # content: it is the user's own (found:), never a seeded
            # copy the product may later update over. The identical-
            # content case cannot be told apart from a copy the user
            # placed, and user content wins.
            seeded[name] = ('found:' + hashlib.md5(
                target.read_bytes()).hexdigest())
            continue
        fonts_dir.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
        seeded[name] = digest
    if not record_broken:
        temp = record.with_suffix('.tmp')
        temp.write_text(''.join(f'{name} {seeded[name]}\n'
                                for name in sorted(seeded)))
        temp.replace(record)
    jobs = [(assets / 'system32' / name, root / 'windows/syswow64' / name)
            for name in APP_FILES]
    jobs += [(assets / 'system32' / name, root / 'windows/syswow64' / name)
             for name in WMP_FILES]
    jobs += [(assets / 'system32' / name, root / 'windows/syswow64' / name)
             for name in COMPANION_FILES]
    jobs.append((assets / 'system32/mplayer2.inf', root / 'windows/inf/mplayer2.inf'))
    jobs.append((assets / 'system32/intl.inf', root / 'windows/inf/intl.inf'))
    jobs.append((assets / 'system32/layout.inf', root / 'windows/inf/layout.inf'))
    # The sound set of a genuine install lives in the windows
    # directory's Media folder; the event-sound scheme names the
    # files there. The extract's media group is the whole set, so
    # it is placed by directory rather than by name list.
    media_dir = assets / 'media'
    if media_dir.is_dir():
        jobs += [(path, root / 'windows/Media' / path.name)
                 for path in sorted(media_dir.iterdir()) if path.is_file()]
    jobs.append((assets / 'windows/welcome.exe', root / 'windows/welcome.exe'))
    stage_desktop_wallpaper(dest, assets)
    jobs.append((assets / 'system32-com/comexp.msc',
                 root / 'windows/syswow64/Com/comexp.msc'))
    for sub, names in PF_FILES.items():
        jobs += [(assets / 'program-files' / Path(sub) / name,
                  root / 'Program Files' / Path(sub) / name)
                 for name in names]
    for source, target in jobs:
        if not source.is_file():
            continue
        if target.is_file() and filecmp.cmp(source, target, shallow=False):
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    # Register the folder as the shell namespace implemented by occache.dll.
    dpf = root / 'windows/Downloaded Program Files'
    dpf.mkdir(parents=True, exist_ok=True)
    install_default_ini(dpf / 'desktop.ini', shell_class_info(CLSID=ACTIVEX_CACHE_FOLDER))


def heal_applets(dest, assets):
    """Place applets and their support files on both create and stage."""
    assets = Path(assets)
    # Prefixes created before the control panel applets were staged
    # lack them in the system directory; the assets still have them.
    # Missing is not the only gap: a wineboot update plants Wine's own
    # copies of the applets Wine also ships (appwiz, inetcpl, joy were
    # measured replaced), so heal by content, into the system directory
    # and into the native stash place_files() restores from.
    heal = [([stem + '.cpl' for stem in CPLS] + ['logon.scr'], 'cpl'), (list(SCREEN_SAVERS), 'screensavers')]
    heal += [([f'{name}.dll' for name in CPL_DLLS + PANEL_DLLS + PRINTER_DLLS + CLASS_DLLS + NETWORK_DLLS],
              'system32')]
    for names, sub in heal:
        for name in names:
            source = assets / sub / name
            if not source.is_file():
                continue
            system = dest / 'drive_c/windows/syswow64' / name
            native = dest / 'drive_c/win2k/native' / name
            for target in (system, native):
                if not target.is_file() or not filecmp.cmp(source, target, shallow=False):
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(source, target)
    # The applets' plain support files (CPL_FILES) belong only in the
    # system directory; they are not loaded as modules, so there is
    # no native stash copy for place_files() to restore.
    for name in CPL_FILES + MENU_RESOURCE_DLLS:
        source = assets / 'system32' / name
        if not source.is_file():
            continue
        target = dest / 'drive_c/windows/syswow64' / name
        if not target.is_file() or not filecmp.cmp(source, target, shallow=False):
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)


def stage_desktop_wallpaper(dest, assets):
    windows = Path(dest) / 'drive_c/windows'
    for group, directory in (('bitmaps', windows), ('wallpaper', windows / 'Web/Wallpaper')):
        for source in sorted((Path(assets) / 'desktop' / group).glob('*')):
            target = directory / source.name
            if source.is_file() and not target.exists():
                directory.mkdir(parents=True, exist_ok=True)
                Prefix.place(source, target)


def create(assets, dest, home, wine, lang):
    assets, dest, home = assets.resolve(strict=True), dest.resolve(), home.resolve(strict=True)
    if dest.exists():
        raise SystemExit(f'Refusing existing prefix: {dest}')
    media = json.loads((assets / 'media.json').read_text(encoding='utf-8'))
    check_assets(assets)     # H59: refuse an incomplete extract up front
    prefix = Prefix(dest, wine, lang)
    dest.parent.mkdir(parents=True, exist_ok=True)
    prefix.run('wineboot', '-u', timeout=900, env=dict(prefix.env, WINEARCH='win64'))
    # A new prefix's own first update may still be writing the 32-bit system directory.
    # The first update's wine.inf install is single-threaded registry work: on
    # this VM it ran for minutes (the 120-second wait timed out while rundll32
    # was still burning CPU on it), so the wait gets the same 900 seconds the
    # wineboot step itself allows.
    prefix.wait(timeout=900)
    if not prefix.system.is_dir():
        raise SystemExit('Expected a 64-bit prefix: use the WoW64 build of the patched Wine')
    w2k = dest / 'drive_c/win2k'
    native = w2k / 'native'
    native.mkdir(parents=True)
    shutil.copyfile(assets / 'windows/explorer.exe', w2k / 'w2k-explorer.exe')
    for name in SHELL_DLLS + EXTRA_DLLS:
        shutil.copyfile(assets / f'system32/{name}.dll', native / f'{name}.dll')
    # The genuine user32.dll is data only: Wine's user32 reads the system
    # icons (the Start flag among them) from it there, never loading it.
    res = w2k / 'res'
    res.mkdir(exist_ok=True)
    shutil.copyfile(assets / 'resources/user32.dll', res / 'user32-win2k.dll')
    # The control panel applets and the logon screen saver are not the
    # shell's, but a Windows 2000 desktop has them in its system
    # directory.
    for name in [stem + '.cpl' for stem in CPLS] + ['logon.scr']:
        source = assets / 'cpl' / name
        if source.is_file():
            shutil.copyfile(source, prefix.system / name)
            # Stashed as well, so stage() can place them into prefixes
            # this version did not create.
            shutil.copyfile(source, native / name)
    for name in CPL_DLLS + PANEL_DLLS:
        source = assets / f'system32/{name}.dll'
        if source.is_file():
            shutil.copyfile(source, prefix.system / f'{name}.dll')
            shutil.copyfile(source, native / f'{name}.dll')
    fonts = dest / 'drive_c/windows/Fonts'
    for name in ('tahoma.ttf', 'tahomabd.ttf'):
        shutil.copyfile(assets / 'fonts' / name, fonts / name)
    if lang == 'ja':
        shutil.copyfile(assets / 'fonts/msgothic.ttc', fonts / 'msgothic.ttc')
    # Wine has a Marlett of its own; Windows 2000's has the glyphs its menus use.
    shutil.copyfile(assets / 'fonts/marlett.ttf', fonts / 'w2k-marlett.ttf')
    quick_launch(dest)
    (dest / 'dosdevices/h:').symlink_to(home)
    try:
        prefix.reg(r'HKCU\Software\Wine', 'Version', 'win2000')
        for suffix in ('Shell Folders', 'User Shell Folders'):
            prefix.reg('HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\' + suffix, 'Personal', 'H:\\')
        prefix.reg(r'HKCU\Software\Wine\X11 Driver', 'Managed', 'Y')
        prefix.reg(r'HKCU\Software\Wine\X11 Driver', 'Decorated', 'N')
        prefix.reg(r'HKCU\Control Panel\Desktop', 'LogPixels', 96, 'REG_DWORD')
        prefix.wait()
        heal_applets(dest, assets)
        prefix.place_files()
        stage_components(dest, assets)
        prefix.registrations(assets)
        prefix.webview(assets, fresh=True)
        prefix.shortcuts(assets)
        prefix.desktop_patterns(assets)
        prefix.deactivate_theme(check=True)
        prefix.appearance()
    finally:
        prefix.stop()
    check_assets(assets)     # H59: no completion on an incomplete extract
    check_assets(assets, dest)     # Verify placement before either completion record
    prefix.seed_quick_launch()
    update = (dest / '.update-timestamp').read_text().strip()
    (dest / '.w2k-registry-version').write_text(f'{VERSION} {update}\n')
    (dest / MARKER).write_text(json.dumps({'assets': str(assets), 'home': str(home), 'wine': str(prefix.wine),
                                           'lang': lang, 'extract_version': media['extract_version']},
                                          indent=2) + '\n')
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

    Wine rewrites the font links when the prefix starts under other code
    pages, its record of which is HKCU\\Software\\Wine\\Fonts "Codepages".
    The next start in the prefix's own locale rewrites them again to Wine's,
    so the links themselves are checked too."""
    fonts = registry_values(dest / 'user.reg', r'Software\\Wine\\Fonts')
    if fonts.get('Codepages') != f'"{CODEPAGES[lang]}"':
        return False
    if lang == 'ja':
        links = registry_values(dest / 'system.reg',
                                r'Software\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink')
        return all('MSGOTHIC' in links.get(face, '') for face in LINKED_FONTS)
    return True


def legacy_common_folders(dest):
    """Wine can repopulate its Public folders without changing the prefix version."""
    registry = dest / 'system.reg'
    for root in (r'Software', r'Software\\Wow6432Node'):
        folders = registry_values(
            registry, root + r'\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders')
        for name in ('Common Desktop', 'Common AppData'):
            if folders.get(name, '').lower().startswith(r'"c:\\users\\public\\'):
                return True
    return False


def stage(dest, wine=None):
    config = json.loads((dest / MARKER).read_text())
    prefix = Prefix(dest, wine or config['wine'], config.get('lang', 'en'))
    inf = prefix.wine.parent.parent / 'share/wine/wine.inf'
    timestamp = dest / '.update-timestamp'
    version = dest / '.w2k-registry-version'
    current = timestamp.read_text().strip() if timestamp.is_file() else ''
    wine_current = inf.is_file() and current == str(int(inf.stat().st_mtime))
    applied = version.read_text().split() if version.is_file() else []
    lang = config.get('lang', 'en')
    check_assets(config['assets'])     # H59: every stage, before any change
    quick_launch(dest)
    overrides = registry_values(dest / 'user.reg', r'Software\\Wine\\DllOverrides')
    if overrides.get('desk.cpl') == '"builtin"':
        prefix.reg(r'HKCU\Software\Wine\DllOverrides', 'desk.cpl', 'native')
    # Prefixes created before the system icons were staged lack the data
    # file Wine's user32 reads them from; the assets still have it.
    res_icon = dest / 'drive_c/win2k/res/user32-win2k.dll'
    if not res_icon.is_file():
        source = Path(config['assets']) / 'resources/user32.dll'
        if source.is_file():
            res_icon.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, res_icon)
    heal_applets(dest, config['assets'])
    # An earlier stage mirrored the system directory's rundll32.exe
    # into the windows directory because applet launching checked
    # that exact path and failed without it. The check was the
    # genuine shell32 launcher reading Wine's planted SharedDir
    # value (see registrations()); with the value deleted the
    # launcher searches for the bare name and finds the system
    # directory's copy, as on a genuine install, which has no
    # rundll32 in its windows directory either. Remove a mirror an
    # earlier stage left (identified by content: it is a copy of the
    # prefix's own rundll32), so the prefix matches the genuine
    # layout again.
    rundll = dest / 'drive_c/windows/rundll32.exe'
    rundll_source = dest / 'drive_c/windows/syswow64/rundll32.exe'
    if rundll.is_file() and rundll_source.is_file() \
            and filecmp.cmp(rundll_source, rundll, shallow=False):
        rundll.unlink()
    if wine_current and applied == [str(VERSION), current] and locale_current(dest, lang):
        # Nothing changed, but a first wineboot or an update may have replaced files.
        prefix.place_files()
        if legacy_common_folders(dest):
            print('Restoring the Windows 2000 common profile folders', flush=True)
            try:
                prefix.profile_layout()
            finally:
                prefix.stop()
        stage_components(dest, config['assets'])
        prefix.webview(config['assets'])
        prefix.desktop_patterns(config['assets'])
        check_assets(config['assets'])     # H59, as in create()
        check_assets(config['assets'], dest)     # Check actual installed locations
        return
    print('Updating the Windows 2000 shell prefix', flush=True)
    try:
        if not wine_current:
            prefix.run('wineboot', '-u', timeout=900)
            prefix.wait()
        prefix.place_files()
        stage_components(dest, config['assets'])
        # Prefixes recorded by version 20 or earlier were planted with
        # a StartMenuLogoff value a genuine install does not have (its
        # Start menu shows no logoff item). Delete it once; the version
        # record this stage leaves behind keeps it from running again.
        # (Their window metrics need no one-time heal here: every
        # pass since has left the genuine values stored -- the theme
        # deactivation's snapshot restore was always overwritten by
        # the re-plant that followed it -- so a stored value now is
        # either genuine or the user's own later change, and
        # registrations() plants only the ones that are missing.)
        if applied and applied[0].isdigit() and int(applied[0]) < 21:
            prefix.run('reg', 'delete',
                       r'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced',
                       '/v', 'StartMenuLogoff', '/f', check=False)
        prefix.registrations(config['assets'])
        prefix.webview(config['assets'], refresh=True)
        prefix.shortcuts(config['assets'])
        prefix.desktop_patterns(config['assets'])
        check_assets(config['assets'])     # H59, as in create()
        check_assets(config['assets'], dest)     # Check actual installed locations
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
    p = commands.add_parser('stage')
    p.add_argument('prefix', type=Path)
    p.add_argument('--wine')
    args = parser.parse_args()
    if args.command == 'create':
        create(args.assets, args.prefix, args.home, args.wine, args.lang)
    else:
        path = args.prefix.resolve(strict=True)
        if not (path / MARKER).is_file():
            raise SystemExit('Not a Windows 2000 shell prefix')
        stage(path, args.wine)
