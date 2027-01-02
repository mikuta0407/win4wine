// Package extras is `w4w extras`: XP
// Explorer's additions (xp-explorer/) in the XP shell session's prefix.
// stage calls State and Stage.
//
//	w4w extras PREFIX [--wine WINE]   apply (scripts/setup.sh runs it)
//	w4w extras PREFIX --check WINE    exit 1 when they need applying again
//	w4w extras PREFIX --stage         put XP's files back after a Wine update
package extras

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"sort"
	"strings"
	"time"
	"unicode"
	"unicode/utf8"

	"win4wine/w4w/internal/cli"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xpcomponents"
	"win4wine/w4w/internal/xpnetwork"
	"win4wine/w4w/internal/xpprefix"
	"win4wine/w4w/internal/xpreg"
	"win4wine/w4w/internal/xpschemes"
	"win4wine/w4w/internal/xputil"
)

const description = `Add XP Explorer's additions (xp-explorer/) to the XP shell session's prefix.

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
Accounts, over the Linux users (useraccounts.dll; our nusrmgr.cpl without XP's); and XP's Regional
and Language Options, whose input languages the session's keyboard layout follows
(session/keyboard.c); and XP's database components, ADO and the Jet 4.0 engine,
for programs with an Access database; XP's accessories and games (Paint,
Calculator, WordPad, Solitaire, Pinball ...) from the INFs of XP's optional
components, and the New menu's items (w4w xp-components). This applies them to a prefix made by w4w create, with
internal/xpprefix's code, and again when they change.

  w4w extras PREFIX --wine WINE      apply (scripts/setup.sh runs it)
  w4w extras PREFIX --check WINE     exit 1 when they need applying again
  w4w extras PREFIX --stage          put XP's files back after a Wine update
`

func must(err error) { xputil.Must(err) }

func root() string   { return winerun.Root() }
func bridge() string { return filepath.Join(root(), ".local/bridge") }

// Version is bumped when apply() changes; setup.sh applies it again on
// existing prefixes.
const Version = "75"

// Marker is the file that records the applied version.
const Marker = ".xp-extras"

var (
	// What goes from .local/bridge to C:\xp\bin.
	helpers = []string{"xptray.exe", "autoplay.exe", "startmenu.exe", "iexplore.exe", "linux-links.exe", "linux-launch.exe",
		"linuxcols.dll", "linuxrun.dll", "linuxscroll.dll", "iso-mount", "iso-disc.ico", "linuxnp.dll", "smb-connect", "linuxshare.dll",
		"smb-share", "linuxaccounts.dll", "account", "useraccounts.dll", "swsynth.dll"}
	// The Python helpers that C programs took over, taken out of C:\xp\bin.
	oldHelpers = []string{"iso_mount.py", "smb_connect.py", "smb_share.py", "posix_acl.py", "wine_dacl.py",
		"account.py"}
	// What goes from .local/bridge to the system directory: our nusrmgr.cpl
	// (xp-explorer/helpers/linuxusers.c), Control Panel's User Accounts, which
	// opens XP's dialog in netplwiz.dll, until XP's own is over it (useraccounts.go);
	// and our
	// systray.exe (xp-explorer/helpers/systray.c), which Sounds and Audio Devices
	// runs to show the volume icon.
	systemHelpers = []string{"nusrmgr.cpl", "systray.exe"}
	// Stand-ins for XP programs the prefix lacks (xp-explorer/helpers/notimpl.c):
	// "Not implemented yet". They go into the system directory only where no other
	// file of the name is, and are updated while the file there is still ours (it
	// holds NOT_IMPLEMENTED). Set up a home or small office network (hnetwiz.dll)
	// and Set up a wireless network (wzcdlg.dll).
	standIns = []string{"hnetwiz.dll", "wzcdlg.dll"}
	// Ours that starts XP's (xp-explorer/helpers/mshta.c), over Wine's in the
	// system directory, where XP's User Accounts is.
	accountsHelpers = []string{htmlHost}
)

const (
	mailRecipient = "{9E56BE60-C50F-11CF-9A2C-00A0C90A90CE}"
	photoPrinting = "{60FD46DE-F830-4894-A628-6FA81BC0190D}"
	// XP's Photo Printing Wizard (assets/shell), in syswow64, and the class of
	// netplwiz's Add Network Place Wizard ("Shell Publishing Wizard Object"), which
	// netplwiz registers in its REGINST only (Wine's regsvr32 does not apply it).
	photoWizard      = "photowiz.dll"
	publishingWizard = "{6B33163C-76A5-4B6C-BF21-45DE9CD503A1}"
	// linuxcols.dll's column handler (xp-explorer/helpers/linuxcols.c), and the
	// property set of its columns.
	linuxColumns    = "{48E91554-B8E3-45CE-A5C9-E7E65E654FF0}"
	linuxProperties = "{9EFE7827-D3D3-4E38-BE40-BBFF8B12F657}"
	// Its context menu handler, "Open in Linux Terminal", and the classes that ask
	// it: folders, drives and the background of a folder window or the desktop.
	linuxTerminal = "{8524E83F-A4B4-4B25-8120-520029CC6172}"
	// linuxrun.dll's hook (xp-explorer/helpers/linuxrun.c): Linux commands in Run.
	linuxRun = "{3BD1F6A4-52C7-4E0B-8D5E-961A7C40E2B8}"
	// linuxscroll.dll's page in Mouse Properties (xp-explorer/helpers/linuxscroll.c).
	linuxScroll = "{7C2E5B90-1D4A-4F63-B807-5AE931C64D72}"
	// The filter for the desktop's page (XP's shell32) and the HTML engine (mshtml).
	webViewFilter = "{733AC4CB-F1A4-11D0-B951-00A0C90312E1}"
	htmlDocument  = "{25336920-03F9-11CF-8FD0-00AA00686F13}"
	comProxy      = "{B8DA6310-E19B-11D0-933C-00A0C90DCAA9}"
	// The class of .iso files, whose "Mount" starts linux-launch.exe --mount-iso.
	isoClass = "win4wine.isoimage"
	// The class of .desktop files, which linux-launch.exe --desktop starts.
	desktopClass = "win4wine.desktopentry"
	layoutsKey   = `System\CurrentControlSet\Control\Keyboard Layouts`
	// XP's Sharing tab, "Sharing and Security..." and the hand on a shared folder's
	// icon (assets/network): ntshrui.dll, native in XP Explorer only, and its
	// classes for sharing and for a shared folder that is moved or deleted.
	sharing         = "ntshrui.dll"
	sharingPage     = "{f81e9010-6ea4-11ce-a7ff-00aa003ca9f6}"
	sharingCopyHook = "{40dd6e20-7c17-11ce-a804-00aa003ca9f6}"
	// shgina.dll's Shell.LocalMachine, which ntshrui asks whether guests may come
	// in: linuxshare.dll's.
	localMachine   = "{60664caf-af0d-0005-a300-5c7d25ff22a0}"
	connectionTray = "{7007ACCF-3202-11D1-AAD2-00805FC1270E}"
	// XP's SP2 strings (assets/tray), in the system directory where XP's shell32
	// looks for them: a network drive's name, "share on 'server'", among them.
	sp2Strings = "xpsp2res.dll"
	// Our network provider (xp-explorer/helpers/linuxnp.c): its service key, and
	// the name XP's ntlanman.dll has, which XP's shell shows.
	networkProvider = "linuxnp"
	// Where XP has an icon handler that this prefix lacks: shell32's TrueType icon
	// for fontext.dll's, and a screen saver's own icon, as a program's.
	trueTypeIcon = `%SystemRoot%\system32\shell32.dll,-156`
	// The security zones' policies for ShellExecute of high, moderate and low risk
	// items (1806 to 1808), as XP's urlmon.dll registers them.
	zonesKey = `HKLM\Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones`
)

var (
	// IE6's engine (assets/ie) for XP's wizards that show HTML:
	// Add a network place (netplwiz.dll, started through rundll32) and Print
	// pictures (photowiz.dll, in XP Explorer's own process).
	ieEngineHosts = []string{"rundll32.exe", "xp-explorer.exe"}
	ieShared      = []string{"urlmon", "wininet", "mlang"}
	notImpl       = textenc.UTF16LEBytes("Not implemented yet.")
	// The static verbs of version 11, which would show the item a second time.
	terminalClasses = []string{"Directory", "Drive", `Directory\Background`}
	oldVerbs        = []string{"Directory", "Drive"}
	// The task pane's Details section for files and folders: XP's own lines, and
	// between them the handler's hidden columns with a name in their values (IDs 6
	// to 9). XP reads a property ID after a space; after a comma it takes 0.
	linuxDetails = func() string {
		s := "prop:Name;Type;"
		for n := 6; n < 10; n++ {
			s += fmt.Sprintf("%s %d;", linuxProperties, n)
		}
		return s + "Write;Size"
	}()
	// XP's Regional and Language Options and what it loads (assets/intl), native
	// in rundll32 and in XP Explorer, whose Control Panel lists it.
	intl       = []string{"intl.cpl", "input.dll", "syssetup.dll", "sfcfiles.dll"}
	intlNative = []string{"intl.cpl", "input", "syssetup", "sfcfiles"}
	// XP's own settings dialogs (assets/settings), in the 32-bit system directory.
	settings = []string{"timedate.cpl", "main.cpl", "devmgr.dll", "powercfg.cpl", "batmeter.dll", "mmsys.cpl", "mmdriver.inf",
		"sndvol32.exe", "sysdm.cpl", "netid.dll", "ncpa.cpl", "console.dll"}
	// The INFs of the mouse and keyboard devices that Wine patch setupapi-input-devices makes of the
	// Linux ones, out of Wine's own driver search (input.inf is Wine's name too).
	deviceInfs = []string{"msmouse.inf", "keyboard.inf", "input.inf"}
	// XP's actxprxy.dll (assets/com): the proxies with which a COM call crosses
	// apartments, native in XP Explorer only.
	com            = []string{"actxprxy.dll"}
	trayInterfaces = [][2]string{{"{FB852B2C-6BAD-4605-9551-F15F87830935}", "ITrayNotify"},
		{"{D782CCBA-AFB0-43F1-94DB-FDA3779EACCB}", "INotificationCB"}}
	// XP's connect and disconnect dialogs (assets/network).
	network = []string{"mprui.dll", "netplwiz.dll", "netui0.dll", "netui1.dll", "netui2.dll", "netrap.dll"}
	// XP's printer windows (assets/print), native in XP Explorer only.
	printDLLs = []string{"printui.dll", "compstui.dll"}
	// XP's Network Connections folder, in the 32-bit system directory.
	connectionsDLLs = []string{"netshell.dll", "netcfgx.dll", "dot3api.dll", "dot3dlg.dll", "onex.dll", "eappcfg.dll",
		"eappprxy.dll", "wzcsapi.dll"}
	connectionsNative = []string{"netcfgx", "wzcsapi"}
	netmanClasses     = []string{"{BA126AD1-2166-11D1-B1D0-00805FC1270E}", "{BA126AE5-2166-11D1-B1D0-00805FC1270E}",
		"{BA126ADB-2166-11D1-B1D0-00805FC1270E}", "{BA126AD8-2166-11D1-B1D0-00805FC1270E}"}
	// XP's database components (assets/data): where XP's MDAC.INF puts them,
	// below Common Files; every other file of the group goes into the system
	// directory.
	dataFolders = []struct {
		path  string
		names []string
	}{
		{"System/ADO", []string{"msado15.dll", "msader15.dll", "msador15.dll", "msadomd.dll", "msadox.dll", "msadrh15.dll",
			"msjro.dll", "msado20.tlb", "msado21.tlb", "msado25.tlb", "msado26.tlb", "msado27.tlb"}},
		{"System/msadc", []string{"msadce.dll", "msadcer.dll", "msadcf.dll", "msadcfr.dll", "msadco.dll", "msadcor.dll"}},
		{"System/OLE DB", []string{"oledb32.dll", "oledb32r.dll", "msdadc.dll", "msdaenum.dll", "msdaer.dll", "msdaosp.dll",
			"msdaps.dll", "msdasc.dll", "msdasql.dll", "msdasqlr.dll", "msdatt.dll", "msdaurl.dll",
			"msxactps.dll", "msdatl3.dll"}},
		{"Microsoft Shared/DAO", []string{"dao360.dll"}},
	}
	// What XP's setup registers (the RegisterDlls of MDAC.INF and SYSSETUP.INF).
	dataRegister = []string{"msado15.dll", "msador15.dll", "msadrh15.dll", "msjro.dll", "msadox.dll", "msadomd.dll",
		"msdadc.dll", "msdaenum.dll", "msdaer.dll", "msdaps.dll", "msdasc.dll", "msdasql.dll",
		"msdatt.dll", "msdaurl.dll", "msxactps.dll", "oledb32.dll", "oledb32r.dll", "msdaosp.dll",
		"msadce.dll", "msadcf.dll", "msadco.dll", "msjet40.dll", "msjtes40.dll", "msrd3x40.dll",
		"msjetoledb40.dll", "msexch40.dll", "msexcl40.dll", "msltus40.dll", "mspbde40.dll",
		"msrd2x40.dll", "mstext40.dll", "msxbde40.dll", "dao360.dll"}
	// Those that Wine has too: XP's, where they are (32-bit).
	dataOverrides = []string{"msado15", "oledb32", "msdaps", "msdasql"}
	// File types that take XP's class, name and icon from its HIVECLS.INF.
	fileTypes = []string{".ani", ".bat", ".bfc", ".cmd", ".cur", ".dll", ".doc", ".drv", ".fon", ".hlp", ".ico", ".inf", ".ini",
		".log", ".otf", ".pnf", ".reg", ".scr", ".sys", ".ttc", ".ttf", ".txt", ".wav"}
	fileTypeIcons  = map[string]string{"ttffile": trueTypeIcon, "ttcfile": trueTypeIcon, "otffile": trueTypeIcon, "scrfile": "%1"}
	perceivedTypes = []string{"audio", "video", "text"}
	shellZones     = [][3]int{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {1, 1, 0}, {3, 1, 0}}
	// urlmon.dll's names of the security zones 0 to 4 (its REGINST's strings).
	zoneNames = []string{"local", "intranet", "trusted", "internet", "untrusted"}
	// Wine's languages of the prefix languages, for tz-names.exe.
	locales = map[string]string{"ja": "ja_JP.UTF-8", "de": "de_DE.UTF-8"}
)

