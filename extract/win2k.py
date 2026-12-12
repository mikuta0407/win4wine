#!/usr/bin/env python3
"""Extract only from a user supplied local Windows 2000 SP4 ISO or Windows directory.

  win2k.py SOURCE OUTPUT

SOURCE is the ISO or an installed Windows 2000 directory (its WINNT folder).
The medium's files are mostly in I386, each compressed on its own (the last
letter of the extension replaced by "_"); TXTSETUP.SIF says the name setup
installs a file under when the medium names it otherwise, and LAYOUT.INF
which sounds it installs into the Media folder. Only the files that the
Windows 2000 shell prefix uses are kept (prefix/win2k.py). Nothing is
downloaded; the ISO and the extracted files stay on this machine.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
sys.path.insert(0, str(Path(__file__).resolve().parent))
from media import language as media_language  # noqa: E402
from media import resource_directory  # noqa: E402
from media import resource_payloads  # noqa: E402

# The power component: the Power Options applet and the battery meter it
# takes its battery page from. The power profile library stays Wine's
# builtin powrprof (Wine patch 0252 gives it the schemes).
POWER_APPLET = 'powercfg.cpl'
POWER_BATTERY = 'batmeter.dll'


def named_resource(path, rtype, name, language):
    """The data of the resource RTYPE/NAME (strings) in LANGUAGE (a LANGID) if
    it has it, else in its first language; or None."""
    directory = resource_directory(path)
    if not directory:
        return None
    data, base, entries, offset = directory

    def label(entry):
        if not entry & 0x80000000:
            return entry
        pos = base + (entry & 0x7fffffff)
        length = struct.unpack_from('<H', data, pos)[0]
        return data[pos + 2:pos + 2 + 2 * length].decode('utf-16-le')

    level = base
    for key in (rtype, name):
        for entry, target in entries(level):
            if label(entry) == key and target & 0x80000000:
                level = base + (target & 0x7fffffff)
                break
        else:
            return None
    leaves = entries(level)
    leaves = [leaf for leaf in leaves if leaf[0] == language] + leaves
    if not leaves:
        return None
    rva, size = struct.unpack_from('<II', data, base + leaves[0][1])
    start = offset(rva)
    return None if start is None else data[start:start + size]

# Bump when the extracted files change; setup.sh then extracts again.
EXTRACT_VERSION = 45

# The bitmaps installed in %SystemRoot%. The Japanese names and
# source files were paired by hash against the installed SP4 system.
DESKTOP_BITMAPS = {
    'blulac16': ('青いレース編み 16', 'Blue Lace 16'),
    'bubbles': ('シャボン', 'Bubbles'),
    'coffeebn': ('珈琲カップ', 'Coffee Bean'),
    'feather': ('羽毛', 'FeatherTexture'),
    'gonefish': ('フィッシング', 'Gone Fishing'),
    'grnstone': ('グリーン ストーン', 'Green Stone'),
    'prairie': ('大草原の風', 'Prairie Wind'),
    'rhody': ('しゃくなげ', 'Rhododendron'),
    'rvrsumid': ('隅田川', 'River Sumida'),
    'santafe': ('サンタフェ', 'Santa Fe Stucco'),
    'zapotec': ('サポテック織り', 'Zapotec'),
}

FILES = {
    'hivedef.inf': 'setup', 'hivesft.inf': 'setup', 'hivesys.inf': 'setup',
    'syssetup.inf': 'setup', 'inseng.dll': 'setup',
    # The Accessibility component, installed by default: the mouse
    # pointer schemes and their cursor files (cursor_files()).
    'optional.inf': 'setup',
    # The default network components' INFs: TCP/IP (with NetBIOS over
    # TCP/IP), Client for Microsoft Networks and File and Printer Sharing,
    # which prefix/win2k.py installs as Windows 2000's setup does.
    'nettcpip.inf': 'setup', 'netmscli.inf': 'setup', 'netserv.inf': 'setup',
    # The Hardware tab's mice and keyboards (prefix/win2k.py).
    'msmouse.inf': 'setup', 'keyboard.inf': 'setup', 'input.inf': 'setup',
    'explorer.exe': 'windows',
    # The Getting Started program the Start menu names;
    # setup installs it beside explorer.exe.
    'welcome.exe': 'windows',
    # The Component Services console lives in its own
    # subdirectory of the system directory.
    'comexp.msc': 'system32-com',
    **dict.fromkeys(('shell32.dll', 'browseui.dll', 'shdocvw.dll', 'shlwapi.dll',
                     'browselc.dll', 'shdoclc.dll', 'msgina.dll', 'comctl32.dll', 'linkinfo.dll',
                     # The desktop wallpapers also live in webvw's resources.
                     'webvw.dll',
                     # Only the icons of My Documents and My Pictures are read from mydocs.dll.
                     'mydocs.dll',
                     # The control panel applets' own imports: intl.cpl
                     # needs syssetup (which itself needs sfcfiles),
                     # main.cpl and mmsys.cpl need devmgr, powercfg.cpl
                     # needs batmeter (and powrprof, Wine's builtin with
                     # patch 0252). Without the
                     # files the loader refuses the applet and the
                     # panel silently shows no item for it (measured
                     # in the shell log).
                     'syssetup.dll', 'devmgr.dll', 'dmocx.dll', 'netid.dll', POWER_BATTERY, 'sfcfiles.dll',
                     # sysdm.cpl hides the Driver Signing button without this DLL.
                     'sigtab.dll',
                     # joy.cpl (the game controllers applet) is an MFC
                     # application and imports the Unicode MFC 4.2 runtime.
                     'mfc42u.dll',
                     # The ODBC applet is a pair with its driver
                     # manager: odbccp32.cpl loads odbccp32.dll, whose
                     # DllMain in turn loads its resource DLL
                     # odbcint.dll from the same directory and fails
                     # (ERROR_DLL_INIT_FAILED) without it.
                     'odbccp32.dll', 'odbcint.dll',
                     # The control panel's namespace items are classes
                     # of their own: the Scheduled Tasks folder is
                     # mstask.dll's, Network and Dial-up Connections is
                     # netshell.dll's, the Fonts folder is fontext.dll's,
                     # and Users and Passwords is launched from
                     # netplwiz.dll (its icon is read from there too).
                     # A default Windows 2000 install has all four in
                     # system32; prefix/win2k.py registers the classes.
                     'mstask.dll', 'netshell.dll', 'fontext.dll', 'netplwiz.dll',
                     # The Printers folder is shell32's, but it is
                     # built on printui.dll's folder API (hFolder-
                     # Register, bFolderEnumPrinters, the change
                     # notification pair), which itself drives
                     # ntprint.dll. Wine's printui and ntprint are
                     # stubs whose entry points abort the caller, and
                     # the genuine shell calls them during ordinary
                     # folder operation (measured: opening the control
                     # panel or the Printers folder killed the shell).
                     'printui.dll', 'ntprint.dll',
                     # Network drives: Wine's mpr.dll shows mprui.dll's
                     # Map Network Drive and Disconnect dialogs (patch
                     # 0223), which load the LAN Manager libraries.
                     'mprui.dll', 'netui0.dll', 'netui1.dll', 'netui2.dll', 'netrap.dll',
                     # The Sharing tab of folders and drives.
                     'ntshrui.dll',
                     # Support files the applets look for in the
                     # system directory when they open (all three are
                     # in TXTSETUP.SIF's system32 list): inetcpl.cpl's
                     # dialog templates live in its MUI satellite
                     # inetcplc.dll -- without it the Internet Options
                     # sheet opens with no pages at all; joy.cpl reads
                     # its controller definitions from gcdef.dll and
                     # loads the virtual joystick driver vjoy.dll;
                     # mmsys.cpl's drivers page is built from
                     # mmdriver.inf, whose absence it reports on open.
                     'inetcplc.dll', 'gcdef.dll', 'vjoy.dll', 'mmdriver.inf',
                     # A pure resource DLL: the Start menu's Set Program
                     # Access and Defaults shortcut takes its icon from
                     # it (sp3res.dll,-1505). It is never loaded as code.
                     'sp3res.dll',
                     # The programs the Start menu names, with the
                     # companions they load from the system
                     # directory (cards.dll is the card library
                     # sol.exe and freecell.exe share), and the
                     # management console with its documents.
                     'accwiz.exe', 'calc.exe', 'cards.dll', 'cdplayer.exe', 'charmap.exe', 'cleanmgr.exe', 'cmd.exe', 'eudcedit.exe', 'freecell.exe', 'magnify.exe', 'mmc.exe', 'mobsync.exe', 'mspaint.exe', 'notepad.exe', 'ntbackup.exe', 'odbcad32.exe', 'osk.exe', 'sndrec32.exe', 'sndvol32.exe', 'sol.exe', 'tlntadmn.exe', 'utilman.exe', 'winmine.exe', 'wupdmgr.exe', 'compmgmt.msc', 'devmgmt.msc', 'dfrg.msc', 'eventvwr.msc', 'perfmon.msc', 'secpol.msc', 'services.msc',
                     # The consoles' snap-in libraries and the
                     # icons their shortcuts name (the defragmenter
                     # pair, the event viewer's, the management
                     # snap-ins, the performance monitor control),
                     # and the console host's own manager library.
                     'DfrgRes.dll', 'dfrgsnap.dll', 'dfrgui.dll', 'dfrgfat.exe',
                     'dfrgntfs.exe', 'els.dll', 'filemgmt.dll',
                     'mmcbase.dll', 'mmcndmgr.dll', 'mycomput.dll', 'sysmon.ocx', 'wsecedit.dll',
                     # Windows Media Player 6.4's system side: the
                     # player executable in Program Files imports
                     # msdxm.ocx directly, and the OCX drives the
                     # ASF/DirectShow runtime (dxmasf, strmdll,
                     # asfsipc), the DRM pair and the DirectShow
                     # codec filters. mplayer2.inf is the component's
                     # own setup INF; prefix/win2k.py installs it
                     # into the INF directory.
                     'msdxm.ocx', 'dxmasf.dll', 'strmdll.dll', 'asfsipc.dll',
                     'drmclien.dll', 'drmstor.dll', 'dxmrtp.dll', 'msdxmlc.dll',
                     'winstrm.dll', 'l3codecx.ax', 'mpg4ds32.ax', 'mplayer2.inf',
                     # The Regional Options applet reads its locale
                     # and language-group lists from intl.inf, whose
                     # [Version] names layout.inf as its layout file:
                     # SetupOpenAppendInfFileW fails without layout.inf
                     # and the applet then shows both lists empty
                     # (measured 2026-11-17). prefix/win2k.py installs
                     # both into the INF directory, like mplayer2.inf.
                     'intl.inf', 'layout.inf',
                     # Companions the staged programs import from
                     # the system directory (an import sweep over
                     # every staged binary found these; without them
                     # the loader refuses the program: charmap needs
                     # getuname, the console host and its manager
                     # need msvcp50, osk needs msswch, magnify needs
                     # mag_hook, ntbackup needs ntmsapi, mobsync its
                     # own dll, the security snap-in scecli,
                     # HyperTerminal hypertrm, the connection wizard
                     # inetcfg, Outlook Express msoeacct/msoert2,
                     # the Kodak viewers oieng400/imgcmn, and
                     # winlogon profmap).
                     'getuname.dll', 'msvcp50.dll', 'msswch.dll', 'mag_hook.dll',
                     'ntmsapi.dll', 'mobsync.dll', 'scecli.dll', 'hypertrm.dll',
                     'inetcfg.dll', 'msoeacct.dll', 'msoert2.dll', 'oieng400.dll',
                     'imgcmn.dll', 'profmap.dll',
                     # The resource libraries Outlook Express's
                     # account manager and mail engine load by name
                     # at run time (an import sweep cannot see
                     # them; without acctres.dll the account
                     # manager cannot initialize and msimn.exe
                     # refuses to start).
                     'acctres.dll', 'inetres.dll',
                     # The identity manager Outlook Express
                     # enumerates and logs on the user's identity
                     # through (Wine's is a stub: its enumeration
                     # and logon functions return not-implemented
                     # and msoe.dll aborts its initialization).
                     'msident.dll', 'msidntld.dll', 'icfgnt5.dll',
                     # The group policy snap-in's family (its
                     # console, secpol.msc, names the snap-in's
                     # CLSID; the snap-in and its policy engines
                     # live here), the Component Services snap-in's
                     # COM+ family, and Outlook Express's mail
                     # engine, whose registration the prefix plants
                     # (msoe.dll loads it through that registration,
                     # not through an import).
                     'gpedit.dll', 'gptext.dll', 'fdeploy.dll', 'appmgmts.dll',
                     'scesrv.dll', 'gpedit.msc',
                     'catsrv.dll', 'catsrvut.dll', 'catsrvps.dll', 'mfcsubs.dll', 'comsnap.dll',
                     'clbcatq.dll', 'clbcatex.dll', 'colbact.dll', 'comrepl.dll',
                     'comuid.dll', 'mtxclu.dll', 'msdtcui.dll', 'msdtclog.dll',
                     'msdtcprx.dll', 'mfc42.dll',
                     'mtxex.dll', 'mtxlegih.dll', 'inetcomm.dll',
                     # Disk Cleanup's handlers, which cleanmgr.exe
                     # CoCreates out of the VolumeCaches registrations
                     # (no staged binary imports them, so an import
                     # sweep cannot see them): dataclen.dll is the
                     # data-driven cleaner, the Compress old files
                     # and Content Indexer cleaners and their
                     # property bags; occache.dll is the Downloaded
                     # Program Files cleaner (measured 2026-11-17).
                     'dataclen.dll', 'occache.dll',
                     # The task tray's residents, started by name
                     # and by registration rather than by import:
                     # internat.exe (the input indicator) and its
                     # icon library indicdll.dll, and the shell's
                     # delay-loaded service objects stobject.dll
                     # (SysTray) and webcheck.dll (WebCheck); the
                     # third, in netshell.dll, is staged above.
                     'internat.exe', 'indicdll.dll', 'stobject.dll',
                     'webcheck.dll',
                     # The device setup classes' own modules: the
                     # class keys' Installer32 and EnumPropPages32
                     # values name them (measured on the reference
                     # guest, astra-bitmap1201-pkg/
                     # guest-classkey.decoded.txt), and the class
                     # image list resolves a non-negative Icon
                     # value through the Installer32 module (Q6).
                     # batt.dll is the battery class installer,
                     # mdminst.dll the modem class installer,
                     # netcfgx.dll the network class installer
                     # and property pages, sti_ci.dll the
                     # imaging class installer, msports.dll the
                     # ports class installer. storprop.dll (the
                     # storage property pages and the CD-ROM
                     # class installer) is not on the medium
                     # outside DRIVER.CAB, which this extractor
                     # does not open; that module is a known
                     # gap, and the class keys name it anyway
                     # (prefix/win2k.py's CLASS_KEYS).
                     'batt.dll', 'mdminst.dll', 'netcfgx.dll',
                     'sti_ci.dll', 'msports.dll',
                     # The logon screen's strings are read from winlogon.exe (greeter/).
                     'winlogon.exe',
                     # Display Properties' Effects tab (plustab.dll) and the
                     # Adapter, Monitor and Troubleshooting pages of its
                     # Advanced dialog (deskadp, deskmon, deskperf), which
                     # hivesft.inf registers as desk.cpl's extensions.
                     'plustab.dll', 'deskadp.dll', 'deskmon.dll', 'deskperf.dll'), 'system32'),
    # The control panel applets of a default Windows 2000 Professional
    # install, and its logon screen saver. prefix/win2k.py stages them
    # and overrides Wine's same-named builtins to the genuine files.
    **dict.fromkeys(('access.cpl', 'appwiz.cpl', 'desk.cpl', 'hdwwiz.cpl',
                     'inetcpl.cpl', 'intl.cpl', 'irprops.cpl', 'joy.cpl',
                     'main.cpl', 'mmsys.cpl', 'ncpa.cpl', 'odbccp32.cpl',
                     POWER_APPLET, 'sticpl.cpl', 'sysdm.cpl',
                     'telephon.cpl', 'timedate.cpl', 'wuaucpl.cpl',
                     'logon.scr'), 'cpl'),
    # The full font set of a genuine install: every file its Fonts
    # registry key names (measured in the reference install's own
    # export), plus marlett.ttf and app932.fon, which the system
    # loads by file name with no registry entry. Anything the
    # shell or an application names that is missing here renders
    # in a host substitute with different glyphs.
    **dict.fromkeys(('app932.fon', 'arial.ttf', 'arialbd.ttf', 'arialbi.ttf', 'ariali.ttf', 'ariblk.ttf', 'comic.ttf', 'comicbd.ttf', 'cour.ttf', 'courbd.ttf', 'courbi.ttf', 'coure.fon', 'couri.ttf', 'georgia.ttf', 'georgiab.ttf', 'georgiai.ttf', 'georgiaz.ttf', 'impact.ttf', 'jsmalle.fon', 'l_10646.ttf', 'lucon.ttf', 'marlett.ttf', 'micross.ttf', 'modern.fon', 'msgothic.ttc', 'msmincho.ttc', 'pala.ttf', 'palab.ttf', 'palabi.ttf', 'palai.ttf', 'roman.fon', 'script.fon', 'serife.fon', 'sserife.fon', 'symbol.ttf', 'symbole.fon', 'tahoma.ttf', 'tahomabd.ttf', 'times.ttf', 'timesbd.ttf', 'timesbi.ttf', 'timesi.ttf', 'trebuc.ttf', 'trebucbd.ttf', 'trebucbi.ttf', 'trebucit.ttf', 'verdana.ttf', 'verdanab.ttf', 'verdanai.ttf', 'verdanaz.ttf', 'webdings.ttf', 'wingding.ttf'), 'fonts'),
    # Only the cursors are read from user32.dll (greeter/cursors.py); it is kept out of
    # system32, whose DLLs prefix/win2k.py copies into the prefix.
    'user32.dll': 'resources',
    # Read class and status icons as resources, never as system SetupAPI code.
    'setupapi.dll': 'resources',
    # The desktop's browser icon is read from the local module as data.
    'mshtml.dll': 'resources',
    # The screen savers a Windows 2000 Professional setup installs (its
    # LAYOUT.INF), besides logon.scr in the cpl group. prefix/win2k.py
    # puts them where the Screen Saver tab looks, as the XP shell does.
    **dict.fromkeys(('scrnsave.scr', 'ss3dfo.scr', 'ssbezier.scr', 'ssflwbox.scr', 'ssmarque.scr',
                     'ssmaze.scr', 'ssmyst.scr', 'sspipes.scr', 'ssstars.scr', 'sstext3d.scr'),
                    'screensavers'),
    # The Explorer Web View uses the matching HTML engine from this medium.
    **dict.fromkeys(('urlmon.dll', 'wininet.dll', 'mshtmled.dll', 'jscript.dll',
                     'vbscript.dll', 'msls31.dll', 'mlang.dll', 'mshtml.tlb'), 'webview'),
    # The Program Files applications the Start menu names, each
    # with its whole folder as a genuine install has it
    # (measured in the reference install's own listing): the
    # programs load their companions from beside themselves.
    **dict.fromkeys(('laprxy.dll', 'logagent.exe', 'mplayer2.exe', 'npds.zip', 'npdsplay.dll', 'npwmsdrm.dll'), 'program-files/Windows Media Player'),
    **dict.fromkeys(('dialer.exe', 'htrn_jis.dll', 'hypertrm.exe'), 'program-files/Windows NT'),
    **dict.fromkeys(('wordpad.exe',), 'program-files/Windows NT/Accessories'),
    **dict.fromkeys(('kodakimg.exe', 'kodakprv.exe'), 'program-files/Windows NT/Accessories/ImageVue'),
    **dict.fromkeys(('IEFILES5.INF', 'IEINFO5.MOF', 'IEINFO5.OCX', 'msinfo32.dll', 'msinfo32.exe', 'msinfo32.msc'), 'program-files/Common Files/Microsoft Shared/MSInfo'),
    **dict.fromkeys(('directdb.dll', 'wab32.dll', 'wab32res.dll'), 'program-files/Common Files/System'),
    **dict.fromkeys(('icwconn.dll', 'icwconn1.exe', 'icwconn2.exe', 'icwdl.dll', 'icwhelp.dll', 'icwip.dun', 'icwres.dll', 'icwrmind.exe', 'icwtutor.exe', 'icwutil.dll', 'icwx25a.dun', 'icwx25b.dun', 'icwx25c.dun', 'inetwiz.exe', 'isignup.exe', 'msicw.isp', 'msn.isp', 'phone.icw', 'phone.ver', 'state.icw', 'support.icw', 'trialoc.dll'), 'program-files/Internet Explorer/Connection Wizard'),
    **dict.fromkeys(('Blip.wav', 'callcont.dll', 'cb32.exe', 'conf.exe', 'confmrsl.dll', 'dcap32.dll', 'h323cc.dll', 'MST120.DLL', 'MST123.DLL', 'nac.dll', 'netmeet.htm', 'nmas.dll', 'nmasnt.dll', 'nmchat.dll', 'nmcom.dll', 'nmft.dll', 'nmoldwb.dll', 'nmwb.dll', 'rrcm.dll', 'TestSnd.wav', 'wb32.exe'), 'program-files/NetMeeting'),
    **dict.fromkeys(('csapi3t1.dll', 'msimn.exe', 'msoe.dll', 'msoe.txt', 'msoeres.dll', 'oeimport.dll', 'oemig50.exe', 'oemiglib.dll', 'setup50.exe', 'wab.exe', 'wabfind.dll', 'wabimp.dll', 'wabmig.exe'), 'program-files/Outlook Express'),
    **dict.fromkeys(('FONT.DAT', 'PINBALL.DAT', 'PINBALL.EXE', 'PINBALL.MID', 'PINBALL2.MID', 'SOUND1.WAV', 'SOUND104.WAV', 'SOUND105.WAV', 'SOUND108.WAV', 'SOUND111.WAV', 'SOUND112.WAV', 'SOUND12.WAV', 'SOUND13.WAV', 'SOUND131.WAV', 'SOUND136.WAV', 'SOUND14.WAV', 'SOUND16.WAV', 'SOUND17.WAV', 'SOUND18.WAV', 'SOUND181.WAV', 'SOUND19.WAV', 'SOUND20.WAV', 'SOUND21.WAV', 'SOUND22.WAV', 'SOUND24.WAV', 'SOUND240.WAV', 'SOUND243.WAV', 'SOUND25.WAV', 'SOUND26.WAV', 'SOUND27.WAV', 'SOUND28.WAV', 'SOUND29.WAV', 'SOUND3.WAV', 'SOUND30.WAV', 'SOUND34.WAV', 'SOUND35.WAV', 'SOUND36.WAV', 'SOUND38.WAV', 'SOUND39.WAV', 'SOUND4.WAV', 'SOUND42.WAV', 'SOUND43.WAV', 'SOUND45.WAV', 'SOUND49.WAV', 'SOUND49D.WAV', 'SOUND5.WAV', 'SOUND50.WAV', 'SOUND528.WAV', 'SOUND53.WAV', 'SOUND54.WAV', 'SOUND55.WAV', 'SOUND560.WAV', 'SOUND563.WAV', 'SOUND57.WAV', 'SOUND58.WAV', 'SOUND6.WAV', 'SOUND65.WAV', 'SOUND68.WAV', 'SOUND7.WAV', 'SOUND713.WAV', 'SOUND735.WAV', 'SOUND8.WAV', 'SOUND827.WAV', 'SOUND9.WAV', 'SOUND999.WAV', 'table.bmp', 'wavemix.inf'), 'program-files/Windows NT/Pinball'),
}


def setup_sources(paths):
    """{installed name: name on the medium} for the files that TXTSETUP.SIF
    installs under another name."""
    sif = next((p for p in paths if p.name.lower() == 'txtsetup.sif'), None)
    if not sif:
        return {}
    sources, section = {}, None
    for raw in sif.read_text(encoding='latin-1').splitlines():
        line = raw.split(';', 1)[0].strip()
        if line.startswith('['):
            section = line.strip('[]').lower()
        elif section and section.startswith('sourcedisksfiles') and '=' in line:
            name, value = (part.strip().lower() for part in line.split('=', 1))
            fields = [f.strip() for f in value.split(',')]
            if len(fields) > 10 and fields[10] and fields[10] != name:
                sources.setdefault(fields[10], name)
    return sources


def media_files(paths):
    """Windows 2000's sounds: what LAYOUT.INF installs into %windir%\\Media
    (directory 26), with the names setup gives them."""
    layout = next((p for p in paths if p.name.lower() == 'layout.inf'), None)
    if not layout:
        return {}
    strings, files, section = {}, {}, None
    for raw in layout.read_text(encoding='latin-1').splitlines():
        line = raw.split(';', 1)[0].strip()
        if line.startswith('['):
            section = line.strip('[]').lower()
        elif section == 'strings' and '=' in line:
            key, value = line.split('=', 1)
            strings[key.strip().lower()] = value.strip().strip('"')
        elif section and section.startswith('sourcedisksfiles') and '=' in line:
            name, value = (part.strip() for part in line.split('=', 1))
            fields = [f.strip() for f in value.split(',')]
            # Directory 26 is %windir%\Media. notify.wav and
            # recycle.wav carry no directory in LAYOUT.INF (an INF
            # copy list installs them), but a genuine install has
            # them in Media as well (measured in the reference
            # install's own listing), as it has the two MIDI samples.
            if len(fields) > 7 and (fields[7] == '26'
                                    and name.lower().endswith(('.wav', '.mid'))
                                    or name.lower() in ('notify.wav', 'recycle.wav')):
                files[name.lower()] = fields[10] if len(fields) > 10 else ''
    renamed = {}
    for name, rename in files.items():
        key = rename.strip('%').lower()
        renamed[name] = strings.get(key, name) if rename.startswith('%') else (rename or name)
    # The INF's strings are in the medium's ANSI code page, read above as
    # latin-1 (byte for byte). On Japanese media that is code page 932:
    # a name with bytes above ASCII is such a string, so read its bytes as
    # 932 to get the name setup installs ("Windows ログオン.wav").
    for name, target in renamed.items():
        if any(ord(c) > 127 for c in target):
            try:
                renamed[name] = target.encode('latin-1').decode('cp932')
            except (UnicodeEncodeError, UnicodeDecodeError):
                pass
    return renamed


def cursor_files(paths):
    """The cursor files of the pointer schemes: what OPTIONAL.INF's copy
    sections put into the windows directory's Cursors folder (directory
    25, "Cursors"), which the Mouse dialog's schemes name."""
    inf = next((p for p in paths if p.name.lower() in ('optional.inf', 'optional.in_')), None)
    if not inf:
        return []
    if inf.name.lower().endswith('_'):
        with tempfile.TemporaryDirectory() as temp:
            run('cabextract', '-q', '-d', temp, str(inf))
            raw = next(Path(temp).iterdir()).read_bytes()
    else:
        raw = inf.read_bytes()
    text = raw.decode('utf-16') if raw.startswith((b'\xff\xfe', b'\xfe\xff')) else raw.decode('latin-1')
    sections, current, wanted = {}, None, set()
    for raw_line in text.splitlines():
        line = raw_line.split(';', 1)[0].strip()
        if line.startswith('['):
            current = line.strip('[]').strip().lower()
            sections[current] = []
        elif current and line:
            sections[current].append(line)
    for line in sections.get('destinationdirs', []):
        name, _, value = line.partition('=')
        if [v.strip().lower() for v in value.split(',')] == ['25', 'cursors']:
            wanted.add(name.strip().lower())
    return sorted({line.split(',')[0].strip().lower() for name in wanted for line in sections.get(name, [])})


