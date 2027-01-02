// Package extractwin7 is `w4w extract-win7`:
// extract the files of Windows 7's shell from a user supplied Windows 7 SP1
// x64 ISO.
package extractwin7

import (
	"fmt"
	"html"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"sort"
	"strconv"
	"strings"

	"win4wine/w4w/internal/cli"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/hive"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/manifests"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xmltree"
)

const description = `Extract the files of Windows 7's shell from a user supplied Windows 7 SP1 x64 ISO.

  w4w extract-win7 ISO OUTPUT

ISO is the file, or the folder where it is mounted.
Its sources/install.wim holds one image per edition; the shell's files
are the same in all of them, and the Professional image is used when there is
one (else the last). Only the files that the Windows 7 shell prefix uses are
kept (w4w win7), with the MUI files of the image's language, and the
registry entries of their components (w4w manifests). Nothing is
downloaded; the ISO and the extracted files stay on this machine.
`

const rtGroupIcon = 14

// ExtractVersion is EXTRACT_VERSION: bump when the extracted files change;
// setup.sh then extracts again.
const ExtractVersion = 53

// languages: the image's language -> our language (the session's and the prefix's).
var languages = map[string]string{"ja-JP": "ja", "en-US": "en"}

// system32: Windows 7's shell and the DLLs it uses from Windows 7
// (`w4w win7` says which are loaded only by the shell and which only
// for their resources).
var system32 = []string{"explorerframe.dll", "shell32.dll", "shlwapi.dll", "propsys.dll", "shdocvw.dll",
	"dui70.dll", "duser.dll", "profapi.dll", "sndvolsso.dll", "winbrand.dll", "shacct.dll",
	"thumbcache.dll", "authui.dll", "linkinfo.dll", "actxprxy.dll",
	"imageres.dll", "sud.dll", "DeviceCenter.dll", "printui.dll", "compstui.dll",
	// The shell's views in Windows Classic (Aero's shellstyle.dll is in its theme)
	"shellstyle.dll"}

// syswow64: their 32-bit copies (SysWOW64): every program of the session
// uses Windows 7's shell DLLs for its file dialogs (`w4w win7`).
var syswow64 = []string{"explorerframe.dll", "shell32.dll", "shlwapi.dll", "propsys.dll", "shdocvw.dll", "dui70.dll",
	"duser.dll", "profapi.dll", "sndvolsso.dll", "winbrand.dll", "shacct.dll", "thumbcache.dll",
	"authui.dll", "linkinfo.dll", "actxprxy.dll", "imageres.dll", "shellstyle.dll"}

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
// dlls-date-time-to-linux and w32time-linux-ntp-service; its classes give the clock's calendar flyout) and Sound
// (the volume icon's Playback and Recording devices; Wine patches mmdevapi-win7-sound-device-interface and
// comctl32-listview-tile-view give its device list and its tiles) and Power Options (its page in
// the Control Panel window, powercpl.dll, and its advanced settings,
// powercfg.cpl; Wine patches powrprof-power-plans and comctl32-propsheet-lastchanceapply give the plans and the saving,
// comctl32-propsheet-fusion-context the advanced settings from the page) and System Properties'
// Computer Name (SystemPropertiesComputerName.exe with sysdm.cpl and
// netid.dll: the new name goes to the Linux host name, Wine patch dlls-computer-name-to-linux;
// netjoin-licensing-check, netapi32-name-validate, ntdll-win7-system-properties-comctl32 give what netid.dll needs) and
// Display's pages in the Control Panel window (Display.dll: text size, screen resolution;
// shgina.dll's local machine object {60664caf-...}, without which
// Display.dll opens no window; Wine patches combase-32-bit-surrogate-from-64-bit, user32-align-rects,
// user32-set-display-config, ntdll-rtl-registry-user and user32-win7-stretch-keeps-alpha give the Control Panel's
// pictures, its page navigation, the resolution change and the text size) and System (systemcpl.dll, the Computer's
// Properties; its edition and logo from the branding DLLs below, its links
// to System Properties' tabs) and Display's ClearType Text Tuner
// (cttune.exe; it sets the smoothing for the user, its elevated server for
// all users is left out) and Mouse and Keyboard (main.cpl: their changes
// reach the Linux input through Wine patch dlls-mouse-keyboard-to-linux; devmgr.dll for their
// Hardware tabs, Wine patches setupapi-bidi-localized and ntdll-win7-comctl32-builtin-programs, whose devices Wine
// patch setupapi-input-devices makes of the Linux mice and keyboards) and Personalization
// (themecpl.dll, Display's "Change color scheme") with its Window Color and
// Appearance (desk.cpl over Wine's own, themeui.dll; Wine patches dwmapi-composition-capable,
// shlwapi-property-bag, uxtheme-enum-theme-properties and shell32-win7-control-rundll-fields,
// shell32-display-html-extensions,
// shell32-win7-open-control-panel give what they need; its changes are not applied yet) and User Accounts (usercpl.dll,
// over the Linux users through the account provider, `w4w win7`, and Wine patches oleaut32-expand-typelib-path and
// the seven from netapi32-win7-user-accounts to winbio-no-units in the series;
// shpafact.dll, the elevation factory its administrator pages ask for) with
// User Account Control Settings (UserAccountControlSettings.exe and .dll;
// nothing in the session asks for them). The rest of the User Accounts and
// Family Safety category: Parental Controls (wpccpl.dll, Wpc.dll; Wine's
// wpc.dll prefers the native one), Windows CardSpace (infocardcpl.cpl with
// infocardapi.dll, icardres.dll for its name and icon; its service is not
// there, and it says so as Windows 7 does) and Credential Manager
// (Vault.dll; Wine patch vaultcli-no-service's vaultcli.dll has no vaults, as without the
// vault service). Region and Language (intl.cpl; Wine patch kernelbase-win7-intl-cpl gives what
// it asks of kernel32) with its Text Services and Input Languages
// (input.dll; the session's keyboard layout follows its input languages,
// session/keyboard.c), and the Fonts folder (fontext.dll, with fms.dll that
// lists the fonts; win32u-font-file-info gives the font files as Windows does), and the
// pictures' thumbnail provider (PhotoMetadataHandler.dll; Personalization
// shows the themes' backgrounds with it, from Wine's surrogate as Windows 7
// does: Wine patch combase-rpcss-cross-process-calls-one-surrogate passes the bitmaps on), the country theme's name
// (mctres.dll) and the search folder that the Desktop Background page lists
// a location's pictures with (SearchFolder.dll; without it the page stayed
// at the solid colors), and the screen savers that its Screen Saver
// Settings list and the session runs (session/screen.c), and Programs and
// Features (appwiz.cpl, with osbaseln.dll that it asks for the components of
// Windows that programs share), and the console windows' Properties and
// Defaults (console.dll, which Wine's conhost opens: patch conhost-rundll32-windows-property-sheet). Placed in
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
// netshell.dll, which loads wlanutil.dll), a connection's
// properties (netcfgx.dll: the network components and their bindings) and
// the TCP/IP properties (tcpipcfg.dll): Wine patches setupapi-win7-network-components and the
// seven from rasdlg-win7-manual-dial to netman-win7-rename in the series
// give the connections (the Linux interfaces, setupapi and netman), the
// components' strings and icons and the settings, which go to
// NetworkManager. The Network and Sharing Center (netcenter.dll, with
// qutil.dll), the Control Panel's way to the connections ("Change adapter
// settings"), with its network map and its networks from Wine patch netprofm-win7-private-list-manager's
// Network List Manager; the notification area's network icon (pnidui.dll,
// netshell's component registers it) with its flyout (VAN.dll, View
// Available Networks) and its media managers, for dial-up and VPN (RASMM.dll)
// and wireless networks (WlanMM.dll). Placed in system32 as devices, netcfgx.dll over Wine's own.
var network = []string{"ncpa.cpl", "netshell.dll", "wlanutil.dll", "netcfgx.dll", "tcpipcfg.dll",
	"netcenter.dll", "qutil.dll", "pnidui.dll", "VAN.dll", "RASMM.dll", "WlanMM.dll",
	// connecting to a wireless network: a wizard of the extensible wizards'
	// host; of wlandlg.dll only the key's dialog is read (Wine's wlanapi.dll)
	"WLanConn.dll", "wlandlg.dll",
	"xwizards.dll", "xwizard.dtd", "xwreg.dll", "xwtpdui.dll", "xwtpw32.dll",
	// the device classes' names (their keys' ClassDesc, SysClass.dll's strings)
	"SysClass.dll"}

