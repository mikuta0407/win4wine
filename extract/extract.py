#!/usr/bin/env python3
"""Extract only from a user supplied local XP SP3 ISO or Windows directory."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'prefix'))
from media import language as media_language
import xp_components

FILES = {
    'explorer.exe': 'windows',
    **dict.fromkeys(('shell32.dll', 'browseui.dll', 'shdocvw.dll', 'shlwapi.dll',
                     'browselc.dll', 'shdoclc.dll', 'msgina.dll', 'comctl32.dll', 'linkinfo.dll', 'uxtheme.dll', 'shellstyle.dll', 'explorer.exe.manifest',
                     # Only the icons of My Documents and My Pictures are read from mydocs.dll.
                     'mydocs.dll',
                     # The login screen reads images and strings from these (greeter/).
                     'logonui.exe', 'winlogon.exe',
                     # DirectUser: draws the folder task pane (common tasks).
                     'duser.dll'), 'system32'),
    # XP's Display Properties (Themes, Desktop, Screen Saver, Appearance, Settings).
    **dict.fromkeys(('desk.cpl', 'themeui.dll', 'deskadp.dll', 'deskmon.dll', 'logon.scr'), 'cpl'),
    # XP's other screen savers, listed by the Screen Saver tab (prefix/extras.py
    # puts them in syswow64 with logon.scr, "Windows XP").
    **dict.fromkeys(('scrnsave.scr', 'ss3dfo.scr', 'ssbezier.scr', 'ssflwbox.scr', 'ssmarque.scr',
                     'ssmypics.scr', 'ssmyst.scr', 'sspipes.scr', 'ssstars.scr', 'sstext3d.scr'), 'screensavers'),
    # Icons and dialog templates of the notification area's network, battery
    # and volume icons, and the icons and texts of its hotplug balloons
    # (xp-explorer/helpers/xptray.c). And winsrv.dll, for its "End Program"
    # dialog and texts, and win32k.sys, for the "(Not Responding)" of a hung
    # window's title, a message of its message table (bridge-wm/hung.c). And
    # a connection's Properties (xp-explorer/helpers/netprops.c): netcfgx.dll's
    # TCP/IP pages and texts, and the network INFs that name the items.
    **dict.fromkeys(('stobject.dll', 'powercfg.cpl', 'batmeter.dll', 'netshell.dll', 'sndvol32.exe', 'xpsp2res.dll',
                     'hotplug.dll', 'newdev.dll', 'winsrv.dll', 'win32k.sys', 'netcfgx.dll', 'nettcpip.inf',
                     'netmscli.inf', 'netserv.inf', 'netpschd.inf'), 'tray'),
    # Internet Explorer 6 for the desktop's Internet icon, installed beside its
    # iexplore.exe (prefix/extras.py), never over Wine's system DLLs.
    **dict.fromkeys(('iexplore.exe', 'mshtml.dll', 'mshtmled.dll', 'mshtmler.dll', 'mshtml.tlb', 'jscript.dll',
                     'vbscript.dll', 'urlmon.dll', 'wininet.dll', 'mlang.dll', 'msls31.dll', 'iepeers.dll',
                     'imgutil.dll', 'pngfilt.dll', 'msrating.dll', 'dxtrans.dll', 'dxtmsft.dll',
                     'iedkcs32.dll'), 'ie'),
    # Windows Media Player 9 (and 6.4, mplayer2.exe) with the Windows Media Format
    # runtime and decoders, installed beside wmplayer.exe (prefix/extras.py).
    **dict.fromkeys(('wmplayer.exe', 'mplayer2.exe', 'wmp.dll', 'wmploc.dll', 'wmpcore.dll', 'wmpui.dll',
                     'wmpband.dll', 'wmpasf.dll', 'wmpdxm.dll', 'wmpns.dll', 'wmpcd.dll', 'wmpshell.dll',
                     'mpvis.dll', 'wmvcore.dll', 'wmasf.dll', 'wmnetmgr.dll', 'wmidx.dll', 'wmerror.dll',
                     'wmerrenu.dll', 'qasf.dll', 'msnetobj.dll', 'dxmasf.dll', 'wmadmod.dll', 'wmvdmod.dll',
                     'wmv8dmod.dll', 'wmspdmod.dll', 'mp43dmod.dll', 'msscp.dll', 'drmclien.dll',
                     'drmstor.dll', 'blackbox.dll', 'drmv2clt.dll', 'setup_wm.exe', 'unregmp2.exe',
                     'custsat.dll', 'wmp.inf'), 'wmp'),
    # XP's Regional and Language Options with its Text Services and Input
    # Languages (input.dll) and what they load, and the INFs that list XP's
    # keyboard layouts (prefix/extras.py).
    **dict.fromkeys(('intl.cpl', 'input.dll', 'syssetup.dll', 'sfcfiles.dll', 'intl.inf', 'hivesys.inf'), 'intl'),
    # XP's "Map Network Drive" and "Disconnect Network Drives" dialogs, which
    # Wine's mpr.dll asks mprui.dll for (patch 0223), and what mprui loads that
    # Wine does not have; and XP's Sharing tab, ntshrui.dll (prefix/extras.py).
    **dict.fromkeys(('mprui.dll', 'netplwiz.dll', 'netui0.dll', 'netui1.dll', 'netui2.dll', 'netrap.dll',
                     'ntshrui.dll'), 'network'),
    # XP's own settings dialogs for the Control Panel, whose changes reach the
    # Linux system through Wine patch 0249 and session/settings.c (prefix/extras.py).
    # Date and Time; Mouse and Keyboard, which load devmgr.dll (Hardware tab,
    # whose devices Wine patch 0318 matches against msmouse.inf and
    # keyboard.inf, under input.inf's USB input device; their class icons are
    # XP's setupapi.dll's, which the prefix keeps apart from Wine's);
    # Sounds and Audio Devices, which reads its devices' list from mmdriver.inf
    # (and opens Volume Control, sndvol32.exe of the tray group); System
    # Properties, whose Computer Name tab is netid.dll.
    **dict.fromkeys(('timedate.cpl', 'main.cpl', 'devmgr.dll', 'mmsys.cpl', 'mmdriver.inf', 'sysdm.cpl', 'netid.dll',
                     'msmouse.inf', 'keyboard.inf', 'input.inf', 'setupapi.dll'), 'settings'),
    # XP's Network Connections folder (netshell.dll and netcfgx.dll of the tray
    # group) and what netshell.dll loads that Wine does not have: the wired
    # and wireless authentication DLLs of SP3 (prefix/extras.py).
    **dict.fromkeys(('dot3api.dll', 'dot3dlg.dll', 'onex.dll', 'eappcfg.dll', 'eappprxy.dll', 'wzcsapi.dll'),
                    'connections'),
    # XP's "Enter Network Password" dialog, whose banner of keys the permission
    # prompt draws (greeter/permission.c).
    'credui.dll': 'credui',
    # XP's Printers and Faxes: its folder, queue and property windows, which
    # Wine's printui.dll does not have (prefix/extras.py).
    **dict.fromkeys(('printui.dll', 'compstui.dll'), 'print'),
    # XP's registry defaults (sounds, Explorer settings, file types and their
    # icons), read by prefix/extras.py.
    **dict.fromkeys(('hivedef.inf', 'hivesft.inf', 'hivecls.inf'), 'inf'),
    # XP's proxies for the shell's COM interfaces. Taskbar Properties' Customize
    # Notifications reaches the notification area through two that Wine's lacks.
    'actxprxy.dll': 'com',
    # Image thumbnails and previews in folder windows (and Windows Picture and Fax Viewer).
    'shimgvw.dll': 'shell',
    # XP's Photo Printing Wizard, Picture Tasks' "Print pictures" (prefix/extras.py).
    'photowiz.dll': 'shell',
    # XP's Windows Classic theme for Display Properties (CLASSIC.THE_ on the CD).
    'classic.the': 'themes',
    **dict.fromkeys(('tahoma.ttf', 'tahomabd.ttf', 'msgothic.ttc', 'marlett.ttf',
                     'trebuc.ttf', 'trebucbd.ttf', 'trebucit.ttf', 'trebucbi.ttf', 'arial.ttf'), 'fonts'),
    'luna.msstyles': 'themes/Luna', 'luna.theme': 'themes',
    # XP's default wallpaper and its 23 default user account pictures (48x48).
    'bliss.jpg': 'web/wallpaper',
    # Only the cursors are read from user32.dll (greeter/cursors.c); it is kept out of
    # system32, whose DLLs prefix/create.py copies into the prefix.
    'user32.dll': 'resources',
    **dict.fromkeys(('airplane.bmp', 'astro.bmp', 'beach.bmp', 'butterfl.bmp', 'car.bmp', 'cat.bmp',
                     'chess.bmp', 'dirtbike.bmp', 'dog.bmp', 'drip.bmp', 'duck.bmp', 'fish.bmp',
                     'frog.bmp', 'guitar.bmp', 'horses.bmp', 'kick.bmp', 'liftoff.bmp', 'palmtree.bmp',
                     'pnkflowr.bmp', 'redflowr.bmp', 'skater.bmp', 'snwflake.bmp', 'soccer.bmp'), 'pictures'),
    # XP's database components, which many programs of its time expect: ADO and
    # OLE DB (MDAC 2.8, as MDAC.INF lists them), DAO and the Jet 4.0 engine
    # (prefix/extras.py).
    **dict.fromkeys(('msado15.dll', 'msader15.dll', 'msador15.dll', 'msadomd.dll', 'msadox.dll', 'msadrh15.dll',
                     'msjro.dll', 'msado20.tlb', 'msado21.tlb', 'msado25.tlb', 'msado26.tlb', 'msado27.tlb',
                     'msadce.dll', 'msadcer.dll', 'msadcf.dll', 'msadcfr.dll', 'msadco.dll', 'msadcor.dll',
                     'oledb32.dll', 'oledb32r.dll', 'msdadc.dll', 'msdaenum.dll', 'msdaer.dll', 'msdaosp.dll',
                     'msdaps.dll', 'msdasc.dll', 'msdasql.dll', 'msdasqlr.dll', 'msdatt.dll', 'msdaurl.dll',
                     'msxactps.dll', 'msdatl3.dll', 'msdart.dll', 'dao360.dll', 'msjet40.dll',
                     'msjetoledb40.dll', 'msjint40.dll', 'msjter40.dll', 'msjtes40.dll', 'mswstr10.dll',
                     'mswdat10.dll', 'msrd2x40.dll', 'msrd3x40.dll', 'msrepl40.dll', 'msexch40.dll',
                     'msexcl40.dll', 'msltus40.dll', 'mspbde40.dll', 'mstext40.dll', 'msxbde40.dll',
                     'expsrv.dll', 'vbajet32.dll'), 'data'),
    # XP's accessories and games: the INFs of its optional components, from which
    # copy_accessories() takes the files they install (prefix/xp_components.py).
    **dict.fromkeys((*xp_components.COMPONENTS, xp_components.SYSSETUP), 'accessories'),
    # XP's General MIDI sound set (Roland GS), for MIDI and DirectMusic.
    'gm.dls': 'midi',
    'blue_ss.dll': 'themes/Luna/Shell/NormalColor',
    'home_ss.dll': 'themes/Luna/Shell/Homestead',
    'metal_ss.dll': 'themes/Luna/Shell/Metallic',
}

# Western XP fonts where Japanese XP uses MS UI Gothic: the Luna theme's
# Franklin Gothic Medium (Start panel), the Welcome screen's Arial with its
# bold and italic faces, Microsoft Sans Serif behind MS Shell Dlg, and the
# console's raster Terminal fonts, which Wine does not have.
WESTERN_FONTS = dict.fromkeys(('framd.ttf', 'framdit.ttf', 'arialbd.ttf', 'arialbi.ttf', 'ariali.ttf',
                               'micross.ttf', 'vgaoem.fon'), 'fonts')
# Japanese XP's MS Mincho (MS 明朝), which Japanese programs and documents ask
# for; without it Wine gave them a font without Japanese.
JAPANESE_FONTS = {'msmincho.ttc': 'fonts'}
LANGUAGE_FILES = {'en': WESTERN_FONTS, 'de': {**WESTERN_FONTS, 'vga850.fon': 'fonts'}, 'ja': JAPANESE_FONTS}

# The service pack's cabinet, which holds the files that SP3 added and the
# medium has nowhere else (wzcsapi.dll).
SERVICE_PACK_CAB = 'sp3.cab'
# Files that XP's setup installs under another name (LAYOUT.INF).
RENAMED = {'classic.the': 'Windows Classic.theme'}
# Groups a later version added; setup.sh adds them to an earlier extraction (--only).
ADDED_GROUPS = ('cpl', 'tray', 'ie', 'wmp', 'inf', 'shell', 'media', 'duser', 'intl', 'themes',
                'screensavers', 'com', 'network', 'credui', 'print', 'settings', 'connections', 'fonts', 'data', 'accessories',
                'midi')


def setup_sources(paths):
    """{installed name: name on the medium} for the files that TXTSETUP.SIF
    installs under another name (Japanese XP's xpsp2res.dll is SPRT0411.DLL)."""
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
    """XP's sounds: what LAYOUT.INF installs into %windir%\\Media (directory 26),
    with the names setup gives them ("Windows XP Start.wav")."""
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
            if name.lower().endswith('.wav') and len(fields) > 7 and fields[7] == '26':
                files[name.lower()] = fields[10] if len(fields) > 10 else ''
    renamed = {}
    for name, rename in files.items():
        key = rename.strip('%').lower()
        renamed[name] = strings.get(key, name) if rename.startswith('%') else (rename or name)
    return renamed


def missing_groups(output):
    """The ADDED_GROUPS an extraction made before them lacks."""
    def has(paths):
        return all((output / path).exists() for path in ((paths,) if isinstance(paths, str) else paths))
    checks = {'cpl': 'cpl/desk.cpl',
              'tray': ('tray/hotplug.dll', 'tray/winsrv.dll', 'tray/win32k.sys', 'tray/netcfgx.dll', 'tray/nettcpip.inf'),
              'ie': 'ie/iexplore.exe', 'wmp': 'wmp/wmplayer.exe', 'inf': 'inf/hivecls.inf', 'shell': ('shell/shimgvw.dll', 'shell/photowiz.dll'),
              'media': 'media', 'duser': 'system32/duser.dll', 'intl': 'intl/input.dll',
              'themes': 'themes/Windows Classic.theme', 'screensavers': 'screensavers/ssstars.scr',
              'com': 'com/actxprxy.dll', 'network': 'network/ntshrui.dll', 'credui': 'credui/credui.dll',
              'print': ('print/printui.dll', 'print/compstui.dll'), 'settings': ('settings/timedate.cpl', 'settings/main.cpl', 'settings/devmgr.dll',
                           'settings/mmsys.cpl', 'settings/mmdriver.inf', 'settings/sysdm.cpl', 'settings/netid.dll',
                           'settings/msmouse.inf', 'settings/keyboard.inf', 'settings/input.inf',
                           'settings/setupapi.dll'),
              'connections': tuple(f'connections/{name}' for name, group in FILES.items() if group == 'connections'),
              'fonts': tuple(f'fonts/{name}' for name in language_files(output)),
              'data': ('data/msado15.dll', 'data/msjet40.dll', 'data/msjetoledb40.dll'),
              'accessories': ('accessories/accessor.inf', 'accessories/mspaint.exe', 'accessories/appwiz.cpl',
                              'accessories/eudcedit.exe', 'accessories/banana.ani'),
              'midi': 'midi/gm.dls'}
    return [group for group in ADDED_GROUPS if not has(checks[group])]


def language_files(output):
    """The files of the extraction's language (LANGUAGE_FILES), or none when it is not known."""
    try:
        return LANGUAGE_FILES.get(media_language(output), {})
    except (OSError, ValueError, SystemExit):
        return {}


def run(*args):
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)