def run(*args):
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)


def desktop_patterns(path, language):
    """Read the stock patterns and their localized names from setup's user hive INF."""
    encoding = 'cp932' if language == 'ja' else 'cp1252'
    data = path.read_bytes()
    lines = data.decode('utf-16' if data.startswith(b'\xff\xfe') else encoding,
                        errors='replace').splitlines()
    names, patterns = {}, {}
    in_strings = False
    for raw in lines:
        line = raw.strip()
        if line.startswith('['):
            in_strings = line.lower() == '[strings]'
        elif in_strings and '=' in line and not line.startswith(';'):
            key, value = line.split('=', 1)
            names[key.strip().lower()] = value.strip().strip('"')
        elif line.lower().startswith('hkcu,"control panel\\patterns",'):
            _, _, name, _, value = next(csv.reader([line], skipinitialspace=True))[:5]
            patterns[name] = value

    def expand(value):
        return names.get(value[1:-1].lower(), value) if value.startswith('%') and value.endswith('%') else value
    return {expand(name): expand(value) for name, value in patterns.items()}


def web_wallpaper(webvw, language):
    """Read the Web Wallpaper JPEGs and installed names from webvw.dll."""
    lang = 0x411 if language == 'ja' else 0x409
    images = {name.lower(): data for name, data in resource_payloads(webvw, 23, lang)
              if isinstance(name, str) and name.lower().endswith('.jpg')}
    for block, data in resource_payloads(webvw, 6, lang):
        if not isinstance(block, int) or block not in (188, 189):
            continue
        offset = 0
        for index in range(16):
            size = 2 * struct.unpack_from('<H', data, offset)[0]
            offset += 2
            value = data[offset:offset + size].decode('utf-16-le')
            offset += size
            if not 3000 <= (block - 1) * 16 + index <= 3011:
                continue
            source, sep, name = value.partition(';')
            if sep and name.lower().endswith('.jpg') and Path(name).name == name and '\\' not in name:
                yield source, name, images[source.lower()]