// networkComponents: their registrations (registry-network.reg), with the
// network components' keys from the image's SYSTEM hive (networkRegistry).
var networkComponents = []string{"microsoft-windows-netshell", "microsoft-windows-networkcenter", "microsoft-windows-van",
	"microsoft-windows-rasmm", "microsoft-windows-wlanmediamanager", "microsoft-windows-wlanconnectionflow",
	"microsoft-windows-wlan-dialog", "microsoft-windows-xwizards", "microsoft-windows-xwizards-registration",
	"microsoft-windows-xwizards-duiplugin", "microsoft-windows-xwizards-win32plugin"}

// networkClasses: the network components' classes, their keys in the SYSTEM hive.
var networkClasses = []string{"{4D36E973-E325-11CE-BFC1-08002BE10318}", "{4D36E974-E325-11CE-BFC1-08002BE10318}",
	"{4D36E975-E325-11CE-BFC1-08002BE10318}"}

const netClass = "{4D36E972-E325-11CE-BFC1-08002BE10318}"

// deviceClasses: the mouse and keyboard classes, whose devices Wine patch
// setupapi-input-devices makes of the Linux ones with these INFs (in the prefix's
// inf\win4wine) and their strings' translations. The INFs after input are for
// the USB devices and disks (setupapi-win7-system-devices).
var deviceClasses = []string{"{4D36E96F-E325-11CE-BFC1-08002BE10318}", "{4D36E96B-E325-11CE-BFC1-08002BE10318}"}
var deviceINFs = []string{"msmouse", "keyboard", "input",
	"usb", "usbport", "usbstor", "bth", "usbvideo", "wdma_usb", "usbprint", "disk", "cdrom"}

// namedClasses: the other classes that Wine has devices of, with the DLL and
// the number of their names. Only the name and the icon are taken, for Device
// Manager: their keys also name class installers and filter drivers, which the
// prefix does not have.
var namedClasses = []struct {
	guid, dll string
	id        int
}{
	{"{36FC9E60-C465-11CF-8056-444553540000}", "", 0},                 // USB controllers (SysClass.dll)
	{"{4D36E965-E325-11CE-BFC1-08002BE10318}", "storprop.dll", 17001}, // DVD/CD-ROM drives
	{"{4D36E967-E325-11CE-BFC1-08002BE10318}", "storprop.dll", 17000}, // disk drives
	{"{4D36E968-E325-11CE-BFC1-08002BE10318}", "dispci.dll", 3100},    // display adapters
	{"{4D36E96C-E325-11CE-BFC1-08002BE10318}", "mmci.dll", 3000},      // sound, video and game controllers
	{"{4D36E96E-E325-11CE-BFC1-08002BE10318}", "montr_ci.dll", 3100},  // monitors
	{"{4D36E978-E325-11CE-BFC1-08002BE10318}", "msports.dll", 10000},  // ports
	{"{4D36E97D-E325-11CE-BFC1-08002BE10318}", "", 0},                 // system devices (SysClass.dll, in the prefix)
	{"{6BDD1FC6-810F-11D0-BEC7-08002BE2092F}", "sti_ci.dll", 52},      // imaging devices
	{"{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}", "hid.dll", 101},        // human interface devices
	{"{E0CBF06C-CD8B-4647-BB8A-263B43F0F974}", "bthci.dll", 4001},     // Bluetooth radios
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
	"microsoft-windows-devicecenter",
	// The shell's settings (Explorer\Advanced) and the Network folder's registration.
	"microsoft-windows-shell-client", "microsoft-windows-networkexplorer",
	// Text files' type, icon and verbs (Wine's Notepad opens them).
	"microsoft-windows-notepad"}

