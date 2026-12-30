// Package extractwin7 is `w4w extract-win7`:
// extract the files of Windows 7's shell from a user supplied Windows 7 SP1
// x64 ISO.
package extractwin7

import (
	"fmt"
	"html"
	"math/big"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"unicode"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/etree"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/hive"
	"win4wine/w4w/internal/manifests"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

const description = `Extract the files of Windows 7's shell from a user supplied Windows 7 SP1 x64 ISO.

  w4w extract-win7 ISO OUTPUT

The ISO's sources/install.wim holds one image per edition; the shell's files
are the same in all of them, and the Professional image is used when there is
one (else the last). Only the files that the Windows 7 shell prefix uses are
kept (w4w win7), with the MUI files of the image's language, and the
registry entries of their components (w4w manifests). Nothing is
downloaded; the ISO and the extracted files stay on this machine.
`

const rtGroupIcon = 14

// ExtractVersion is EXTRACT_VERSION: bump when the extracted files change;
// setup.sh then extracts again.
const ExtractVersion = 47

// languages: the image's language -> our language (the session's and the prefix's).
var languages = map[string]string{"ja-JP": "ja", "en-US": "en"}

// system32: Windows 7's shell and the DLLs it uses from Windows 7
// (`w4w win7` says which are loaded only by the shell and which only
// for their resources).
var system32 = []string{"explorerframe.dll", "shell32.dll", "shlwapi.dll", "propsys.dll", "shdocvw.dll",
	"dui70.dll", "duser.dll", "profapi.dll", "sndvolsso.dll", "winbrand.dll", "shacct.dll",
	"thumbcache.dll", "authui.dll", "linkinfo.dll", "actxprxy.dll",
	// The Open, Save, Color, Font and Print dialogs
	"comdlg32.dll",
	"imageres.dll", "sud.dll", "DeviceCenter.dll", "printui.dll", "compstui.dll",
	// The shell's views in Windows Classic (Aero's shellstyle.dll is in its theme)
	"shellstyle.dll"}

// syswow64: their 32-bit copies (SysWOW64): every program of the session
// uses Windows 7's shell DLLs for its file dialogs (`w4w win7`).
var syswow64 = []string{"explorerframe.dll", "shell32.dll", "shlwapi.dll", "propsys.dll", "shdocvw.dll", "dui70.dll",
	"duser.dll", "profapi.dll", "sndvolsso.dll", "winbrand.dll", "shacct.dll", "thumbcache.dll",
	"authui.dll", "linkinfo.dll", "actxprxy.dll", "comdlg32.dll", "imageres.dll", "shellstyle.dll"}

// devices: Devices and Printers (DeviceCenter.dll): Function Discovery and
// its providers of devices (PnP) and printers, the provider process of the
// device display objects with the device metadata it reads, Windows
// Search's query parser for the view's filter, and the printers folder
// (prnfldr.dll) with its cache of the print queues and printui's helper
// (puiapi.dll). None of them has a Wine counterpart: placed in system32.
var devices = []string{"fundisc.dll", "fdProxy.dll", "DDOIProxy.dll", "DeviceDisplayObjectProvider.exe",
	"DeviceDisplayStatusManager.dll", "DDORes.dll", "fdPnp.dll", "fdprint.dll", "PNPXAssoc.dll",
	"PNPXAssocPrx.dll", "DeviceMetadataParsers.dll", "dmrc.dll", "devobj.dll", "devrtl.dll",
	"StructuredQuery.dll", "prncache.dll", "prnfldr.dll", "puiapi.dll"}

// deviceComponents: their components: the prefix imports their registry
// entries (registry-devices.reg).
var deviceComponents = []string{"fundisc", "fdproxy", "microsoft-windows-ddoiproxy", "microsoft-windows-fdddo",
	"microsoft-windows-d..isplaystatusmanager", "microsoft-windows-ddores",
	"microsoft-windows-fdpnp", "microsoft-windows-printing-fdprint", "pnpxassoc", "pnpxassocprx",
	"microsoft-windows-devicemetadataparsers", "microsoft-windows-mrc",
	"windowssearchengine-structuredquery", "microsoft-windows-printing-printcache",
	"microsoft-windows-p..randprintui-prnfldr"}

// tray: the notification area's system icons (stobject.dll: volume and
// power, with batmeter.dll's battery meter), the endpoints' icons
// (mmres.dll) and the volume flyout and mixer (SndVol.exe), which the
// volume icon opens. Placed in system32 as devices.
var tray = []string{"stobject.dll", "batmeter.dll", "mmres.dll", "SndVol.exe"}

// trayComponents: their registrations (registry-tray.reg): the system tray
// object, and the power settings and schemes that its power icon and the
// Power Options read.
var trayComponents = []string{"microsoft-windows-stobject", "microsoft-windows-p..-policy-definitions"}

// settings: Windows 7's own settings dialogs that work in the session:
// Date and Time (its changes reach the Linux system through Wine patches
// 0292 and 0301; its classes give the clock's calendar flyout) and Sound
// (the volume icon's Playback and Recording devices; Wine patches 0307 and
// 0176 give its device list and its tiles) and Power Options (its page in
// the Control Panel window, powercpl.dll, and its advanced settings,
// powercfg.cpl; Wine patches 0352 and 0178 give the plans and the saving,
// 0179 the advanced settings from the page) and System Properties'
// Computer Name (SystemPropertiesComputerName.exe with sysdm.cpl and
// netid.dll: the new name goes to the Linux host name, Wine patch 0298;
// 0354 to 0356 give what netid.dll needs) and Display's pages in the
// Control Panel window (Display.dll: text size, screen resolution;
// shgina.dll's local machine object {60664caf-...}, without which
// Display.dll opens no window; Wine patches 0168, 0181 to 0183 and 0358
// give the Control Panel's pictures, its page navigation, the resolution
// change and the text size) and System (systemcpl.dll, the Computer's
// Properties; its edition and logo from the branding DLLs below, its links
// to System Properties' tabs) and Display's ClearType Text Tuner
// (cttune.exe; it sets the smoothing for the user, its elevated server for
// all users is left out) and Mouse and Keyboard (main.cpl: their changes
// reach the Linux input through Wine patch 0294; devmgr.dll for their
// Hardware tabs, Wine patches 0363 and 0357, whose devices Wine patch 0366
// makes of the Linux mice and keyboards) and Personalization
// (themecpl.dll, Display's "Change color scheme") with its Window Color and
// Appearance (desk.cpl over Wine's own, themeui.dll; Wine patches 0187 to
// 0189 and 0368 to 0370 give what they need; its changes are not applied
// yet) and User Accounts (usercpl.dll, over the Linux users through the
// account provider, `w4w win7`, and Wine patches 0190 and 0386 to 0392;
// shpafact.dll, the elevation factory its administrator pages ask for) with
// User Account Control Settings (UserAccountControlSettings.exe and .dll;
// nothing in the session asks for them). The rest of the User Accounts and
// Family Safety category: Parental Controls (wpccpl.dll, Wpc.dll; Wine's
// wpc.dll prefers the native one), Windows CardSpace (infocardcpl.cpl with
// infocardapi.dll, icardres.dll for its name and icon; its service is not
// there, and it says so as Windows 7 does) and Credential Manager
// (Vault.dll; Wine patch 0393's vaultcli.dll has no vaults, as without the
// vault service). Region and Language (intl.cpl; Wine patch 0372 gives what
// it asks of kernel32) with its Text Services and Input Languages
// (input.dll; the session's keyboard layout follows its input languages,
// session/keyboard.c), and the Fonts folder (fontext.dll, with fms.dll that
// lists the fonts; 0192 gives the font files as Windows does), and the
// pictures' thumbnail provider (PhotoMetadataHandler.dll; Personalization
// shows the themes' backgrounds with it, from Wine's surrogate as Windows 7
// does: Wine patch 0201 passes the bitmaps on), the country theme's name
// (mctres.dll) and the search folder that the Desktop Background page lists
// a location's pictures with (SearchFolder.dll; without it the page stayed
// at the solid colors), and the screen savers that its Screen Saver
// Settings list and the session runs (session/screen.c), and Programs and
// Features (appwiz.cpl, with osbaseln.dll that it asks for the components of
// Windows that programs share), and the console windows' Properties and
// Defaults (console.dll, which Wine's conhost opens: patch 0478). Placed in
// system32 as devices.
var settings = []string{"timedate.cpl", "mmsys.cpl", "powercfg.cpl", "powercpl.dll", "sysdm.cpl", "netid.dll",
	"SystemPropertiesComputerName.exe", "SystemPropertiesAdvanced.exe", "SystemPropertiesRemote.exe",
	"SystemPropertiesProtection.exe", "Display.dll", "shgina.dll", "systemcpl.dll", "cttune.exe",
	"main.cpl", "devmgr.dll", "themecpl.dll", "themeui.dll", "desk.cpl",
	"usercpl.dll", "shpafact.dll", "UserAccountControlSettings.exe", "UserAccountControlSettings.dll",
	"wpccpl.dll", "Wpc.dll", "infocardcpl.cpl", "infocardapi.dll", "icardres.dll", "Vault.dll",
	"intl.cpl", "fontext.dll", "fms.dll", "input.dll", "PhotoMetadataHandler.dll", "mctres.dll",
	"SearchFolder.dll", "Bubbles.scr", "Mystify.scr", "PhotoScreensaver.scr", "Ribbons.scr",
	"scrnsave.scr", "ssText3d.scr", "appwiz.cpl", "osbaseln.dll", "console.dll"}

// settingsComponents: their registrations (registry-settings.reg).
var settingsComponents = []string{"microsoft-windows-timedate", "microsoft-windows-mmsys", "microsoft-windows-display",
	"microsoft-windows-shgina", "microsoft-windows-systemcpl",
	// Power Options' page and its plan object (powercpl.dll); powercfg.cpl
	// left out of Control Panel's items ("don't load"), as on Windows 7
	"microsoft-windows-powercpl", "microsoft-windows-powercfg",
	// Personalization, its Window Color and Appearance and desk.cpl
	"microsoft-windows-themecpl", "microsoft-windows-themeui", "microsoft-windows-desk",
	"microsoft-windows-personalization",
	// User Accounts, its elevation factory and User Account Control Settings
	"microsoft-windows-usercpl", "microsoft-windows-shpafact",
	"microsoft-windows-u..ountcontrolsettings",
	// Parental Controls, Windows CardSpace and Credential Manager
	"microsoft-windows-parentalcontrolspanel", "microsoft-windows-p..talcontrolssettings",
	"wcf-infocardcpl_cpl", "microsoft-windows-security-vault-cpl",
	// Region and Language, the Fonts folder, and Mouse and Keyboard's
	// items (the Hardware and Sound category's Mouse link)
	"microsoft-windows-intl", "microsoft-windows-fontext", "microsoft-windows-main",
	// The pictures' thumbnails (Personalization's themes, Explorer's views)
	// and the search folder (the Desktop Background page's pictures)
	"microsoft-windows-photometadatahandler", "microsoft-windows-searchfolder",
	// The search: and search-ms: protocols and the object that runs them
	// (explorerframe.dll), which the Start menu's "See more results" and
	// search-ms: links run
	"microsoft-windows-search-explorer",
	// Programs and Features and the Create Shortcut wizard
	"microsoft-windows-appwiz"}

// settingsWow64: the 32-bit ones of settings, with their registrations
// (registry-settings-wow64.reg): Programs and Features uninstalls 32-bit
// programs in a 32-bit dllhost.exe. And runonce.exe, with which explorer.exe
// starts the 32-bit programs of the Run key. Placed in syswow64.
var settingsWow64 = []string{"appwiz.cpl", "osbaseln.dll", "runonce.exe"}
var settingsWow64Components = []string{"microsoft-windows-appwiz"}

// network: Windows 7's Network Connections (ncpa.cpl opens the folder,
// netshell.dll, which loads nlaapi.dll and wlanutil.dll), a connection's
// properties (netcfgx.dll: the network components and their bindings) and
// the TCP/IP properties (tcpipcfg.dll): Wine patches 0313 and 0315 to 0321
// give the connections (the Linux interfaces, setupapi and netman), the
// components' strings and icons and the settings, which go to
// NetworkManager. The Network and Sharing Center (netcenter.dll, with
// qutil.dll), the Control Panel's way to the connections ("Change adapter
// settings"), with its network map and its networks from Wine patch 0333's
// Network List Manager; the notification area's network icon (pnidui.dll,
// netshell's component registers it) with its flyout (VAN.dll, View
// Available Networks; it closes unless a media manager such as RASMM.dll is
// registered). Placed in system32 as devices, netcfgx.dll over Wine's own.
var network = []string{"ncpa.cpl", "netshell.dll", "nlaapi.dll", "wlanutil.dll", "netcfgx.dll", "tcpipcfg.dll",
	"netcenter.dll", "qutil.dll", "pnidui.dll", "VAN.dll", "RASMM.dll",
	// the device classes' names (their keys' ClassDesc, SysClass.dll's strings)
	"SysClass.dll"}

// networkComponents: their registrations (registry-network.reg), with the
// network components' keys from the image's SYSTEM hive (networkRegistry).
var networkComponents = []string{"microsoft-windows-netshell", "microsoft-windows-networkcenter", "microsoft-windows-van",
	"microsoft-windows-rasmm"}

// networkClasses: the network components' classes, their keys in the SYSTEM hive.
var networkClasses = []string{"{4D36E973-E325-11CE-BFC1-08002BE10318}", "{4D36E974-E325-11CE-BFC1-08002BE10318}",
	"{4D36E975-E325-11CE-BFC1-08002BE10318}"}

const netClass = "{4D36E972-E325-11CE-BFC1-08002BE10318}"

// deviceClasses: the mouse and keyboard classes, whose devices Wine patch
// 0366 makes of the Linux ones with these INFs (in the prefix's
// inf\win4wine) and their strings' translations.
var deviceClasses = []string{"{4D36E96F-E325-11CE-BFC1-08002BE10318}", "{4D36E96B-E325-11CE-BFC1-08002BE10318}"}
var deviceINFs = []string{"msmouse", "keyboard", "input"}

// namedClasses: the other classes that Wine has devices of, with the DLL and
// the number of their names. Only the name and the icon are taken, for Device
// Manager: their keys also name class installers and filter drivers, which the
// prefix does not have.
var namedClasses = []struct {
	guid, dll string
	id        int
}{
	{"{4D36E967-E325-11CE-BFC1-08002BE10318}", "storprop.dll", 17000}, // disk drives
	{"{4D36E968-E325-11CE-BFC1-08002BE10318}", "dispci.dll", 3100},    // display adapters
	{"{4D36E96E-E325-11CE-BFC1-08002BE10318}", "montr_ci.dll", 3100},  // monitors
	{"{4D36E978-E325-11CE-BFC1-08002BE10318}", "msports.dll", 10000},  // ports
	{"{4D36E97D-E325-11CE-BFC1-08002BE10318}", "", 0},                 // system devices (SysClass.dll, in the prefix)
	{"{6BDD1FC6-810F-11D0-BEC7-08002BE2092F}", "sti_ci.dll", 52},      // imaging devices
	{"{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}", "hid.dll", 101},        // human interface devices
}

// classIcons: where the prefix keeps Windows 7's setupapi.dll, read for the
// device classes' icons (the class keys' IconPath) only.
const classIcons = `C:\w7\res\setupapi.dll`

// components: the components of these files, whose registry entries the prefix gets.
var components = []string{"microsoft-windows-explorer", "microsoft-windows-explorerframe", "microsoft-windows-shell32",
	"microsoft-windows-shlwapi", "microsoft-windows-propsys", "microsoft-windows-shdocvw",
	"microsoft-windows-dui70", "microsoft-windows-duser", "microsoft-windows-profapi",
	"microsoft-windows-audio-volumecontrol", "microsoft-windows-branding-engine",
	"microsoft-windows-shacct", "microsoft-windows-thumbnailcache",
	"microsoft-windows-authentication-authui", "microsoft-windows-linkinfo",
	"microsoft-windows-activexproxy", "microsoft-windows-imageres", "microsoft-windows-sud",
	"microsoft-windows-devicecenter", "microsoft-windows-comdlg32",
	// The shell's settings (Explorer\Advanced) and the Network folder's registration.
	"microsoft-windows-shell-client", "microsoft-windows-networkexplorer",
	// Text files' type, icon and verbs.
	"microsoft-windows-notepad"}

// Python's \d and \w (Unicode) in Go's syntax.
const (
	digit = `\p{Nd}`
	word  = `[\p{L}\p{N}_]`
)

// programFonts: Arial (and Black), Calibri, Cambria, Candara, Comic Sans MS,
// Consolas, Constantia, Corbel, Courier New, Franklin Gothic, Gabriola,
// Georgia, Impact, Lucida Console and Sans Unicode, MV Boli, Palatino
// Linotype, Segoe Print, Script, UI Semibold and Black, Sylfaen, Symbol, Times New
// Roman, Trebuchet MS, Verdana, Webdings and Wingdings.
const programFonts = `arial(bd|bi|i)?\.ttf|ariblk\.ttf|(calibri|candara|constan|corbel|consola|georgia|verdana)(b|i|z|l|li)?\.ttf|` +
	`cambria\.ttc|cambria[biz]\.ttf|comic(bd|i|z)?\.ttf|cour(bd|bi|i)?\.ttf|framd(it)?\.ttf|gabriola\.ttf|impact\.ttf|` +
	`lucon\.ttf|l_10646\.ttf|mvboli\.ttf|pala(b|bi|i)?\.ttf|segoe(pr|sc)b?\.ttf|segui(sb|sbi|sli|bl|bli|li)\.ttf|sylfaen\.ttf|` +
	`symbol\.ttf|times(bd|bi|i)?\.ttf|trebuc(bd|bi|it)?\.ttf|webdings\.ttf|wingding\.ttf`

// fonts: Segoe UI, Tahoma and Microsoft Sans Serif (MS Shell Dlg 2, MS
// Shell Dlg), and Meiryo and MS UI Gothic (msgothic.ttc) for Japanese.
// Segoe UI Symbol (Calculator's Backspace and 1/x keys) and Consolas
// (Calculator's display and worksheets).
// Marlett: its hinted glyphs are the Windows Classic caption buttons' and
// the Start menu's arrows (Wine's own Marlett has no hinting, and crosses
// for those arrows). And for English media the console's Raster Fonts: the
// Terminal font of the code pages 437 and 850, and the old programs' MS Sans
// Serif, MS Serif, Courier, Small Fonts, System and Fixedsys (Wine's have
// fewer sizes). Segoe UI Symbol and Segoe MDL2
// Assets hold the pictures of Windows 8's and 10's Start and taskbar. The
// programs' own (programFonts): their widths and shapes differ between
// Windows versions, and from those of a host that has some of them.
var fonts = map[string]*regexp.Regexp{
	"ja": regexp.MustCompile(`^(segoeui` + word + `*\.ttf|tahoma` + word + `*\.ttf|micross\.ttf|meiryo` + word + `*\.ttc|msgothic\.ttc|marlett\.ttf|seguisym\.ttf|segmdl2\.ttf|` + programFonts + `|vga932\.fon|app932\.fon)$`),
	"en": regexp.MustCompile(`^(segoeui` + word + `*\.ttf|tahoma` + word + `*\.ttf|micross\.ttf|marlett\.ttf|seguisym\.ttf|segmdl2\.ttf|` + programFonts + `|` +
		`(dosapp|app850|vgaoem|vga850|8514oem|(cga|ega)(40|80)(woa|850)|coure|serife|sserife|smalle|vgasys|vgafix)\.fon)$`),
}

// fontComponents: the components of those fonts: only their names in the
// registry's Fonts key are read (fonts.json), for the Fonts folder
// (`w4w win7`). Their other values (font substitutes, the console's
// font) are left out.
var fontComponents = []string{"microsoft-windows-font-truetype-segoeui", "microsoft-windows-font-truetype-tahoma",
	"microsoft-windows-font-truetype-consolas",
	"microsoft-windows-f..-microsoftsansserif", "microsoft-windows-font-truetype-meiryo",
	"microsoft-windows-f..truetype-meiryobold", "microsoft-windows-font-truetype-msgothic"}

// startMenu: the localized names of the Start menu's folders.
var startMenu = []string{"Start Menu", "Start Menu/Programs", "Start Menu/Programs/Startup",
	"Start Menu/Programs/Administrative Tools"}

// quickLaunch: the default user's Quick Launch folder: Show Desktop, Window
// Switcher and their localized names.
var quickLaunch = []string{"Shows Desktop.lnk", "Window Switcher.lnk", "desktop.ini"}

// userShortcuts: Explorer's own items of a new user's Start menu, as files:
// Explorer pins its item to the taskbar at the first logon and takes the
// taskbar button's icon and name from it (its AppUserModelID). The Win+X
// menu's (winX) carry a hash without which Explorer leaves an item out.
var userShortcuts = []string{"desktop.ini", "Documents.lnk", "Pictures.lnk",
	"Accessories/desktop.ini", "Accessories/Windows Explorer.lnk", "Accessories/Run.lnk",
	"Accessories/System Tools/desktop.ini", "Accessories/System Tools/computer.lnk", "Accessories/System Tools/Control Panel.lnk",
	"System Tools/desktop.ini", "System Tools/File Explorer.lnk", "System Tools/Run.lnk", "System Tools/computer.lnk",
	"System Tools/Control Panel.lnk"}

const winX = "Users/Default/AppData/Local/Microsoft/Windows/WinX/"

type app struct{ arch, name string }

func archApps(arch string, names ...string) []app {
	out := make([]app, len(names))
	for i, n := range names {
		out[i] = app{arch, n}
	}
	return out
}

type appGroup struct {
	group string
	files []app
}

// apps (APPS): Windows 7's own programs, which `w4w win7` installs as
// Windows 7's setup does: the components (WinSxS) that hold these files,
// each with the component of its strings in the language (FILE.mui). A
// component's manifest says where its files go, its Start menu shortcuts
// and its registry entries.
// accessories: Calculator, Character Map (with the names of the characters, a
// DLL without which it does not start), Paint, WordPad, Sound Recorder,
// Snipping Tool, Sticky Notes, Private Character Editor (and the help
// pane's proxy, which it creates at startup and stops without), the ribbon
// of Paint and WordPad, the Briefcase, MFC (WordPad), Command Prompt (64-bit
// and 32-bit: a 32-bit program's batch files run in syswow64's), Task Manager
// (which lists the Linux programs too), Notepad, Alt+Tab's box, Magnifier
// (with Wine's magnification.dll: Windows 7's draws through win32k calls
// that Wine's user32 does not have).
// games: those that need no network. data: Jet 4.0, DAO and the 32-bit
// data access components (ADO, OLE DB), for programs with a database
// (Windows 7 has no 64-bit Jet). "wow64" is the 32-bit component (wow64_
// or x86_).
// console: the management console with Services and Device Manager.
// shortcuts: only the Start menu items of these components that open
// these programs (Windows Explorer in Accessories), which are the
// session's shell: none of their files or registry entries (shortcutsGroup). The shell's component
// has other items too (Run, Help, Control Panel), which open shell
// objects; they are left out.
var apps = []appGroup{
	{"accessories", append(archApps("amd64",
		"calc.exe", "charmap.exe", "mspaint.exe", "wordpad.exe", "SoundRecorder.exe", "SnippingTool.exe",
		"StikyNot.exe", "eudcedit.exe", "helppaneproxy.dll", "UIRibbon.dll", "syncui.dll", "mfc42u.dll", "cmd.exe",
		"Magnify.exe", "getuname.dll", "taskmgr.exe", "notepad.exe",
		// Win+P, and the link of the displays' page
		"DisplaySwitch.exe",
		// Alt+Tab's box with the windows' pictures; Windows 8's is with its shell (immersiveFiles)
		"AltTab.dll",
		// The ink objects: Snipping Tool's pen and Sticky Notes' text
		// (InkObj.dll starts wisptis.exe)
		"InkObj.dll", "rtscom.dll", "InkDiv.dll", "tpcps.dll", "InkEd.dll", "wisptis.exe"),
		app{"wow64", "UIRibbon.dll"}, app{"wow64", "syncui.dll"}, app{"wow64", "cmd.exe"}, app{"wow64", "taskmgr.exe"},
		app{"wow64", "notepad.exe"})},
	{"games", archApps("amd64",
		"Solitaire.exe", "SpiderSolitaire.exe", "FreeCell.exe", "Hearts.exe", "MineSweeper.exe", "PurblePlace.exe",
		"Mahjong.exe", "Chess.exe", "CardGames.dll")},
	{"data", archApps("wow64",
		"msado15.dll", "msader15.dll", "msadox.dll", "msadomd.dll", "msadrh15.dll", "msjro.dll", "msado27.tlb",
		"msadce.dll", "msadco.dll", "oledb32.dll", "oledb32r.dll", "msdadc.dll", "msdaenum.dll", "msdaer.dll",
		"msdaps.dll", "msdasc.dll", "msdasql.dll", "msdatl3.dll", "msdart.dll", "dao360.dll", "msjet40.dll",
		"msjetoledb40.dll", "msjint40.dll", "msjter40.dll", "msjtes40.dll", "mswstr10.dll", "mswdat10.dll",
		"msrd2x40.dll", "msrd3x40.dll", "msrepl40.dll", "msexch40.dll", "msexcl40.dll", "msltus40.dll",
		"mspbde40.dll", "mstext40.dll", "msxbde40.dll", "expsrv.dll", "vbajet32.dll")},
	{"console", archApps("amd64", "mmc.exe", "mmcndmgr.dll", "filemgmt.dll", "services.msc", "devmgr.dll")},
	{shortcutsGroup, archApps("amd64", "explorer.exe")},
}

// shortcutsGroup is the group of apps whose components give their Start menu
// items only.
const shortcutsGroup = "shortcuts"

// shortcutProgram: TARGET is one of shortcutsGroup's programs.
func shortcutProgram(target string) bool {
	name := pystr.Lower(target[strings.LastIndex(target, `\`)+1:])
	for _, g := range apps {
		if g.group != shortcutsGroup {
			continue
		}
		for _, f := range g.files {
			if pystr.Lower(f.name) == name {
				return true
			}
		}
	}
	return false
}

// extendedViewRe: the management console's "Extended" tab of a list, which is
// left out. It is a page for Internet Explorer's own features (behaviors,
// CSS expressions), blank with Wine's HTML engine, and the first one shown.
// Consoles open with the list alone, as their "Standard" tab.
var extendedViewRe = regexp.MustCompile(`(?mi)^"\{B708457E-DB61-4C55-A92F-0D4B5E9B1224\}"=.*\r?\n`)

// appSkip: files of these components that are not installed: their licenses.
const appSkip = ".xrm-ms"

// wow64Runtime: where a 32-bit component's files go on 64-bit Windows 7.
var wow64Runtime = func() map[string]string {
	m := map[string]string{}
	for k, v := range manifests.Runtime {
		m[k] = v
	}
	m["runtime.system32"] = `C:\windows\syswow64`
	m["runtime.programFiles"] = `C:\Program Files (x86)`
	m["runtime.commonFiles"] = `C:\Program Files (x86)\Common Files`
	return m
}()

// wim: 7z shows a WIM that holds one image (the media of a single edition,
// such as Enterprise) without the image's number in its paths and without
// [1].xml, unless it is told to show the number.
const wim = "-mis=on"

var versionRe = regexp.MustCompile(`_(` + digit + `+)\.(` + digit + `+)\.(` + digit + `+)\.(` + digit + `+)_`)

// version is the component's version in NAME (as numbers), or (0,).
func version(name string) []*big.Int {
	m := versionRe.FindStringSubmatch(name)
	if m == nil {
		return []*big.Int{big.NewInt(0)}
	}
	out := make([]*big.Int, 4)
	for i := range out {
		n, err := pyint.ParseBig(m[i+1], 10)
		extract.Must(err)
		out[i] = n
	}
	return out
}

// compareVersions compares two versions as Python compares tuples.
func compareVersions(a, b []*big.Int) int {
	for i := 0; i < len(a) && i < len(b); i++ {
		if c := a[i].Cmp(b[i]); c != 0 {
			return c
		}
	}
	return len(a) - len(b)
}

// sortByVersion is sorted(items, key=version) (stable).
func sortByVersion(items []string) []string {
	keys := make(map[string][]*big.Int, len(items))
	for _, it := range items {
		if _, ok := keys[it]; !ok {
			keys[it] = version(it)
		}
	}
	sort.SliceStable(items, func(i, j int) bool { return compareVersions(keys[items[i]], keys[items[j]]) < 0 })
	return items
}

func runQuiet(args ...string) {
	_, err := winerun.Run(winerun.Opts{Check: true, Stdout: winerun.Discard}, args...)
	extract.Must(err)
}

type image struct{ index, edition, language string }

// findText is element.findtext(path): the text of the element at PATH
// (slash-separated tags), "" for no text; ok is false when there is none.
func findText(e *etree.Element, path string) (string, bool) {
	for _, tag := range strings.Split(path, "/") {
		if e = e.Find(tag); e == nil {
			return "", false
		}
	}
	return e.Text, true
}

// images are [(index, edition, default language)] of install.wim's x64 images.
func images(wimPath, temp string) []image {
	runQuiet("7z", "x", "-y", wim, "-o"+temp, wimPath, "[1].xml")
	data, err := os.ReadFile(filepath.Join(temp, "[1].xml"))
	extract.Must(err)
	root, err := etree.ParseBytes([]byte(textenc.UTF16(data)))
	extract.Must(err)
	var found []image
	for _, img := range root.Iter("IMAGE") {
		if arch, ok := findText(img, "WINDOWS/ARCH"); !ok || arch != "9" {
			continue
		}
		index, ok := img.Get("INDEX")
		if !ok {
			index = "None"
		}
		edition, _ := findText(img, "WINDOWS/EDITIONID")
		if edition == "" {
			flags, _ := findText(img, "FLAGS")
			edition = vistaEditions[strings.ToUpper(flags)]
		}
		lang, _ := findText(img, "WINDOWS/LANGUAGES/DEFAULT")
		found = append(found, image{index, edition, lang})
	}
	return found
}

// listing is the paths of image INDEX in install.wim, keyed by their lower case path.
func listing(wimPath, index string) *omap.Map[string, string] {
	out, _, err := winerun.Output(winerun.Opts{Check: true}, "7z", "l", "-ba", "-slt", wim, wimPath)
	extract.Must(err)
	prefix := index + "/"
	paths := omap.New[string, string]()
	for _, line := range pystr.SplitLines(textenc.UTF8Replace(out)) {
		if strings.HasPrefix(line, "Path = ") && strings.HasPrefix(line[7:], prefix) {
			path := line[7+len(prefix):]
			paths.Set(pystr.Lower(path), path)
		}
	}
	return paths
}

type appKey struct{ group, arch, stem string }

var (
	sxsFolderRe   = regexp.MustCompile(`^windows/winsxs/((amd64|wow64|x86)_[^/]+)/([^/]+)$`)
	sxsManifestRe = regexp.MustCompile(`^windows/winsxs/manifests/(.+)\.manifest$`)
)

type folderEntry struct{ prefix, stem string }

// stringsFile is the file with NAME's strings in a language: a console
// (.msc) has a whole file of the same name for each.
func stringsFile(name string) string {
	if strings.HasSuffix(name, ".msc") {
		return name
	}
	return name + ".mui"
}

// appComponents are {(group, arch, component): its manifest's image path}
// of apps: for each file, the newest component that holds it and the
// newest of its strings.
func appComponents(paths *omap.Map[string, string], langDir string) *omap.Map[appKey, string] {
	folders := map[string][]folderEntry{}
	manifestDir := map[string]string{}
	for _, path := range paths.Keys() {
		if m := sxsFolderRe.FindStringSubmatch(path); m != nil {
			folders[m[3]] = append(folders[m[3]], folderEntry{m[2], m[1]})
		}
		if m := sxsManifestRe.FindStringSubmatch(path); m != nil {
			manifestDir[m[1]] = path
		}
	}
	marker := "_" + pystr.Lower(langDir) + "_"
	found := omap.New[appKey, string]()
	for _, g := range apps {
		for _, f := range g.files {
			if f.name == "AltTab.dll" && win8 {
				continue
			}
			prefixes := map[string]bool{"amd64": true}
			if f.arch != "amd64" {
				prefixes = map[string]bool{"wow64": true, "x86": true}
			}
			for _, item := range []struct {
				file    string
				strings bool
			}{{pystr.Lower(f.name), false}, {stringsFile(pystr.Lower(f.name)), true}} {
				var stems []string
				for _, e := range folders[item.file] {
					if _, ok := manifestDir[e.stem]; prefixes[e.prefix] && strings.Contains(e.stem, marker) == item.strings && ok {
						stems = append(stems, e.stem)
					}
				}
				stems = sortByVersion(stems)
				if (g.group == shortcutsGroup && !item.strings || f.name == "notepad.exe") && len(stems) > 0 {
					// Every component with the file, the newest of each: the
					// item can be in another than the program's own, and
					// Notepad has two (C:\windows's in microsoft-windows-notepad,
					// system32's in notepadwin).
					newest := map[string]string{}
					var names []string
					for _, stem := range stems {
						name := stem
						if i := strings.Index(stem, "_31bf3856ad364e35_"); i > 0 {
							name = stem[:i]
						}
						if _, ok := newest[name]; !ok {
							names = append(names, name)
						}
						newest[name] = stem
					}
					for _, name := range names {
						real, _ := paths.Get(manifestDir[newest[name]])
						found.Set(appKey{g.group, f.arch, newest[name]}, real)
					}
					continue
				}
				if len(stems) > 0 {
					stem := stems[len(stems)-1]
					real, _ := paths.Get(manifestDir[stem])
					found.Set(appKey{g.group, f.arch, stem}, real)
				} else if !item.strings {
					lacking("the component of %s (%s)", f.name, f.arch)
				}
			}
		}
	}
	return found
}

// dropRunes is s[n:] in code points.
func dropRunes(s string, n int) string {
	for i := range s {
		if n == 0 {
			return s[i:]
		}
		n--
	}
	return ""
}

// selection is select()'s result: image path -> output path, in order.
type selection struct {
	paths  *omap.Map[string, string]
	wanted *omap.Map[string, string]
	// apps: the app components' manifests (image path, output path). Kept
	// apart from wanted, which has one output path for each image path:
	// a manifest that is also wanted for something else (Notepad's, for
	// the text file type) is still an app's (its Start menu item).
	apps []appManifest
}

func (s *selection) want(path, target string, required bool) {
	if real, ok := s.paths.Get(pystr.Lower(path)); ok && real != "" {
		s.wanted.Set(real, target)
	} else if required {
		lacking("%s", path)
	}
}

// matching are the paths (lower case keys, in order) that RE matches.
func matching(keys []string, re *regexp.Regexp) []string {
	var out []string
	for _, p := range keys {
		if re.MatchString(p) {
			out = append(out, p)
		}
	}
	return out
}

var (
	fontsRe     = regexp.MustCompile(`^windows/resources/themes/[^/]+\.theme$`)
	mctRe       = regexp.MustCompile(`^windows/globalization/mct/mct-[a-z]+/`)
	cursorsRe   = regexp.MustCompile(`^windows/cursors/[^/]+\.(cur|ani)$`)
	keyboardRe  = regexp.MustCompile(`^windows/winsxs/manifests/amd64_(microsoft-windows-i\.\.l-keyboard-[0-9a-f]{8})_31bf3856ad364e35_[` + digit + `.]+_none_[0-9a-f]+\.manifest$`)
	controls6Re = map[string]*regexp.Regexp{}
)

func controls6(arch string) *regexp.Regexp {
	if re, ok := controls6Re[arch]; ok {
		return re
	}
	re := regexp.MustCompile(`^windows/winsxs/` + arch + `_microsoft\.windows\.common-controls_6595b64144ccf1df_6\.0\.[` + digit + `.]+_none_[0-9a-f]+/comctl32\.dll$`)
	controls6Re[arch] = re
	return re
}

func componentRe(prefix, component string) *regexp.Regexp {
	return regexp.MustCompile(`^windows/winsxs/manifests/` + prefix + `_` + regexp.QuoteMeta(component) +
		`_31bf3856ad364e35_[` + digit + `.]+_[a-z-]+_[0-9a-f]+\.manifest$`)
}

// selectFiles is select(): image path -> output path of the files to extract.
func selectFiles(paths *omap.Map[string, string], langDir, lang string) (*omap.Map[string, string], []appManifest) {
	s := &selection{paths: paths, wanted: omap.New[string, string]()}
	keys := paths.Keys()
	var manifestKeys []string
	for _, p := range keys {
		if strings.HasPrefix(p, "windows/winsxs/manifests/") {
			manifestKeys = append(manifestKeys, p)
		}
	}
	lowerDir := pystr.Lower(langDir)
	// controlsMUI is Common Controls 6's own MUI file: the newest resources
	// assembly of the language. The one in System32 (SYSTEM, used when the
	// image has no such assembly) is that of Common Controls 5.82 and lacks
	// version 6's strings, among them the word break characters (4193,
	// 4194): without them the Start menu's shut down button has no text and
	// the user picture is placed at the top of the screen (seen with English
	// media).
	controlsMUI := func(arch, system string) string {
		re := regexp.MustCompile(`^windows/winsxs/` + arch + `_microsoft\.windows\.c\.\.-controls\.resources_6595b64144ccf1df_6\.0\.[` + digit + `.]+_` +
			regexp.QuoteMeta(lowerDir) + `_[0-9a-f]+/comctl32\.dll\.mui$`)
		found := sortByVersion(matching(keys, re))
		if len(found) > 0 {
			real, _ := paths.Get(found[len(found)-1])
			return real
		}
		return system
	}
	s.want("Windows/explorer.exe", "shell/explorer.exe", true)
	// The manifest that Common Controls 6 draws its property sheets with in a program without one
	s.want("Windows/WindowsShell.Manifest", "shell/WindowsShell.Manifest", false)
	// Only their strings: the Welcome, log-off and shut-down lines (greeter/w7-splash.c)
	for _, name := range []string{"winlogon.exe", "wininit.exe"} {
		s.want("Windows/System32/"+langDir+"/"+name+".mui", "system32/"+langDir+"/"+name+".mui", false)
	}
	s.want("Windows/"+langDir+"/explorer.exe.mui", "shell/"+langDir+"/explorer.exe.mui", true)
	for _, name := range append(append([]string{}, system32...), vistaFiles()...) {
		s.want("Windows/System32/"+name, "system32/"+name, true)
		s.want("Windows/System32/"+langDir+"/"+name+".mui", "system32/"+langDir+"/"+name+".mui", false)
	}
	// Common Controls 6: the newest amd64 assembly.
	sxs := sortByVersion(matching(keys, controls6("amd64")))
	if len(sxs) == 0 {
		panic(exit.Fail("Not in this %s image: Common Controls 6 (amd64)", product()))
	}
	s.want(sxs[len(sxs)-1], "sxs/comctl32.dll", true)
	s.want(controlsMUI("amd64", "Windows/System32/"+langDir+"/comctl32.dll.mui"), "sxs/"+langDir+"/comctl32.dll.mui", true)
	// The 32-bit Common Controls 6, for the 32-bit copies of the shell DLLs
	sxs = sortByVersion(matching(keys, controls6("x86")))
	if len(sxs) == 0 {
		panic(exit.Fail("Not in this %s image: Common Controls 6 (x86)", product()))
	}
	s.want(sxs[len(sxs)-1], "sxs/wow64/comctl32.dll", true)
	s.want(controlsMUI("x86", "Windows/SysWOW64/"+langDir+"/comctl32.dll.mui"), "sxs/wow64/"+langDir+"/comctl32.dll.mui", true)
	// Common Controls' own activation context (Windows\WindowsShell.Manifest):
	// without it the tabs and buttons of property sheets are version 5's in
	// programs whose manifest does not ask for version 6 (the management console)
	s.want("Windows/WindowsShell.Manifest", "sxs/WindowsShell.Manifest", true)
	fontRe := fonts[lang]
	for path, real := range paths.All() {
		name := pypath.Name(path)
		switch {
		case strings.HasPrefix(path, "windows/fonts/") && fontRe.MatchString(name):
			s.wanted.Set(real, "fonts/"+pypath.Name(real))
		case strings.HasPrefix(path, "windows/resources/themes/aero/") && !strings.HasSuffix(path, "/"):
			// Windows 8 writes the folder small
			s.wanted.Set(real, "themes/Aero/"+dropRunes(real, len("Windows/Resources/Themes/Aero/")))
		case fontsRe.MatchString(path):
			// Personalization's themes (Aero's, with their wallpapers below)
			s.wanted.Set(real, "themes/"+pypath.Name(real))
		case strings.HasPrefix(path, "windows/resources/ease of access themes/") && !strings.HasSuffix(path, "/"):
			// Its basic and high contrast themes
			s.wanted.Set(real, "ease-themes/"+pypath.Name(real))
		case strings.HasPrefix(path, "windows/web/wallpaper/") && !strings.HasSuffix(path, "/"):
			// The desktop backgrounds, by theme
			s.wanted.Set(real, "web/wallpaper/"+dropRunes(real, len("Windows/Web/Wallpaper/")))
		case strings.HasPrefix(path, "windows/web/screen/") && !strings.HasSuffix(path, "/"):
			// Windows 8's lock screen pictures
			s.wanted.Set(real, "web/screen/"+pypath.Name(real))
		case path == "windows/systemresources/windows.ui.logon/windows.ui.logon.pri":
			// Windows 10's sign-in screen's picture is in it
			s.wanted.Set(real, "web/logon.pri")
		case mctRe.MatchString(path) && !strings.HasSuffix(path, "/"):
			// The country's theme of the edition's language (the Japanese
			// media's "Japan"), which Windows 7 installs at the first logon
			s.wanted.Set(real, "mct/"+dropRunes(real, len("Windows/Globalization/MCT/")))
		case cursorsRe.MatchString(path):
			// The cursors of the pointer schemes (Windows\Cursors); the Aero
			// scheme's normal size makes the session's X cursor theme
			s.wanted.Set(real, "cursors/"+pypath.Name(real))
		case strings.HasPrefix(path, "programdata/microsoft/user account pictures/"):
			s.wanted.Set(real, "pictures/"+dropRunes(real, len("ProgramData/Microsoft/User Account Pictures/")))
		case strings.HasPrefix(path, "windows/media/") && !strings.HasSuffix(path, "/"):
			// The sounds of the sound schemes (Windows\Media and its schemes' folders)
			s.wanted.Set(real, "media/"+dropRunes(real, len("Windows/Media/")))
		}
	}
	// The SYSTEM hive, for the network components' keys (not kept)
	s.want("Windows/System32/config/SYSTEM", "hive/SYSTEM", true)
	// The default user's hive, for the sound schemes (registry-sounds.reg; not kept)
	s.want("Users/Default/NTUSER.DAT", "hive/NTUSER.DAT", true)
	// The software hive, for the pointer schemes (registry-cursors.reg; not kept)
	s.want("Windows/System32/config/SOFTWARE", "hive/SOFTWARE", true)
	// Read for the device classes' icons only (`w4w win7`)
	s.want("Windows/System32/setupapi.dll", "res/setupapi.dll", true)
	// Read for Internet Options' name, description and icon in the Control
	// Panel only (Wine's inetcpl.cpl opens; `w4w win7`)
	s.want("Windows/System32/inetcpl.cpl", "res/inetcpl.cpl", true)
	s.want("Windows/System32/"+langDir+"/inetcpl.cpl.mui", "res/"+langDir+"/inetcpl.cpl.mui", false)
	// Read for the security zones' names and descriptions only (media.json;
	// Wine's urlmon has English ones, which Internet Options lists)
	s.want("Windows/System32/"+langDir+"/urlmon.dll.mui", "strings/urlmon.dll.mui", false)
	// The translations of the network components' INF strings (their names),
	// which Wine's setupapi reads from DriverStore\<language> as Windows 7 does
	locRe := regexp.MustCompile(`^windows/system32/driverstore/` + regexp.QuoteMeta(lowerDir) + `/([^/]*\.inf_loc)$`)
	for _, path := range keys {
		if locRe.MatchString(path) {
			real, _ := paths.Get(path)
			s.wanted.Set(real, "network/DriverStore/"+langDir+"/"+pypath.Name(real))
		}
	}
	// Only read: the names of the device classes
	for _, class := range namedClasses {
		if class.dll == "" {
			continue
		}
		s.want("Windows/System32/"+langDir+"/"+class.dll+".mui", "strings/"+class.dll+".mui", false)
	}
	for _, name := range deviceINFs {
		s.want("Windows/inf/"+name+".inf", "network/inf/"+name+".inf", true)
	}
	for _, item := range []struct {
		names  []string
		folder string
	}{{append(append([]string{}, devices...), vistaSystem()...), "devices"}, {tray, "tray"}, {settingsFiles(), "settings"}, {networkFiles(), "network"}} {
		for _, name := range item.names {
			s.want("Windows/System32/"+name, item.folder+"/"+name, true)
			s.want("Windows/System32/"+langDir+"/"+name+".mui", item.folder+"/"+langDir+"/"+name+".mui", false)
		}
	}
	// Only the strings of powrprof.dll, which Wine's powrprof.dll loads (the
	// power settings' units: "10 分", not "600 秒")
	s.want("Windows/System32/"+langDir+"/powrprof.dll.mui", "settings/"+langDir+"/powrprof.dll.mui", false)
	for _, name := range settingsWow64 {
		s.want("Windows/SysWOW64/"+name, "settings/wow64/"+name, true)
		s.want("Windows/SysWOW64/"+langDir+"/"+name+".mui", "settings/wow64/"+langDir+"/"+name+".mui", false)
	}
	for _, name := range append(append([]string{}, syswow64...), vistaFiles()...) {
		s.want("Windows/SysWOW64/"+name, "syswow64/"+name, true)
		s.want("Windows/SysWOW64/"+langDir+"/"+name+".mui", "syswow64/"+langDir+"/"+name+".mui", false)
	}
	for _, name := range extensions {
		for _, side := range [][2]string{{"Windows/System32/", ""}, {"Windows/SysWOW64/", "wow64/"}} {
			s.want(side[0]+name, "extensions/"+side[1]+name, side[1] == "")
			s.want(side[0]+langDir+"/"+name+".mui", "extensions/"+side[1]+langDir+"/"+name+".mui", false)
		}
	}
	if vista {
		// The network list's schema: without it VAN.dll asks no provider
		s.want("Windows/schemas/AvailableNetwork/AvailableNetworkInfo.xsd", "network/schemas/AvailableNetworkInfo.xsd", true)
	}
	// The edition's name on the logon screen (greeter/w7logon.c), and with its
	// strings and the logo (shellbrd.dll) on the System page (`w4w win7`)
	s.want("Windows/Branding/Basebrd/basebrd.dll", "branding/basebrd.dll", true)
	s.want("Windows/Branding/Basebrd/"+langDir+"/basebrd.dll.mui", "branding/"+langDir+"/basebrd.dll.mui", false)
	s.want("Windows/Branding/ShellBrd/shellbrd.dll", "branding/shellbrd.dll", false)
	s.wantExpander(paths)
	if win8 {
		// Read for the colours of immersive windows only (Wine's uxtheme.dll)
		s.want("Windows/System32/uxtheme.dll", "colors/uxtheme.dll", true)
		s.want("Windows/SysWOW64/uxtheme.dll", "colors/wow64/uxtheme.dll", true)
	}
	// Read for its I-beam and crosshair cursors only (greeter/cursors.c --win7)
	s.want("Windows/System32/user32.dll", "cursors/user32.dll", true)
	// Read for the text file's type names only ("Text Document", `w4w win7`)
	s.want("Windows/System32/"+langDir+"/notepad.exe.mui", "res/"+langDir+"/notepad.exe.mui", false)
	// DirectMusic's GM collection, for MIDI through the session's software synth
	// (`w4w win7` midi)
	s.want("Windows/System32/drivers/gm.dls", "midi/gm.dls", true)
	// Only read: the names of the games' Start menu items (apps)
	s.want("Windows/System32/"+langDir+"/gameux.dll.mui", "strings/"+langDir+"/gameux.dll.mui", false)
	s.want(wallpaper(), "web/img0.jpg", true)
	for _, folder := range startMenu {
		s.want("ProgramData/Microsoft/Windows/"+folder+"/desktop.ini", "startmenu/"+folder+"/desktop.ini", false)
	}
	if hasImmersive() {
		for _, name := range append(append(append([]string{}, immersiveFiles...), appFiles...), mediaFiles...) {
			s.want("Windows/System32/"+name, "system32/"+name, true)
			s.want("Windows/System32/"+langDir+"/"+name+".mui", "system32/"+langDir+"/"+name+".mui", false)
		}
		// The desktop's tile
		s.want("ProgramData/Microsoft/Windows/Start Menu/Programs/Desktop.lnk", "startmenu/Desktop.lnk", true)
		s.want("ProgramData/Microsoft/Windows/Start Menu/Programs/"+settingsLink, "startmenu/"+settingsLink, true)
		for path, real := range paths.All() {
			if strings.HasPrefix(path, settingsFolder) && !strings.HasSuffix(path, "/") {
				s.wanted.Set(real, "apps8/ImmersiveControlPanel/"+dropRunes(real, len(settingsFolder)))
			}
			if win81 && appResources.MatchString(path) && !strings.HasSuffix(path, "/") {
				s.wanted.Set(real, "apps8/SystemResources/"+dropRunes(real, len("windows/systemresources/")))
			}
			if storeApps.MatchString(path) && !strings.HasSuffix(path, "/") {
				s.wanted.Set(real, "apps8/WindowsApps/"+dropRunes(real, len("program files/windowsapps/")))
			}
		}
		for _, name := range append(append([]string{picker}, immersiveOther...), searchFiles...) {
			s.want("Windows/System32/"+name, "system32/"+name, true)
		}
		s.want("Windows/System32/wintypes.dll", "system32/"+typeProxyFile, true)
	}
	if win10 {
		immersive10(s, paths, langDir)
	}
	for _, name := range quickLaunch {
		s.want("Users/Default/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch/"+name, "quicklaunch/"+name, false)
	}
	for _, name := range userShortcuts {
		s.want("Users/Default/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/"+name, "userprograms/"+name, false)
	}
	for path, real := range paths.All() {
		if strings.HasPrefix(path, pystr.Lower(winX)) && (strings.HasSuffix(path, ".lnk") || strings.HasSuffix(path, "/desktop.ini")) {
			s.wanted.Set(real, "winx/"+real[strings.Index(pystr.Lower(real), "/winx/")+len("/winx/"):])
		}
	}
	// Component manifests, for the registry (not kept).
	// The 32-bit view of a component is in a manifest of its own: wow64_ for
	// components with 64-bit counterparts, x86_ for the others.
	// Windows 7's own programs (apps): each component's files and its manifest
	for key, manifest := range appComponents(paths, langDir).All() {
		target := "manifests/apps/" + key.group + "/" + key.arch + "/" + key.stem + ".manifest"
		s.wanted.Set(manifest, target)
		s.apps = append(s.apps, appManifest{target, manifest})
		prefix := "windows/winsxs/" + key.stem + "/"
		for path, real := range paths.All() {
			// shortcuts: the manifest only (the items' names are shell32's strings)
			if strings.HasPrefix(path, prefix) && !strings.HasSuffix(path, appSkip) && key.group != shortcutsGroup {
				s.wanted.Set(real, "apps/"+key.group+"/"+key.arch+"/"+key.stem+"/"+pypath.Name(real))
			}
		}
	}
	for _, item := range []struct {
		components []string
		folder     string
	}{{deviceComponents, "devices"}, {trayComponents, "tray"}, {settingsParts(), "settings"}, {networkParts(), "network"}} {
		for _, component := range item.components {
			found := sortByVersion(matching(manifestKeys, componentRe("amd64", component)))
			if len(found) == 0 {
				lacking("the manifest of %s", component)
				continue
			}
			real, _ := paths.Get(found[len(found)-1])
			s.wanted.Set(real, "manifests/"+item.folder+"/"+component+".manifest")
		}
	}
	// The keyboard layouts (HKLM's Keyboard Layouts, their names in input.dll),
	// which Text Services and Input Languages lists; their files are not
	// needed, the keys follow the session's XKB layout (session/keyboard.c).
	layouts := omap.New[string, string]()
	for _, path := range manifestKeys {
		m := keyboardRe.FindStringSubmatch(path)
		if m == nil {
			continue
		}
		if old, ok := layouts.Get(m[1]); !ok || compareVersions(version(path), version(old)) > 0 {
			layouts.Set(m[1], path)
		}
	}
	for component, path := range layouts.All() {
		real, _ := paths.Get(path)
		s.wanted.Set(real, "manifests/settings/"+component+".manifest")
	}
	for _, component := range fontComponents {
		found := sortByVersion(matching(manifestKeys, componentRe("amd64", component)))
		if len(found) > 0 {
			real, _ := paths.Get(found[len(found)-1])
			s.wanted.Set(real, "manifests/fonts/"+component+".manifest")
		}
	}
	shellParts := append(append([]string{}, components...), vistaComponents()...)
	for _, item := range []struct {
		arch     string
		prefixes []string
		parts    []string
	}{{"amd64", []string{"amd64"}, shellParts}, {"wow64", []string{"wow64", "x86"}, shellParts},
		{"extensions", []string{"amd64"}, extensionComponents},
		{"extensions-wow64", []string{"wow64", "x86"}, extensionComponents},
		{"settings-wow64", []string{"wow64", "x86"}, settingsWow64Components}} {
		for _, component := range item.parts {
			done := false
			for _, prefix := range item.prefixes {
				found := sortByVersion(matching(manifestKeys, componentRe(prefix, component)))
				if len(found) > 0 {
					real, _ := paths.Get(found[len(found)-1])
					s.wanted.Set(real, "manifests/"+item.arch+"/"+component+".manifest")
					done = true
					break
				}
			}
			if !done && !strings.HasSuffix(item.arch, "wow64") {
				lacking("the manifest of %s", component)
			}
		}
	}
	return s.wanted, s.apps
}

var variableRe = regexp.MustCompile(`\$\(([^)]+)\)`)

// resolve is TEXT with the manifest's variables ($(runtime.system32))
// resolved; ok is false for one that is not known (None).
func resolve(text string, runtime map[string]string, strs map[string]string) (string, bool) {
	lower := map[string]string{}
	for k, v := range runtime {
		lower[pystr.Lower(k)] = v
	}
	ok := true
	out := variableRe.ReplaceAllStringFunc(text, func(m string) string {
		name := m[2 : len(m)-1]
		if v, found := lower[pystr.Lower(name)]; found {
			return v
		}
		if v, found := strs[name]; found {
			return v
		}
		ok = false
		return ""
	})
	return out, ok
}

// glob is Path(base).glob(pattern) for patterns of '*' components and a
// last one "*.mui" or "*": the directories' own order, as Python's glob.
func glob(base string, parts []string) []string {
	current := []string{base}
	for i, part := range parts {
		last := i == len(parts)-1
		var next []string
		for _, dir := range current {
			if !extract.IsDir(dir) {
				continue
			}
			f, err := os.Open(dir)
			if err != nil {
				continue
			}
			names, err := f.Readdirnames(-1)
			f.Close()
			if err != nil {
				continue
			}
			for _, n := range names {
				if ok, _ := filepath.Match(part, n); !ok {
					continue
				}
				p := filepath.Join(dir, n)
				if !last && !extract.IsDir(p) {
					continue
				}
				next = append(next, p)
			}
		}
		current = next
	}
	return current
}

type appManifest struct{ target, path string }

func isDigits(s string) bool {
	if s == "" {
		return false
	}
	for _, r := range s {
		if !unicode.IsDigit(r) {
			return false
		}
	}
	return true
}

func writeUTF16(path, text string) { extract.Must(textenc.WriteUTF16(path, text)) }

// writeApps is apps(): for each group of apps, apps/GROUP.json, where its
// files go (from the component's folder to a path on C:) and its Start
// menu shortcuts, and registry-apps-GROUP.reg and
// registry-apps-GROUP-wow64.reg, the 64-bit and 32-bit views of their
// registry. A shortcut's name and description are resources
// ("@file,-id"): its 'name' and 'text' are their strings in the media's
// language, from the .mui files extracted (MUIS: more of them, by name), as
// the prefix has no such files for some (gameux.dll).
func writeApps(output string, found []appManifest, icons map[string][]int, muis *omap.Map[string, string]) {
	for _, path := range append(glob(output, []string{"system32", "*", "*.mui"}),
		glob(output, []string{"apps", "*", "amd64", "*", "*.mui"})...) {
		muis.SetDefault(pystr.Lower(filepath.Base(path)), path)
	}
	tables := map[string]map[int]string{}
	resourceString := func(reference string) string {
		ref := strings.TrimLeft(reference, "@")
		file, number := "", ref
		if i := strings.LastIndex(ref, ","); i >= 0 {
			file, number = ref[:i], ref[i+1:]
		}
		file = strings.ReplaceAll(file, "/", `\`)
		name := pystr.Lower(file[strings.LastIndex(file, `\`)+1:]) + ".mui"
		mui, ok := muis.Get(name)
		if !isDigits(strings.TrimLeft(number, "-")) || !ok {
			return ""
		}
		if _, ok := tables[name]; !ok {
			t, err := media.StringTable(mui)
			extract.Must(err)
			tables[name] = t
		}
		n, err := pyint.ParseBig(number, 10)
		extract.Must(err)
		n.Abs(n)
		if !n.IsInt64() || n.Int64() > int64(^uint(0)>>1) {
			return ""
		}
		return tables[name][int(n.Int64())]
	}
	sorted := append([]appManifest(nil), found...)
	sort.SliceStable(sorted, func(i, j int) bool {
		if sorted[i].target != sorted[j].target {
			return sorted[i].target < sorted[j].target
		}
		return sorted[i].path < sorted[j].path
	})
	type component struct{ arch, stem, path string }
	groups := omap.New[string, *[]component]()
	for _, f := range sorted {
		parts := strings.Split(f.target, "/")
		if len(parts) != 5 {
			panic(fmt.Sprintf("ValueError: too many values to unpack (expected 5, got %d)", len(parts)))
		}
		list := groups.SetDefault(parts[2], &[]component{})
		*list = append(*list, component{parts[3], strings.TrimSuffix(parts[4], ".manifest"), f.path})
	}
	for group, list := range groups.All() {
		files, shortcuts := []any{}, []any{}
		views := map[string][]string{"amd64": nil, "wow64": nil}
		for _, c := range *list {
			runtime := manifests.Runtime
			if c.arch != "amd64" {
				runtime = wow64Runtime
			}
			root, err := etree.Parse(c.path)
			extract.Must(err)
			strs := map[string]string{}
			for _, e := range root.Iter(manifests.NS + "string") {
				strs["string."+e.GetDefault("id", "")] = e.GetDefault("value", "")
			}
			folderFiles := map[string]string{}
			for _, p := range glob(filepath.Join(output, "apps", group, c.arch, c.stem), []string{"*"}) {
				folderFiles[pystr.Lower(filepath.Base(p))] = filepath.Base(p)
			}
			for _, e := range root.Iter(manifests.NS + "file") {
				if group == shortcutsGroup {
					break
				}
				name := e.GetDefault("name", "")
				folder, ok := resolve(e.GetDefault("destinationPath", ""), runtime, strs)
				source, have := folderFiles[pystr.Lower(name)]
				if !ok || folder == "" || !have || source == "" {
					continue
				}
				files = append(files, pyjson.NewObject(
					"source", "apps/"+group+"/"+c.arch+"/"+c.stem+"/"+source,
					"target", strings.TrimRight(folder, `\`)+`\`+name))
			}
			for _, e := range root.Iter(manifests.NS + "shortCut") {
				item := pyjson.NewObject()
				values := map[string]string{}
				known := map[string]bool{}
				for _, key := range []string{"destinationPath", "destinationName", "targetPath", "arguments", "iconPath",
					"description", "displayResource"} {
					if v, ok := resolve(e.GetDefault(key, ""), runtime, strs); ok {
						item.Set(key, v)
						values[key], known[key] = v, true
					} else {
						item.Set(key, nil)
					}
				}
				if values["destinationPath"] == "" || values["destinationName"] == "" || values["targetPath"] == "" {
					continue
				}
				if group == shortcutsGroup && !shortcutProgram(values["targetPath"]) {
					continue
				}
				if !known["displayResource"] {
					panic("AttributeError: 'NoneType' object has no attribute 'lstrip'")
				}
				item.Set("name", resourceString(values["displayResource"]))
				if !known["description"] {
					panic("AttributeError: 'NoneType' object has no attribute 'lstrip'")
				}
				item.Set("text", resourceString(values["description"]))
				shortcuts = append(shortcuts, item)
			}
			if group != shortcutsGroup {
				views[c.arch] = append(views[c.arch], c.path)
			}
		}
		extract.WriteText(filepath.Join(output, "apps", group+".json"),
			pyjson.DumpsOpts(pyjson.NewObject("files", files, "shortcuts", shortcuts), pyjson.Options{Indent: 2, Unicode: true})+"\n")
		for _, view := range []struct{ arch, suffix string }{{"amd64", ""}, {"wow64", "-wow64"}} {
			if group == shortcutsGroup {
				break
			}
			runtime := manifests.Runtime
			if view.arch != "amd64" {
				runtime = wow64Runtime
			}
			text, missing, err := manifests.Convert(views[view.arch], icons, runtime)
			extract.Must(err)
			text = extendedViewRe.ReplaceAllString(text, "")
			writeUTF16(filepath.Join(output, "registry-apps-"+group+view.suffix+".reg"), text)
			for _, item := range missing {
				fmt.Fprintf(os.Stderr, "Registry entry left out (%s, %s): %s\n", group, view.arch, item)
			}
		}
	}
}

func openHive(path string) *hive.Hive {
	h, err := hive.Open(path)
	extract.Must(err)
	return h
}

// networkINFs are the INF files of the network components that the SYSTEM
// hive at PATH has (their names lower case, without .inf): only their
// strings' translations are kept.
func networkINFs(path string) map[string]bool {
	system := openHive(path)
	names := map[string]bool{}
	var walk func(key *hive.Key)
	walk = func(key *hive.Key) {
		for _, v := range system.Values(key) {
			if pystr.Lower(v.Name) == "infpath" && v.Kind == 1 {
				text := strings.SplitN(textenc.UTF16LE(v.Data), "\x00", 2)[0]
				names[strings.TrimSuffix(pystr.Lower(text), ".inf")] = true
			}
		}
		for _, sub := range system.Subkeys(key) {
			walk(sub.Key)
		}
	}
	for _, name := range networkClasses {
		if key := system.Open(`ControlSet001\Control\Network\` + name); key != nil {
			walk(key)
		}
	}
	return names
}

var iconPathRe = regexp.MustCompile(`(?i)^%systemroot%\\system32\\setupapi\.dll,(-?` + digit + `+)$`)

// networkRegistry is the .reg text of the network components (the
// clients, services and protocols: their classes' keys and
// Control\Network's) and of the network adapters' class key itself, from
// the SYSTEM hive at PATH, as Windows 7's setup leaves them.
// Control\Network's Config, the components' bindings, is left out:
// netcfgx.dll builds it for the components and the session's adapters. The
// classes' icons are those of Windows 7's setupapi.dll, which the prefix
// keeps as classIcons.
func networkRegistry(path string, muis *omap.Map[string, string]) string {
	system := openHive(path)
	current := int64(1)
	if sel := system.Open("Select"); sel != nil {
		for _, v := range system.Values(sel) {
			if v.Name == "Current" {
				data := v.Data
				if len(data) > 4 {
					data = data[:4]
				}
				current = 0
				for i := len(data) - 1; i >= 0; i-- {
					current = current<<8 | int64(data[i])
				}
				break
			}
		}
	}
	source := fmt.Sprintf("ControlSet%03d", current)
	target := `HKEY_LOCAL_MACHINE\System\CurrentControlSet`
	icons := func(key, name string, kind uint32, data []byte) (uint32, []byte) {
		if pystr.Lower(name) == "iconpath" {
			text := strings.SplitN(textenc.UTF16LE(data), "\x00", 2)[0]
			if m := iconPathRe.FindStringSubmatch(text); m != nil {
				return 1, textenc.UTF16LEBytes(classIcons + "," + m[1] + "\x00")
			}
		}
		return kind, data
	}
	var lines []string
	hive.Export(system, source+`\Control\Network`, target+`\Control\Network`, &lines,
		map[string]bool{pystr.Lower(netClass): true}, map[string]bool{"config": true}, true, nil)
	for _, name := range networkClasses {
		hive.Export(system, source+`\Control\Class\`+name, target+`\Control\Class\`+name, &lines, nil, nil, true, icons)
	}
	hive.Export(system, source+`\Control\Class\`+netClass, target+`\Control\Class\`+netClass, &lines, nil, nil, false, icons)
	for _, name := range deviceClasses {
		hive.Export(system, source+`\Control\Class\`+name, target+`\Control\Class\`+name, &lines, nil, nil, false, icons)
	}
	for _, class := range namedClasses {
		target := target + `\Control\Class\` + class.guid
		key := system.Open(source + `\Control\Class\` + class.guid)
		if key == nil {
			continue
		}
		lines = append(lines, "["+target+"]")
		if mui, ok := muis.Get(class.dll + ".mui"); ok && extract.IsFile(mui) {
			table, err := media.StringTable(mui)
			extract.Must(err)
			if name := table[class.id]; name != "" {
				lines = append(lines, hive.ValueLine("ClassDesc", 1, textenc.UTF16LEBytes(name+"\x00")))
			}
		}
		for _, v := range system.Values(key) {
			if name := pystr.Lower(v.Name); name == "iconpath" || name == "classdesc" && class.dll == "" {
				kind, data := icons(target, v.Name, v.Kind, v.Data)
				lines = append(lines, hive.ValueLine(v.Name, kind, data))
			}
		}
		lines = append(lines, "")
	}
	return strings.Join(lines, "\n") + "\n"
}

// cursorsRegistry is the .reg text of the mouse pointer schemes (Control
// Panel\Cursors: the schemes the Mouse dialog lists and its default), from
// the software hive at PATH.
func cursorsRegistry(path string) string {
	software := openHive(path)
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	key := `Microsoft\Windows\CurrentVersion\Control Panel\Cursors`
	hive.Export(software, key, `HKEY_LOCAL_MACHINE\Software\`+key, &lines, nil, nil, true, nil)
	return strings.Join(lines, "\n") + "\n"
}

// soundsRegistry is the .reg text of the sound schemes (AppEvents: the
// events, their labels and each scheme's sounds) and of Control
// Panel\Sound, as Windows 7 gives a new user, from the default user's hive
// at PATH.
func soundsRegistry(path string) string {
	user := openHive(path)
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for _, key := range []string{"AppEvents", `Control Panel\Sound`} {
		hive.Export(user, key, `HKEY_CURRENT_USER\`+key, &lines, nil, nil, true, nil)
	}
	// The image was made with Windows on D:, and its schemes name their
	// sounds as "D:\Windows\Media\..."; Setup gives a user them on C:
	// (the reference machine: "C:\Windows\Media\Calligraphy\Windows Ding.wav").
	text := strings.Join(lines, "\n") + "\n"
	text = strings.ReplaceAll(text, `"@D:\\Windows\\`, `"@C:\\Windows\\`)
	return strings.ReplaceAll(text, `"D:\\Windows\\`, `"C:\\Windows\\`)
}

var (
	registryKeyRe   = regexp.MustCompile(`(?s)<registryKey keyName="([^"]*)"[^>]*>(.*?)</registryKey>`)
	registryValueRe = regexp.MustCompile(`<registryValue name="([^"]*)"[^>]*value="([^"]*)"`)
)

// fontNames are the registry's names of the extracted fonts ({file: name}),
// from their components, sorted by file.
func fontNames(paths []string, fontsDir string) *pyjson.Object {
	files := map[string]bool{}
	if extract.IsDir(fontsDir) {
		for _, p := range extract.IterDir(fontsDir) {
			files[pystr.Lower(filepath.Base(p))] = true
		}
	}
	names := map[string]string{}
	// in components of their own
	for file, name := range map[string]string{"seguisym.ttf": "Segoe UI Symbol (TrueType)", "segmdl2.ttf": "Segoe MDL2 Assets (TrueType)"} {
		if files[file] {
			names[file] = name
		}
	}
	for _, path := range paths {
		raw, err := os.ReadFile(path)
		extract.Must(err)
		text := textenc.Universal(textenc.UTF8Replace(raw))
		for _, m := range registryKeyRe.FindAllStringSubmatch(text, -1) {
			if !strings.HasSuffix(pystr.Lower(strings.TrimRight(m[1], `\`)), `\currentversion\fonts`) {
				continue
			}
			for _, v := range registryValueRe.FindAllStringSubmatch(m[2], -1) {
				if files[pystr.Lower(v[2])] {
					names[pystr.Lower(v[2])] = html.UnescapeString(v[1])
				}
			}
		}
	}
	keys := make([]string, 0, len(names))
	for k := range names {
		keys = append(keys, k)
	}
	out := pyjson.NewObject()
	for _, k := range pystr.Sorted(keys) {
		out.Set(k, names[k])
	}
	return out
}

// zoneStrings are urlmon.dll's strings of the security zones 0 to 4, as
// Windows 7 registers them (its REGINST's NAME_*_LH and DESC_*, which its
// .mui translates).
var zoneStrings = [][2]int{{4126, 4131}, {4127, 4132}, {4128, 4133}, {4129, 4134}, {4130, 4135}}

// zoneNames are the security zones' [name, description], from urlmon.dll.mui.
func zoneNames(mui string, ok bool) []any {
	if !ok || !extract.IsFile(mui) {
		return []any{}
	}
	table, err := media.StringTable(mui)
	extract.Must(err)
	out := []any{}
	for _, z := range zoneStrings {
		out = append(out, []any{table[z[0]], table[z[1]]})
	}
	return out
}

func run(iso, output string) {
	iso, err := pypath.ResolveStrict(iso)
	extract.Must(err)
	output, err = pypath.Resolve(output)
	extract.Must(err)
	if extract.Exists(output) {
		panic(exit.Fail("Refusing existing destination: %s", output))
	}
	temp, err := os.MkdirTemp("", "win7-extract-")
	extract.Must(err)
	defer os.RemoveAll(temp)
	extract.ExtractISO(temp, iso, "sources/install.wim", "sources/install.wim")
	wimPath := extract.FindPath(temp, "sources/install.wim")
	if !extract.IsFile(wimPath) {
		panic(exit.Fail("%s: no sources/install.wim (not %s installation media)", iso, product()))
	}
	found := images(wimPath, temp)
	if len(found) == 0 {
		panic(exit.Fail("%s: no x64 image (only %s x64 is supported)", iso, product()))
	}
	chosen := found[len(found)-1]
	for _, i := range found {
		if i.edition == preferredEdition() {
			chosen = i
			break
		}
	}
	index, edition, langDir := chosen.index, chosen.edition, chosen.language
	lang, ok := languages[langDir]
	if !ok {
		fmt.Fprintf(os.Stderr, "Warning: this %s is neither Japanese nor English (%s). It is set up as "+
			"English with its own MUI files; it has not been tested at all.\n", product(), langDir)
		lang = "en"
	}
	paths := listing(wimPath, index)
	wanted, appSources := selectFiles(paths, langDir, lang)
	files := filepath.Join(temp, "image")
	listfile := filepath.Join(temp, "list.txt")
	var list strings.Builder
	for _, p := range wanted.Keys() {
		list.WriteString(index + "/" + p + "\n")
	}
	extract.WriteText(listfile, list.String())
	runQuiet("7z", "x", "-y", wim, "-o"+files, wimPath, "@"+listfile)
	if win81 {
		expander := func(target string) string {
			for source, t := range wanted.All() {
				if t == target {
					return pypath.Join(files, index, source)
				}
			}
			panic("StopIteration")
		}
		expandManifests(pypath.Join(files, index, "Windows/WinSxS/Manifests"), expander("hive/msdelta.dll"), expander("hive/wcp.dll"), temp)
	}
	extract.Must(os.MkdirAll(filepath.Dir(output), 0o777))
	extract.Must(os.Mkdir(output, 0o777))
	var manifest []*pyjson.Object
	manifestPaths := map[string][]string{}
	imagePath := func(source string) string { return pypath.Join(files, index, source) }
	hivePath := func(target string) string {
		for source, t := range wanted.All() {
			if t == target {
				return imagePath(source)
			}
		}
		panic("StopIteration")
	}
	systemHive, userHive, softwareHive := hivePath("hive/SYSTEM"), hivePath("hive/NTUSER.DAT"), hivePath("hive/SOFTWARE")
	componentINFs := networkINFs(systemHive)
	var appManifests []appManifest
	for _, a := range appSources {
		appManifests = append(appManifests, appManifest{a.target, imagePath(a.path)})
	}
	type item struct{ source, target string }
	var items []item
	for source, target := range wanted.All() {
		items = append(items, item{source, target})
	}
	sort.SliceStable(items, func(i, j int) bool { return items[i].target < items[j].target })
	isDeviceINF := func(stem string) bool {
		for _, n := range deviceINFs {
			if n == stem {
				return true
			}
		}
		return false
	}
	for _, it := range items {
		path := imagePath(it.source)
		if extract.IsDir(path) {
			continue
		}
		if strings.HasSuffix(pystr.Lower(it.target), ".inf_loc") {
			name := pypath.Name(it.target)
			stem := pystr.Lower(strings.TrimSuffix(name, pypath.Suffix(name)))
			if !componentINFs[stem] && !isDeviceINF(strings.TrimSuffix(stem, ".inf")) {
				continue
			}
		}
		data, err := os.ReadFile(path)
		extract.Must(err)
		if strings.HasPrefix(it.target, "manifests/apps/") {
			continue // appManifests
		}
		if strings.HasPrefix(it.target, "manifests/") {
			kind := strings.Split(it.target, "/")[1]
			manifestPaths[kind] = append(manifestPaths[kind], path)
			continue
		}
		if strings.HasPrefix(it.target, "hive/") || strings.HasPrefix(it.target, "strings/") {
			continue
		}
		dest := pypath.Join(output, it.target)
		extract.MkdirAll(filepath.Dir(dest))
		extract.Must(os.WriteFile(dest, data, 0o666))
		manifest = append(manifest, extract.Entry(it.target, index+"/"+it.source, extract.SHA256(data)))
	}
	ids, err := media.ResourceIDs(filepath.Join(output, "system32/shell32.dll"), rtGroupIcon)
	extract.Must(err)
	if ids == nil {
		ids = []int{}
	}
	muis := omap.New[string, string]()
	for source, target := range wanted.All() {
		if strings.HasPrefix(target, "strings/") {
			muis.Set(pystr.Lower(pypath.Name(target)), imagePath(source))
		}
	}
	icons := map[string][]int{"shell32.dll": ids}
	// registry.reg: the 64-bit view; registry-wow64.reg: the 32-bit view
	for _, reg := range []struct{ arch, name string }{{"amd64", "registry.reg"}, {"wow64", "registry-wow64.reg"},
		{"devices", "registry-devices.reg"}, {"tray", "registry-tray.reg"},
		{"settings", "registry-settings.reg"}, {"settings-wow64", "registry-settings-wow64.reg"}, {"network", "registry-network.reg"},
		{"extensions", "registry-extensions.reg"}, {"extensions-wow64", "registry-extensions-wow64.reg"}} {
		text, missing, err := manifests.Convert(manifestPaths[reg.arch], icons, nil)
		extract.Must(err)
		if reg.arch == "network" {
			text += networkRegistry(systemHive, muis)
		}
		if vista || win8 {
			switch reg.arch {
			case "amd64":
				text += proxyInterfaces(softwareHive, `Classes\Interface`)
			case "wow64":
				text += proxyInterfaces(softwareHive, `Classes\Wow6432Node\Interface`)
			}
		}
		writeUTF16(filepath.Join(output, reg.name), text)
		for _, m := range missing {
			fmt.Fprintf(os.Stderr, "Registry entry left out (%s): %s\n", reg.arch, m)
		}
	}
	writeUTF16(filepath.Join(output, "registry-sounds.reg"), soundsRegistry(userHive))
	writeUTF16(filepath.Join(output, "registry-cursors.reg"), cursorsRegistry(softwareHive))
	if hasImmersive() {
		writeUTF16(filepath.Join(output, "registry-immersive.reg"), immersiveRegistry(softwareHive))
		writeUTF16(filepath.Join(output, "registry-apps8.reg"), appRegistry(softwareHive))
	}
	if win10 {
		writeUTF16(filepath.Join(output, immersive10Registry), registry10(softwareHive))
	}
	writeApps(output, appManifests, icons, muis)
	extract.WriteText(filepath.Join(output, "fonts.json"),
		pyjson.DumpsOpts(fontNames(manifestPaths["fonts"], filepath.Join(output, "fonts")), pyjson.Options{Indent: 2, Unicode: true})+"\n")
	extract.WriteText(filepath.Join(output, "manifest.json"), extract.Manifest(manifest))
	imageNumber, err := pyint.Parse(index, 10)
	extract.Must(err)
	urlmon, haveUrlmon := muis.Get("urlmon.dll.mui")
	info := pyjson.NewObject("lang", lang, "ui_language", langDir, "image", imageNumber, "edition", edition,
		"zones", zoneNames(urlmon, haveUrlmon), "extract_version", extractVersion())
	extract.WriteText(filepath.Join(output, "media.json"), pyjson.DumpsOpts(info, pyjson.Options{Indent: 2, Unicode: true})+"\n")
	fmt.Printf("Extracted %d files of %s %s (%s) to %s\n", len(manifest), product(), edition, langDir, output)
}

// Main runs `w4w extract-win7 ISO OUTPUT`.
func Main(args []string) int { return command("w4w extract-win7", description, args) }

func command(name, about string, args []string) int {
	p := argparse.New(name, about)
	p.Positional("iso", argparse.Arg{})
	p.Positional("output", argparse.Arg{})
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report(name, failure)
	}
	run(ns.String("iso"), ns.String("output"))
	return 0
}