// readOnlyShare is the access of a new share (LanmanServer's
// DefaultSecurity), a self-relative security descriptor: Everyone may read.
var readOnlyShare = func() []byte {
	var b bytes.Buffer
	le := binary.LittleEndian
	w := func(v ...any) {
		for _, x := range v {
			must(binary.Write(&b, le, x))
		}
	}
	w(uint8(1), uint8(0), uint16(0x8004), uint32(0), uint32(0), uint32(0), uint32(20)) // the descriptor: a DACL
	w(uint8(2), uint8(0), uint16(28), uint16(1), uint16(0))                            // the list: one entry
	w(uint8(0), uint8(0), uint16(20), uint32(0x001200a9))                              // allow
	w(uint8(1), uint8(1), [6]byte{0, 0, 0, 0, 0, 1}, uint32(0))                        // S-1-1-0, Everyone
	return b.Bytes()
}()

func concat(lists ...[]string) []string {
	var out []string
	for _, l := range lists {
		out = append(out, l...)
	}
	return out
}

// win4wine's own words in the registry, which XP has not: the prefix's
// language (xp-shell.json), English when it has none of these.
var words = map[string]map[string]string{
	"ja": {"Open in Linux Terminal": "Linux の端末で開く", "Disc Image File": "ディスク イメージ ファイル",
		"HyperText Template": "HyperText テンプレート",
		"&Mount":             "マウント(&M)", "Linux Application": "Linux アプリケーション"},
}

const def = xpprefix.Default