// Python's \d and \w (Unicode) in Go's syntax.
const (
	digit = `\p{Nd}`
	word  = `[\p{L}\p{N}_]`
)

// fonts: Segoe UI, Tahoma and Microsoft Sans Serif (MS Shell Dlg 2, MS
// Shell Dlg), and Meiryo and MS UI Gothic (msgothic.ttc) for Japanese.
// Segoe UI Symbol (Calculator's Backspace and 1/x keys) and Consolas
// (Calculator's display and worksheets).
// Marlett: its hinted glyphs are the Windows Classic caption buttons' and
// the Start menu's arrows (Wine's own Marlett has no hinting, and crosses
// for those arrows). And the raster fonts of the console's Properties: the
// OEM font and those that it loads for the code page.
var fonts = map[string]*regexp.Regexp{
	"ja": regexp.MustCompile(`^(segoeui` + word + `*\.ttf|segui(sb|sym)\.ttf|consola` + word + `?\.ttf|calibri` + word + `?\.ttf|tahoma` + word + `*\.ttf|micross\.ttf|meiryo` + word + `*\.ttc|msgothic\.ttc|marlett\.ttf|vga932\.fon|app932\.fon)$`),
	"en": regexp.MustCompile(`^(segoeui` + word + `*\.ttf|segui(sb|sym)\.ttf|consola` + word + `?\.ttf|calibri` + word + `?\.ttf|tahoma` + word + `*\.ttf|micross\.ttf|marlett\.ttf|vgaoem\.fon|dosapp\.fon|[ce]ga[48]0woa\.fon)$`),
}

// fontComponents: the components of those fonts: only their names in the
// registry's Fonts key are read (fonts.json), for the Fonts folder
// (`w4w win7`). Their other values (font substitutes, the console's
// font) are left out.
var fontComponents = []string{"microsoft-windows-font-truetype-segoeui", "microsoft-windows-font-truetype-tahoma",
	"microsoft-windows-font-truetype-consolas", "microsoft-windows-font-truetype-calibri",
	"microsoft-windows-f..-microsoftsansserif", "microsoft-windows-font-truetype-meiryo",
	"microsoft-windows-f..truetype-meiryobold", "microsoft-windows-font-truetype-msgothic"}

// startMenu: the localized names of the Start menu's folders.
var startMenu = []string{"Start Menu", "Start Menu/Programs", "Start Menu/Programs/Startup",
	"Start Menu/Programs/Administrative Tools"}

// quickLaunch: the default user's Quick Launch folder: Show Desktop, Window
// Switcher and their localized names.
var quickLaunch = []string{"Shows Desktop.lnk", "Window Switcher.lnk", "desktop.ini"}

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
// accessories: Calculator, Character Map (and the characters' names, a DLL
// without which it does not start), Paint, WordPad, Sound Recorder,
// Snipping Tool, Sticky Notes, Private Character Editor (and the help
// pane's proxy, which it creates at startup and stops without), the ribbon
// of Paint and WordPad, the Briefcase, MFC (WordPad), Command Prompt (64-bit
// and 32-bit: a 32-bit program's batch files run in syswow64's), Magnifier
// (with Wine's magnification.dll: Windows 7's draws through win32k calls
// that Wine's user32 does not have).
// games: those that need no network. data: Jet 4.0, DAO and the 32-bit
// data access components (ADO, OLE DB), for programs with a database
// (Windows 7 has no 64-bit Jet). "wow64" is the 32-bit component (wow64_
// or x86_).
// media: Windows Media Player 12, 64-bit and 32-bit (Windows 7 opens files
// with the 32-bit one). Not its network sharing, DRM and disc encoder.
// console: the management console with Services (servdeps.dll: the
// Dependencies tab of a service) and Device Manager.
// gadgets, gadgets-engine: the desktop gadgets, which the user turns on
// (win7/gadgets.go): the program (and gadgetComponents) and the parts of
// Internet Explorer 8 that show them.
// shortcuts: only the Start menu items of these components that open
// these programs (Notepad and Windows Explorer in Accessories), which are
// Wine's own program of the same name or the session's shell: none of
// their files or registry entries (shortcutsGroup). The shell's component
// has other items too (Run, Help, Control Panel), which open shell
// objects; they are left out.
var apps = []appGroup{
	{"accessories", append(archApps("amd64",
		"calc.exe", "charmap.exe", "getuname.dll", "mspaint.exe", "wordpad.exe", "SoundRecorder.exe", "SnippingTool.exe",
		"StikyNot.exe", "eudcedit.exe", "helppaneproxy.dll", "UIRibbon.dll", "syncui.dll", "mfc42u.dll", "cmd.exe",
		"Magnify.exe", "taskmgr.exe",
		// The ink objects: Snipping Tool's pen and Sticky Notes' text
		// (InkObj.dll starts wisptis.exe)
		"InkObj.dll", "rtscom.dll", "InkDiv.dll", "tpcps.dll", "InkEd.dll", "wisptis.exe"),
		app{"wow64", "UIRibbon.dll"}, app{"wow64", "syncui.dll"}, app{"wow64", "cmd.exe"}, app{"wow64", "taskmgr.exe"})},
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
	{"media", append(archApps("amd64", mediaPlayer...), archApps("wow64", mediaPlayer...)...)},
	{"console", archApps("amd64", "mmc.exe", "mmcndmgr.dll", "filemgmt.dll", "services.msc", "servdeps.dll", "devmgr.dll")},
	{"gadgets", archApps("amd64", "sidebar.exe")},
	{engineGroup, archApps("amd64",
		"mshtml.dll", "mshtml.tlb", "jscript.dll", "vbscript.dll", "iertutil.dll", "ieframe.dll", "ieui.dll", "urlmon.dll",
		"wininet.dll", "mshtmled.dll", "imgutil.dll", "pngfilt.dll", "iepeers.dll", "dxtrans.dll", "dxtmsft.dll",
		"msls31.dll", "msfeeds.dll", "msxml3.dll", "msxml3r.dll")},
	{shortcutsGroup, archApps("amd64", "notepad.exe", "explorer.exe")},
}