def setup_strings(raw, language):
    encoding = 'utf-16' if raw.startswith((b'\xff\xfe', b'\xfe\xff')) else (
        'cp932' if language == 'ja' else 'cp1252')
    strings = {}
    in_strings = False
    for line in raw.decode(encoding, errors='replace').splitlines():
        line = line.strip()
        if line.startswith('['):
            in_strings = line.casefold() == '[strings]'
        elif in_strings and '=' in line and not line.startswith(';'):
            key, value = line.split('=', 1)
            value = value.strip()
            strings[key.strip().casefold()] = value[1:-1] if value.startswith('"') and value.endswith('"') else value
    return strings


# urlmon.dll's names of the security zones 0 to 4 (REGINST strings).
ZONE_NAMES = ('local', 'intranet', 'trusted', 'internet', 'untrusted')


def shell_labels(assets, language):
    """Read only the text values the port uses from the media's registration resources."""
    labels = {}
    for name, keys in (
        ('setup/inseng.dll', ('dc_display', 'dc_description')),
        ('system32/occache.dll', ('str_evc_display', 'str_evc_description', 'str_evc_viewfiles')),
        ('system32/shdocvw.dll', ('desc_cachefiles', 'desc_removecachefiles', 'desc_advbuttontext',
                                 'desc_ocachefiles', 'desc_oremovecachefiles', 'desc_oadvbuttontext',
                                 'theinternet_it', 'menu_openhomepage')),
        # The security zones' names, which folder windows show in the status bar.
        ('webview/urlmon.dll', tuple(f'{kind}_{zone}' for zone in ZONE_NAMES for kind in ('name', 'desc'))),
    ):
        path = assets / name
        if not path.is_file():
            continue
        raw = named_resource(path, 'REGINST', 'REGINST', 0x411 if language == 'ja' else 0x409)
        if raw:
            strings = setup_strings(raw, language)
            labels.update({key: strings[key] for key in keys if key in strings})
    if 'str_evc_description' in labels:
        # REGINST uses nested quotes around the folder name. SetupAPI's
        # registry value on NT 5.0 contains the name without those delimiters.
        labels['str_evc_description'] = labels['str_evc_description'].replace('"', '')
    return labels