// registry is registry(xpx, language): what XP Explorer's registry profile
// adds to the session's (`w4w/internal/registry`).
func registry(language string) *xpprefix.Reg {
	word := func(text string) string {
		if w, ok := words[language][text]; ok {
			return w
		}
		return text
	}
	r := xpprefix.NewReg()
	cu := `HKCU\Software\Microsoft\Windows\CurrentVersion\`
	// "Publish this folder to the Web" and "Order prints online" lead to
	// Microsoft's online services, which are gone.
	for _, name := range []string{"NoPublishingWizard", "NoOnlinePrintsWizard"} {
		r.Add(cu+`Policies\Explorer`, name, "1", "REG_DWORD")
	}
	advanced := cu + `Explorer\Advanced`
	// XP's Internet Explorer 6 (and the Linux browser stand-in, also named
	// iexplore.exe); IE6's engine is native in it only.
	xpprefix.IERegistry(r)
	// DirectUser (the folder task pane), mydocs and XP's Display Properties,
	// native in XP Explorer and in rundll32, which XP's shell32 starts
	// Control Panel items with.
	cpl := xpprefix.CPLNames()
	for _, dll := range concat([]string{"duser", "mydocs"}, cpl) {
		r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, dll, "native")
	}
	for _, dll := range concat(xpprefix.Native, cpl, intlNative) {
		r.Add(`HKCU\Software\Wine\AppDefaults\rundll32.exe\DllOverrides`, dll, "native,builtin")
	}
	for _, dll := range intlNative {
		r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, dll, "native")
	}
	// Everywhere else Wine's own proxies, though XP's file is in syswow64. An
	// extraction without it leaves XP Explorer with Wine's too.
	r.Add(`HKCU\Software\Wine\DllOverrides`, "actxprxy", "builtin")
	// The device classes' icons (their Icon, -id) are XP's setupapi.dll's (Wine
	// patch setupapi-input-devices; extras() places it).
	r.Add(`HKLM\Software\Wine\Setupapi`, "ClassIcons", `C:\xp\res\setupapi.dll`)
	r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, "actxprxy", "native,builtin")
	for _, t := range trayInterfaces {
		r.Add(`HKCR\Interface\`+t[0], def, t[1])
		r.Add(`HKCR\Interface\`+t[0]+`\ProxyStubClsid32`, def, comProxy)
	}
	// startmenu.exe drives XP's own Start panel settings and pins.
	// network-links.exe writes My Network Places' shortcuts
	// (session/network-shortcuts.c): one to \\HOST opens only if XP's shell32
	// made it.
	for _, program := range []string{"startmenu.exe", "network-links.exe"} {
		for _, dll := range []string{"shell32", "shlwapi", "comctl32", "linkinfo", "shdocvw", "browseui"} {
			r.Add(`HKCU\Software\Wine\AppDefaults\`+program+`\DllOverrides`, dll, "native")
		}
	}
	// Wine's zones lack these, and its urlmon fails the check without them. XP's
	// shell32 asks before it opens a file system item such as the desktop's My
	// Documents, and drops the click and the context menu without a word. HKCU,
	// where Internet Options writes, still comes first.
	for zone, policies := range shellZones {
		for i, action := range []string{"1806", "1807", "1808"} {
			r.Add(fmt.Sprintf(`%s\%d`, zonesKey, zone), action, fmt.Sprint(policies[i]), "REG_DWORD")
		}
	}
	// XP's task pane on the left of folder windows ("Use common tasks in folders").
	r.Add(advanced, "WebView", "1", "REG_DWORD")
	r.Add(advanced, "Start_ShowRun", "1", "REG_DWORD")
	r.Add(advanced, "Start_ShowNetPlaces", "1", "REG_DWORD")
	// XP's shell32 adds a document to My Recent Documents (SHAddToRecentDocs) only
	// when this is 1; XP's setup writes it and this prefix did not.
	r.Add(advanced, "Start_TrackDocs", "1", "REG_DWORD")
	// StartMenuInit: XP's first logon would clear the usage data and the pins.
	r.Add(advanced, "StartMenuInit", "2", "REG_DWORD")
	// The notification area's icons start with the shell, as XP's systray.exe did.
	r.Add(cu+"Run", "XPTray", `C:\xp\bin\xptray.exe`)
	// XP's shell32 registers this key itself (Open With's lists); the Start menu reads it too.
	associations := `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\FileAssociation`
	r.Add(associations, "KillList", "%1;explorer.exe;dvdplay.exe;mplay32.exe;msohtmed.exe;quikview.exe;"+
		"rundll.exe;rundll32.exe;taskman.exe;bck32api.dll;")
	r.AddMulti(associations, "CutList", []string{"Application File", "MFC Application"})
	// A Control Panel item opened by its file (Run's desk.cpl, a shortcut) runs
	// where XP's Control Panel and desktop run it: C:\windows\rundll32.exe,
	// beside XP's common controls 6 (Wine patch ntdll-external-xp-comctl32-beside-exe).
	r.Add(`HKCR\cplfile\shell\cplopen\command`, def, `C:\windows\rundll32.exe shell32.dll,Control_RunDLL "%1",%*`)
	// XP's .theme files name their visual style with %ResourceDir%.
	r.Add(`HKLM\System\CurrentControlSet\Control\Session Manager\Environment`, "ResourceDir",
		`%SystemRoot%\resources`, "REG_EXPAND_SZ")
	// Where Display Properties' Desktop tab looks for wallpapers, besides the Windows folder.
	r.Add(`HKLM\Software\Microsoft\Windows\CurrentVersion`, "WallPaperDir", `%SystemRoot%\Web\Wallpaper`, "REG_EXPAND_SZ")
	// The folder task pane, Display Properties' pages and the Start menu's
	// other classes (xpprefix.Servers).
	for _, s := range xpprefix.Servers {
		r.Add(`HKCR\CLSID\`+s.CLSID+`\InprocServer32`, def, s.DLL)
		r.Add(`HKCR\CLSID\`+s.CLSID+`\InprocServer32`, "ThreadingModel", "Apartment")
	}
	// "E-mail this file" drops the files on XP's Mail Recipient (sendmail.dll, not here):
	// the stand-in answers with "Not implemented yet."
	mail := `HKCR\CLSID\` + mailRecipient
	r.Add(mail, def, "Mail Recipient")
	r.Add(mail+`\InprocServer32`, def, `C:\windows\syswow64\wzcdlg.dll`)
	r.Add(mail+`\InprocServer32`, "ThreadingModel", "Apartment")
	// "Print pictures" drops the pictures on XP's Photo Printing Wizard (photowiz.dll). Without
	// it in the extraction, the same helper answers with "Not implemented yet.";
	// wizards() registers XP's over it.
	photos := `HKCR\CLSID\` + photoPrinting
	r.Add(photos, def, "DropTarget Object for Photo Printing Wizard")
	r.Add(photos+`\InprocServer32`, def, `C:\windows\syswow64\wzcdlg.dll`)
	r.Add(photos+`\InprocServer32`, "ThreadingModel", "Apartment")
	// Linux permissions, owner, group and path in folder windows' Details view.
	columns := `HKCR\CLSID\` + linuxColumns
	r.Add(columns, def, "Linux columns")
	r.Add(columns+`\InprocServer32`, def, `C:\xp\bin\linuxcols.dll`)
	r.Add(columns+`\InprocServer32`, "ThreadingModel", "Apartment")
	r.Add(`HKCR\Folder\shellex\ColumnHandlers\`+linuxColumns, def, "Linux columns")
	// Folder's open verb as XP has it. Wine's lacks the topic and the quotes: a
	// folder without a path (Control Panel, Network Connections) that another
	// program opened came up as My Computer, with an error.
	open := `HKCR\Folder\shell\open\ddeexec`
	r.Add(open, def, `[ViewFolder("%l", %I, %S)]`)
	r.Add(open+`\topic`, def, "AppProperties")
	// The page that the desktop shows while its icons are hidden (Active Desktop's
	// Desktop.htt), as XP's shell32 and mshtml register it: the filter that fills in a
	// template, and the engine for its result. Without them the shell said that Internet
	// Explorer cannot find the file.
	r.Add(`HKCR\.htt`, def, "HTTfile")
	r.Add(`HKCR\.htt`, "Content Type", "text/webviewhtml")
	r.Add(`HKCR\HTTfile`, def, word("HyperText Template"))
	r.Add(`HKCR\HTTfile`, "EditFlags", "65536", "REG_DWORD")
	r.Add(`HKCR\PROTOCOLS\Filter\text/webviewhtml`, def, "WebView MIME Filter")
	r.Add(`HKCR\PROTOCOLS\Filter\text/webviewhtml`, "CLSID", webViewFilter)
	for mime, extension := range map[string]string{"text/webviewhtml": ".htt", "text/html": ".htm"} {
		r.Add(`HKCR\MIME\Database\Content Type\`+mime, "CLSID", htmlDocument)
		r.Add(`HKCR\MIME\Database\Content Type\`+mime, "Extension", extension)
	}
	// Where XP lists its own extensions (checked with EnforceShellExtensionSecurity).
	r.Add(`HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved`, linuxColumns, "Linux columns")
	// XP's setup gives these keys no Details list in this prefix, and a file
	// type's own list comes first.
	for _, key := range []string{"*", "Directory"} {
		r.Add(`HKCR\`+key, "Details", linuxDetails)
	}
	// "Open in Linux Terminal" (linuxcols.dll's second class), which starts
	// linux-launch.exe (session/linux-launch.c).
	terminal := `HKCR\CLSID\` + linuxTerminal
	r.Add(terminal, def, word("Open in Linux Terminal"))
	r.Add(terminal+`\InprocServer32`, def, `C:\xp\bin\linuxcols.dll`)
	r.Add(terminal+`\InprocServer32`, "ThreadingModel", "Apartment")
	for _, key := range terminalClasses {
		r.Add(`HKCR\`+key+`\shellex\ContextMenuHandlers\LinuxTerminal`, def, linuxTerminal)
	}
	r.Add(`HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved`, linuxTerminal,
		word("Open in Linux Terminal"))
	// Linux commands in the Run dialog, which ShellExecute asks the hook for.
	run := `HKCR\CLSID\` + linuxRun
	r.Add(run, def, "Linux commands")
	r.Add(run+`\InprocServer32`, def, `C:\xp\bin\linuxrun.dll`)
	r.Add(run+`\InprocServer32`, "ThreadingModel", "Apartment")
	r.Add(`HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\ShellExecuteHooks`, linuxRun, "Linux commands")
	// The Scrolling page, which main.cpl adds to Mouse Properties.
	scroll := `HKCR\CLSID\` + linuxScroll
	r.Add(scroll, def, "Mouse scrolling page")
	r.Add(scroll+`\InprocServer32`, def, `C:\xp\bin\linuxscroll.dll`)
	r.Add(scroll+`\InprocServer32`, "ThreadingModel", "Apartment")
	r.Add(`HKLM\Software\Microsoft\Windows\CurrentVersion\Controls Folder\Mouse\shellex\PropertySheetHandlers\Win4WineScroll`,
		def, linuxScroll)
	r.Add(`HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved`, linuxScroll, "Mouse scrolling page")
	iso := `HKCR\` + isoClass
	r.Add(iso, def, word("Disc Image File"))
	r.Add(iso+`\DefaultIcon`, def, `C:\xp\bin\iso-disc.ico`)
	r.Add(iso+`\shell`, def, "mount")
	r.Add(iso+`\shell\mount`, def, word("&Mount"))
	r.Add(iso+`\shell\mount\command`, def, `"C:\xp\bin\linux-launch.exe" --mount-iso "%1"`)
	// linux-apps puts this launcher there, with desktop-entry beside it.
	desktop := `HKCR\` + desktopClass
	r.Add(desktop, def, word("Linux Application"))
	r.Add(desktop+`\DefaultIcon`, def, "shell32.dll,2")
	r.Add(desktop+`\shell\open\command`, def, `"C:\xp\linux-apps\linux-launch.exe" --desktop "%1"`)
	// Network drives: Wine's mpr.dll loads the providers of this list.
	service := `HKLM\System\CurrentControlSet\Services\` + networkProvider
	r.Add(service+`\NetworkProvider`, "Name", "Microsoft Windows Network")
	r.Add(service+`\NetworkProvider`, "ProviderPath", `C:\xp\bin\linuxnp.dll`)
	r.Add(`HKLM\System\CurrentControlSet\Control\NetworkProvider\Order`, "ProviderOrder", networkProvider)
	if language == "ja" {
		// Japanese text in a font without it (Notepad's FixedSys): Windows
		// takes the characters from MS Gothic; Wine's Uniscribe, which edit
		// controls draw with, from SimSun, which the prefix lacks (Wine patch gdi32-uniscribe-fallback-baseline
		// puts the text on the line's baseline). The scripts' tags: hani, kana.
		for _, tag := range []string{"696e6168", "616e616b"} {
			r.Add(`HKCU\Software\Wine\Uniscribe\Fallback`, tag, "MS Gothic")
		}
	}
	return r
}

// connectionFile is where the extraction has one of CONNECTIONS: the tray
// group or its own ("" none).
func connectionFile(assets, name string) string {
	for _, group := range []string{"tray", "connections"} {
		if p := filepath.Join(assets, group, name); files.IsFile(p) {
			return p
		}
	}
	return ""
}

func networkRegistry(assets string) string {
	text, ok, err := xpnetwork.Registry(filepath.Join(assets, "tray"), nil)
	must(err)
	if !ok {
		return ""
	}
	return text
}

// hasConnections is whether XP's Network Connections folder can be set up:
// all its files and the network INFs (`w4w xp-network`).
func hasConnections(assets string) bool {
	for _, name := range connectionsDLLs {
		if connectionFile(assets, name) == "" {
			return false
		}
	}
	return networkRegistry(assets) != ""
}

func connectionsRegistry() *xpprefix.Reg {
	r := xpprefix.NewReg()
	for _, dll := range connectionsNative {
		r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, dll, "native")
	}
	for _, clsid := range netmanClasses {
		key := `HKCR\CLSID\` + clsid + `\InprocServer32`
		r.Add(key, def, "netman.dll")
		r.Add(key, "ThreadingModel", "Both")
		r.Add(key, "LocalServerInProcess", "")
	}
	// ncpa.cpl opens the folder by its name; Control Panel, which has the folder
	// itself, does not list the applet, as in XP.
	r.Add(`HKCU\Control Panel\don't load`, "ncpa.cpl", "No")
	r.Add(`HKLM\Software\Microsoft\Windows\CurrentVersion\ShellServiceObjectDelayLoad`, "Network.ConnectionTray",
		connectionTray)
	// The New Connection Wizard makes Remote Access (dial-up, VPN, PPPoE)
	// connections, which have nothing under them here (Wine's rasapi32): XP's
	// own policy leaves it out of the folder, for administrators too (as
	// measured on XP SP3).
	policies := `HKCU\Software\Policies\Microsoft\Windows\Network Connections`
	r.Add(policies, "NC_NewConnectionWizard", "0", "REG_DWORD")
	r.Add(policies, "NC_EnableAdminProhibits", "1", "REG_DWORD")
	return r
}

// env is dict(os.environ, WINEPREFIX=prefix, WINEDEBUG='-all', MORE...)
// without WINEARCH.
// env disables mscoree, unless MORE has overrides of its own: the first
// program after a Wine update updates the prefix, and would ask on a hidden
// display whether to install Mono.
func env(prefix string, more ...string) []string {
	base := []string{"WINEPREFIX=" + prefix, "WINEDEBUG=-all", "WINEDLLOVERRIDES=mscoree="}
	return winerun.Unset(winerun.Env(nil, append(base, more...)...), "WINEARCH")
}