// engineGroup: of its components, only the files named in apps are kept.
const engineGroup = "gadgets-engine"

// gadgetComponents: the gadgets that need no service on the network, and
// their strings. (Weather, Currency and Feed Headlines show what Microsoft's
// servers gave them, which are gone, and the feeds of Internet Explorer.)
var gadgetComponents = []string{
	"microsoft-windows-gadgets-clock", "microsoft-windows-g..ets-clock.resources",
	"microsoft-windows-gadgets-cpu", "microsoft-windows-gadgets-cpu.resources",
	"microsoft-windows-gadgets-calendar", "microsoft-windows-g..-calendar.resources",
	"microsoft-windows-g..ets-slideshowgadget", "microsoft-windows-g..howgadget-insidebar",
	"microsoft-windows-g..howgadget-ondesktop", "microsoft-windows-g..howgadget.resources",
	"microsoft-windows-g..picturepuzzlegadget", "microsoft-windows-g..zlegadget.resources"}

// keptFile: NAME (in lower case), a file of a component of GROUP, is installed.
func keptFile(group, name string) bool {
	switch group {
	case "gadgets":
		return !strings.HasSuffix(name, ".ptxml") && name != "sbunattend.exe"
	case engineGroup:
		name = strings.TrimSuffix(name, ".mui")
		for _, g := range apps {
			if g.group == group && slices.ContainsFunc(g.files, func(f app) bool { return f.name == name }) {
				return true
			}
		}
		return false
	}
	return !strings.HasSuffix(name, appSkip)
}

// mediaPlayer: a file of each of Windows Media Player's components.
var mediaPlayer = []string{"wmplayer.exe", "wmpdxm.dll", "WmpDui.dll", "wmpeffects.dll", "wmpps.dll", "wmpshell.dll",
	"wmpsrcwp.dll", "wmerror.dll", "wmpcm.dll", "mpvis.DLL", "wmidx.dll", "Revert.wmz", "setup_wm.exe", "wmlaunch.exe",
	"wmprph.exe", "wmpmde.dll"}

// appRegistry: components of a group of apps that have no files, only
// registry entries and Start menu items: Windows Media Player's file types,
// its item, and its handling of DVDs; and the lists of what Windows Explorer
// shows of a song or a video (mediaFoundation).
var appRegistry = map[string][]string{"media": {"microsoft-windows-m..player-wmpfileassoc",
	"microsoft-windows-mediaplayer-shortcut", "microsoft-windows-m..yer-dvdregistration",
	"microsoft-windows-mediaplayer-wmplayout", mediaFoundation}}

// mediaFoundation: of this component, only the keys in fileAssociations are
// kept: which properties the details pane, the details page and the tooltips
// have for each type. Its classes are Wine's own mf.dll.
const mediaFoundation = "microsoft-windows-mediafoundation"