def shortcut_descriptions(assets, language):
    """Fetch the tooltips used by the shortcuts created in the prefix."""
    descriptions = {}
    if language != 'ja':
        return descriptions
    setup = assets / 'setup/syssetup.inf'
    if setup.is_file():
        strings = setup_strings(setup.read_bytes(), language)
        descriptions.update({key: strings[key] for key in ('windowsupdate_infotip', 'configureprograms_infotip')
                             if key in strings})
    resources = assets / 'system32/sp3res.dll'
    if resources.is_file():
        # String 4866, in slot 2 of the third service pack's string block 305.
        block = next((data for ident, data in resource_payloads(resources, 6, 0x411)
                      if ident == 305), None)
        if block:
            offset = 0
            for _ in range(2):
                offset += 2 + 2 * struct.unpack_from('<H', block, offset)[0]
            length = 2 * struct.unpack_from('<H', block, offset)[0]
            descriptions['browser_infotip'] = block[offset + 2:offset + 2 + length].decode('utf-16-le')
    return descriptions


def extract(source, output):
    source, output = source.resolve(strict=True), output.resolve()
    if output.exists():
        raise SystemExit(f'Refusing existing destination: {output}')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='win2k-extract-', dir=output.parent) as temp:
        root = Path(temp)
        if source.is_file():
            media = root / 'media'
            run('7z', 'x', '-y', f'-o{media}', str(source))
        else:
            media = source
        paths = sorted(p for p in media.rglob('*') if p.is_file())
        staging = output.with_name(output.name + '.part')
        if staging.exists():
            shutil.rmtree(staging)
        manifest = []
        sources = setup_sources(paths)
        renamed = media_files(paths)

        def copy_one(name, group, filename=None):
            stem, extension = name.rsplit('.', 1)
            compressed = stem + '.' + extension[:2] + '_'
            matches = [p for p in paths if p.name.lower() in (name.lower(), compressed.lower())]
            if not matches and name in sources:
                # The medium names it otherwise; it lands under NAME all the same.
                return copy_one(sources[name], group, filename)
            if not matches:
                return
            original = matches[0]
            target = staging / group / (filename or renamed.get(name, name))
            target.parent.mkdir(parents=True, exist_ok=True)
            if original.name.lower() == compressed.lower():
                stage = root / 'expanded'
                if stage.exists():
                    shutil.rmtree(stage)
                stage.mkdir()
                run('cabextract', '-q', '-d', str(stage), str(original))
                expanded = list(stage.iterdir())
                if len(expanded) != 1:
                    raise RuntimeError(f'Expected one expanded file: {original}')
                shutil.copyfile(expanded[0], target)
            else:
                shutil.copyfile(original, target)
            manifest.append({'name': str(target.relative_to(staging)),
                             'source': str(original.relative_to(media)),
                             'sha256': hashlib.sha256(target.read_bytes()).hexdigest()})

        for name, group in FILES.items():
            copy_one(name, group)
        for name in renamed:
            if name.endswith(('.wav', '.mid')):
                copy_one(name, 'media')
        for name in cursor_files(paths):
            copy_one(name, 'cursors')
        required = ['windows/explorer.exe', 'resources/setupapi.dll'] + ['system32/' + n for n in
                                                ('shell32.dll', 'browseui.dll', 'shdocvw.dll', 'shlwapi.dll')]
        missing = [n for n in required if not (staging / n).is_file()]
        if missing:
            raise SystemExit('Incomplete Windows 2000 assets: ' + ', '.join(missing))
        language = media_language(staging)
        bitmap_group = 'desktop/bitmaps'
        filenames = {path.name.casefold() for path in paths}
        for stem, localized in DESKTOP_BITMAPS.items():
            filename = localized[language != 'ja'] + '.bmp'
            original = filename if filename.casefold() in filenames else stem + '.bmp'
            copy_one(original, bitmap_group, filename)
        webvw = staging / 'system32/webvw.dll'
        templates = {}
        if webvw.is_file():
            for original, name, data in web_wallpaper(webvw, language):
                target = staging / 'desktop/wallpaper' / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
                manifest.append({'name': str(target.relative_to(staging)),
                                 'source': f'system32/webvw.dll:{original}',
                                 'sha256': hashlib.sha256(data).hexdigest()})
            # SP4 checks a template's MD5 and size. The registry represents the
            # four little-endian words of the digest as consecutive decimals.
            # Register only the .htt resources from the supplied Web View DLL.
            lang = 0x411 if language == 'ja' else 0x409
            for original, data in resource_payloads(webvw, 23, lang):
                if isinstance(original, str) and original.lower().endswith('.htt') and data:
                    digest = hashlib.md5(data, usedforsecurity=False).digest()
                    templates[''.join(map(str, struct.unpack('<4I', digest)))] = len(data)
        hive = next((path for path in paths if path.name.lower() == 'hivedef.inf'), None)
        if hive:
            target = staging / 'desktop/patterns.json'
            target.parent.mkdir(parents=True, exist_ok=True)
            data = json.dumps(desktop_patterns(hive, language), ensure_ascii=False, indent=2) + '\n'
            target.write_text(data, encoding='utf-8')
            manifest.append({'name': str(target.relative_to(staging)),
                             'source': str(hive.relative_to(media)),
                             'sha256': hashlib.sha256(data.encode('utf-8')).hexdigest()})
        # Read PE header architecture; no disassembly.
        pe = (staging / 'windows/explorer.exe').read_bytes()
        offset = int.from_bytes(pe[60:64], 'little')
        if pe[offset:offset + 6] != b'PE\0\0\x4c\x01':
            raise SystemExit('Only x86 Windows 2000 media is supported')
        (staging / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
        (staging / 'media.json').write_text(json.dumps(
            {'lang': language, 'extract_version': EXTRACT_VERSION, 'webview_templates': templates,
             'shortcut_descriptions': shortcut_descriptions(staging, language),
             'shell_labels': shell_labels(staging, language)},
            indent=2) + '\n')
        staging.rename(output)
        print(f'Extracted {len(manifest)} files ({language}) to {output}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source', type=Path, help='the Windows 2000 ISO or Windows directory')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    extract(args.source, args.output)