// connections is XP's Network Connections folder: netshell.dll's and
// netcfgx.dll's own registrations, the classes and overrides of
// connections_registry, and XP's network components (`w4w xp-network`),
// with the files already in syswow64 (stage).
func connections(assets, prefix, wine string) {
	e := env(prefix)
	xputil.Run(e, false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s", `C:\windows\syswow64\netshell.dll`)
	// XP's netcfgx.dll registers the components' notify objects, TCP/IP's
	// (its Properties) among them; Wine's own registers none.
	xputil.Run(winerun.Env(e, "WINEDLLOVERRIDES=netcfgx=n"), false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s",
		`C:\windows\syswow64\netcfgx.dll`)
	regedit(wine, prefix, connectionsRegistry().Text())
	regedit(wine, prefix, networkRegistry(assets))
}

func module(dll string) map[string]string {
	path := `%SystemRoot%\system32\` + dll
	return map[string]string{"_SYS_MOD_PATH": path, "_MOD_PATH": path}
}

func reginst(path, encoding string) string {
	text, err := xpreg.Reginst(path, encoding)
	must(err)
	return text
}

func readINF(path string) string {
	text, err := xpreg.ReadINF(path)
	must(err)
	return text
}

// wizards is IE6's engine in rundll32 and XP Explorer, and the classes of
// XP's wizards that use it (IE_ENGINE_HOSTS), as .reg texts.
func wizards(assets string) []string {
	r := xpprefix.NewReg()
	for _, program := range ieEngineHosts {
		for _, dll := range xpprefix.IENative {
			value := "native"
			if slices.Contains(ieShared, dll) {
				value = "builtin"
			}
			r.Add(`HKCU\Software\Wine\AppDefaults\`+program+`\DllOverrides`, dll, value)
		}
	}
	texts := []string{r.Text()}
	netplwiz := filepath.Join(assets, "network/netplwiz.dll")
	if files.IsFile(netplwiz) {
		texts = append(texts, xpreg.HiveEntries(reginst(netplwiz, ""), "HKCR", []string{`CLSID\` + publishingWizard},
			xpreg.Options{Extra: module("netplwiz.dll")}))
	}
	photowiz := filepath.Join(assets, "shell", photoWizard)
	if files.IsFile(photowiz) {
		text := reginst(photowiz, "")
		for _, root := range []string{"HKCR", "HKLM"} {
			texts = append(texts, xpreg.HiveEntries(text, root, []string{""}, xpreg.Options{Extra: module(photoWizard)}))
		}
	}
	return texts
}

// hasPrint is whether both of XP's printer DLLs were extracted: one alone
// is of no use.
func hasPrint(assets string) bool {
	for _, name := range printDLLs {
		if !files.IsFile(filepath.Join(assets, "print", name)) {
			return false
		}
	}
	return true
}

// printRegistry is XP's printer windows in XP Explorer. Its Add Printer
// wizard installs Windows drivers, which cannot print here, so the policy
// turns it off.
func printRegistry() *xpprefix.Reg {
	r := xpprefix.NewReg()
	for _, name := range printDLLs {
		dll := strings.TrimSuffix(name, ".dll")
		r.Add(`HKCU\Software\Wine\DllOverrides`, dll, "builtin")
		r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, dll, "native")
	}
	r.Add(`HKCU\Software\Microsoft\Windows\CurrentVersion\Policies\Explorer`, "NoAddPrinter", "1", "REG_DWORD")
	return r
}

// sharingRegistry is what XP's setup registers for ntshrui.dll (HIVECLS.INF,
// HIVESFT.INF), and what it needs to show anything.
func sharingRegistry() *xpprefix.Reg {
	r := xpprefix.NewReg()
	r.Add(`HKCU\Software\Wine\DllOverrides`, "ntshrui", "builtin")
	r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, "ntshrui", "native")
	approved := `HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved`
	for _, clsid := range []string{sharingPage, sharingCopyHook} {
		key := `HKCR\CLSID\` + clsid
		r.Add(key, def, "Shell extensions for sharing")
		r.Add(key+`\InprocServer32`, def, sharing)
		r.Add(key+`\InprocServer32`, "ThreadingModel", "Apartment")
		r.Add(approved, clsid, "Shell extensions for sharing")
	}
	for _, item := range []string{"Directory", "Drive"} {
		for _, handlers := range []string{"ContextMenuHandlers", "PropertySheetHandlers"} {
			r.Add(`HKCR\`+item+`\shellex\`+handlers+`\Sharing`, def, sharingPage)
		}
	}
	r.Add(`HKCR\Directory\shellex\CopyHookHandlers\Sharing`, def, sharingCopyHook)
	key := `HKCR\CLSID\` + localMachine
	r.Add(key, def, "Shell Local Machine")
	r.Add(key+`\InprocServer32`, def, `C:\xp\bin\linuxshare.dll`)
	r.Add(key+`\InprocServer32`, "ThreadingModel", "Apartment")
	// The shell asks it whether a folder is shared.
	r.Add(`HKCR\Network\SharingHandler`, def, sharing)
	// Simple File Sharing is XP's own way on a computer outside a domain:
	// "Share this folder on the network". The Server service (Wine's
	// LanmanServer) need not run for it.
	r.Add(`HKLM\System\CurrentControlSet\Control\Lsa`, "ForceGuest", "1", "REG_DWORD")
	r.Add(`HKLM\System\CurrentControlSet\Services\LanmanServer\DefaultSecurity`, "SrvsvcDefaultShareInfo",
		hex.EncodeToString(readOnlyShare), "REG_BINARY")
	// Wine's netapi32 passes the shares to ours (patch netapi32-local-shares).
	r.Add(`HKLM\Software\win4wine`, "ShareProvider", `C:\xp\bin\linuxshare.dll`)
	return r
}

// accountsRegistry: Wine's netapi32 passes XP's User Accounts over the Linux
// users to ours (patch netapi32-local-accounts): linuxaccounts.dll, which the account helper
// of session/account.c serves.
func accountsRegistry() *xpprefix.Reg {
	r := xpprefix.NewReg()
	r.Add(`HKLM\Software\win4wine`, "AccountProvider", `C:\xp\bin\linuxaccounts.dll`)
	return r
}

// hasData is whether XP's database components were extracted.
func hasData(assets string) bool {
	for _, name := range []string{"msado15.dll", "oledb32.dll", "msjet40.dll"} {
		if !files.IsFile(filepath.Join(assets, "data", name)) {
			return false
		}
	}
	return true
}

func dataRegistry() *xpprefix.Reg {
	r := xpprefix.NewReg()
	for _, dll := range dataOverrides {
		r.Add(`HKCU\Software\Wine\DllOverrides`, dll, "native,builtin")
	}
	// The version of the data access components, as programs check for it (HIVESFT.INF).
	for _, name := range []string{"Version", "FullInstallVer"} {
		r.Add(`HKLM\Software\Microsoft\DataAccess`, name, "2.81.1132.0")
	}
	return r
}

type dataTarget struct{ source, target string }

// dataTargets are (file of the data group, where it goes in the prefix).
func dataTargets(prefix string) []dataTarget {
	drive := filepath.Join(prefix, "drive_c")
	common := filepath.Join(drive, "Program Files (x86)/Common Files")
	placed := map[string]string{}
	for _, f := range dataFolders {
		for _, name := range f.names {
			// Wine's folders may differ in case from XP's; Linux tells them apart.
			placed[name] = files.Find(common, f.path)
		}
	}
	system := filepath.Join(drive, "windows/syswow64")
	var out []dataTarget
	for _, source := range files.Glob(filepath.Join(prefix, "drive_c/xp/data"), "*") {
		dir, ok := placed[filepath.Base(source)]
		if !ok {
			dir = system
		}
		out = append(out, dataTarget{source, filepath.Join(dir, filepath.Base(source))})
	}
	return out
}

func stageData(prefix string) {
	for _, t := range dataTargets(prefix) {
		if !samefile.Same(t.source, t.target) {
			must(os.MkdirAll(filepath.Dir(t.target), 0o777))
			temporary := filepath.Join(filepath.Dir(t.target), "."+filepath.Base(t.target)+".xp")
			files.Copy(t.source, temporary)
			must(os.Rename(temporary, t.target))
		}
	}
}

// installData: XP's database components register themselves, as XP's
// setup has them do. After wineboot, which registers Wine's own ADO and
// OLE DB over them.
func installData(prefix, wine string) {
	e := env(prefix, "WINEDLLOVERRIDES=mscoree,mshtml=")
	targets := map[string]string{}
	for _, t := range dataTargets(prefix) {
		targets[filepath.Base(t.source)] = t.target
	}
	for _, name := range dataRegister {
		target, ok := targets[name]
		if !ok {
			continue
		}
		// By its path on C:, which the library writes into the registry.
		rel, err := filepath.Rel(filepath.Join(prefix, "drive_c"), target)
		must(err)
		path := `C:\` + strings.ReplaceAll(rel, "/", `\`)
		code := xputil.Run(e, false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s", path)
		if code != 0 {
			fmt.Printf("* %s did not register (regsvr32 returned %d)\n", name, code)
		}
	}
}

// searchNative are XP's own in XP Explorer only: the parser of the Search
// Companion's pages, written for IE5's XSL, which Wine's msxml3 does not have,
// and the text filter of the search for a word in the files, a stub in Wine.
var searchNative = []string{"msxml3.dll", "msxml3r.dll", "query.dll"}

// searchFilters are the filters of HTML, Office and mail files, which Wine
// does not have.
var searchFilters = []string{"nlhtml.dll", "offfilt.dll", "mimefilt.dll"}

var searchSystem = concat(searchNative, searchFilters)

func hasSearch(assets string) bool {
	for _, name := range append([]string{"srchasst.inf", "srchui.dll", "agentsvr.exe"}, searchSystem...) {
		if !files.IsFile(filepath.Join(assets, "search", name)) {
			return false
		}
	}
	return true
}

// searchTarget is the folder below %SystemRoot% that XP's setup puts NAME of
// the search group in, LCID being the Companion's language ("" none).
func searchTarget(name, lcid string) string {
	switch ext := filepath.Ext(name); {
	case name == "merlin.acs":
		return "msagent/chars"
	case ext == ".acs":
		return "srchasst/chars"
	case ext == ".xml" || ext == ".xsl":
		return "srchasst/mui/" + lcid
	case agentLanguage.MatchString(name):
		return "msagent/intl"
	case strings.HasPrefix(name, "ag") || name == "mslwvtts.dll":
		return "msagent"
	case ext == ".inf" || slices.Contains(searchSystem, name):
		return ""
	}
	return "srchasst"
}

var (
	agentLanguage = regexp.MustCompile(`^agt[0-9a-f]{4}\.dll$`)
	searchLCID    = regexp.MustCompile(`(?m)^LCID\s*=\s*"([0-9A-Fa-f]{4})"`)
)

// searchRegistry has XP's search pane show the Companion (srchui.dll), as
// XP's setup does for a new user.
func searchRegistry() *xpprefix.Reg {
	r := xpprefix.NewReg()
	for _, name := range searchNative {
		dll := strings.TrimSuffix(name, ".dll")
		r.Add(`HKCU\Software\Wine\DllOverrides`, dll, "builtin")
		r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, dll, "native")
	}
	explorer := `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer`
	r.Add(explorer, "FileFindBandHook", "{FFAC7A18-EDF9-40de-BA3F-49FC2269855E}")
	r.Add(explorer, "WebFindBandHook", "{68F2D3FC-8366-4a46-8224-58EFA2749425}")
	return r
}

// installSearch puts the Search Companion and Microsoft Agent in place and
// registers them.
func installSearch(assets, prefix, wine string) {
	inf, err := xpreg.ReadINF(filepath.Join(assets, "search/srchasst.inf"))
	must(err)
	lcid := "0409"
	if m := searchLCID.FindStringSubmatch(inf); m != nil {
		lcid = m[1]
	}
	windows := filepath.Join(prefix, "drive_c/windows")
	for _, source := range files.Glob(filepath.Join(assets, "search"), "*") {
		if folder := searchTarget(filepath.Base(source), lcid); folder != "" {
			must(os.MkdirAll(filepath.Join(windows, folder), 0o777))
			files.Copy(source, filepath.Join(windows, folder, filepath.Base(source)))
		}
	}
	regedit(wine, prefix, searchRegistry().Text())
	e := env(prefix, "WINEDLLOVERRIDES=mscoree,mshtml=;query=n")
	for _, dll := range []string{`system32\query.dll`, `system32\nlhtml.dll`, `system32\offfilt.dll`,
		`system32\mimefilt.dll`, `srchasst\srchui.dll`, `msagent\agentdp2.dll`, `msagent\agentdpv.dll`,
		`msagent\agentmpx.dll`, `msagent\agentpsh.dll`, `msagent\agentsr.dll`, `msagent\mslwvtts.dll`} {
		if code := xputil.Run(e, false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s", `C:\windows\`+dll); code != 0 {
			fmt.Printf("* %s did not register (regsvr32 returned %d)\n", dll, code)
		}
	}
	xputil.Run(e, false, 0, wine, `C:\windows\msagent\agentsvr.exe`, "/regserver")
}

var regSZ = regexp.MustCompile(`REG_(?:EXPAND_)?SZ[ \t]+(.*)`)

// unset says whether reg.exe's text for a default value is "(value not set)": a
// key without one. The text is in the user's language, in parentheses in all.
func unset(value string) bool {
	return strings.HasPrefix(value, "(") && strings.HasSuffix(value, ")")
}

// setClass makes files with EXTENSION those of CLASS, unless a program has
// given them a class of its own.
func setClass(wine, prefix, extension, class string) {
	e := env(prefix, "WINEDLLOVERRIDES=mscoree,mshtml=")
	out, _, status := xputil.Capture(e, 0, nil, true, wine, "reg", "query", `HKCR\`+extension, "/ve")
	var value []string
	if status == 0 {
		value = regSZ.FindStringSubmatch(out)
	}
	if value == nil || slices.Contains([]string{"", class}, strings.TrimSpace(value[1])) || unset(strings.TrimSpace(value[1])) {
		regedit(wine, prefix, "Windows Registry Editor Version 5.00\r\n\r\n"+
			"[HKEY_CLASSES_ROOT\\"+extension+"]\r\n@=\""+class+"\"\r\n")
	}
}

func lowerName(name string) string {
	if name == xpreg.NoneName || name == "" {
		return name
	}
	return strings.ToLower(name)
}

// fileTypesText is file_types(hivecls, shell32, present): the .reg text
// that gives FILE_TYPES what XP's setup registers for them (HIVECLS, its
// INF's text): the extension's class, the class's name, AlwaysShowExt and
// icon, and what runs a batch file; the names of the classes that Wine names in
// English; and the extensions of PERCEIVED_TYPES their kind (SHELL32, its
// REGINST's text). Only values missing from PRESENT (an export of HKCR)
// are added, and an extension that has another class keeps it.
func fileTypesText(hivecls, shell32, presentText string) string {
	present := xpreg.RegValues(presentText)
	const root = `HKEY_CLASSES_ROOT\`
	added := omap.New[string, *omap.Map[string, string]]()
	defaultOf := func(keys *omap.Map[string, *xpreg.RegKey], key string) string {
		line, _ := xpreg.Lookup(keys, root+key, xpreg.NoneName)
		if strings.HasPrefix(line, `@="`) && len(line) >= 4 {
			_, size := utf8.DecodeLastRuneInString(line)
			return line[3 : len(line)-size]
		}
		return ""
	}
	add := func(key, name, line string) {
		old, ok := xpreg.Lookup(present, root+key, lowerName(name))
		if !ok || old == `@=""` {
			values, ok := added.Get(root + key)
			if !ok {
				values = omap.New[string, string]()
				added.Set(root+key, values)
			}
			values.Set(name, line)
		}
	}
	// The names that Wine gives in English.
	var english []string
	for class, name := range xpreg.WineNames {
		if defaultOf(present, class) == name {
			key, _ := present.Get(strings.ToLower(root + class))
			delete(key.Values, xpreg.NoneName)
			english = append(english, class)
		}
	}
	sort.Strings(english)
	for _, class := range english {
		own := xpreg.RegValues(xpreg.HiveEntries(hivecls, "HKCR", []string{class}, xpreg.Options{}))
		if line, _ := xpreg.Lookup(own, root+class, xpreg.NoneName); line != "" {
			add(class, xpreg.NoneName, line)
		}
	}
	extensions := xpreg.RegValues(xpreg.HiveEntries(hivecls, "HKCR", fileTypes, xpreg.Options{}))
	classes := omap.New[string, string]()
	set := map[string]bool{}
	for _, extension := range fileTypes {
		name := defaultOf(extensions, extension)
		classes.Set(extension, name)
		if name != "" {
			set[name] = true
		}
	}
	var names []string
	for name := range set {
		names = append(names, name)
	}
	sort.Strings(names)
	xp := xpreg.RegValues(xpreg.HiveEntries(hivecls, "HKCR", names, xpreg.Options{}))
	for extension, name := range classes.All() {
		if name == "" {
			continue
		}
		if d := defaultOf(present, extension); d != "" && d != name {
			continue
		}
		add(extension, xpreg.NoneName, `@="`+name+`"`)
		for _, kv := range [][2]string{{name, xpreg.NoneName}, {name, "AlwaysShowExt"}, {name + `\DefaultIcon`, xpreg.NoneName}} {
			if line, _ := xpreg.Lookup(xp, root+kv[0], lowerName(kv[1])); line != "" {
				add(kv[0], kv[1], line)
			}
		}
		// What runs or edits a batch file; Wine has no commands for its class.
		if name == "batfile" || name == "cmdfile" {
			for _, verb := range []string{"open", "edit"} {
				key := name + `\shell\` + verb + `\command`
				if line, _ := xpreg.Lookup(xp, root+key, xpreg.NoneName); line != "" {
					add(key, xpreg.NoneName, line)
				}
			}
		}
		if icon, ok := fileTypeIcons[name]; ok {
			add(name+`\DefaultIcon`, xpreg.NoneName, "@=hex(2):"+winerun.HexBytes(textenc.UTF16LEBytes(icon+"\x00")))
		}
	}
	for _, k := range xpreg.RegValues(xpreg.HiveEntries(shell32, "HKCR", []string{""}, xpreg.Options{})).All() {
		extension := ""
		if len(k.Key) >= len(root) {
			extension = k.Key[len(root):]
		}
		line := k.Values["perceivedtype"]
		_, after, _ := strings.Cut(line, "=")
		if strings.HasPrefix(extension, ".") && !strings.Contains(extension, `\`) &&
			slices.Contains(perceivedTypes, strings.Trim(after, `"`)) {
			add(extension, "PerceivedType", line)
		}
	}
	// XP's setup gives text files' icon; wmp.inf has given audio's and video's.
	text := `SystemFileAssociations\text\DefaultIcon`
	if line, ok := xpreg.Lookup(xpreg.RegValues(xpreg.HiveEntries(hivecls, "HKCR", []string{text}, xpreg.Options{})), root+text, xpreg.NoneName); ok && line != "" {
		add(text, xpreg.NoneName, line)
	}
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for key, values := range added.All() {
		lines = append(lines, "["+key+"]")
		for _, line := range values.All() {
			lines = append(lines, line)
		}
		lines = append(lines, "")
	}
	return strings.Join(lines, "\r\n") + "\r\n"
}

