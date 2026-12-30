// Package extractwin2k is `w4w extract-win2k`:
// extract only from a user supplied local Windows 2000 SP4 ISO or Windows
// directory.
package extractwin2k

import (
	"crypto/md5"
	"encoding/binary"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pe"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

const description = `Extract only from a user supplied local Windows 2000 SP4 ISO or Windows directory.

  w4w extract-win2k SOURCE OUTPUT

SOURCE is the ISO or an installed Windows 2000 directory (its WINNT folder).
The medium's files are mostly in I386, each compressed on its own (the last
letter of the extension replaced by "_"); TXTSETUP.SIF says the name setup
installs a file under when the medium names it otherwise, and LAYOUT.INF
which sounds it installs into the Media folder. Only the files that the
Windows 2000 shell prefix uses are kept (w4w win2k). Nothing is
downloaded; the ISO and the extracted files stay on this machine.
`

// The power component: the Power Options applet and the battery meter it
// takes its battery page from. The power profile library stays Wine's
// builtin powrprof (Wine patch dlls-power-options-to-linux gives it the schemes).
const (
	powerApplet  = "powercfg.cpl"
	powerBattery = "batmeter.dll"
)

// ExtractVersion is EXTRACT_VERSION: bump when the extracted files change;
// setup.sh then extracts again.
const ExtractVersion = 50

type bitmap struct{ stem, ja, en string }

// desktopBitmaps are the bitmaps installed in %SystemRoot%. The Japanese
// names and source files were paired by hash against the installed SP4
// system.
var desktopBitmaps = []bitmap{
	{"blulac16", "青いレース編み 16", "Blue Lace 16"},
	{"bubbles", "シャボン", "Bubbles"},
	{"coffeebn", "珈琲カップ", "Coffee Bean"},
	{"feather", "羽毛", "FeatherTexture"},
	{"gonefish", "フィッシング", "Gone Fishing"},
	{"grnstone", "グリーン ストーン", "Green Stone"},
	{"prairie", "大草原の風", "Prairie Wind"},
	{"rhody", "しゃくなげ", "Rhododendron"},
	{"rvrsumid", "隅田川", "River Sumida"},
	{"santafe", "サンタフェ", "Santa Fe Stucco"},
	{"zapotec", "サポテック織り", "Zapotec"},
}

type file struct{ name, group string }

func group(g, name string) []file { return []file{{name, g}} }

func keys(names ...string) []string { return names }

func fromKeys(names []string, g string) []file {
	out := make([]file, len(names))
	for i, n := range names {
		out[i] = file{n, g}
	}
	return out
}

func concat(lists ...[]file) []file {
	var out []file
	for _, l := range lists {
		out = append(out, l...)
	}
	return out
}

// files is FILES: each file and the group (folder) it goes to, in order.
var files = concat(
	group("setup", "hivedef.inf"), group("setup", "hivesft.inf"), group("setup", "hivesys.inf"),
	// The file types (`w4w win2k`).
	group("setup", "hivecls.inf"),
	group("setup", "syssetup.inf"), group("setup", "inseng.dll"),
	// The Accessibility component, installed by default: the mouse
	// pointer schemes and their cursor files (cursor_files()).
	group("setup", "optional.inf"),
	// The default network components' INFs: TCP/IP (with NetBIOS over
	// TCP/IP), Client for Microsoft Networks and File and Printer Sharing,
	// which `w4w win2k` installs as Windows 2000's setup does.
	group("setup", "nettcpip.inf"), group("setup", "netmscli.inf"), group("setup", "netserv.inf"),
	// The Hardware tab's mice and keyboards (`w4w win2k`).
	group("setup", "msmouse.inf"), group("setup", "keyboard.inf"), group("setup", "input.inf"),
	group("windows", "explorer.exe"),
	// The Getting Started program the Start menu names;
	// setup installs it beside explorer.exe.
	group("windows", "welcome.exe"),
	// The Component Services console lives in its own
	// subdirectory of the system directory.
	group("system32-com", "comexp.msc"),
	fromKeys(keys("shell32.dll", "browseui.dll", "shdocvw.dll", "shlwapi.dll",
		"browselc.dll", "shdoclc.dll", "msgina.dll", "comctl32.dll", "linkinfo.dll",
		// The desktop wallpapers also live in webvw's resources.
		"webvw.dll",
		// Only the icons of My Documents and My Pictures are read from mydocs.dll.
		"mydocs.dll",
		// The control panel applets' own imports: intl.cpl
		// needs syssetup (which itself needs sfcfiles),
		// main.cpl and mmsys.cpl need devmgr, powercfg.cpl
		// needs batmeter (and powrprof, Wine's builtin with
		// patch dlls-power-options-to-linux). Without the
		// files the loader refuses the applet and the
		// panel silently shows no item for it (measured
		// in the shell log).
		"syssetup.dll", "devmgr.dll", "dmocx.dll", "netid.dll", powerBattery, "sfcfiles.dll",
		// sysdm.cpl hides the Driver Signing button without this DLL.
		"sigtab.dll",
		// joy.cpl (the game controllers applet) is an MFC
		// application and imports the Unicode MFC 4.2 runtime.
		"mfc42u.dll",
		// The ODBC applet is a pair with its driver
		// manager: odbccp32.cpl loads odbccp32.dll, whose
		// DllMain in turn loads its resource DLL
		// odbcint.dll from the same directory and fails
		// (ERROR_DLL_INIT_FAILED) without it.
		"odbccp32.dll", "odbcint.dll",
		// The control panel's namespace items are classes
		// of their own: the Scheduled Tasks folder is
		// mstask.dll's, Network and Dial-up Connections is
		// netshell.dll's, the Fonts folder is fontext.dll's,
		// and Users and Passwords is launched from
		// netplwiz.dll (its icon is read from there too).
		// A default Windows 2000 install has all four in
		// system32; `w4w win2k` registers the classes.
		"mstask.dll", "netshell.dll", "fontext.dll", "netplwiz.dll",
		// The Printers folder is shell32's, but it is
		// built on printui.dll's folder API (hFolder-
		// Register, bFolderEnumPrinters, the change
		// notification pair), which itself drives
		// ntprint.dll. Wine's printui and ntprint are
		// stubs whose entry points abort the caller, and
		// the genuine shell calls them during ordinary
		// folder operation (measured: opening the control
		// panel or the Printers folder killed the shell).
		"printui.dll", "ntprint.dll",
		// Network drives: Wine's mpr.dll shows mprui.dll's
		// Map Network Drive and Disconnect dialogs (patch
		// mpr-external-connect-dialogs), which load the LAN Manager libraries.
		"mprui.dll", "netui0.dll", "netui1.dll", "netui2.dll", "netrap.dll",
		// The Sharing tab of folders and drives.
		"ntshrui.dll",
		// Support files the applets look for in the
		// system directory when they open (all three are
		// in TXTSETUP.SIF's system32 list): inetcpl.cpl's
		// dialog templates live in its MUI satellite
		// inetcplc.dll -- without it the Internet Options
		// sheet opens with no pages at all; joy.cpl reads
		// its controller definitions from gcdef.dll and
		// loads the virtual joystick driver vjoy.dll;
		// mmsys.cpl's drivers page is built from
		// mmdriver.inf, whose absence it reports on open.
		"inetcplc.dll", "gcdef.dll", "vjoy.dll", "mmdriver.inf",
		// A pure resource DLL: the Start menu's Set Program
		// Access and Defaults shortcut takes its icon from
		// it (sp3res.dll,-1505). It is never loaded as code.
		"sp3res.dll",
		// The programs the Start menu names, with the
		// companions they load from the system
		// directory (cards.dll is the card library
		// sol.exe and freecell.exe share), and the
		// management console with its documents.
		"accwiz.exe", "calc.exe", "cards.dll", "cdplayer.exe", "charmap.exe", "cleanmgr.exe", "cmd.exe", "eudcedit.exe", "freecell.exe", "magnify.exe", "mmc.exe", "mobsync.exe", "mspaint.exe", "notepad.exe", "ntbackup.exe", "odbcad32.exe", "osk.exe", "sndrec32.exe", "sndvol32.exe", "sol.exe", "taskmgr.exe", "tlntadmn.exe", "utilman.exe", "winmine.exe", "wupdmgr.exe", "compmgmt.msc", "devmgmt.msc", "dfrg.msc", "eventvwr.msc", "perfmon.msc", "secpol.msc", "services.msc",
		// The consoles' snap-in libraries and the
		// icons their shortcuts name (the defragmenter
		// pair, the event viewer's, the management
		// snap-ins, the performance monitor control),
		// and the console host's own manager library.
		"DfrgRes.dll", "dfrgsnap.dll", "dfrgui.dll", "dfrgfat.exe",
		"dfrgntfs.exe", "els.dll", "filemgmt.dll",
		"mmcbase.dll", "mmcndmgr.dll", "mycomput.dll", "sysmon.ocx", "wsecedit.dll",
		// Windows Media Player 6.4's system side: the
		// player executable in Program Files imports
		// msdxm.ocx directly, and the OCX drives the
		// ASF/DirectShow runtime (dxmasf, strmdll,
		// asfsipc), the DRM pair and the DirectShow
		// codec filters. mplayer2.inf is the component's
		// own setup INF; `w4w win2k` installs it
		// into the INF directory.
		"msdxm.ocx", "dxmasf.dll", "strmdll.dll", "asfsipc.dll",
		"drmclien.dll", "drmstor.dll", "dxmrtp.dll", "msdxmlc.dll",
		"winstrm.dll", "l3codecx.ax", "mpg4ds32.ax", "mplayer2.inf",
		// The Regional Options applet reads its locale
		// and language-group lists from intl.inf, whose
		// [Version] names layout.inf as its layout file:
		// SetupOpenAppendInfFileW fails without layout.inf
		// and the applet then shows both lists empty
		// (measured 2026-11-17). `w4w win2k` installs
		// both into the INF directory, like mplayer2.inf.
		"intl.inf", "layout.inf",
		// Display Properties' Font Size list (Settings,
		// Advanced, General) reads its Small Fonts and
		// Large Fonts entries from font.inf [Font Sizes];
		// without it the list holds only Other.
		"font.inf",
		// Companions the staged programs import from
		// the system directory (an import sweep over
		// every staged binary found these; without them
		// the loader refuses the program: charmap needs
		// getuname, the console host and its manager
		// need msvcp50, osk needs msswch, magnify needs
		// mag_hook, ntbackup needs ntmsapi, mobsync its
		// own dll, the security snap-in scecli,
		// HyperTerminal hypertrm, the connection wizard
		// inetcfg, Outlook Express msoeacct/msoert2,
		// the Kodak viewers oieng400/imgcmn, and
		// winlogon profmap).
		"getuname.dll", "msvcp50.dll", "msswch.dll", "mag_hook.dll",
		"ntmsapi.dll", "mobsync.dll", "scecli.dll", "hypertrm.dll",
		"inetcfg.dll", "msoeacct.dll", "msoert2.dll", "oieng400.dll",
		"imgcmn.dll", "profmap.dll",
		// The resource libraries Outlook Express's
		// account manager and mail engine load by name
		// at run time (an import sweep cannot see
		// them; without acctres.dll the account
		// manager cannot initialize and msimn.exe
		// refuses to start).
		"acctres.dll", "inetres.dll",
		// The identity manager Outlook Express
		// enumerates and logs on the user's identity
		// through (Wine's is a stub: its enumeration
		// and logon functions return not-implemented
		// and msoe.dll aborts its initialization).
		"msident.dll", "msidntld.dll", "icfgnt5.dll",
		// The group policy snap-in's family (its
		// console, secpol.msc, names the snap-in's
		// CLSID; the snap-in and its policy engines
		// live here), the Component Services snap-in's
		// COM+ family, and Outlook Express's mail
		// engine, whose registration the prefix plants
		// (msoe.dll loads it through that registration,
		// not through an import).
		"gpedit.dll", "gptext.dll", "fdeploy.dll", "appmgmts.dll",
		"scesrv.dll", "gpedit.msc",
		"catsrv.dll", "catsrvut.dll", "catsrvps.dll", "mfcsubs.dll", "comsnap.dll",
		"clbcatq.dll", "clbcatex.dll", "colbact.dll", "comrepl.dll",
		"comuid.dll", "mtxclu.dll", "msdtcui.dll", "msdtclog.dll",
		"msdtcprx.dll", "mfc42.dll",
		"mtxex.dll", "mtxlegih.dll", "inetcomm.dll",
		// Disk Cleanup's handlers, which cleanmgr.exe
		// CoCreates out of the VolumeCaches registrations
		// (no staged binary imports them, so an import
		// sweep cannot see them): dataclen.dll is the
		// data-driven cleaner, the Compress old files
		// and Content Indexer cleaners and their
		// property bags; occache.dll is the Downloaded
		// Program Files cleaner (measured 2026-11-17).
		"dataclen.dll", "occache.dll",
		// The task tray's residents, started by name
		// and by registration rather than by import:
		// internat.exe (the input indicator) and its
		// icon library indicdll.dll, and the shell's
		// delay-loaded service objects stobject.dll
		// (SysTray) and webcheck.dll (WebCheck); the
		// third, in netshell.dll, is staged above.
		"internat.exe", "indicdll.dll", "stobject.dll",
		"webcheck.dll",
		// The device setup classes' own modules: the
		// class keys' Installer32 and EnumPropPages32
		// values name them (measured on the reference
		// guest, astra-bitmap1201-pkg/
		// guest-classkey.decoded.txt), and the class
		// image list resolves a non-negative Icon
		// value through the Installer32 module (Q6).
		// batt.dll is the battery class installer,
		// mdminst.dll the modem class installer,
		// netcfgx.dll the network class installer
		// and property pages, sti_ci.dll the
		// imaging class installer, msports.dll the
		// ports class installer. storprop.dll (the
		// storage property pages and the CD-ROM
		// class installer) is not on the medium
		// outside DRIVER.CAB, which this extractor
		// does not open; that module is a known
		// gap, and the class keys name it anyway
		// (`w4w win2k`'s classKeys).
		"batt.dll", "mdminst.dll", "netcfgx.dll",
		"sti_ci.dll", "msports.dll",
		// The logon screen's strings are read from winlogon.exe (greeter/).
		"winlogon.exe",
		// Display Properties' Effects tab (plustab.dll) and the
		// Adapter, Monitor and Troubleshooting pages of its
		// Advanced dialog (deskadp, deskmon, deskperf), which
		// hivesft.inf registers as desk.cpl's extensions.
		"plustab.dll", "deskadp.dll", "deskmon.dll", "deskperf.dll",
		// The console windows' Properties and Defaults, which Wine's
		// conhost opens (patch conhost-rundll32-windows-property-sheet).
		"console.dll"), "system32"),
	// The control panel applets of a default Windows 2000 Professional
	// install, and its logon screen saver. `w4w win2k` stages them
	// and overrides Wine's same-named builtins to the genuine files.
	fromKeys(keys("access.cpl", "appwiz.cpl", "desk.cpl", "hdwwiz.cpl",
		"inetcpl.cpl", "intl.cpl", "irprops.cpl", "joy.cpl",
		"main.cpl", "mmsys.cpl", "ncpa.cpl", "odbccp32.cpl",
		powerApplet, "sticpl.cpl", "sysdm.cpl",
		"telephon.cpl", "timedate.cpl", "wuaucpl.cpl",
		"logon.scr"), "cpl"),
	// The full font set of a genuine install: every file its Fonts
	// registry key names (measured in the reference install's own
	// export), plus marlett.ttf and app932.fon, which the system
	// loads by file name with no registry entry, and the bitmap
	// fonts of both font sizes that its Fonts folder holds
	// unregistered: switching between Small and Large Fonts
	// copies them from font.inf unless they are already there,
	// and asks for the CD when they are not. Anything the
	// shell or an application names that is missing here renders
	// in a host substitute with different glyphs.
	fromKeys(keys("8514fix.fon", "8514oem.fon", "8514sys.fon", "app850.fon", "app932.fon", "arial.ttf", "arialbd.ttf", "arialbi.ttf", "ariali.ttf", "ariblk.ttf", "cga40850.fon", "cga40woa.fon", "cga80850.fon", "cga80woa.fon", "comic.ttf", "comicbd.ttf", "cour.ttf", "courbd.ttf", "courbi.ttf", "coure.fon", "courf.fon", "couri.ttf", "dosapp.fon", "ega40850.fon", "ega40woa.fon", "ega80850.fon", "ega80woa.fon", "georgia.ttf", "georgiab.ttf", "georgiai.ttf", "georgiaz.ttf", "impact.ttf", "j8514fix.fon", "j8514oem.fon", "j8514sys.fon", "jsmalle.fon", "jsmallf.fon", "jvgafix.fon", "jvgasys.fon", "l_10646.ttf", "lucon.ttf", "marlett.ttf", "micross.ttf", "modern.fon", "msgothic.ttc", "msmincho.ttc", "pala.ttf", "palab.ttf", "palabi.ttf", "palai.ttf", "roman.fon", "script.fon", "serife.fon", "seriff.fon", "smalle.fon", "smallf.fon", "sserife.fon", "sseriff.fon", "symbol.ttf", "symbole.fon", "tahoma.ttf", "tahomabd.ttf", "times.ttf", "timesbd.ttf", "timesbi.ttf", "timesi.ttf", "trebuc.ttf", "trebucbd.ttf", "trebucbi.ttf", "trebucit.ttf", "verdana.ttf", "verdanab.ttf", "verdanai.ttf", "verdanaz.ttf", "vga850.fon", "vga860.fon", "vga863.fon", "vga865.fon", "vga932.fon", "vgafix.fon", "vgaoem.fon", "vgasys.fon", "webdings.ttf", "wingding.ttf"), "fonts"),
	// Only the cursors are read from user32.dll (greeter/cursors.py); it is kept out of
	// system32, whose DLLs `w4w win2k` copies into the prefix.
	group("resources", "user32.dll"),
	// Read class and status icons as resources, never as system SetupAPI code.
	group("resources", "setupapi.dll"),
	// The desktop's browser icon is read from the local module as data.
	group("resources", "mshtml.dll"),
	// The icons of pages, pictures, sounds and videos.
	group("resources", "iexplore.exe"), group("resources", "quartz.dll"),
	// The screen savers a Windows 2000 Professional setup installs (its
	// LAYOUT.INF), besides logon.scr in the cpl group. `w4w win2k`
	// puts them where the Screen Saver tab looks, as the XP shell does.
	fromKeys(keys("scrnsave.scr", "ss3dfo.scr", "ssbezier.scr", "ssflwbox.scr", "ssmarque.scr",
		"ssmaze.scr", "ssmyst.scr", "sspipes.scr", "ssstars.scr", "sstext3d.scr"),
		"screensavers"),
	// The Explorer Web View uses the matching HTML engine from this medium.
	fromKeys(keys("urlmon.dll", "wininet.dll", "mshtmled.dll", "jscript.dll",
		"vbscript.dll", "msls31.dll", "mlang.dll", "mshtml.tlb"), "webview"),
	// The Program Files applications the Start menu names, each
	// with its whole folder as a genuine install has it
	// (measured in the reference install's own listing): the
	// programs load their companions from beside themselves.
	fromKeys(keys("laprxy.dll", "logagent.exe", "mplayer2.exe", "npds.zip", "npdsplay.dll", "npwmsdrm.dll"), "program-files/Windows Media Player"),
	fromKeys(keys("dialer.exe", "htrn_jis.dll", "hypertrm.exe"), "program-files/Windows NT"),
	fromKeys(keys("wordpad.exe"), "program-files/Windows NT/Accessories"),
	fromKeys(keys("kodakimg.exe", "kodakprv.exe"), "program-files/Windows NT/Accessories/ImageVue"),
	fromKeys(keys("IEFILES5.INF", "IEINFO5.MOF", "IEINFO5.OCX", "msinfo32.dll", "msinfo32.exe", "msinfo32.msc"), "program-files/Common Files/Microsoft Shared/MSInfo"),
	fromKeys(keys("directdb.dll", "wab32.dll", "wab32res.dll"), "program-files/Common Files/System"),
	fromKeys(keys("icwconn.dll", "icwconn1.exe", "icwconn2.exe", "icwdl.dll", "icwhelp.dll", "icwip.dun", "icwres.dll", "icwrmind.exe", "icwtutor.exe", "icwutil.dll", "icwx25a.dun", "icwx25b.dun", "icwx25c.dun", "inetwiz.exe", "isignup.exe", "msicw.isp", "msn.isp", "phone.icw", "phone.ver", "state.icw", "support.icw", "trialoc.dll"), "program-files/Internet Explorer/Connection Wizard"),
	fromKeys(keys("Blip.wav", "callcont.dll", "cb32.exe", "conf.exe", "confmrsl.dll", "dcap32.dll", "h323cc.dll", "MST120.DLL", "MST123.DLL", "nac.dll", "netmeet.htm", "nmas.dll", "nmasnt.dll", "nmchat.dll", "nmcom.dll", "nmft.dll", "nmoldwb.dll", "nmwb.dll", "rrcm.dll", "TestSnd.wav", "wb32.exe"), "program-files/NetMeeting"),
	fromKeys(keys("csapi3t1.dll", "msimn.exe", "msoe.dll", "msoe.txt", "msoeres.dll", "oeimport.dll", "oemig50.exe", "oemiglib.dll", "setup50.exe", "wab.exe", "wabfind.dll", "wabimp.dll", "wabmig.exe"), "program-files/Outlook Express"),
	fromKeys(keys("FONT.DAT", "PINBALL.DAT", "PINBALL.EXE", "PINBALL.MID", "PINBALL2.MID", "SOUND1.WAV", "SOUND104.WAV", "SOUND105.WAV", "SOUND108.WAV", "SOUND111.WAV", "SOUND112.WAV", "SOUND12.WAV", "SOUND13.WAV", "SOUND131.WAV", "SOUND136.WAV", "SOUND14.WAV", "SOUND16.WAV", "SOUND17.WAV", "SOUND18.WAV", "SOUND181.WAV", "SOUND19.WAV", "SOUND20.WAV", "SOUND21.WAV", "SOUND22.WAV", "SOUND24.WAV", "SOUND240.WAV", "SOUND243.WAV", "SOUND25.WAV", "SOUND26.WAV", "SOUND27.WAV", "SOUND28.WAV", "SOUND29.WAV", "SOUND3.WAV", "SOUND30.WAV", "SOUND34.WAV", "SOUND35.WAV", "SOUND36.WAV", "SOUND38.WAV", "SOUND39.WAV", "SOUND4.WAV", "SOUND42.WAV", "SOUND43.WAV", "SOUND45.WAV", "SOUND49.WAV", "SOUND49D.WAV", "SOUND5.WAV", "SOUND50.WAV", "SOUND528.WAV", "SOUND53.WAV", "SOUND54.WAV", "SOUND55.WAV", "SOUND560.WAV", "SOUND563.WAV", "SOUND57.WAV", "SOUND58.WAV", "SOUND6.WAV", "SOUND65.WAV", "SOUND68.WAV", "SOUND7.WAV", "SOUND713.WAV", "SOUND735.WAV", "SOUND8.WAV", "SOUND827.WAV", "SOUND9.WAV", "SOUND999.WAV", "table.bmp", "wavemix.inf"), "program-files/Windows NT/Pinball"),
)

// mediaFiles are Windows 2000's sounds: what LAYOUT.INF installs into
// %windir%\Media (directory 26), with the names setup gives them.
func mediaFiles(paths []string) *omap.Map[string, string] {
	renamed := omap.New[string, string]()
	var layout string
	for _, p := range paths {
		if pystr.Lower(extract.Name(p)) == "layout.inf" {
			layout = p
			break
		}
	}
	if layout == "" {
		return renamed
	}
	data, err := os.ReadFile(layout)
	extract.Must(err)
	strs := map[string]string{}
	found := omap.New[string, string]()
	section := ""
	for _, raw := range pystr.SplitLines(textenc.Latin1(data)) {
		line := pystr.Strip(strings.SplitN(raw, ";", 2)[0])
		if strings.HasPrefix(line, "[") {
			section = pystr.Lower(pystr.StripChars(line, "[]"))
		} else if section == "strings" && strings.Contains(line, "=") {
			kv := strings.SplitN(line, "=", 2)
			strs[pystr.Lower(pystr.Strip(kv[0]))] = pystr.StripChars(pystr.Strip(kv[1]), `"`)
		} else if strings.HasPrefix(section, "sourcedisksfiles") && strings.Contains(line, "=") {
			kv := strings.SplitN(line, "=", 2)
			name, value := pystr.Strip(kv[0]), pystr.Strip(kv[1])
			fields := strings.Split(value, ",")
			for i := range fields {
				fields[i] = pystr.Strip(fields[i])
			}
			// Directory 26 is %windir%\Media. notify.wav and recycle.wav
			// carry no directory in LAYOUT.INF (an INF copy list installs
			// them), but a genuine install has them in Media as well
			// (measured in the reference install's own listing), as it
			// has the two MIDI samples.
			lower := pystr.Lower(name)
			if len(fields) > 7 && (fields[7] == "26" && (strings.HasSuffix(lower, ".wav") || strings.HasSuffix(lower, ".mid")) ||
				lower == "notify.wav" || lower == "recycle.wav") {
				v := ""
				if len(fields) > 10 {
					v = fields[10]
				}
				found.Set(lower, v)
			}
		}
	}
	for name, rename := range found.All() {
		key := pystr.Lower(pystr.StripChars(rename, "%"))
		target := name
		switch {
		case strings.HasPrefix(rename, "%"):
			if s, ok := strs[key]; ok {
				target = s
			}
		case rename != "":
			target = rename
		}
		// The INF's strings are in the medium's ANSI code page, read above
		// as latin-1 (byte for byte). On Japanese media that is code page
		// 932: a name with bytes above ASCII is such a string, so read its
		// bytes as 932 to get the name setup installs.
		if nonASCII(target) {
			raw := make([]byte, 0, len(target))
			ok := true
			for _, r := range target {
				if r > 0xff {
					ok = false
					break
				}
				raw = append(raw, byte(r))
			}
			if ok {
				// A strict decoding: cp932 has no character U+FFFD.
				if decoded := textenc.CP932(raw); !strings.ContainsRune(decoded, '�') {
					target = decoded
				}
			}
		}
		renamed.Set(name, target)
	}
	return renamed
}

func nonASCII(s string) bool {
	for _, r := range s {
		if r > 127 {
			return true
		}
	}
	return false
}

// decodeINF is raw.decode('utf-16') with a byte order mark, else latin-1.
func decodeINF(raw []byte) string {
	if len(raw) >= 2 && (raw[0] == 0xff && raw[1] == 0xfe || raw[0] == 0xfe && raw[1] == 0xff) {
		return textenc.UTF16(raw)
	}
	return textenc.Latin1(raw)
}

// cursorFiles are the cursor files of the pointer schemes: what
// OPTIONAL.INF's copy sections put into the windows directory's Cursors
// folder (directory 25, "Cursors"), which the Mouse dialog's schemes name.
func cursorFiles(paths []string) []string {
	var inf string
	for _, p := range paths {
		if l := pystr.Lower(extract.Name(p)); l == "optional.inf" || l == "optional.in_" {
			inf = p
			break
		}
	}
	if inf == "" {
		return nil
	}
	var raw []byte
	if strings.HasSuffix(pystr.Lower(extract.Name(inf)), "_") {
		temp, err := os.MkdirTemp("", "tmp")
		extract.Must(err)
		func() {
			defer os.RemoveAll(temp)
			extract.Run("cabextract", "-q", "-d", temp, inf)
			entries := extract.IterDir(temp)
			if len(entries) == 0 {
				panic("StopIteration")
			}
			raw, err = os.ReadFile(entries[0])
			extract.Must(err)
		}()
	} else {
		var err error
		raw, err = os.ReadFile(inf)
		extract.Must(err)
	}
	text := decodeINF(raw)
	sections := map[string][]string{}
	current, have := "", false
	for _, rawLine := range pystr.SplitLines(text) {
		line := pystr.Strip(strings.SplitN(rawLine, ";", 2)[0])
		if strings.HasPrefix(line, "[") {
			current, have = pystr.Lower(pystr.Strip(pystr.StripChars(line, "[]"))), true
			sections[current] = []string{}
		} else if have && current != "" && line != "" {
			sections[current] = append(sections[current], line)
		}
	}
	wanted := map[string]bool{}
	for _, line := range sections["destinationdirs"] {
		name, value, _ := strings.Cut(line, "=")
		parts := strings.Split(value, ",")
		if len(parts) == 2 && pystr.Lower(pystr.Strip(parts[0])) == "25" && pystr.Lower(pystr.Strip(parts[1])) == "cursors" {
			wanted[pystr.Lower(pystr.Strip(name))] = true
		}
	}
	set := map[string]bool{}
	for name := range wanted {
		for _, line := range sections[name] {
			set[pystr.Lower(pystr.Strip(strings.Split(line, ",")[0]))] = true
		}
	}
	out := make([]string, 0, len(set))
	for n := range set {
		out = append(out, n)
	}
	return pystr.Sorted(out)
}

// casefold is str.casefold() for the names here (lower case, and the full
// foldings of ß and the ligatures that lower() keeps).
func casefold(s string) string {
	return foldReplacer.Replace(pystr.Lower(s))
}

var foldReplacer = strings.NewReplacer("ß", "ss", "ẞ", "ss", "ﬀ", "ff", "ﬁ", "fi", "ﬂ", "fl", "ﬃ", "ffi",
	"ﬄ", "ffl", "ﬅ", "st", "ﬆ", "st", "ς", "σ")

// decodeText is raw.decode(utf-16 with a byte order mark, else cp932 for
// Japanese and cp1252 for others, errors='replace').
func decodeText(raw []byte, language string, anyBOM bool) string {
	if len(raw) >= 2 && raw[0] == 0xff && raw[1] == 0xfe || anyBOM && len(raw) >= 2 && raw[0] == 0xfe && raw[1] == 0xff {
		return textenc.UTF16Replace(raw)
	}
	if language == "ja" {
		return textenc.CP932(raw)
	}
	return textenc.CP1252(raw)
}

// csvFields is next(csv.reader([line], skipinitialspace=True)) for a line
// without line breaks (the excel dialect, not strict).
func csvFields(line string) []string {
	const (
		startField = iota
		inField
		inQuoted
		quoteInQuoted
	)
	var fields []string
	var field strings.Builder
	state := startField
	save := func() {
		fields = append(fields, field.String())
		field.Reset()
	}
	for _, c := range line {
		switch state {
		case startField:
			switch c {
			case '"':
				state = inQuoted
			case ' ':
			case ',':
				save()
			default:
				field.WriteRune(c)
				state = inField
			}
		case inField:
			if c == ',' {
				save()
				state = startField
			} else {
				field.WriteRune(c)
			}
		case inQuoted:
			if c == '"' {
				state = quoteInQuoted
			} else {
				field.WriteRune(c)
			}
		case quoteInQuoted:
			switch c {
			case '"':
				field.WriteRune('"')
				state = inQuoted
			case ',':
				save()
				state = startField
			default:
				field.WriteRune(c)
				state = inField
			}
		}
	}
	save()
	return fields
}

// desktopPatterns reads the stock patterns and their localized names from
// setup's user hive INF.
func desktopPatterns(path, language string) *pyjson.Object {
	data, err := os.ReadFile(path)
	extract.Must(err)
	names := map[string]string{}
	patterns := omap.New[string, string]()
	inStrings := false
	for _, raw := range pystr.SplitLines(decodeText(data, language, false)) {
		line := pystr.Strip(raw)
		switch {
		case strings.HasPrefix(line, "["):
			inStrings = pystr.Lower(line) == "[strings]"
		case inStrings && strings.Contains(line, "=") && !strings.HasPrefix(line, ";"):
			kv := strings.SplitN(line, "=", 2)
			names[pystr.Lower(pystr.Strip(kv[0]))] = pystr.StripChars(pystr.Strip(kv[1]), `"`)
		case strings.HasPrefix(pystr.Lower(line), `hkcu,"control panel\patterns",`):
			fields := csvFields(line)
			if len(fields) > 5 {
				fields = fields[:5]
			}
			if len(fields) != 5 {
				panic(fmt.Sprintf("ValueError: not enough values to unpack (expected 5, got %d)", len(fields)))
			}
			patterns.Set(fields[2], fields[4])
		}
	}
	expand := func(value string) string {
		if strings.HasPrefix(value, "%") && strings.HasSuffix(value, "%") {
			inner := ""
			if len(value) >= 2 {
				inner = value[1 : len(value)-1]
			}
			if n, ok := names[pystr.Lower(inner)]; ok {
				return n
			}
		}
		return value
	}
	out := pyjson.NewObject()
	for name, value := range patterns.All() {
		out.Set(expand(name), expand(value))
	}
	return out
}

type wallpaper struct {
	source, name string
	data         []byte
}

// webWallpaper reads the Web Wallpaper JPEGs and installed names from webvw.dll.
func webWallpaper(webvw, language string, each func(wallpaper)) {
	lang := uint32(0x409)
	if language == "ja" {
		lang = 0x411
	}
	payloads, err := media.ResourcePayloads(webvw, 23, lang)
	extract.Must(err)
	images := map[string][]byte{}
	for _, p := range payloads {
		if p.IsName && strings.HasSuffix(pystr.Lower(p.Name), ".jpg") {
			images[pystr.Lower(p.Name)] = p.Data
		}
	}
	blocks, err := media.ResourcePayloads(webvw, 6, lang)
	for _, b := range blocks {
		if b.IsName || b.ID != 188 && b.ID != 189 {
			continue
		}
		data := b.Data
		offset := 0
		for index := 0; index < 16; index++ {
			if offset+2 > len(data) {
				panic("struct.error: unpack_from requires a buffer of at least 2 bytes")
			}
			size := 2 * int(pe.U16(data, offset))
			offset += 2
			value := textenc.UTF16LE(pe.Slice(data, offset, offset+size))
			offset += size
			if id := (int(b.ID)-1)*16 + index; id < 3000 || id > 3011 {
				continue
			}
			source, name, sep := strings.Cut(value, ";")
			if sep && strings.HasSuffix(pystr.Lower(name), ".jpg") && pypath.Name(name) == name && !strings.Contains(name, `\`) {
				image, ok := images[pystr.Lower(source)]
				if !ok {
					panic("KeyError: " + pystr.Repr(pystr.Lower(source)))
				}
				each(wallpaper{source, name, image})
			}
		}
	}
	extract.Must(err)
}

// setupStrings are the [Strings] of an INF's text (keys case folded).
func setupStrings(raw []byte, language string) map[string]string {
	strs := map[string]string{}
	inStrings := false
	for _, line := range pystr.SplitLines(decodeText(raw, language, true)) {
		line = pystr.Strip(line)
		switch {
		case strings.HasPrefix(line, "["):
			inStrings = casefold(line) == "[strings]"
		case inStrings && strings.Contains(line, "=") && !strings.HasPrefix(line, ";"):
			kv := strings.SplitN(line, "=", 2)
			value := pystr.Strip(kv[1])
			if strings.HasPrefix(value, `"`) && strings.HasSuffix(value, `"`) {
				if len(value) >= 2 {
					value = value[1 : len(value)-1]
				} else {
					value = ""
				}
			}
			strs[casefold(pystr.Strip(kv[0]))] = value
		}
	}
	return strs
}

// namedResource is the data of the resource RTYPE/NAME (strings) in
// LANGUAGE (a LANGID) if it has it, else in its first language; or nil.
func namedResource(path, rtype, name string, language uint32) []byte {
	d, err := media.ResourceDirectory(path)
	extract.Must(err)
	if d == nil {
		return nil
	}
	data := d.Data
	label := func(entry uint32) (string, bool) {
		if entry&0x80000000 == 0 {
			return "", false
		}
		pos := d.Base + int(entry&0x7fffffff)
		length := int(pe.U16(data, pos))
		return textenc.UTF16LE(pe.Slice(data, pos+2, pos+2+2*length)), true
	}
	level := d.Base
	for _, key := range []string{rtype, name} {
		found := false
		for _, e := range d.Entries(level) {
			if l, ok := label(e.Name); ok && l == key && e.Target&0x80000000 != 0 {
				level = d.Base + int(e.Target&0x7fffffff)
				found = true
				break
			}
		}
		if !found {
			return nil
		}
	}
	leaves := d.Entries(level)
	var first *pe.Entry
	for i := range leaves {
		if leaves[i].Name == language {
			first = &leaves[i]
			break
		}
	}
	if first == nil {
		if len(leaves) == 0 {
			return nil
		}
		first = &leaves[0]
	}
	at := int64(d.Base) + int64(first.Target)
	if at+8 > int64(len(data)) {
		panic("struct.error: unpack_from requires a buffer of at least 8 bytes")
	}
	rva, size := pe.U32(data, int(at)), int64(pe.U32(data, int(at)+4))
	start, ok := d.Offset(rva)
	if !ok {
		return nil
	}
	end := int64(start) + size
	if end > int64(len(data)) {
		end = int64(len(data))
	}
	if int64(start) >= end {
		return []byte{}
	}
	return data[start:end]
}

// zoneNames are urlmon.dll's names of the security zones 0 to 4 (REGINST strings).
var zoneNames = []string{"local", "intranet", "trusted", "internet", "untrusted"}

// shellLabels reads only the text values the port uses from the media's
// registration resources.
func shellLabels(assets, language string) *pyjson.Object {
	var zoneKeys []string
	for _, zone := range zoneNames {
		zoneKeys = append(zoneKeys, "name_"+zone, "desc_"+zone)
	}
	labels := pyjson.NewObject()
	lang := uint32(0x409)
	if language == "ja" {
		lang = 0x411
	}
	for _, item := range []struct {
		name string
		keys []string
	}{
		{"setup/inseng.dll", []string{"dc_display", "dc_description"}},
		{"system32/occache.dll", []string{"str_evc_display", "str_evc_description", "str_evc_viewfiles"}},
		{"system32/shdocvw.dll", []string{"desc_cachefiles", "desc_removecachefiles", "desc_advbuttontext",
			"desc_ocachefiles", "desc_oremovecachefiles", "desc_oadvbuttontext",
			"theinternet_it", "menu_openhomepage"}},
		// The security zones' names, which folder windows show in the status bar.
		{"webview/urlmon.dll", zoneKeys},
	} {
		path := filepath.Join(assets, item.name)
		if !extract.IsFile(path) {
			continue
		}
		raw := namedResource(path, "REGINST", "REGINST", lang)
		if len(raw) > 0 {
			strs := setupStrings(raw, language)
			for _, k := range item.keys {
				if v, ok := strs[k]; ok {
					labels.Set(k, v)
				}
			}
		}
	}
	if _, ok := labels.Get("str_evc_description"); ok {
		// REGINST uses nested quotes around the folder name. SetupAPI's
		// registry value on NT 5.0 contains the name without those delimiters.
		labels.Set("str_evc_description", strings.ReplaceAll(labels.String("str_evc_description"), `"`, ""))
	}
	return labels
}

// shortcutDescriptions fetches the tooltips used by the shortcuts created in the prefix.
func shortcutDescriptions(assets, language string) *pyjson.Object {
	descriptions := pyjson.NewObject()
	if language != "ja" {
		return descriptions
	}
	setup := filepath.Join(assets, "setup/syssetup.inf")
	if extract.IsFile(setup) {
		raw, err := os.ReadFile(setup)
		extract.Must(err)
		strs := setupStrings(raw, language)
		for _, k := range []string{"windowsupdate_infotip", "configureprograms_infotip"} {
			if v, ok := strs[k]; ok {
				descriptions.Set(k, v)
			}
		}
	}
	resources := filepath.Join(assets, "system32/sp3res.dll")
	if extract.IsFile(resources) {
		// String 4866, in slot 2 of the third service pack's string block 305.
		payloads, err := media.ResourcePayloads(resources, 6, 0x411)
		var block []byte
		found := false
		for _, p := range payloads {
			if !p.IsName && p.ID == 305 {
				block, found = p.Data, true
				break
			}
		}
		if !found {
			extract.Must(err)
		}
		if len(block) > 0 {
			u16 := func(at int) int {
				if at+2 > len(block) {
					panic("struct.error: unpack_from requires a buffer of at least 2 bytes")
				}
				return int(pe.U16(block, at))
			}
			offset := 0
			for i := 0; i < 2; i++ {
				offset += 2 + 2*u16(offset)
			}
			length := 2 * u16(offset)
			descriptions.Set("browser_infotip", textenc.UTF16LE(pe.Slice(block, offset+2, offset+2+length)))
		}
	}
	return descriptions
}

type extractor struct {
	root, media, staging string
	paths, lower         []string
	manifest             []*pyjson.Object
	sources              map[string]string
	renamed              *omap.Map[string, string]
}

func (x *extractor) copyOne(name, group, filename string) {
	compressed := extract.Compressed(name)
	lname, lcompressed := pystr.Lower(name), pystr.Lower(compressed)
	var original string
	for i, p := range x.paths {
		if x.lower[i] == lname || x.lower[i] == lcompressed {
			original = p
			break
		}
	}
	if original == "" {
		if source, ok := x.sources[name]; ok {
			// The medium names it otherwise; it lands under NAME all the same.
			x.copyOne(source, group, filename)
		}
		return
	}
	if filename == "" {
		filename = name
		if r, ok := x.renamed.Get(name); ok {
			filename = r
		}
	}
	target := pypath.Join(x.staging, group, filename)
	extract.MkdirAll(filepath.Dir(target))
	if pystr.Lower(extract.Name(original)) == lcompressed {
		stage := filepath.Join(x.root, "expanded")
		if extract.Exists(stage) {
			extract.Must(os.RemoveAll(stage))
		}
		extract.Must(os.Mkdir(stage, 0o777))
		extract.Run("cabextract", "-q", "-d", stage, original)
		expanded := extract.IterDir(stage)
		if len(expanded) != 1 {
			panic(fmt.Sprintf("Expected one expanded file: %s", original))
		}
		extract.CopyFile(expanded[0], target)
	} else {
		extract.CopyFile(original, target)
	}
	x.manifest = append(x.manifest, extract.Entry(extract.Rel(target, x.staging), extract.Rel(original, x.media),
		extract.FileSHA256(target)))
}

func run(source, output string) {
	source, err := pypath.ResolveStrict(source)
	extract.Must(err)
	output, err = pypath.Resolve(output)
	extract.Must(err)
	if extract.Exists(output) {
		panic(exit.Fail("Refusing existing destination: %s", output))
	}
	extract.MkdirAll(filepath.Dir(output))
	root, err := os.MkdirTemp(filepath.Dir(output), "win2k-extract-")
	extract.Must(err)
	defer os.RemoveAll(root)
	x := &extractor{root: root}
	if extract.IsFile(source) {
		x.media = filepath.Join(root, "media")
		extract.ExtractISO(x.media, source, "i386")
	} else {
		x.media = source
	}
	x.paths = extract.Files(x.media)
	x.lower = make([]string, len(x.paths))
	for i, p := range x.paths {
		x.lower[i] = pystr.Lower(extract.Name(p))
	}
	x.staging = output + ".part"
	if extract.Exists(x.staging) {
		extract.Must(os.RemoveAll(x.staging))
	}
	x.sources = extract.SetupSources(x.paths)
	x.renamed = mediaFiles(x.paths)
	for _, f := range files {
		x.copyOne(f.name, f.group, "")
	}
	for name := range x.renamed.All() {
		if strings.HasSuffix(name, ".wav") || strings.HasSuffix(name, ".mid") {
			x.copyOne(name, "media", "")
		}
	}
	help := extract.HelpFiles(x.paths)
	for name, target := range help.All() {
		x.renamed.Set(name, target)
		x.copyOne(name, extract.HelpGroup, "")
	}
	for _, name := range cursorFiles(x.paths) {
		x.copyOne(name, "cursors", "")
	}
	var missing []string
	for _, n := range []string{"windows/explorer.exe", "resources/setupapi.dll", "system32/shell32.dll",
		"system32/browseui.dll", "system32/shdocvw.dll", "system32/shlwapi.dll"} {
		if !extract.IsFile(filepath.Join(x.staging, n)) {
			missing = append(missing, n)
		}
	}
	if len(missing) > 0 {
		panic(exit.Fail("Incomplete Windows 2000 assets: %s", strings.Join(missing, ", ")))
	}
	language, err := media.Language(x.staging)
	extract.Must(err)
	filenames := map[string]bool{}
	for _, p := range x.paths {
		filenames[casefold(extract.Name(p))] = true
	}
	for _, b := range desktopBitmaps {
		filename := b.en + ".bmp"
		if language == "ja" {
			filename = b.ja + ".bmp"
		}
		original := b.stem + ".bmp"
		if filenames[casefold(filename)] {
			original = filename
		}
		x.copyOne(original, "desktop/bitmaps", filename)
	}
	webvw := filepath.Join(x.staging, "system32/webvw.dll")
	templates := pyjson.NewObject()
	if extract.IsFile(webvw) {
		webWallpaper(webvw, language, func(w wallpaper) {
			target := filepath.Join(x.staging, "desktop/wallpaper", w.name)
			extract.MkdirAll(filepath.Dir(target))
			extract.Must(os.WriteFile(target, w.data, 0o666))
			x.manifest = append(x.manifest, extract.Entry(extract.Rel(target, x.staging),
				"system32/webvw.dll:"+w.source, extract.SHA256(w.data)))
		})
		// SP4 checks a template's MD5 and size. The registry represents the
		// four little-endian words of the digest as consecutive decimals.
		// Register only the .htt resources from the supplied Web View DLL.
		lang := uint32(0x409)
		if language == "ja" {
			lang = 0x411
		}
		payloads, err := media.ResourcePayloads(webvw, 23, lang)
		for _, p := range payloads {
			if p.IsName && strings.HasSuffix(pystr.Lower(p.Name), ".htt") && len(p.Data) > 0 {
				digest := md5.Sum(p.Data)
				var key strings.Builder
				for i := 0; i < 4; i++ {
					key.WriteString(strconv.FormatUint(uint64(binary.LittleEndian.Uint32(digest[4*i:])), 10))
				}
				templates.Set(key.String(), len(p.Data))
			}
		}
		extract.Must(err)
	}
	var hive string
	for i, p := range x.paths {
		if x.lower[i] == "hivedef.inf" {
			hive = p
			break
		}
	}
	if hive != "" {
		target := filepath.Join(x.staging, "desktop/patterns.json")
		extract.MkdirAll(filepath.Dir(target))
		data := pyjson.DumpsOpts(desktopPatterns(hive, language), pyjson.Options{Indent: 2, Unicode: true}) + "\n"
		extract.WriteText(target, data)
		x.manifest = append(x.manifest, extract.Entry(extract.Rel(target, x.staging), extract.Rel(hive, x.media),
			extract.SHA256([]byte(data))))
	}
	// Read PE header architecture; no disassembly.
	data, err := os.ReadFile(filepath.Join(x.staging, "windows/explorer.exe"))
	extract.Must(err)
	if !extract.IsX86(data) {
		panic(exit.Fail("Only x86 Windows 2000 media is supported"))
	}
	extract.WriteText(filepath.Join(x.staging, "manifest.json"), extract.Manifest(x.manifest))
	info := pyjson.NewObject("lang", language, "extract_version", ExtractVersion, "webview_templates", templates,
		"shortcut_descriptions", shortcutDescriptions(x.staging, language),
		"shell_labels", shellLabels(x.staging, language))
	extract.WriteText(filepath.Join(x.staging, "media.json"), pyjson.DumpsIndent(info, 2)+"\n")
	extract.Must(os.Rename(x.staging, output))
	fmt.Printf("Extracted %d files (%s) to %s\n", len(x.manifest), language, output)
}

// Main runs `w4w extract-win2k SOURCE OUTPUT`.
func Main(args []string) int {
	p := argparse.New("w4w extract-win2k", description)
	p.Positional("source", argparse.Arg{Help: "the Windows 2000 ISO or Windows directory"})
	p.Positional("output", argparse.Arg{})
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report("w4w extract-win2k", failure)
	}
	run(ns.String("source"), ns.String("output"))
	return 0
}