const fileAssociations = `HKEY_CLASSES_ROOT\SystemFileAssociations\`

// keysUnder gives the sections of TEXT, the text of a .reg file, whose keys
// start with PREFIX.
func keysUnder(text, prefix string) string {
	kept := ""
	for _, section := range strings.Split(text, "\r\n\r\n") {
		if strings.HasPrefix(section, "["+prefix) {
			kept += strings.TrimRight(section, "\r\n") + "\r\n\r\n"
		}
	}
	return kept
}

// shortcutsGroup is the group of apps whose components give their Start menu
// items only.
const shortcutsGroup = "shortcuts"

// shortcutProgram: TARGET is one of shortcutsGroup's programs.
func shortcutProgram(target string) bool {
	name := strings.ToLower(target[strings.LastIndex(target, `\`)+1:])
	for _, g := range apps {
		if g.group != shortcutsGroup {
			continue
		}
		for _, f := range g.files {
			if strings.ToLower(f.name) == name {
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

var versionRe = regexp.MustCompile(`_(\d+)\.(\d+)\.(\d+)\.(\d+)_`)

// version is the component's version in NAME, or 0.
func version(name string) []int {
	m := versionRe.FindStringSubmatch(name)
	if m == nil {
		return []int{0}
	}
	out := make([]int, 4)
	for i := range out {
		n, err := strconv.Atoi(m[i+1])
		extract.Must(err)
		out[i] = n
	}
	return out
}

// sortByVersion sorts ITEMS by their versions.
func sortByVersion(items []string) []string {
	slices.SortStableFunc(items, func(a, b string) int { return slices.Compare(version(a), version(b)) })
	return items
}

func runQuiet(args ...string) {
	_, err := winerun.Run(winerun.Opts{Check: true, Stdout: winerun.Discard}, args...)
	extract.Must(err)
}

type image struct{ index, edition, language string }

// findText is element.findtext(path): the text of the element at PATH
// (slash-separated tags), "" for no text; ok is false when there is none.
func findText(e *xmltree.Element, path string) (string, bool) {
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
	root, err := xmltree.Parse([]byte(textenc.UTF16(data)))
	extract.Must(err)
	var found []image
	for _, img := range root.All("IMAGE") {
		if arch, ok := findText(img, "WINDOWS/ARCH"); !ok || arch != "9" {
			continue
		}
		edition, _ := findText(img, "WINDOWS/EDITIONID")
		lang, _ := findText(img, "WINDOWS/LANGUAGES/DEFAULT")
		found = append(found, image{img.Get("INDEX"), edition, lang})
	}
	return found
}

// listing is the paths of image INDEX in install.wim, keyed by their lower case path.
func listing(wimPath, index string) *omap.Map[string, string] {
	out, _, err := winerun.Output(winerun.Opts{Check: true}, "7z", "l", "-ba", "-slt", wim, wimPath)
	extract.Must(err)
	prefix := index + "/"
	paths := omap.New[string, string]()
	for _, line := range textenc.Lines(textenc.UTF8Replace(out)) {
		if strings.HasPrefix(line, "Path = ") && strings.HasPrefix(line[7:], prefix) {
			path := line[7+len(prefix):]
			paths.Set(strings.ToLower(path), path)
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
// newest of its strings; and the newest of gadgetComponents.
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
	marker := "_" + strings.ToLower(langDir) + "_"
	found := omap.New[appKey, string]()
	for _, g := range apps {
		for _, f := range g.files {
			prefixes := map[string]bool{"amd64": true}
			if f.arch != "amd64" {
				prefixes = map[string]bool{"wow64": true, "x86": true}
			}
			for _, item := range []struct {
				file    string
				strings bool
			}{{strings.ToLower(f.name), false}, {stringsFile(strings.ToLower(f.name)), true}} {
				var stems []string
				for _, e := range folders[item.file] {
					if _, ok := manifestDir[e.stem]; prefixes[e.prefix] && strings.Contains(e.stem, marker) == item.strings && ok {
						stems = append(stems, e.stem)
					}
				}
				stems = sortByVersion(stems)
				if g.group == shortcutsGroup && !item.strings && len(stems) > 0 {
					// Every component with the file, the newest of each: the
					// item can be in another than the program's own
					// (Notepad's is in microsoft-windows-notepad, whose
					// notepad.exe is C:\windows's, not notepadwin's).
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
					panic(exit.Fail("Not in this Windows 7 image: the component of %s (%s)", f.name, f.arch))
				}
			}
		}
	}
	for _, component := range gadgetComponents {
		language := "_none_"
		if strings.HasSuffix(component, ".resources") {
			language = marker
		}
		var stems []string
		for stem := range manifestDir {
			if strings.HasPrefix(stem, "amd64_"+component+"_31bf3856ad364e35_") && strings.Contains(stem, language) {
				stems = append(stems, stem)
			}
		}
		if len(stems) == 0 {
			panic(exit.Fail("Not in this Windows 7 image: the component %s", component))
		}
		stem := sortByVersion(stems)[len(stems)-1]
		real, _ := paths.Get(manifestDir[stem])
		found.Set(appKey{"gadgets", "amd64", stem}, real)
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
	if real, ok := s.paths.Get(strings.ToLower(path)); ok && real != "" {
		s.wanted.Set(real, target)
	} else if required {
		panic(exit.Fail("Not in this Windows 7 image: %s", path))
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
	lowerDir := strings.ToLower(langDir)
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
	// Only their strings: the Welcome, log-off and shut-down lines (greeter/w7-splash.c)
	for _, name := range []string{"winlogon.exe", "wininit.exe"} {
		s.want("Windows/System32/"+langDir+"/"+name+".mui", "system32/"+langDir+"/"+name+".mui", false)
	}
	s.want("Windows/"+langDir+"/explorer.exe.mui", "shell/"+langDir+"/explorer.exe.mui", true)
	for _, name := range system32 {
		s.want("Windows/System32/"+name, "system32/"+name, true)
		s.want("Windows/System32/"+langDir+"/"+name+".mui", "system32/"+langDir+"/"+name+".mui", false)
	}
	// Common Controls 6: the newest amd64 assembly.
	sxs := sortByVersion(matching(keys, controls6("amd64")))
	if len(sxs) == 0 {
		panic(exit.Fail("Not in this Windows 7 image: Common Controls 6 (amd64)"))
	}
	s.want(sxs[len(sxs)-1], "sxs/comctl32.dll", true)
	s.want(controlsMUI("amd64", "Windows/System32/"+langDir+"/comctl32.dll.mui"), "sxs/"+langDir+"/comctl32.dll.mui", true)
	// The 32-bit Common Controls 6, for the 32-bit copies of the shell DLLs
	sxs = sortByVersion(matching(keys, controls6("x86")))
	if len(sxs) == 0 {
		panic(exit.Fail("Not in this Windows 7 image: Common Controls 6 (x86)"))
	}
	s.want(sxs[len(sxs)-1], "sxs/wow64/comctl32.dll", true)
	s.want(controlsMUI("x86", "Windows/SysWOW64/"+langDir+"/comctl32.dll.mui"), "sxs/wow64/"+langDir+"/comctl32.dll.mui", true)
	// Common Controls' own activation context (Windows\WindowsShell.Manifest):
	// without it the tabs and buttons of property sheets are version 5's in
	// programs whose manifest does not ask for version 6 (the management console)
	s.want("Windows/WindowsShell.Manifest", "sxs/WindowsShell.Manifest", true)
	fontRe := fonts[lang]
	for path, real := range paths.All() {
		name := filepath.Base(path)
		switch {
		case strings.HasPrefix(path, "windows/fonts/") && fontRe.MatchString(name):
			s.wanted.Set(real, "fonts/"+filepath.Base(real))
		case strings.HasPrefix(path, "windows/resources/themes/aero/") && !strings.HasSuffix(path, "/"):
			s.wanted.Set(real, "themes/"+dropRunes(real, len("Windows/Resources/Themes/")))
		case fontsRe.MatchString(path):
			// Personalization's themes (Aero's, with their wallpapers below)
			s.wanted.Set(real, "themes/"+filepath.Base(real))
		case strings.HasPrefix(path, "windows/resources/ease of access themes/") && !strings.HasSuffix(path, "/"):
			// Its basic and high contrast themes
			s.wanted.Set(real, "ease-themes/"+filepath.Base(real))
		case strings.HasPrefix(path, "windows/web/wallpaper/") && !strings.HasSuffix(path, "/"):
			// The desktop backgrounds, by theme
			s.wanted.Set(real, "web/wallpaper/"+dropRunes(real, len("Windows/Web/Wallpaper/")))
		case mctRe.MatchString(path) && !strings.HasSuffix(path, "/"):
			// The country's theme of the edition's language (the Japanese
			// media's "Japan"), which Windows 7 installs at the first logon
			s.wanted.Set(real, "mct/"+dropRunes(real, len("Windows/Globalization/MCT/")))
		case cursorsRe.MatchString(path):
			// The cursors of the pointer schemes (Windows\Cursors); the Aero
			// scheme's normal size makes the session's X cursor theme
			s.wanted.Set(real, "cursors/"+filepath.Base(real))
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
			s.wanted.Set(real, "network/DriverStore/"+langDir+"/"+filepath.Base(real))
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
	}{{devices, "devices"}, {tray, "tray"}, {settings, "settings"}, {network, "network"}} {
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
	for _, name := range syswow64 {
		s.want("Windows/SysWOW64/"+name, "syswow64/"+name, true)
		s.want("Windows/SysWOW64/"+langDir+"/"+name+".mui", "syswow64/"+langDir+"/"+name+".mui", false)
	}
	// The edition's name on the logon screen (greeter/w7logon.c), and with its
	// strings and the logo (shellbrd.dll) on the System page (`w4w win7`)
	s.want("Windows/Branding/Basebrd/basebrd.dll", "branding/basebrd.dll", true)
	s.want("Windows/Branding/Basebrd/"+langDir+"/basebrd.dll.mui", "branding/"+langDir+"/basebrd.dll.mui", false)
	s.want("Windows/Branding/ShellBrd/shellbrd.dll", "branding/shellbrd.dll", false)
	// Read for its I-beam and crosshair cursors only (greeter/cursors.c --win7)
	s.want("Windows/System32/user32.dll", "cursors/user32.dll", true)
	// Read for the text file's type names only ("Text Document", `w4w win7`)
	s.want("Windows/System32/"+langDir+"/notepad.exe.mui", "res/"+langDir+"/notepad.exe.mui", false)
	// DirectMusic's GM collection, for MIDI through the session's software synth
	// (`w4w win7` midi)
	s.want("Windows/System32/drivers/gm.dls", "midi/gm.dls", true)
	// Only read: the names of the games' Start menu items (apps)
	s.want("Windows/System32/"+langDir+"/gameux.dll.mui", "strings/"+langDir+"/gameux.dll.mui", false)
	s.want("Windows/Web/Wallpaper/Windows/img0.jpg", "web/img0.jpg", true)
	for _, folder := range startMenu {
		s.want("ProgramData/Microsoft/Windows/"+folder+"/desktop.ini", "startmenu/"+folder+"/desktop.ini", false)
	}
	for _, name := range quickLaunch {
		s.want("Users/Default/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch/"+name, "quicklaunch/"+name, false)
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
			if strings.HasPrefix(path, prefix) && keptFile(key.group, filepath.Base(path)) && key.group != shortcutsGroup {
				s.wanted.Set(real, "apps/"+key.group+"/"+key.arch+"/"+key.stem+"/"+filepath.Base(real))
			}
		}
	}
	for _, g := range apps {
		for _, component := range appRegistry[g.group] {
			for _, arch := range []struct {
				name     string
				prefixes []string
			}{{"amd64", []string{"amd64"}}, {"wow64", []string{"wow64", "x86"}}} {
				for _, prefix := range arch.prefixes {
					found := sortByVersion(matching(manifestKeys, componentRe(prefix, component)))
					if len(found) == 0 {
						continue
					}
					real, _ := paths.Get(found[len(found)-1])
					target := "manifests/apps/" + g.group + "/" + arch.name + "/" + filepath.Base(real)
					s.wanted.Set(real, target)
					s.apps = append(s.apps, appManifest{target, real})
					break
				}
			}
		}
	}
	for _, item := range []struct {
		components []string
		folder     string
	}{{deviceComponents, "devices"}, {trayComponents, "tray"}, {settingsComponents, "settings"}, {networkComponents, "network"}} {
		for _, component := range item.components {
			found := sortByVersion(matching(manifestKeys, componentRe("amd64", component)))
			if len(found) == 0 {
				panic(exit.Fail("Not in this Windows 7 image: the manifest of %s", component))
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
		if old, ok := layouts.Get(m[1]); !ok || slices.Compare(version(path), version(old)) > 0 {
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
	for _, item := range []struct {
		arch       string
		prefixes   []string
		components []string
	}{{"amd64", []string{"amd64"}, components}, {"wow64", []string{"wow64", "x86"}, components},
		{"settings-wow64", []string{"wow64", "x86"}, settingsWow64Components}} {
		for _, component := range item.components {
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
			if !done && item.arch == "amd64" {
				panic(exit.Fail("Not in this Windows 7 image: the manifest of %s", component))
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
		lower[strings.ToLower(k)] = v
	}
	ok := true
	out := variableRe.ReplaceAllStringFunc(text, func(m string) string {
		name := m[2 : len(m)-1]
		if v, found := lower[strings.ToLower(name)]; found {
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
			if !files.IsDir(dir) {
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
				if !last && !files.IsDir(p) {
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
		muis.SetDefault(strings.ToLower(filepath.Base(path)), path)
	}
	tables := map[string]map[int]string{}
	resourceString := func(reference string) string {
		ref := strings.TrimLeft(reference, "@")
		file, number := "", ref
		if i := strings.LastIndex(ref, ","); i >= 0 {
			file, number = ref[:i], ref[i+1:]
		}
		file = strings.ReplaceAll(file, "/", `\`)
		name := strings.ToLower(file[strings.LastIndex(file, `\`)+1:]) + ".mui"
		mui, ok := muis.Get(name)
		n, err := strconv.Atoi(strings.TrimLeft(number, "-"))
		if err != nil || !ok {
			return ""
		}
		if _, ok := tables[name]; !ok {
			t, err := media.StringTable(mui)
			extract.Must(err)
			tables[name] = t
		}
		return tables[name][n]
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
			panic("not manifests/apps/GROUP/ARCH/COMPONENT: " + f.target)
		}
		list := groups.SetDefault(parts[2], &[]component{})
		*list = append(*list, component{parts[3], strings.TrimSuffix(parts[4], ".manifest"), f.path})
	}
	for group, list := range groups.All() {
		placed, shortcuts := []any{}, []any{}
		views := map[string][]string{"amd64": nil, "wow64": nil}
		for _, c := range *list {
			runtime := manifests.Runtime
			if c.arch != "amd64" {
				runtime = wow64Runtime
			}
			root, err := xmltree.Read(c.path)
			extract.Must(err)
			strs := map[string]string{}
			for _, e := range root.All(manifests.NS + "string") {
				strs["string."+e.Get("id")] = e.Get("value")
			}
			folderFiles := map[string]string{}
			for _, p := range glob(filepath.Join(output, "apps", group, c.arch, c.stem), []string{"*"}) {
				folderFiles[strings.ToLower(filepath.Base(p))] = filepath.Base(p)
			}
			for _, e := range root.All(manifests.NS + "file") {
				if group == shortcutsGroup {
					break
				}
				name := e.Get("name")
				folder, ok := resolve(e.Get("destinationPath"), runtime, strs)
				source, have := folderFiles[strings.ToLower(name)]
				if !ok || folder == "" || !have || source == "" {
					continue
				}
				placed = append(placed, jsonfile.Object{"source": "apps/" + group + "/" + c.arch + "/" + c.stem + "/" + source, "target": strings.TrimRight(folder, `\`) + `\` + name})
			}
			for _, e := range root.All(manifests.NS + "shortCut") {
				item := jsonfile.Object{}
				values := map[string]string{}
				known := map[string]bool{}
				for _, key := range []string{"destinationPath", "destinationName", "targetPath", "arguments", "iconPath",
					"description", "displayResource"} {
					if v, ok := resolve(e.Get(key), runtime, strs); ok {
						item[key] = v
						values[key], known[key] = v, true
					} else {
						item[key] = nil
					}
				}
				if values["destinationPath"] == "" || values["destinationName"] == "" || values["targetPath"] == "" {
					continue
				}
				if group == shortcutsGroup && !shortcutProgram(values["targetPath"]) {
					continue
				}
				if !known["displayResource"] || !known["description"] {
					panic("unknown variable in the shortcut " + values["destinationName"])
				}
				item["name"] = resourceString(values["displayResource"])
				item["text"] = resourceString(values["description"])
				shortcuts = append(shortcuts, item)
			}
			if group != shortcutsGroup {
				views[c.arch] = append(views[c.arch], c.path)
			}
		}
		extract.WriteText(filepath.Join(output, "apps", group+".json"),
			jsonfile.Text(jsonfile.Object{"files": placed, "shortcuts": shortcuts}))
		for _, view := range []struct{ arch, suffix string }{{"amd64", ""}, {"wow64", "-wow64"}} {
			if group == shortcutsGroup {
				break
			}
			runtime := manifests.Runtime
			if view.arch != "amd64" {
				runtime = wow64Runtime
			}
			var whole, lists []string
			for _, path := range views[view.arch] {
				if strings.Contains(filepath.Base(path), "_"+mediaFoundation+"_") {
					lists = append(lists, path)
				} else {
					whole = append(whole, path)
				}
			}
			text, missing, err := manifests.Convert(whole, icons, runtime)
			extract.Must(err)
			if len(lists) > 0 {
				associations, _, err := manifests.Convert(lists, icons, runtime)
				extract.Must(err)
				text += keysUnder(associations, fileAssociations)
			}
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
			if strings.ToLower(v.Name) == "infpath" && v.Kind == 1 {
				text := strings.SplitN(textenc.UTF16LE(v.Data), "\x00", 2)[0]
				names[strings.TrimSuffix(strings.ToLower(text), ".inf")] = true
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
		if strings.ToLower(name) == "iconpath" {
			text := strings.SplitN(textenc.UTF16LE(data), "\x00", 2)[0]
			if m := iconPathRe.FindStringSubmatch(text); m != nil {
				return 1, textenc.UTF16LEBytes(classIcons + "," + m[1] + "\x00")
			}
		}
		return kind, data
	}
	var lines []string
	hive.Export(system, source+`\Control\Network`, target+`\Control\Network`, &lines,
		map[string]bool{strings.ToLower(netClass): true}, map[string]bool{"config": true}, true, nil)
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
		if mui, ok := muis.Get(class.dll + ".mui"); ok && files.IsFile(mui) {
			table, err := media.StringTable(mui)
			extract.Must(err)
			if name := table[class.id]; name != "" {
				lines = append(lines, hive.ValueLine("ClassDesc", 1, textenc.UTF16LEBytes(name+"\x00")))
			}
		}
		for _, v := range system.Values(key) {
			if name := strings.ToLower(v.Name); name == "iconpath" || name == "classdesc" && class.dll == "" {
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
func fontNames(paths []string, fontsDir string) jsonfile.Object {
	present := map[string]bool{}
	if files.IsDir(fontsDir) {
		for _, p := range files.List(fontsDir) {
			present[strings.ToLower(filepath.Base(p))] = true
		}
	}
	names := jsonfile.Object{}
	for _, path := range paths {
		raw, err := os.ReadFile(path)
		extract.Must(err)
		text := textenc.Universal(textenc.UTF8Replace(raw))
		for _, m := range registryKeyRe.FindAllStringSubmatch(text, -1) {
			if !strings.HasSuffix(strings.ToLower(strings.TrimRight(m[1], `\`)), `\currentversion\fonts`) {
				continue
			}
			for _, v := range registryValueRe.FindAllStringSubmatch(m[2], -1) {
				if present[strings.ToLower(v[2])] {
					names[strings.ToLower(v[2])] = html.UnescapeString(v[1])
				}
			}
		}
	}
	return names
}

// zoneStrings are urlmon.dll's strings of the security zones 0 to 4, as
// Windows 7 registers them (its REGINST's NAME_*_LH and DESC_*, which its
// .mui translates).
var zoneStrings = [][2]int{{4126, 4131}, {4127, 4132}, {4128, 4133}, {4129, 4134}, {4130, 4135}}

// zoneNames are the security zones' [name, description], from urlmon.dll.mui.
func zoneNames(mui string, ok bool) []any {
	if !ok || !files.IsFile(mui) {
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

func run(source, output string) {
	source = files.ResolveExisting(source)
	output = files.Resolve(output)
	if files.Exists(output) {
		panic(exit.Fail("Refusing existing destination: %s", output))
	}
	temp, err := os.MkdirTemp("", "win7-extract-")
	extract.Must(err)
	defer os.RemoveAll(temp)
	folder := source
	if files.IsFile(source) {
		folder = temp
		extract.ExtractISO(folder, source, "sources/install.wim", "sources/install.wim")
	}
	wimPath := extract.FindPath(folder, "sources/install.wim")
	if !files.IsFile(wimPath) {
		panic(exit.Fail("%s: no sources/install.wim (not Windows 7 installation media)", source))
	}
	found := images(wimPath, temp)
	if len(found) == 0 {
		panic(exit.Fail("%s: no x64 image (only Windows 7 x64 is supported)", source))
	}
	chosen := found[len(found)-1]
	for _, i := range found {
		if i.edition == "Professional" {
			chosen = i
			break
		}
	}
	index, edition, langDir := chosen.index, chosen.edition, chosen.language
	lang, ok := languages[langDir]
	if !ok {
		fmt.Fprintf(os.Stderr, "Warning: this Windows 7 is neither Japanese nor English (%s). It is set up as "+
			"English Windows 7 with its own MUI files; it has not been tested at all.\n", langDir)
		lang = "en"
	}
	paths := listing(wimPath, index)
	wanted, appSources := selectFiles(paths, langDir, lang)
	unpacked := filepath.Join(temp, "image")
	listfile := filepath.Join(temp, "list.txt")
	var list strings.Builder
	for _, p := range wanted.Keys() {
		list.WriteString(index + "/" + p + "\n")
	}
	extract.WriteText(listfile, list.String())
	runQuiet("7z", "x", "-y", wim, "-o"+unpacked, wimPath, "@"+listfile)
	extract.Must(os.MkdirAll(filepath.Dir(output), 0o777))
	extract.Must(os.Mkdir(output, 0o777))
	var manifest []jsonfile.Object
	manifestPaths := map[string][]string{}
	imagePath := func(source string) string { return filepath.Join(unpacked, index, source) }
	hivePath := func(target string) string {
		for source, t := range wanted.All() {
			if t == target {
				return imagePath(source)
			}
		}
		panic("not in this Windows 7 image: " + target)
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
		if files.IsDir(path) {
			continue
		}
		if strings.HasSuffix(strings.ToLower(it.target), ".inf_loc") {
			name := filepath.Base(it.target)
			stem := strings.ToLower(strings.TrimSuffix(name, filepath.Ext(name)))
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
		dest := filepath.Join(output, it.target)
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
			muis.Set(strings.ToLower(filepath.Base(target)), imagePath(source))
		}
	}
	icons := map[string][]int{"shell32.dll": ids}
	// registry.reg: the 64-bit view; registry-wow64.reg: the 32-bit view
	for _, reg := range []struct{ arch, name string }{{"amd64", "registry.reg"}, {"wow64", "registry-wow64.reg"},
		{"devices", "registry-devices.reg"}, {"tray", "registry-tray.reg"},
		{"settings", "registry-settings.reg"}, {"settings-wow64", "registry-settings-wow64.reg"}, {"network", "registry-network.reg"}} {
		text, missing, err := manifests.Convert(manifestPaths[reg.arch], icons, nil)
		extract.Must(err)
		if reg.arch == "network" {
			text += networkRegistry(systemHive, muis)
		}
		writeUTF16(filepath.Join(output, reg.name), text)
		for _, m := range missing {
			fmt.Fprintf(os.Stderr, "Registry entry left out (%s): %s\n", reg.arch, m)
		}
	}
	writeUTF16(filepath.Join(output, "registry-sounds.reg"), soundsRegistry(userHive))
	writeUTF16(filepath.Join(output, "registry-cursors.reg"), cursorsRegistry(softwareHive))
	writeApps(output, appManifests, icons, muis)
	extract.WriteText(filepath.Join(output, "fonts.json"),
		jsonfile.Text(fontNames(manifestPaths["fonts"], filepath.Join(output, "fonts"))))
	extract.WriteText(filepath.Join(output, "manifest.json"), extract.Manifest(manifest))
	imageNumber, err := strconv.Atoi(index)
	extract.Must(err)
	urlmon, haveUrlmon := muis.Get("urlmon.dll.mui")
	info := jsonfile.Object{"lang": lang, "ui_language": langDir, "image": imageNumber, "edition": edition, "zones": zoneNames(urlmon, haveUrlmon), "extract_version": ExtractVersion}
	extract.WriteText(filepath.Join(output, "media.json"), jsonfile.Text(info))
	fmt.Printf("Extracted %d files of Windows 7 %s (%s) to %s\n", len(manifest), edition, langDir, output)
}

// Main runs `w4w extract-win7 ISO OUTPUT`.
func Main(args []string) int {
	given := cli.Parse(cli.New("w4w extract-win7", "ISO OUTPUT", description), args, 2, 2)
	run(given[0], given[1])
	return 0
}