def extract(source, output, only=None):
    source, output = source.resolve(strict=True), output.resolve()
    if output.exists() and not only:
        raise SystemExit(f'Refusing existing destination: {output}')
    with tempfile.TemporaryDirectory(prefix='xp-extract-') as temp:
        root = Path(temp)
        if source.is_file():
            media = root / 'media'
            run('7z', 'x', '-y', f'-o{media}', str(source))
        else:
            media = source
        paths = sorted(p for p in media.rglob('*') if p.is_file())
        output.mkdir(parents=True, exist_ok=bool(only))
        manifest = []
        sources = setup_sources(paths)
        def copy(files):
            for name, group in files.items():
                copy_one(name, group)
        def copy_one(name, group):
            stem, extension = name.rsplit('.', 1)
            compressed = stem + '.' + extension[:2] + '_'
            matches = [p for p in paths if p.name.lower() in (name, compressed)]
            if not matches and name in sources:
                # The medium names it otherwise; it lands under NAME all the same.
                RENAMED.setdefault(sources[name], name)
                return copy_one(sources[name], group)
            # System32 controls v5 must not accidentally be replaced with SxS v6.
            matches.sort(key=lambda p: (any(s.lower() in ('winsxs', 'asms') for s in p.parts), len(p.parts)))
            if not matches:
                return from_cabinet(name, group)
            original = matches[0]
            # The accessories keep their names on the CD, which their INFs name.
            renamed = name if group == 'accessories' else RENAMED.get(name, name)
            target = output / group / ('shellstyle.dll' if name.endswith('_ss.dll') else renamed)
            target.parent.mkdir(parents=True, exist_ok=True)
            if original.name.lower() == compressed:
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
            manifest.append({'name': str(target.relative_to(output)),
                             'source': str(original.relative_to(media)),
                             'sha256': hashlib.sha256(target.read_bytes()).hexdigest()})
        def from_cabinet(name, group):
            cabinet = next((p for p in paths if p.name.lower() == SERVICE_PACK_CAB), None)
            if not cabinet:
                return
            stage = root / 'cabinet'
            if stage.exists():
                shutil.rmtree(stage)
            stage.mkdir()
            subprocess.run(['cabextract', '-q', '-F', name, '-d', str(stage), str(cabinet)],
                           check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            expanded = [p for p in stage.iterdir() if p.name.lower() == name]
            if not expanded:
                return
            target = output / group / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(expanded[0], target)
            manifest.append({'name': str(target.relative_to(output)),
                             'source': f'{cabinet.relative_to(media)}:{name}',
                             'sha256': hashlib.sha256(target.read_bytes()).hexdigest()})
        def copy_accessories():
            folder = output / 'accessories'
            infs = {name: xp_components.read(folder / name)
                    for name in (*xp_components.COMPONENTS, xp_components.SYSSETUP) if (folder / name).is_file()}
            for name in xp_components.source_files(infs):
                copy_one(name, 'accessories')
        sounds = media_files(paths)
        RENAMED.update(sounds)
        if only:
            # Add groups of files to assets extracted before they existed.
            groups = set(only)
            group_files = {name: group for name, group in FILES.items() if group in groups}
            if 'duser' in groups:
                group_files['duser.dll'] = 'system32'
            if 'media' in groups:
                group_files.update(dict.fromkeys(sounds, 'media'))
            if 'fonts' in groups:
                group_files.update(language_files(output))
            copy(group_files)
            if 'accessories' in groups:
                copy_accessories()
            listed = output / 'manifest.json'
            old = json.loads(listed.read_text()) if listed.is_file() else []
            names = {entry['name'] for entry in manifest}
            listed.write_text(json.dumps([e for e in old if e['name'] not in names] + manifest, indent=2) + '\n')
            print(f'Extracted {len(manifest)} files ({", ".join(only)}) to {output}')
            return
        copy(FILES)
        copy_accessories()
        copy(dict.fromkeys(sounds, 'media'))
        for original in paths:
            if original.name.lower() != 'shellstyle.dll':
                continue
            parent = original.parent.name.lower()
            if parent not in ('normalcolor', 'homestead', 'metallic'):
                continue
            target = output / 'themes/Luna/Shell' / parent / 'shellstyle.dll'
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(original, target)
            manifest.append({'name': str(target.relative_to(output)),
                             'source': str(original.relative_to(media)),
                             'sha256': hashlib.sha256(target.read_bytes()).hexdigest()})
        # Keep SxS material separate, including its assembly identity manifest.
        for p in paths:
            if p.name.lower() not in ('comctl32.dll', 'comctl32.dl_', 'controls.man'):
                continue
            if not any(s.lower() in ('asms', 'winsxs') for s in p.parts):
                continue
            dest = output / 'sxs' / str(p.relative_to(media)).lower()
            if p.name.lower() == 'comctl32.dl_':
                dest = dest.with_name('comctl32.dll')
                stage = root / 'sxs-expanded'
                if stage.exists():
                    shutil.rmtree(stage)
                stage.mkdir()
                run('cabextract', '-q', '-d', str(stage), str(p))
                source_file = next(stage.iterdir())
            else:
                source_file = p
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source_file, dest)
            manifest.append({'name': str(dest.relative_to(output)), 'source': str(p.relative_to(media)),
                             'sha256': hashlib.sha256(dest.read_bytes()).hexdigest()})
        # Installed XP keeps manifests in WinSxS/Manifests, separate from DLLs.
        for original in paths:
            if original.suffix.lower() != '.manifest' or original.parent.name.lower() != 'manifests':
                continue
            if not any(part.lower() == 'winsxs' for part in original.parts):
                continue
            try:
                identity = ET.parse(original).getroot().find('{urn:schemas-microsoft-com:asm.v1}assemblyIdentity')
            except ET.ParseError:
                continue
            if identity is None or identity.get('name', '').lower() != 'microsoft.windows.common-controls':
                continue
            # Match the actual sibling assembly folder without inferring its hash.
            assembly_name = original.stem.lower()
            siblings = [folder for folder in original.parent.parent.iterdir()
                        if folder.is_dir() and folder.name.lower() == assembly_name]
            if not siblings:
                continue
            target = output / 'sxs' / str(siblings[0].relative_to(media)).lower() / 'controls.man'
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(original, target)
            manifest.append({'name': str(target.relative_to(output)),
                             'source': str(original.relative_to(media)),
                             'sha256': hashlib.sha256(target.read_bytes()).hexdigest()})
        required = ['windows/explorer.exe'] + ['system32/' + n for n in ('shell32.dll', 'browseui.dll', 'shdocvw.dll', 'shlwapi.dll')]
        missing = [n for n in required if not (output / n).is_file()]
        if missing:
            raise SystemExit('Incomplete XP assets: ' + ', '.join(missing))
        language = media_language(output)
        copy(LANGUAGE_FILES.get(language, {}))
        # Read PE header architecture; no disassembly.
        pe = (output / 'windows/explorer.exe').read_bytes()
        offset = int.from_bytes(pe[60:64], 'little')
        if pe[offset:offset+6] != b'PE\0\0\x4c\x01':
            raise SystemExit('Only x86 XP media is supported')
        (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
        print(f'Extracted {len(manifest)} files ({language}) to {output}')

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, nargs='?', help='the XP ISO or Windows directory')
    parser.add_argument('output', type=Path)
    parser.add_argument('--only', metavar='GROUP', action='append', choices=ADDED_GROUPS,
                        help='add only this group of files to an existing extraction (repeatable)')
    parser.add_argument('--missing', action='store_true', help='print the groups an existing extraction lacks')
    args = parser.parse_args()
    if args.missing:
        print(' '.join(missing_groups(args.output.resolve())))
        raise SystemExit
    if not args.source:
        parser.error('the XP media is needed')
    extract(args.source, args.output, args.only)