// addFileTypes is XP's icons for file types, as far as the prefix has none
// (file_types).
func addFileTypes(assets, prefix, wine string) {
	inf := filepath.Join(assets, "inf/hivecls.inf")
	if !files.IsFile(inf) {
		return
	}
	e := env(prefix)
	temp, err := os.MkdirTemp("", "tmp")
	must(err)
	present := func() string {
		defer os.RemoveAll(temp)
		export := filepath.Join(temp, "classes.reg")
		xputil.Run(e, true, 0, wine, `C:\windows\syswow64\regedit.exe`, "/E", winerun.WindowsPath(export), "HKEY_CLASSES_ROOT")
		return readINF(export)
	}()
	shell32 := reginst(filepath.Join(assets, "system32/shell32.dll"), "")
	regedit(wine, prefix, fileTypesText(readINF(inf), shell32, present))
	regedit(wine, prefix, mediaTypesText(present))
}

// mediaTypes are Windows Media Player's classes, which XP's unregmp2.exe
// registers in code: those of a file's kind (audio, video) are for Explorer
// alone, and ShellExecute found no program for the others' files. TITLE is the
// number of the name in unregmp2.exe. (.avi, .mid and .wav have HIVECLS.INF's.)
var mediaTypes = []struct {
	class, name string
	title       int
	extensions  []string
}{
	{"mp3file", "MP3 Format Sound", 9925, []string{".mp3"}},
	{"m3ufile", "M3U file", 9926, []string{".m3u"}},
	{"mpegfile", "Movie Clip", 9902, []string{".m1v", ".mp2", ".mp2v", ".mpa", ".mpe", ".mpeg", ".mpg", ".mpv2"}},
	{"WMAFile", "Windows Media Audio file", 9912, []string{".wma"}},
	{"WMVFile", "Windows Media Audio/Video file", 9914, []string{".wmv"}},
	{"ASFFile", "Windows Media Audio/Video file", 9909, []string{".asf", ".wm"}},
	{"ASXFile", "Windows Media Audio/Video playlist", 9910, []string{".asx", ".wmx"}},
	{"WAXFile", "Windows Media Audio shortcut", 9911, []string{".wax"}},
	{"WVXFile", "Windows Media Audio/Video playlist", 9913, []string{".wvx"}},
	{"WPLFile", "Windows Media playlist", 9923, []string{".wpl"}},
	{"AUFile", "AU Format Sound", 9904, []string{".au", ".snd"}},
	{"AIFFFile", "AIFF Format Sound", 9903, []string{".aif", ".aifc", ".aiff"}},
	{"CDAFile", "CD Audio Track", 9918, []string{".cda"}},
}

// mediaTypesText is the .reg text of mediaTypes. An extension that has a class
// in PRESENT, an export of HKEY_CLASSES_ROOT, keeps it.
func mediaTypesText(present string) string {
	const root, folder = `HKEY_CLASSES_ROOT\`, `C:\Program Files (x86)\Windows Media Player\`
	values := xpreg.RegValues(present)
	r := xpprefix.NewReg()
	for _, t := range mediaTypes {
		for _, extension := range t.extensions {
			line, _ := xpreg.Lookup(values, root+extension, xpreg.NoneName)
			if class := strings.Trim(strings.TrimPrefix(line, "@="), `"`); class == "" {
				r.Add(`HKCR\`+extension, def, t.class)
			}
		}
		class := `HKCR\` + t.class
		if _, ok := xpreg.Lookup(values, root+t.class+`\shell\play\command`, xpreg.NoneName); ok {
			continue
		}
		r.Add(class, def, t.name)
		r.Add(class, "FriendlyTypeName", fmt.Sprintf("@%sunregmp2.exe,-%d", folder, t.title))
		r.Add(class+`\DefaultIcon`, def, folder+"wmplayer.exe,-120")
		r.Add(class+`\shell`, def, "play")
		for _, vo := range [][2]string{{"open", "/Open"}, {"play", "/Play"}} {
			r.Add(class+`\shell\`+vo[0]+`\command`, def, `"`+folder+`wmplayer.exe" `+vo[1]+` "%L"`)
		}
	}
	return r.Text()
}

func upperPrefix(line string, n int) string {
	var b strings.Builder
	for i, r := range line {
		if i >= n {
			break
		}
		b.WriteRune(unicode.ToUpper(r))
	}
	return b.String()
}

// shellNew is the New menu's items that XP's HIVECLS.INF registers (Text
// Document, Rich Text Document, Wave Sound, Shortcut, Briefcase): its
// ShellNew keys, as .reg text. The components' AddReg then changes some of
// them, as on XP.
func shellNew(assets string) string {
	text := readINF(filepath.Join(assets, "inf/hivecls.inf"))
	set := map[string]bool{}
	for _, line := range textenc.Lines(text) {
		if strings.HasPrefix(upperPrefix(line, 5), "HKCR,") && strings.Contains(strings.ToLower(line), "shellnew") {
			fields := xpreg.Fields(line)
			if len(fields) < 2 {
				panic(fmt.Errorf("IndexError: list index out of range"))
			}
			set[fields[1]] = true
		}
	}
	var keys []string
	for k := range set {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	var selected []string
	for _, k := range keys {
		if strings.HasSuffix(strings.ToLower(k), "shellnew") {
			selected = append(selected, k)
		}
	}
	return xpreg.HiveEntries(text, "HKCR", selected, xpreg.Options{})
}

func lastRunes(s string, n int) string {
	r := []rune(s)
	if len(r) > n {
		r = r[len(r)-n:]
	}
	return string(r)
}

// installComponents is XP's accessories and games, and the New menu (xp_components).
func installComponents(assets, prefix, wine string) {
	e := env(prefix)
	if hivecls := filepath.Join(assets, "inf/hivecls.inf"); files.IsFile(hivecls) {
		regedit(wine, prefix, shellNew(assets))
		regedit(wine, prefix, xpreg.HiveEntries(readINF(hivecls), "HKCR", xpcomponents.Classes, xpreg.Options{}))
	}
	links := func(text string) error {
		linkEnv := winerun.Env(e, "WINEDLLOVERRIDES=winemenubuilder.exe=d")
		out, errOut, status := xputil.Capture(linkEnv, 120*time.Second, &text, false, wine,
			filepath.Join(prefix, "drive_c/xp/bin/linux-links.exe"))
		var failed []string
		for _, line := range textenc.Lines(out) {
			if !strings.HasPrefix(line, "ok ") {
				failed = append(failed, line)
			}
		}
		if status != 0 || failed != nil {
			what := fmt.Sprintf("%q", failed)
			if failed == nil {
				what = lastRunes(errOut, 500)
			}
			fmt.Printf("* Start menu items failed: %s\n", what)
		}
		return nil
	}
	register := func(path string) error {
		xputil.Run(e, false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s", path)
		return nil
	}
	// XP's Wave Sound class (SoundRec, for .wav) has only Record; on XP, Windows
	// Media Player's unregmp2.exe adds Play and Open in code. The same verbs as
	// xp-explorer's install_wmp gives the other media types.
	player := `"%ProgramFiles%\Windows Media Player\wmplayer.exe"`
	verbs := xpprefix.NewReg()
	verbs.Add(`HKCR\SoundRec\shell`, def, "play")
	for _, vo := range [][2]string{{"open", "/Open"}, {"play", "/Play"}} {
		verbs.Add(`HKCR\SoundRec\shell\`+vo[0]+`\command`, def, player+" "+vo[1]+` "%1"`, "REG_EXPAND_SZ")
	}
	// The same for Video Clip (AVIFile, .avi), with the icon that .avi files have
	// from their kind (video).
	verbs.Add(`HKCR\AVIFile\DefaultIcon`, def, `%ProgramFiles%\Windows Media Player\wmplayer.exe,-120`, "REG_EXPAND_SZ")
	verbs.Add(`HKCR\AVIFile\shell`, def, "play")
	for _, vo := range [][2]string{{"open", "/Open"}, {"play", "/Play"}} {
		verbs.Add(`HKCR\AVIFile\shell\`+vo[0]+`\command`, def, player+" "+vo[1]+` "%1"`, "REG_EXPAND_SZ")
	}
	// MIDI Sequence (MIDFile, .mid and .rmi) with Media Player 5.1's command
	// (HIVECLS.INF's for MPlayer): Windows Media Player 9 cannot play MIDI here
	// (quartz has no parser for it); Media Player 5.1 plays it through the
	// synth (swsynth.dll) and closes at the end.
	verbs.Add(`HKCR\MIDFile\shell`, def, "play")
	verbs.Add(`HKCR\MIDFile\shell\play`, def, "&Play")
	verbs.Add(`HKCR\MIDFile\shell\play\command`, def, `mplay32.exe /play /close "%L"`)
	verbs.Add(`HKCR\MIDFile\shell\open`, def, "&Open")
	verbs.Add(`HKCR\MIDFile\shell\open\command`, def, `mplay32.exe "%L"`)
	// The EUDC registration XP carries, as `w4w win2k` plants it: the
	// code ranges under Nls\Codepage (without them eudcedit.exe exits at
	// startup) and the default EUDC font of each Far East code page (where
	// the editor saves and from which text draws the user's characters).
	eudcRange := `HKLM\SYSTEM\CurrentControlSet\Control\Nls\Codepage\EUDCCodeRange`
	for _, cr := range [][2]string{{"932", "F040-F9FC"}, {"936", "AAA1-AFFE,F8A1-FEFE,A140-A7A0"},
		{"949", "C9A1-C9FE,FEA1-FEFE"}, {"950", "FA40-FEFE,8E40-A0FE,8140-8DFE,C6A1-C8FE"},
		{"Unicode", "E000-F8FF"}} {
		verbs.Add(eudcRange, cr[0], cr[1])
	}
	for _, codepage := range []string{"932", "936", "949", "950"} {
		verbs.Add(`HKCU\EUDC\`+codepage, "SystemDefaultEUDCFont", `C:\windows\fonts\EUDC.TTE`)
	}
	regedit(wine, prefix, verbs.Text())
	copies, items, err := xpcomponents.Install(assets, prefix, user(prefix),
		func(text string) error { regedit(wine, prefix, text); return nil }, links, register)
	must(err)
	n := 0
	for _, i := range items {
		if i.File != "" {
			n++
		}
	}
	fmt.Printf("* %d files, %d Start menu items\n", len(copies), n)
	// XP's shell keeps the New menu's list here and would not show the new items.
	regedit(wine, prefix, "Windows Registry Editor Version 5.00\r\n\r\n[-HKEY_CURRENT_USER\\Software\\Microsoft"+
		"\\Windows\\CurrentVersion\\Explorer\\Discardable\\PostSetup\\ShellNew]\r\n\r\n")
}

// user is the user's profile folder name in the prefix.
func user(prefix string) string {
	entries, err := os.ReadDir(filepath.Join(prefix, "drive_c/users"))
	must(err)
	var names []string
	for _, e := range entries {
		p := filepath.Join(prefix, "drive_c/users", e.Name())
		if files.IsDir(p) && !files.IsSymlink(p) && !slices.Contains([]string{"public", "default"}, strings.ToLower(e.Name())) {
			names = append(names, e.Name())
		}
	}
	if u, ok := os.LookupEnv("USER"); ok && slices.Contains(names, u) {
		return u
	}
	if names != nil {
		return names[0]
	}
	return "Public"
}

// removals are the keys of earlier versions that are in the way (Reg only adds).
func removals() string {
	var b strings.Builder
	for _, key := range oldVerbs {
		b.WriteString(`[-HKEY_CLASSES_ROOT\` + key + "\\shell\\linuxterminal]\r\n\r\n")
	}
	return "Windows Registry Editor Version 5.00\r\n\r\n" + b.String()
}

// keyboardLayouts is XP's keyboard layouts (HKLM's Keyboard Layouts), as
// XP's setup registers them: HIVESYS.INF's US layouts and INTL.INF's
// language groups. Input methods (IME) are left out: they need their own
// files.
func keyboardLayouts(assets string) []string {
	dir := filepath.Join(assets, "intl")
	texts := []string{xpreg.HiveEntries(readINF(filepath.Join(dir, "hivesys.inf")), "HKLM", []string{layoutsKey}, xpreg.Options{})}
	raw, err := os.ReadFile(filepath.Join(dir, "intl.inf"))
	must(err)
	var text string
	if bytes.HasPrefix(raw, []byte{0xff, 0xfe}) || bytes.HasPrefix(raw, []byte{0xfe, 0xff}) {
		text = textenc.UTF16(raw)
	} else {
		text = textenc.Latin1(raw)
	}
	// Its strings and the sections that add the layouts of each language
	// group, named [AddReg] for xpreg (not the ones that remove them).
	var lines []string
	section, inSection := "", false
	for _, line := range textenc.Lines(text) {
		if strings.HasPrefix(strings.TrimSpace(line), "[") {
			section, inSection = strings.ToLower(strings.Trim(strings.TrimSpace(line), "[]")), true
			if section == "strings" || strings.HasPrefix(section, "kbd.lgreg.install.") {
				if section == "strings" {
					lines = append(lines, "[Strings]")
				} else {
					lines = append(lines, "[AddReg]")
				}
			}
		} else if inSection && (section == "strings" || strings.HasPrefix(section, "kbd.lgreg.install.")) {
			lines = append(lines, line)
		}
	}
	texts = append(texts, xpreg.HiveEntries(strings.Join(lines, "\n"), "HKLM", []string{layoutsKey}, xpreg.Options{}))
	return texts
}

// regedit is regedit(wine, prefix, text, programs).
func regedit(wine, prefix, text string, programs ...string) {
	xputil.Regedit(wine, env(prefix), "extras.reg", programs, text)
}

var mapID = regexp.MustCompile(`Time Zones\\([^"]+)","MapID",0x00000002,"([^"]*)"`)

// timeZones is XP's Date and Time Properties with Wine's time zones: their
// names in the prefix's language and XP's MapID (the world map's regions
// of a zone), from the user's HIVESFT.INF (prefix/tz-names.c).
func timeZones(assets, prefix, wine, language string) {
	helper := filepath.Join(bridge(), "tz-names.exe")
	hivesft := filepath.Join(assets, "inf/hivesft.inf")
	if !files.IsFile(helper) {
		fmt.Println("* Left out: time zone names, tz-names.exe is not built (bridge-wm/build.sh)")
		return
	}
	if files.IsFile(hivesft) {
		key := `HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Time Zones`
		var b strings.Builder
		b.WriteString("Windows Registry Editor Version 5.00\n\n")
		for _, m := range mapID.FindAllStringSubmatch(readINF(hivesft), -1) {
			b.WriteString("[" + key + `\` + m[1] + "]\n\"MapID\"=\"" + m[2] + "\"\n\n")
		}
		// Both registry views (C:\windows\regedit.exe is the 64-bit one).
		regedit(wine, prefix, b.String(), `C:\windows\syswow64\regedit.exe`, `C:\windows\regedit.exe`)
	}
	locale, ok := locales[language]
	if !ok {
		locale = "en_US.UTF-8"
	}
	xputil.Run(env(prefix, "LANG="+locale, "LC_ALL="+locale), false, 0, wine, helper)
}

var powerCfg = regexp.MustCompile(`(?m)^\[Control Panel\\\\PowerCfg\]`)

// powerSchemes is Power Options' schemes as XP sets them up, from the
// user's HIVEDEF.INF and HIVESFT.INF: Wine has none. A prefix that has them
// already keeps the user's choices.
func powerSchemes(assets, prefix, wine string) {
	hivedef, hivesft := filepath.Join(assets, "inf/hivedef.inf"), filepath.Join(assets, "inf/hivesft.inf")
	if !(files.IsFile(hivedef) && files.IsFile(hivesft)) {
		return
	}
	userReg, err := xputil.ReadTextReplace(filepath.Join(prefix, "user.reg"))
	must(err)
	if powerCfg.MatchString(userReg) {
		return
	}
	user := xpreg.HiveEntries(readINF(hivedef), "HKCU", []string{`Control Panel\PowerCfg`}, xpreg.Options{})
	machine := xpreg.HiveEntries(readINF(hivesft), "HKLM",
		[]string{`SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\PowerCfg`}, xpreg.Options{})
	regedit(wine, prefix, user)
	// The machine's part where the 32-bit Power Options reads it.
	regedit(wine, prefix, machine)
}

var notepadFont = regexp.MustCompile(`(?ms)^\[Software\\\\Microsoft\\\\Notepad\][^\[]*?^"lfFaceName"="([^"]*)"`)

// notepadDefaults is Notepad's font as XP sets it up, from the user's
// HIVEDEF.INF (FixedSys, 9 points); Wine's own default is System. A font
// the user chose stays.
func notepadDefaults(assets, prefix, wine string) {
	hivedef := filepath.Join(assets, "inf/hivedef.inf")
	if !files.IsFile(hivedef) {
		return
	}
	userReg, err := xputil.ReadTextReplace(filepath.Join(prefix, "user.reg"))
	must(err)
	if m := notepadFont.FindStringSubmatch(userReg); m != nil && m[1] != "System" {
		return
	}
	regedit(wine, prefix, xpreg.HiveEntries(readINF(hivedef), "HKCU", []string{`Software\Microsoft\Notepad`}, xpreg.Options{}))
}

// zoneNamesText is zone_names: the security zones' names and descriptions
// as XP's urlmon.dll registers them; Wine's are English.
func zoneNamesRegistry(assets, prefix, wine, language string) {
	urlmon := filepath.Join(assets, "ie/urlmon.dll")
	if !files.IsFile(urlmon) {
		return
	}
	encoding := "cp1252"
	if language == "ja" {
		encoding = "cp932"
	}
	strs := map[string]string{}
	for _, line := range textenc.Lines(reginst(urlmon, encoding)) {
		key, value, sep := strings.Cut(line, "=")
		if sep {
			strs[strings.ToLower(strings.TrimSpace(key))] = strings.Trim(strings.TrimSpace(value), `"`)
		}
	}
	zones := `Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones`
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for zone, name := range zoneNames {
		var values []string
		for _, vk := range [][2]string{{"DisplayName", "name_" + name}, {"Description", "desc_" + name}} {
			if s := strs[vk[1]]; s != "" {
				values = append(values, `"`+vk[0]+`"="`+s+`"`)
			}
		}
		if values != nil {
			for _, r := range []string{"HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE"} {
				lines = append(lines, fmt.Sprintf(`[%s\%s\%d]`, r, zones, zone))
				lines = append(lines, values...)
				lines = append(lines, "")
			}
		}
	}
	// Both registry views (C:\windows\regedit.exe is the 64-bit one).
	regedit(wine, prefix, strings.Join(lines, "\r\n")+"\r\n", `C:\windows\syswow64\regedit.exe`, `C:\windows\regedit.exe`)
}

// screenSaverMapping: Display Properties writes the chosen screen saver to
// system.ini's [boot] and reads it from the registry: Windows keeps that
// entry in the registry (IniFileMapping), which Wine follows once it is
// set up.
func screenSaverMapping(wine, prefix string) {
	e := env(prefix, "WINEDLLOVERRIDES=mscoree,mshtml=")
	// Wine reads the mapping from the 64-bit view only.
	xputil.Run(e, true, 0, wine, "reg", "add",
		`HKLM\Software\Microsoft\Windows NT\CurrentVersion\IniFileMapping\system.ini\boot`,
		"/v", "SCRNSAVE.EXE", "/d", `USR:Control Panel\Desktop`, "/f", "/reg:64")
}

func stop(wine, prefix string) {
	e := winerun.Env(nil, "WINEPREFIX="+prefix)
	server := filepath.Join(filepath.Dir(xputil.Which(wine)), "wineserver")
	xputil.Run(e, false, 30*time.Second, server, "-k")
	xputil.Run(e, false, 120*time.Second, server, "-w")
}

func copyFiles(assets, prefix string) {
	xp := filepath.Join(prefix, "drive_c/xp")
	must(os.MkdirAll(filepath.Join(xp, "bin"), 0o777))
	for _, helper := range helpers {
		files.Clone(filepath.Join(bridge(), helper), filepath.Join(xp, "bin", helper))
	}
	for _, old := range oldHelpers {
		files.Remove(filepath.Join(xp, "bin", old))
	}
	if files.IsDir(filepath.Join(assets, "tray")) {
		files.CopyTree(filepath.Join(assets, "tray"), filepath.Join(xp, "tray"))
	}
	native := filepath.Join(xp, "native")
	paths := concat([]string{filepath.Join(assets, "system32/duser.dll")}, files.Glob(filepath.Join(assets, "cpl"), "*"),
		files.Glob(filepath.Join(assets, "shell"), "*"))
	for _, path := range paths {
		if files.IsFile(path) {
			files.Copy(path, filepath.Join(native, filepath.Base(path)))
		}
	}
	// XP's screen savers where the Screen Saver tab looks for them: the 32-bit
	// system directory (syswow64), with logon.scr ("Windows XP") from the cpl group.
	system := filepath.Join(prefix, "drive_c/windows/syswow64")
	for _, path := range concat([]string{filepath.Join(assets, "cpl/logon.scr")}, files.Glob(filepath.Join(assets, "screensavers"), "*.scr")) {
		if files.IsFile(path) && files.IsDir(system) {
			files.Copy(path, filepath.Join(system, filepath.Base(path)))
		}
	}
	// XP's Windows Classic theme for Display Properties. A prefix has both
	// Wine's windows/resources/themes and win4wine's Resources/Themes; on
	// Linux they are two folders, and Display Properties lists one of them.
	windows := filepath.Join(prefix, "drive_c/windows")
	for _, name := range []string{"Resources/Themes", "resources/themes"} {
		if files.IsDir(filepath.Join(assets, "themes")) && files.IsDir(filepath.Join(windows, name)) {
			files.CopyTree(filepath.Join(assets, "themes"), filepath.Join(windows, name))
		}
	}
	copyIf := func(source, target string) {
		files.Copy(source, target)
	}
	for _, name := range com {
		if files.IsFile(filepath.Join(assets, "com", name)) {
			copyIf(filepath.Join(assets, "com", name), filepath.Join(native, name))
		}
	}
	if files.IsFile(filepath.Join(assets, "network/netplwiz.dll")) {
		for _, name := range network {
			copyIf(filepath.Join(assets, "network", name), filepath.Join(native, name))
		}
	}
	if files.IsFile(filepath.Join(assets, "network", sharing)) {
		copyIf(filepath.Join(assets, "network", sharing), filepath.Join(native, sharing))
	}
	copyUserAccounts(assets, prefix)
	if hasPrint(assets) {
		for _, name := range printDLLs {
			copyIf(filepath.Join(assets, "print", name), filepath.Join(native, name))
		}
	}
	if hasSearch(assets) {
		for _, name := range searchSystem {
			copyIf(filepath.Join(assets, "search", name), filepath.Join(native, name))
		}
	}
	if files.IsFile(filepath.Join(assets, "tray", sp2Strings)) {
		copyIf(filepath.Join(assets, "tray", sp2Strings), filepath.Join(native, sp2Strings))
	}
	if hasConnections(assets) {
		for _, name := range connectionsDLLs {
			copyIf(connectionFile(assets, name), filepath.Join(native, name))
		}
	}
	for _, name := range settings {
		// Power Options and its battery meter come with the tray (stobject.dll).
		for _, group := range []string{"settings", "tray"} {
			if files.IsFile(filepath.Join(assets, group, name)) {
				copyIf(filepath.Join(assets, group, name), filepath.Join(native, name))
				break
			}
		}
	}
	writeInfs(assets, windows)
	for _, name := range deviceInfs {
		if files.IsFile(filepath.Join(assets, "settings", name)) {
			must(os.MkdirAll(filepath.Join(windows, "inf/win4wine"), 0o777))
			copyIf(filepath.Join(assets, "settings", name), filepath.Join(windows, "inf/win4wine", name))
		}
	}
	// XP's setupapi.dll, for the device classes' icons only (registry()).
	if files.IsFile(filepath.Join(assets, "settings/setupapi.dll")) {
		must(os.MkdirAll(filepath.Join(filepath.Dir(windows), "xp/res"), 0o777))
		copyIf(filepath.Join(assets, "settings/setupapi.dll"), filepath.Join(filepath.Dir(windows), "xp/res/setupapi.dll"))
	}
	if files.IsFile(filepath.Join(assets, "intl/input.dll")) {
		for _, name := range intl {
			copyIf(filepath.Join(assets, "intl", name), filepath.Join(native, name))
		}
		mkdirExistOK(filepath.Join(windows, "inf"))
		copyIf(filepath.Join(assets, "intl/intl.inf"), filepath.Join(windows, "inf/intl.inf"))
	}
	if hasData(assets) {
		files.CopyTree(filepath.Join(assets, "data"), filepath.Join(xp, "data"))
	}
	// Ours, so that XP Explorer's stage() keeps the common controls 6 assembly
	// in winsxs and puts XP's comctl32 beside rundll32 (Wine patch ntdll-external-xp-comctl32-beside-exe).
	must(xputil.WriteText(filepath.Join(prefix, ".patched-wine"), "1\n"))
}

func mkdirExistOK(path string) {
	if err := os.Mkdir(path, 0o777); err != nil && !files.IsDir(path) {
		panic(err)
	}
}

// Display Properties' DPI setting (Settings, Advanced) lists the sizes of
// C:\windows\inf\font.inf's [Font Sizes] and installs its section
// Font.CP<OEM code page>.<DPI>, with the source disks of its LayoutFile: XP's
// own (FONT.INF, LAYOUT.INF), which copy the bitmap fonts of the size (in
// the Fonts folder already, from the user's medium: setupapi asks whether
// to keep them, as XP's does) and switch the system fonts and LogPixels in
// HKLM's hardware profile, where XP and Wine's XP shell read the DPI. An
// extraction made before it took them gets ours, without files or disks:
// the section only drops the user's own value, which Wine would otherwise
// read first.
var (
	fontSizes = []int{96, 120}
	codePages = []int{437, 720, 737, 775, 850, 852, 855, 857, 860, 861, 862, 863, 864, 865, 866, 869, 874, 932, 936, 949,
		950, 1250, 1251, 1252, 1253, 1254, 1255, 1256, 1257, 1258}
)

func fontInf() string {
	lines := []string{"[Version]", `Signature="$Windows NT$"`, "LayoutFile=layout.inf", "",
		"[Font Sizes]", "Normal=96", "Large=120", "",
		"[UserDPI]", `HKCU,"Control Panel\Desktop","LogPixels"`, ""}
	for _, cp := range codePages {
		for _, dpi := range fontSizes {
			lines = append(lines, fmt.Sprintf("[Font.CP%d.%d]", cp, dpi), "DelReg=UserDPI", "")
		}
	}
	return strings.Join(lines, "\r\n")
}

const layoutInf = "[Version]\r\nSignature=\"$Windows NT$\"\r\n\r\n[SourceDisksNames]\r\n1=win4wine\r\n"

func writeInfs(assets, windows string) {
	inf := filepath.Join(windows, "inf")
	mkdirExistOK(inf)
	font, layout := filepath.Join(assets, "inf/font.inf"), filepath.Join(assets, "inf/layout.inf")
	if files.IsFile(font) && files.IsFile(layout) {
		files.Copy(font, filepath.Join(inf, "font.inf"))
		files.Copy(layout, filepath.Join(inf, "layout.inf"))
		return
	}
	must(os.WriteFile(filepath.Join(inf, "font.inf"), []byte(fontInf()), 0o666))
	must(os.WriteFile(filepath.Join(inf, "layout.inf"), []byte(layoutInf), 0o666))
}

// themes is Display Properties' Windows XP and Windows Classic themes.
func themes(assets, prefix, wine string) {
	e := env(prefix, "WINEDLLOVERRIDES=themeui=n")
	// The Windows XP theme's Bliss.bmp: `w4w stage`'s StageMedia, at each start.
	// themeui's own registration: Theme.Manager, the visual style folders,
	// .theme and .msstyles files.
	xputil.Run(e, false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s", `C:\windows\system32\themeui.dll`)
	// The Windows Classic style's color schemes and the themes' visual style
	// settings, which XP's themeui writes at first logon and Wine's does not:
	// made from the user's HIVEDEF.INF and themeui.dll (`w4w xp-schemes`).
	hivedef, themeui := filepath.Join(assets, "inf/hivedef.inf"), filepath.Join(assets, "cpl/themeui.dll")
	if files.IsFile(hivedef) && files.IsFile(themeui) {
		text, err := xpschemes.Registry(readINF(hivedef), themeui)
		must(err)
		regedit(wine, prefix, text)
	}
}

// Stage puts XP's files back in syswow64 after Wine updates the prefix:
// XP Explorer's, the COM proxies over Wine's, the Regional and Language
// Options over Wine's intl.cpl, the network dialogs, XP's settings dialogs
// and the SP2 strings.
func Stage(prefix string) {
	xpprefix.Stage(prefix)
	// The helpers as bridge-wm/build.sh last built them.
	system := filepath.Join(prefix, "drive_c/windows/syswow64")
	type pair struct{ helper, folder string }
	var pairs []pair
	for _, h := range helpers {
		pairs = append(pairs, pair{h, filepath.Join(prefix, "drive_c/xp/bin")})
	}
	for _, h := range systemHelpers {
		pairs = append(pairs, pair{h, system})
	}
	// XP's User Accounts, if it is there, goes over our nusrmgr.cpl below.
	if files.IsFile(filepath.Join(prefix, "drive_c/xp/native", accountsApplet)) {
		for _, h := range accountsHelpers {
			pairs = append(pairs, pair{h, system})
		}
	}
	for _, p := range pairs {
		source, target := filepath.Join(bridge(), p.helper), filepath.Join(p.folder, p.helper)
		if files.IsFile(source) && files.IsDir(filepath.Dir(target)) && !samefile.Same(source, target) {
			temporary := filepath.Join(filepath.Dir(target), "."+p.helper+".new")
			// With its mode: the Linux helpers are programs.
			files.Clone(source, temporary)
			must(os.Rename(temporary, target))
		}
	}
	for _, name := range standIns {
		source, target := filepath.Join(bridge(), name), filepath.Join(system, name)
		if !files.IsFile(source) || !files.IsDir(system) {
			continue
		}
		if files.Exists(target) {
			data, err := os.ReadFile(target)
			must(err)
			if !bytes.Contains(data, notImpl) {
				fmt.Printf("* %s is there already (%s): left alone\n", name, target)
				continue
			}
		}
		if !samefile.Same(source, target) {
			temporary := filepath.Join(system, "."+name+".new")
			files.Copy(source, temporary)
			must(os.Rename(temporary, target))
		}
	}
	for _, name := range concat(intl, com, network, printDLLs, settings, connectionsDLLs, searchSystem, []string{sharing, sp2Strings, photoWizard, accountsApplet}) {
		source, target := filepath.Join(prefix, "drive_c/xp/native", name), filepath.Join(system, name)
		if files.IsFile(source) && !samefile.Same(source, target) {
			temporary := filepath.Join(system, "."+name+".xp")
			files.Copy(source, temporary)
			must(os.Rename(temporary, target))
		}
	}
	stageData(prefix)
}

// State is the applied version and Wine build ("" none).
func State(prefix string) string {
	text, err := xputil.ReadText(filepath.Join(prefix, Marker))
	if _, ok := err.(*textenc.DecodeError); ok {
		panic(err) // not text
	}
	if err != nil {
		return ""
	}
	return strings.TrimSpace(text)
}

// wanted: IE6 and Windows Media Player register again after each Wine
// build: wineboot registers Wine's own mshtml and wmp over them.
func wanted(wine string) string {
	return Version + " " + xpprefix.WineBuild(wine)
}

func apply(prefix, wine string) error {
	config, err := jsonfile.Load[jsonfile.Object](filepath.Join(prefix, "xp-shell.json"))
	must(err)
	assets := jsonfile.String(config, "assets")
	var missing []string
	for _, h := range concat(helpers, systemHelpers, standIns, accountsHelpers) {
		if !files.IsFile(filepath.Join(bridge(), h)) {
			missing = append(missing, h)
		}
	}
	if missing != nil {
		return exit.Fail("Missing %s: run bridge-wm/build.sh first", strings.Join(missing, ", "))
	}
	e := env(prefix, "WINEDLLOVERRIDES=mscoree,mshtml=")
	language := jsonfile.StringOr(config, "language", "en")
	// A prefix of another Wine build: the first regedit below would have Wine
	// start the update by itself, and InstallIE's update, which has to come
	// after XP's registrations, would do all of it again. That one is the
	// only one: until then Wine leaves the prefix as it is.
	must(shellprefix.HoldWineUpdate(prefix, wine))
	fmt.Println("* XP Explorer additions: files")
	stop(wine, prefix)
	copyFiles(assets, prefix)
	fmt.Println("* XP Explorer additions: registry")
	regedit(wine, prefix, removals())
	regedit(wine, prefix, registry(language).Text())
	regedit(wine, prefix, xpprefix.XPRegistrations(assets))
	if files.IsFile(filepath.Join(assets, "network", sharing)) {
		regedit(wine, prefix, sharingRegistry().Text())
	}
	if hasPrint(assets) {
		regedit(wine, prefix, printRegistry().Text())
	} else {
		fmt.Printf("* Left out: %s, which Printers and Faxes needs, were not both extracted\n", strings.Join(printDLLs, " and "))
	}
	regedit(wine, prefix, accountsRegistry().Text())
	if hasUserAccounts(assets) {
		regedit(wine, prefix, userAccountsRegistry().Text())
	} else {
		fmt.Println("* Left out: XP's User Accounts, which was not extracted; Control Panel opens ours")
	}
	for _, text := range wizards(assets) {
		regedit(wine, prefix, text)
	}
	if hasData(assets) {
		regedit(wine, prefix, dataRegistry().Text())
	} else {
		fmt.Println("* Left out: XP's database components (Jet, ADO), which were not extracted")
	}
	setClass(wine, prefix, ".iso", isoClass)
	setClass(wine, prefix, ".desktop", desktopClass)
	// HIVECLS.INF's classes. Without one, the kind (audio) sends MIDI files to
	// Windows Media Player, which cannot play them here. Media Player 5.1 asks
	// to repair its settings at each start while .avi is not AVIFile.
	for _, extension := range []string{".mid", ".midi", ".rmi"} {
		setClass(wine, prefix, extension, "MIDFile")
	}
	setClass(wine, prefix, ".avi", "AVIFile")
	screenSaverMapping(wine, prefix)
	timeZones(assets, prefix, wine, language)
	powerSchemes(assets, prefix, wine)
	notepadDefaults(assets, prefix, wine)
	zoneNamesRegistry(assets, prefix, wine, language)
	if files.IsFile(filepath.Join(assets, "intl/input.dll")) {
		for _, text := range keyboardLayouts(assets) {
			regedit(wine, prefix, text)
		}
	}
	// The Linux system's layout becomes XP's input language, once.
	xputil.Run(nil, false, 0, filepath.Join(root(), ".local/bridge/keyboard"), "seed", prefix, "--wine", wine)
	// With the wineserver stopped (KnownDlls), XP's files go in place.
	stop(wine, prefix)
	Stage(prefix)
	// SHGetSetSettings writes the task pane setting where XP's shell32 reads it.
	xputil.Run(e, false, 0, wine, `C:\xp\bin\startmenu.exe`, "webview")
	fmt.Println("* XP's sounds, Explorer settings, image previews and Network Connections")
	xpprefix.XPDefaults(assets, prefix, wine)
	stop(wine, prefix)
	fmt.Println("* XP's Windows XP and Windows Classic themes")
	themes(assets, prefix, wine)
	stop(wine, prefix)
	fmt.Println("* Internet Explorer 6 and Windows Media Player 9")
	xpprefix.InstallIE(assets, prefix, wine)
	// A Wine update registers XP's shell32 again, whose My Computer icon is
	// %SystemRoot%\Explorer.exe,0: Wine's explorer.exe, a blank page. Ours is
	// XP's explorer under its own name (`w4w/internal/registry`).
	regedit(wine, prefix, "Windows Registry Editor Version 5.00\r\n\r\n"+
		"[HKEY_CLASSES_ROOT\\CLSID\\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\DefaultIcon]\r\n"+
		"@=\"C:\\\\xp\\\\xp-explorer.exe,0\"\r\n")
	if hasData(assets) {
		fmt.Println("* XP's database components (ADO, OLE DB, Jet 4.0)")
		Stage(prefix)
		installData(prefix, wine)
		stop(wine, prefix)
	}
	if files.IsFile(filepath.Join(assets, "accessories/accessor.inf")) {
		fmt.Println("* XP's accessories and games, and the New menu")
		installComponents(assets, prefix, wine)
		stop(wine, prefix)
	} else {
		fmt.Println("* Left out: XP's accessories and games, which were not extracted")
	}
	if hasSearch(assets) {
		fmt.Println("* XP's Search Companion")
		installSearch(assets, prefix, wine)
		stop(wine, prefix)
	} else {
		fmt.Println("* Left out: XP's Search Companion, which was not extracted; Search has its classic pane")
	}
	// After everything that registers file types of its own.
	fmt.Println("* XP's file types and their icons")
	addFileTypes(assets, prefix, wine)
	stop(wine, prefix)
	Stage(prefix)
	if hasConnections(assets) {
		fmt.Println("* XP's Network Connections")
		connections(assets, prefix, wine)
		stop(wine, prefix)
	} else {
		fmt.Println("* Left out: XP's Network Connections folder, whose files were not all extracted")
	}
	must(xputil.WriteText(filepath.Join(prefix, Marker), wanted(wine)+"\n"))
	return nil
}

// Main runs `w4w extras ARGS...` and returns the exit status.
func Main(args []string) int {
	defer samefile.Save()
	fs := cli.New("w4w extras", "PREFIX", description)
	wineOption := fs.String("wine", "", "the Wine to use (default: the prefix's)")
	check := fs.String("check", "", "exit 1 when the additions are not up to date for this `WINE`")
	stage := fs.Bool("stage", false, "only bring the files up to date")
	prefix := files.ResolveExisting(cli.Parse(fs, args, 1, 1)[0])
	if !files.IsFile(filepath.Join(prefix, "xp-shell.json")) {
		return exit.Report("", exit.Fail("Not a dedicated XP prefix"))
	}
	if *check != "" {
		if State(prefix) != wanted(*check) {
			return 1
		}
		return 0
	}
	if *stage {
		if State(prefix) != "" {
			Stage(prefix)
		}
		return 0
	}
	wine := *wineOption
	if wine == "" {
		config, err := jsonfile.Load[jsonfile.Object](filepath.Join(prefix, "xp-shell.json"))
		must(err)
		wine = jsonfile.String(config, "wine")
	}
	return exit.Report("w4w extras", apply(prefix, wine))
}
