// Package xpprefix is `w4w xp-prefix`: the Wine prefix that runs XP's
// explorer.exe in a Wine virtual desktop, trimmed from win4wine's own for a
// stock Wine. `w4w extras` imported it as a module with its helpers
// taken from .local/bridge; extras sets Bin the same way.
//
//	w4w xp-prefix ASSETS PREFIX [--wine WINE]
//	w4w xp-prefix --defaults-version
//	w4w xp-prefix --defaults PREFIX [--wine WINE]
//	w4w xp-prefix --wine-build WINE
//	w4w xp-prefix --ie PREFIX [--wine WINE]
//	w4w xp-prefix --stage PREFIX [WxH]
package xpprefix

import (
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/etree"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pins"
	"win4wine/w4w/internal/pixbuf"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pyshutil"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xattr"
	"win4wine/w4w/internal/xpmedia"
	"win4wine/w4w/internal/xpreg"
	"win4wine/w4w/internal/xputil"
)

const description = `Create the Wine prefix that runs XP's explorer.exe in a Wine virtual desktop.

Trimmed from win4wine's w4w create, w4w/internal/registry and w4w stage
(LGPL-2.1-or-later) for a stock, unpatched Wine: no session, no greeter, no
Japanese profile. Usage: w4w xp-prefix ASSETS PREFIX
`

// Root is the script's ROOT: the checkout's xp-explorer folder.
func Root() string { return filepath.Join(winerun.Root(), "xp-explorer") }

// Bin is where the helpers are: ROOT/.local/bin, or what a caller sets
// (`w4w extras` set .local/bridge).
var Bin string

func bin() string {
	if Bin != "" {
		return Bin
	}
	return filepath.Join(Root(), ".local/bin")
}

// User is pwd.getpwuid(os.getuid()).pw_name.
func User() string { return winerun.LoginName() }

// XP's shell DLLs, loaded native by XP Explorer only; every other program keeps Wine's.
// XP's Display Properties, native in rundll32 (which XP's shell32 starts from
// C:\windows) and in XP Explorer.
// Internet Explorer 6's engine (assets/ie), beside its iexplore.exe.
var (
	IENative = []string{"mshtml", "mshtmled", "jscript", "vbscript", "urlmon", "wininet", "mlang", "msls31", "iepeers",
		"imgutil", "pngfilt", "msrating", "dxtrans", "dxtmsft", "iedkcs32"}
	IERegister = []string{"urlmon.dll", "mshtml.dll", "jscript.dll", "vbscript.dll", "mlang.dll", "iepeers.dll",
		"imgutil.dll", "pngfilt.dll", "mshtmled.dll", "dxtrans.dll", "dxtmsft.dll"}
	CPL = []string{"desk.cpl", "themeui.dll", "deskadp.dll", "deskmon.dll", "deskperf.dll", "logon.scr",
		// Image thumbnails and previews (shell group of the assets).
		"shimgvw.dll"}
	Native = []string{"shell32", "shdocvw", "browseui", "shlwapi", "comctl32", "linkinfo", "browselc", "shdoclc",
		"msgina", "mydocs", "duser"}
)

// displayDevice has the page handlers of Display Properties' Advanced dialog,
// and displayPages are their classes (deskadp.dll, deskmon.dll, deskperf.dll).
const displayDevice = `SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\Device`

var displayPages = []string{`CLSID\{42071712-76d4-11d1-8b24-00a0c9068ff3}`,
	`CLSID\{42071713-76d4-11d1-8b24-00a0c9068ff3}`, `CLSID\{f92e8c40-3d33-11d2-b1aa-080036a75b03}`}

// Server is a COM class and its DLL.
type Server struct{ CLSID, DLL string }

// Servers are the COM servers XP Explorer needs that Wine's prefix does not
// register (from win4wine's registry profile, w4w/internal/registry).
var Servers = func() []Server {
	var s []Server
	add := func(dll string, classes ...string) {
		for _, c := range classes {
			s = append(s, Server{c, dll})
		}
	}
	add("browseui.dll",
		"{DD313E04-FEFF-11D1-8ECD-0000F87A470C}", "{0BE35200-8F91-11CE-9DE3-00AA004BB851}",
		"{00BB2765-6A77-11D0-A535-00C04FD7D062}", "{01E04581-4EEE-11D0-BFE9-00AA005B4383}",
		"{A08C11D2-A228-11D0-825B-00AA005B4383}", "{F61FFEC1-754F-11D0-80CA-00AA005B4383}",
		"{ECD4FC4D-521C-11D0-B792-00A0C90312E1}", "{ECD4FC4E-521C-11D0-B792-00A0C90312E1}",
		"{ECD4FC4F-521C-11D0-B792-00A0C90312E1}", "{E13EF4E4-D2F2-11D0-9816-00C04FD91972}",
		"{22BF0C20-6DA7-11D0-B373-00A0C9034938}", "{AF604EFE-8897-11D1-B944-00A0C90312E1}",
		"{EF8AD2D1-AE36-11D1-B2D2-006097DF8C11}", "{5E6AB780-7743-11CF-A12B-00AA004AE837}",
		"{AF4F6510-F982-11D0-8595-00AA004CD6D8}",
		"{603D3800-BD81-11D0-A3A5-00C04FD706EC}", "{603D3801-BD81-11D0-A3A5-00C04FD706EC}")
	add("shdocvw.dll",
		"{A5E46E3A-8849-11D1-9D8C-00C04FC99D61}",
		"{42AEDC87-2188-41FD-B9A3-0C966FEABEC1}",
		"{EFA24E64-B078-11D0-89E4-00C04FC9E26E}",
		// MruLongList, which shell32's SHAddToRecentDocs creates; XP's shdocvw serves it (Wine's own
		// registration points at shell32, whose native file has no such class).
		"{53BD6B4E-3780-4693-AFC3-7161C2F3EE9C}")
	add("shell32.dll",
		"{26FDC864-BE88-46E7-9235-032D8EA5162E}", "{7EB5FBE4-2100-49E6-8593-17E130122F91}",
		"{5B4DAE26-B807-11D0-9815-00C04FD91972}", "{4622AD11-FF23-11D0-8D34-00A0C90F2719}",
		"{A2A9545D-A0C2-42B4-9708-A0B2BADD77C8}", // Start menu pins (left column)
		"{7849596A-48EA-486E-8937-A2A3009F31A9}", "{D912F8CF-0396-4915-884E-FB425D32943B}",
		"{3F6953F0-5359-47FC-BD99-9F2CB95A62FD}", "{6D5313C0-8C62-11D1-B2CD-006097DF8C11}",
		"{1EBDCF80-A200-11D0-A3A4-00C04FD706EC}", "{3FC0B520-68A9-11D0-8D77-00C04FD70822}",
		"{7487CD30-F71A-11D0-9EA7-00805F714772}")
	// Found with DllGetClassObject on the XP DLLs, as win4wine does: the folder
	// task pane (browseui) and Display Properties' pages (themeui).
	add("browseui.dll", "{3F4EEF80-BFE8-11D0-A3A5-00C04FD706EC}")
	add("themeui.dll",
		"{8B4A02DB-97BB-4C1B-BE75-8827A7358CD0}", "{B12AE898-D056-4378-A844-6D393FE37956}",
		"{DD522ACC-F821-461A-A407-50B198B896DC}", "{4C892621-6757-4FE0-AD8C-A6301BE7FBA2}",
		"{ADB9F5A4-E73E-49B8-99B6-2FA317EF9DBC}", "{B7BBD408-F09C-4AA8-B65E-A00B8FE0F0B9}")
	return s
}()

const shell32 = `@%SystemRoot%\system32\SHELL32.dll,`

var namespaceStrings = [][3]string{
	{"{20D04FE0-3AEA-1069-A2D8-08002B30309D}", shell32 + "-9216", shell32 + "-22913"},
	{"{208D2C60-3AEA-1069-A2D7-08002B30309D}", shell32 + "-9217", shell32 + "-22912"},
	{"{645FF040-5081-101B-9F08-00AA002F954E}", shell32 + "-8964", shell32 + "-22915"},
	{"{450D8FBA-AD25-11D0-98A8-0800361B1103}", shell32 + "-9227", shell32 + "-22914"},
	{"{2227A280-3AEA-1069-A2DE-08002B30309D}", shell32 + "-9319", shell32 + "-12696"},
	{"{21EC2020-3AEA-1069-A2DD-08002B30309D}", shell32 + "-4161", shell32 + "-31361"},
}

// XP's Start menu folders of these items, in the media's language: the names
// XP's setup gives them (COMMUNIC.INF's and MULTIMED.INF's ProfileItems, which
// `w4w xp-components` follows for the accessories). Prefixes made before
// had them in English folders on Japanese XP too, beside XP's own.
const programs = `C:\ProgramData\Microsoft\Windows\Start Menu\Programs`

var accessoryFolders = map[string]map[string]string{
	"ja": {"communications": "アクセサリ\\通信", "entertainment": "アクセサリ\\エンターテイメント"},
	"en": {"communications": `Accessories\Communications`, "entertainment": `Accessories\Entertainment`},
}

var oldAccessoryLinks = []string{"Accessories/Communications/Network Connections.lnk",
	"Accessories/Communications/Wireless Network Connection.lnk",
	"Accessories/Entertainment/Windows Media Player.lnk"}

func must(err error) { xputil.Must(err) }

func language(assets string) string {
	l, err := xpmedia.Language(assets)
	must(err)
	return l
}

// accessoryLink is the path of the Start menu item NAME in XP's folder KIND
// (ACCESSORY_FOLDERS); the item's old English one goes where XP's is another.
func accessoryLink(assets, prefix, kind, name string) string {
	folders, ok := accessoryFolders[language(assets)]
	if !ok {
		panic(fmt.Errorf("KeyError: %q", language(assets)))
	}
	folder := folders[kind]
	if !strings.HasPrefix(folder, "Accessories") {
		progs := filepath.Join(prefix, "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs")
		for _, old := range oldAccessoryLinks {
			if strings.HasSuffix(old, "/"+name) {
				path := filepath.Join(progs, old)
				must(pyshutil.Unlink(path))
				for _, parent := range []string{filepath.Dir(path), filepath.Dir(filepath.Dir(path))} {
					_ = os.Remove(parent) // rmdir; an OSError is ignored
				}
			}
		}
	}
	return programs + `\` + folder + `\` + name
}

// SaveShortcut creates an XP Start menu link with the Shell Link API.
func SaveShortcut(wine, prefix string, env []string, link, target, arguments, directory, icon, desc string) {
	helper := filepath.Join(bin(), "linux-links.exe")
	overrides, _ := winerun.Getenv(env, "WINEDLLOVERRIDES")
	if overrides != "" {
		overrides += ";"
	}
	linkEnv := winerun.Env(env, "WINEDLLOVERRIDES="+overrides+"winemenubuilder.exe=d", "WINEPREFIX="+prefix)
	line := strings.Join([]string{link, target, arguments, directory, icon, desc}, "\t") + "\n"
	out, errOut, status := xputil.Capture(linkEnv, 60*time.Second, &line, false, wine, helper)
	failed := false
	for _, item := range pystr.SplitLines(out) {
		if strings.HasPrefix(item, "fail ") {
			failed = true
		}
	}
	if status != 0 || failed {
		panic(fmt.Errorf("Could not create %s: %s %s", link, pystr.Strip(out), pystr.Strip(errOut)))
	}
}

// IERegistry is ie_registry(r).
func IERegistry(r *Reg) *Reg {
	r.Add(`HKCU\Software\Wine\DllOverrides`, "iexplore.exe", "native")
	for _, dll := range append(append([]string(nil), Native...), IENative...) {
		r.Add(`HKCU\Software\Wine\AppDefaults\iexplore.exe\DllOverrides`, dll, "native")
	}
	// IE6's engine registers itself with regsvr32 (install_ie); an environment
	// override would also reach Wine's 64-bit helpers, which have no native DLLs.
	for _, dll := range IENative {
		r.Add(`HKCU\Software\Wine\AppDefaults\regsvr32.exe\DllOverrides`, dll, "native,builtin")
	}
	main := `HKCU\Software\Microsoft\Internet Explorer\Main`
	// IE6 cannot open today's HTTPS sites: start on a blank page, and do not
	// ask to become the default browser (the Linux browser opens web links).
	r.Add(main, "Start Page", "about:blank")
	r.Add(main, "Check_Associations", "no")
	// XP's setup turns off IE's update check (HIVEDEF.INF); without this a
	// start without an address goes to microsoft.com's page of 2001.
	r.Add(main, "NoUpdateCheck", "1", "REG_DWORD")
	// No first-run or "update finished" page (it needs microsoft.com of 2008).
	r.Add(main, "RunOnceHasShown", "1", "REG_DWORD")
	r.Add(main, "RunOnceComplete", "1", "REG_DWORD")
	r.Add(main, "DisableFirstRunCustomize", "1", "REG_DWORD")
	// Wine registers its own IE's version (11); IE6's About box and pages read it.
	r.Add(`HKLM\Software\Microsoft\Internet Explorer`, "Version", "6.0.2900.5512")
	r.Add(`HKLM\Software\Microsoft\Internet Explorer`, "Build", "62900.5512")
	// Its icon on the desktop, which XP's Start menu setting hides by default.
	r.Add(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel`,
		"{871C5380-42A0-1069-A2EA-08002B30309D}", "0", "REG_DWORD")
	// IE opens its windows in its own process, where its engine is native
	// (XP's default hands them to the shell's process).
	r.Add(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\BrowseNewProcess`, "BrowseNewProcess", "yes")
	return r
}

// CPLNames are CPL's names without ".dll" (c.rsplit('.', 1)[0] if c.endswith('.dll') else c).
func CPLNames() []string {
	var out []string
	for _, c := range CPL {
		out = append(out, strings.TrimSuffix(c, ".dll"))
	}
	return out
}

func registry() *Reg {
	r := NewReg()
	cu := `HKCU\Software\Microsoft\Windows\CurrentVersion\`
	advanced := cu + `Explorer\Advanced`
	r.Add(`HKCU\Software\Wine`, "Version", "winxp")
	r.Add(`HKCU\Software\Wine\Drivers`, "Graphics", "x11")
	r.Add(`HKCU\Software\Wine\DllOverrides`, "win4wine-controls", "builtin")
	r.Add(`HKCU\Software\Wine\DllOverrides`, "mshtml", "")
	// XP's Internet Explorer 6 (and our Linux browser stand-in, helpers/iexplore.c,
	// also named iexplore.exe) instead of Wine's; IE6's engine is native in it only.
	IERegistry(r)
	for _, dll := range Native {
		r.Add(`HKCU\Software\Wine\DllOverrides`, dll, "builtin")
		r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, dll, "native")
	}
	for _, dll := range append(append([]string(nil), Native...), CPLNames()...) {
		r.Add(`HKCU\Software\Wine\AppDefaults\rundll32.exe\DllOverrides`, dll, "native,builtin")
	}
	for _, name := range CPLNames() {
		r.Add(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, name, "native")
	}
	// Our Start menu helper drives XP's own Start panel settings and pins.
	for _, dll := range []string{"shell32", "shlwapi", "comctl32", "linkinfo", "shdocvw", "browseui"} {
		r.Add(`HKCU\Software\Wine\AppDefaults\startmenu.exe\DllOverrides`, dll, "native")
	}
	r.Add(advanced, "ListviewShadow", "1", "REG_DWORD")
	r.Add(advanced, "TaskbarSizeMove", "0", "REG_DWORD")
	// XP's task pane on the left of folder windows ("Use common tasks in folders").
	r.Add(advanced, "WebView", "1", "REG_DWORD")
	r.Add(advanced, "Start_ShowRun", "1", "REG_DWORD")
	r.Add(advanced, "Start_ShowNetPlaces", "1", "REG_DWORD")
	// StartMenuInit: XP's first logon would clear the usage data and the pins.
	r.Add(advanced, "StartMenuInit", "2", "REG_DWORD")
	r.Add(cu+`Policies\Explorer`, "NoSimpleStartMenu", "0", "REG_DWORD")
	r.Add(cu+"Explorer", "Logon User Name", User())
	r.Add(`HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon`, "LogonType", "1", "REG_DWORD")
	r.Add(`HKCU\Control Panel\Desktop`, "UserPreferencesMask", "be3e0780", "REG_BINARY")
	// XP's shell32 registers this key itself (Open With's lists); XP Explorer's
	// Start menu reads it too, and its AddRemoveApps/AddRemoveNames values.
	associations := `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\FileAssociation`
	r.Add(associations, "KillList", "%1;explorer.exe;dvdplay.exe;mplay32.exe;msohtmed.exe;quikview.exe;"+
		"rundll.exe;rundll32.exe;taskman.exe;bck32api.dll;")
	r.AddMulti(associations, "CutList", []string{"Application File", "MFC Application"})
	// XP's .theme files name their visual style with %ResourceDir%.
	r.Add(`HKLM\System\CurrentControlSet\Control\Session Manager\Environment`, "ResourceDir",
		`%SystemRoot%\resources`, "REG_EXPAND_SZ")
	r.Add(`HKCU\Control Panel\Desktop`, "LogPixels", "96", "REG_DWORD")
	r.Add(`HKCU\Control Panel\Desktop`, "Wallpaper", `C:\users\`+User()+`\AppData\Local\Microsoft\Wallpaper1.bmp`)
	r.Add(`HKCU\Control Panel\Desktop`, "WallpaperStyle", "2")
	r.Add(`HKCU\Control Panel\Desktop`, "TileWallpaper", "0")
	for _, suffix := range []string{"Shell Folders", "User Shell Folders"} {
		r.Add(cu+`Explorer\`+suffix, "Personal", `H:\`)
	}
	// Our notification area icons start with the shell, as XP's systray.exe did.
	r.Add(cu+"Run", "XPTray", `C:\xp\bin\xptray.exe`)
	for _, ns := range namespaceStrings {
		r.Add(`HKCR\CLSID\`+ns[0], "LocalizedString", ns[1], "REG_EXPAND_SZ")
		r.Add(`HKCR\CLSID\`+ns[0], "InfoTip", ns[2], "REG_EXPAND_SZ")
	}
	r.Add(`HKCR\CLSID\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\DefaultIcon`, Default, `C:\xp\xp-explorer.exe,0`)
	r.Add(`HKCR\CLSID\{450D8FBA-AD25-11D0-98A8-0800361B1103}\DefaultIcon`, Default,
		`%SystemRoot%\system32\mydocs.dll,0`, "REG_EXPAND_SZ")
	for _, fileType := range []string{"exefile", "lnkfile"} {
		r.Add(`HKCR\`+fileType+`\shellex\ContextMenuHandlers\StartMenuPin`, Default,
			"{A2A9545D-A0C2-42B4-9708-A0B2BADD77C8}")
	}
	for _, s := range Servers {
		r.Add(`HKCR\CLSID\`+s.CLSID+`\InprocServer32`, Default, s.DLL)
		r.Add(`HKCR\CLSID\`+s.CLSID+`\InprocServer32`, "ThreadingModel", "Apartment")
	}
	r.Add(`HKCR\CLSID\{D969A300-E7FF-11d0-A93B-00A0C90F2719}`, "flags", "0", "REG_DWORD")
	r.Add(`HKCR\Folder\shell\open\command`, Default, `C:\xp\xp-explorer.exe /idlist,%I,%L`)
	r.Add(`HKCR\Folder\shell\explore\command`, Default, `C:\xp\xp-explorer.exe /e,/idlist,%I,%L`)
	explore := `HKCR\Folder\shell\explore`
	r.Add(explore, "BrowserFlags", "34", "REG_DWORD")
	r.Add(explore, "ExplorerFlags", "33", "REG_DWORD")
	r.Add(explore+`\ddeexec`, Default, `[ExploreFolder("%l", %I, %S)]`)
	r.Add(explore+`\ddeexec`, "NoActivateHandler", "")
	r.Add(explore+`\ddeexec\application`, Default, "Folders")
	r.Add(explore+`\ddeexec\topic`, Default, "AppProperties")
	for _, extension := range []string{".exe", ".com"} {
		r.Add(`HKCR\`+extension, Default, "exefile")
	}
	return r
}

func wineLib(wine string) string {
	return filepath.Join(filepath.Dir(filepath.Dir(xputil.Which(wine))), "lib/wine")
}

// patched is whether WINE was built with win4wine's patches (wine/build.sh):
// it brings its themed controls module.
func patched(wine string) bool {
	return pyshutil.IsFile(filepath.Join(wineLib(wine), "i386-windows/win4wine-controls.dll"))
}

// Classes taken from XP's own self-registration (`w4w xpreg`): the Start
// menu's Internet and E-mail items (shdocvw) and their icon extractor.
var xpClasses = []struct {
	dll     string
	classes []string
}{
	// The Start menu's Internet, E-mail, Search, Help and Support and Run items.
	{"shell32.dll", []string{"{2559a1f4-21d7-11d4-bdaf-00c04f60b9f0}", "{2559a1f5-21d7-11d4-bdaf-00c04f60b9f0}",
		"{2559a1f0-21d7-11d4-bdaf-00c04f60b9f0}", "{2559a1f1-21d7-11d4-bdaf-00c04f60b9f0}",
		"{2559a1f3-21d7-11d4-bdaf-00c04f60b9f0}",
		"{25585dc7-4da0-438d-ad04-e42c8d2d64b9}",
		// ShellTreeWalker, which folder windows ask for, and the history of
		// a folder view, saved when a window navigates back or closes.
		"{95ce8412-7027-11d1-b879-006008059382}", "{7febaf7c-18cf-11d2-993f-00a0c91f3880}"}},
	// Search: its toolbar button and Start menu item, its pane, and the
	// completion of what is typed into it, which Wine registers to its shell32
	// (Wine 0230 gives it to other programs from its browseui).
	{"browseui.dll", []string{"{169a0691-8df9-11d1-a1c4-00c04fd75d13}", "{21569614-b795-46b1-85f4-e737a8dc09ad}",
		"{00bb2763-6a77-11d0-a535-00c04fd7d062}", "{00bb2764-6a77-11d0-a535-00c04fd7d062}",
		"{00bb2765-6a77-11d0-a535-00c04fd7d062}", "{03c036f1-a186-11d0-824a-00aa005b4383}",
		"{6935db93-21e8-4ccc-beb9-9fe3c77a297a}"}},
	// The desktop's Internet icon (it opens Internet Explorer 6) and ShellWindows,
	// which IE6 asks for; Wine registers both to its own ieframe.dll.
	{"shdocvw.dll", []string{"{871c5380-42a0-1069-a2ea-08002b30309d}", "{9ba05972-f6a8-11cf-a442-00a0c90a8f39}",
		// The Search pane's control.
		"{2e71fd0f-aab1-42c0-9146-6d2c4edcf07d}", "{9461b922-3c5a-11d2-bf8b-00c04fb93661}"}},
}

// XPRegistrations is xp_registrations(assets): XP's own registry entries
// for XP_CLASSES, as .reg text.
func XPRegistrations(assets string) string {
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for _, c := range xpClasses {
		// XP Explorer is C:\xp\xp-explorer.exe here; Wine's explorer.exe has no such resources.
		renames := []xpreg.Rename{{Old: `C:\windows\explorer.exe`, New: `C:\xp\xp-explorer.exe`},
			{Old: "@explorer.exe,", New: `@C:\xp\xp-explorer.exe,`},
			// XP's setup defines this string as IE's command line.
			{Old: "%MSIEXPLORE%", New: `"%ProgramFiles%\Internet Explorer\iexplore.exe"`}}
		text, err := xpreg.Reginst(filepath.Join(assets, "system32", c.dll), "")
		must(err)
		for key, values := range xpreg.Convert(text, c.dll, c.classes, renames).All() {
			lines = append(lines, "["+key+"]")
			lines = append(lines, *values...)
			lines = append(lines, "")
		}
	}
	// The association element behind them, which XP's shell32 registers itself.
	lines = append(lines, `[HKEY_CLASSES_ROOT\CLSID\{3c81e7fa-1f3b-464a-a350-114a25beb2a2}\InProcServer32]`,
		`@="shell32.dll"`, `"ThreadingModel"="Apartment"`, "")
	// The handlers of shortcuts, which XP's shell32 registers itself. XP
	// Explorer's Start menu reads a shortcut's target through them: without
	// them its list of most used programs stays empty.
	for _, iid := range []string{"{000214EE-0000-0000-C000-000000000046}", "{000214F9-0000-0000-C000-000000000046}",
		"{00021500-0000-0000-C000-000000000046}", "{BB2E617C-0920-11d1-9A0B-00C04FC2D6C1}"} {
		lines = append(lines, `[HKEY_CLASSES_ROOT\.lnk\ShellEx\`+iid+`]`, `@="{00021401-0000-0000-C000-000000000046}"`, "")
	}
	return strings.Join(lines, "\r\n") + "\r\n" + searchKeys(assets)
}

// searchKeys are the keys of XP's shell32 outside its classes that Search
// needs, without a .reg file's header: the search commands, and the folders of
// the files and computers found. Without the folders a search never started.
func searchKeys(assets string) string {
	encoding := "cp1252"
	if language(assets) == "ja" {
		encoding = "cp932"
	}
	commands, desktop := explorerKey+`\FindExtensions\Static\ShellSearch`, explorerKey+`\Desktop\NameSpace\`
	text := xpreg.HiveEntries(reginst(filepath.Join(assets, "system32/shell32.dll"), encoding), "HKLM",
		[]string{commands, desktop + "{e17d4fc0-5564-11d1-83f2-00a0c90dc849}", desktop + "{1f4de370-d627-11d1-ba4f-00a0c91eedba}"},
		// The printers of an Active Directory.
		xpreg.Options{Extra: module("shell32.dll"), Exclude: []string{commands + `\2`}})
	_, keys, _ := strings.Cut(text, "\r\n\r\n")
	// IFileSearchBand, of shell32's type library: through it a new search
	// window shows the folder of the files found before the search starts.
	band := NewReg()
	key := `HKCR\Interface\{2D91EEA1-9932-11D2-BE86-00A0C9A83DA1}`
	band.Add(key, Default, "IFileSearchBand")
	band.Add(key+`\ProxyStubClsid32`, Default, "{00020424-0000-0000-C000-000000000046}")
	band.Add(key+`\TypeLib`, Default, "{50A7E9B0-70EF-11D1-B75A-00A0C90564FE}")
	band.Add(key+`\TypeLib`, "Version", "1.0")
	_, entry, _ := strings.Cut(band.Text(), "\r\n\r\n")
	return keys + entry
}

func same(source, target string) bool { return samefile.Same(source, target) }

// replace copies SOURCE to TARGET through TEMP, renamed over TARGET.
func replaceVia(source, temp, target string) {
	must(pyshutil.CopyFile(source, temp))
	must(os.Rename(temp, target))
}

// Stage puts XP's shell DLLs back in syswow64. Wine may restore its own files
// there when it updates the prefix; run this with the wineserver stopped,
// since the next wineserver maps these files as KnownDlls.
func Stage(prefix string) {
	system := filepath.Join(prefix, "drive_c/windows/syswow64")
	for _, name := range Native {
		source := filepath.Join(prefix, "drive_c/xp/native", name+".dll")
		target := filepath.Join(system, name+".dll")
		if pyshutil.IsFile(source) && !same(source, target) {
			replaceVia(source, filepath.Join(system, "."+name+".xp"), target)
		}
	}
	// XP's Internet Explorer 6 where the shell starts it, with its engine and
	// XP's common controls beside it (see install_ie); without it, our stand-in
	// (helpers/iexplore.c), which opens the Linux browser.
	ie := filepath.Join(prefix, "drive_c/xp/ie")
	var sources []string
	if pyshutil.IsFile(filepath.Join(ie, "iexplore.exe")) {
		entries, err := pyshutil.ScanDir(ie)
		must(err)
		for _, e := range entries {
			sources = append(sources, filepath.Join(ie, e.Name()))
		}
		sources = pyshutil.Sorted(sources)
	} else if p := filepath.Join(prefix, "drive_c/xp/bin/iexplore.exe"); pyshutil.IsFile(p) {
		sources = []string{p}
	}
	for _, folder := range []string{"Program Files", "Program Files (x86)"} {
		target := filepath.Join(prefix, "drive_c", folder, "Internet Explorer")
		if !pyshutil.IsDir(target) {
			continue
		}
		for _, source := range sources {
			if !same(source, filepath.Join(target, filepath.Base(source))) {
				must(pyshutil.CopyFile(source, filepath.Join(target, filepath.Base(source))))
			}
		}
	}
	// XP's shell32 runs Control Panel items with C:\windows\rundll32.exe.
	windows := filepath.Join(prefix, "drive_c/windows")
	if pyshutil.IsFile(filepath.Join(system, "rundll32.exe")) && !pyshutil.IsFile(filepath.Join(windows, "rundll32.exe")) {
		must(pyshutil.CopyFile(filepath.Join(system, "rundll32.exe"), filepath.Join(windows, "rundll32.exe")))
	}
	// ... and with XP's common controls 6 beside it, which Wine patch 0154 lets
	// shell processes load from their own folder: Luna tabs and buttons.
	xpControls := filepath.Join(prefix, "drive_c/xp/comctl32.dll")
	if pyshutil.IsFile(xpControls) && pyshutil.IsFile(filepath.Join(prefix, ".patched-wine")) {
		target := filepath.Join(windows, "comctl32.dll")
		if !same(xpControls, target) {
			must(pyshutil.CopyFile(xpControls, target))
		}
	}
	// XP's Display Properties and the shell style of the task pane (classic theme).
	for _, name := range append(append([]string(nil), CPL...), "shellstyle.dll") {
		source := filepath.Join(prefix, "drive_c/xp/native", name)
		target := filepath.Join(system, name)
		if pyshutil.IsFile(source) && !same(source, target) {
			replaceVia(source, filepath.Join(system, "."+name+".xp"), target)
		}
	}
	if pyshutil.IsFile(filepath.Join(prefix, ".patched-wine")) {
		return
	}
	// Wine's x86 common controls 6 assembly can be loaded only as native in
	// XP Explorer (where comctl32 is native) and fails there; without it the
	// shell's modules fall back to XP's v6 in syswow64. 32-bit Wine programs
	// still get Wine's builtin comctl32 (load order "b").
	winsxs := filepath.Join(prefix, "drive_c/windows/winsxs")
	paths := append(pyshutil.Glob(winsxs, "x86_microsoft.windows.common-controls_*_6.0.*"),
		pyshutil.Glob(filepath.Join(winsxs, "manifests"), "x86_microsoft.windows.common-controls_*_6.0.*")...)
	for _, path := range paths {
		if pyshutil.IsDir(path) {
			must(os.RemoveAll(path))
		} else {
			must(os.Remove(path))
		}
	}
}

// DefaultsVersion is bumped when xp_defaults() changes; xp.sh runs it again
// on existing prefixes.
const DefaultsVersion = "13"

const explorerKey = `SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer`

// HIVESFT.INF's item of My Network Places whose class nothing here registers: it
// showed without a name, with a generic icon.
const blankNetworkItem = explorerKey + `\NetworkNeighborhood\NameSpace\{3c5c43a3-9ce9-4a9b-9699-2ac0cf6cc4bf}`

// Wine's Unix root folder ("/"), a desktop item of Wine's shell namespace
const unixRoot = "{9D20AAE8-0625-44B0-9CA7-71889C2254D9}"

var (
	images      = []string{".bmp", ".dib", ".gif", ".jpg", ".jpeg", ".jpe", ".jfif", ".png", ".tif", ".tiff", ".ico", ".emf", ".wmf"}
	imageProgID = []string{"Paint.Picture", "giffile", "jpegfile", "pjpegfile", "pngfile", "TIFImage.Document",
		"emffile", "wmffile"}
	wmpExtensions = []string{".aif", ".aifc", ".aiff", ".asf", ".asx", ".avi", ".cda", ".dvr-ms", ".ivf", ".m1v",
		".m3u", ".mid", ".midi", ".mp2", ".mp2v", ".mp3", ".mpa", ".mpe", ".mpeg", ".mpg", ".mpv2",
		".rmi", ".snd", ".wav", ".wax", ".wm", ".wma", ".wmd", ".wmp", ".wms", ".wmv", ".wmx", ".wmz",
		".wvx"}
)

// Folder customizations as XP's setup writes them (desktop.ini); names and icons
// from XP's shell32.dll (strings 21779, 21790; icon 237, 21) and mydocs.dll (101).
var folderInis = []struct {
	folder, name, iconFile string
	iconIndex              int
	hasIndex               bool
}{
	{"Pictures", `@%SystemRoot%\system32\shell32.dll,-21779`, `%SystemRoot%\system32\mydocs.dll`, -101, true},
	{"Music", `@%SystemRoot%\system32\shell32.dll,-21790`, `%SystemRoot%\system32\shell32.dll`, -237, true},
	{"AppData/Roaming/Microsoft/Windows/Recent", "", `%SystemRoot%\system32\shell32.dll`, -21, true},
	// The public folders (in the prefix), with XP's names for them.
	{"../Public/Documents", `@%SystemRoot%\system32\shell32.dll,-21785`, "", 0, false},
	{"../Public/Music", `@%SystemRoot%\system32\shell32.dll,-28995`, `%SystemRoot%\system32\shell32.dll`, -237, true},
	{"../Public/Pictures", `@%SystemRoot%\system32\shell32.dll,-28997`, `%SystemRoot%\system32\mydocs.dll`, -101, true},
}

// folderIni is XP's own desktop.ini: XP reads IconFile and IconIndex
// (IconResource is for later Windows).
func folderIni(name, iconFile string, iconIndex int) string {
	lines := []string{"[.ShellClassInfo]"}
	if name != "" {
		lines = append(lines, "LocalizedResourceName="+name)
	}
	if iconFile != "" {
		lines = append(lines, fmt.Sprintf("IconResource=%s,%d", iconFile, iconIndex),
			"IconFile="+iconFile, fmt.Sprintf("IconIndex=%d", iconIndex))
	}
	return strings.Join(lines, "\r\n") + "\r\n"
}

// setDosAttributes: Wine keeps DOS attributes in the user.DOSATTRIB extended attribute.
func setDosAttributes(path string, attributes int) {
	_ = xattr.Set(path, "user.DOSATTRIB", []byte(fmt.Sprintf("0x%x", attributes)), true)
}

func module(dll string) map[string]string {
	path := `%SystemRoot%\system32\` + dll
	return map[string]string{"_SYS_MOD_PATH": path, "_MOD_PATH": path}
}

func readINF(path string) string {
	text, err := xpreg.ReadINF(path)
	must(err)
	return text
}

func reginst(path, encoding string) string {
	text, err := xpreg.Reginst(path, encoding)
	must(err)
	return text
}

// wineEnv is dict(os.environ, WINEPREFIX=prefix, WINEDEBUG='-all', ...).
func wineEnv(prefix string, more ...string) []string {
	return winerun.Env(nil, append([]string{"WINEPREFIX=" + prefix, "WINEDEBUG=-all"}, more...)...)
}

// XPDefaults is xp_defaults(assets, prefix, wine, folders): XP's own
// defaults for the shell, from the user's files: its sounds (Windows\Media
// and HIVEDEF.INF's sound scheme), HIVESFT.INF's Explorer settings,
// shimgvw.dll's image handlers and XP's folder icons (FOLDERS: win4wine's
// session marks its own folders, never the user's Linux ones).
func XPDefaults(assets, prefix, wine string, folders bool) {
	media := filepath.Join(assets, "media")
	if pyshutil.IsDir(media) {
		target := filepath.Join(prefix, "drive_c/windows/Media")
		if err := os.Mkdir(target, 0o777); err != nil && !pyshutil.IsDir(target) {
			panic(err)
		}
		entries, err := pyshutil.ScanDir(media)
		must(err)
		for _, wav := range entries {
			must(pyshutil.CopyFile(filepath.Join(media, wav.Name()), filepath.Join(target, wav.Name())))
		}
	}
	// Every class XP's shell32 registers itself (its REGINST: Namespace Walker for
	// the picture viewer, ...), then XP_CLASSES from the other DLLs over them.
	shell32 := filepath.Join(assets, "system32/shell32.dll")
	texts := []string{
		xpreg.HiveEntries(reginst(shell32, ""), "HKCR", []string{"CLSID"}, xpreg.Options{Extra: module("shell32.dll"),
			Renames: []xpreg.Rename{{Old: `C:\windows\explorer.exe`, New: `C:\xp\xp-explorer.exe`},
				{Old: "%MSIEXPLORE%", New: `"%ProgramFiles%\Internet Explorer\iexplore.exe"`}}}),
		XPRegistrations(assets)}
	inf := filepath.Join(assets, "inf")
	userExplorer := strings.ReplaceAll(explorerKey, "SOFTWARE", "Software")
	if pyshutil.IsFile(filepath.Join(inf, "hivedef.inf")) {
		hivedef := readINF(filepath.Join(inf, "hivedef.inf"))
		// Not "User Shell Folders": the user's folders are their Linux ones.
		texts = append(texts, xpreg.HiveEntries(hivedef, "HKCU", []string{"AppEvents", `Control Panel\Sound`, userExplorer},
			xpreg.Options{Exclude: []string{userExplorer + `\User Shell Folders`}}))
	}
	// Folder Options' Advanced settings, Performance Options' visual effects
	// and the classic Start menu's options list what shell32 registers under
	// these keys (its REGINST, in the code page of XP's language), with their
	// defaults: XP's My Computer leaves out Control Panel unless the option
	// is checked (HideMyComputerIcons).
	encoding := "cp1252"
	if language(assets) == "ja" {
		encoding = "cp932"
	}
	var keys []string
	for _, key := range []string{"Advanced", "VisualEffects", "StartMenu", "HideMyComputerIcons"} {
		keys = append(keys, explorerKey+`\`+key)
	}
	texts = append(texts, xpreg.HiveEntries(reginst(shell32, encoding), "HKLM", keys, xpreg.Options{Extra: module("shell32.dll")}))
	if pyshutil.IsFile(filepath.Join(inf, "hivesft.inf")) {
		hivesft := readINF(filepath.Join(inf, "hivesft.inf"))
		// Controls Folder\Desk: with its page handler, XP's Display Properties
		// applies visual styles and color schemes (themeui's ApplyPressed).
		texts = append(texts, xpreg.HiveEntries(hivesft, "HKLM", []string{explorerKey,
			`SOFTWARE\Microsoft\Windows\CurrentVersion\Shell Extensions`,
			`SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\Desk`,
			displayDevice},
			// (No Color Management page: it is icmui.dll's, which is not extracted.)
			xpreg.Options{Exclude: []string{displayDevice + `\shellex\PropertySheetHandlers\ICM Monitor Management`,
				explorerKey + `\Shell Folders`, explorerKey + `\User Shell Folders`, blankNetworkItem}}))
	}
	// The classes of its Advanced dialog's Adapter, Monitor and Troubleshoot pages.
	if hivecls := filepath.Join(inf, "hivecls.inf"); pyshutil.IsFile(hivecls) {
		texts = append(texts, xpreg.HiveEntries(readINF(hivecls), "HKCR", displayPages, xpreg.Options{}))
	}
	// Prefixes made before it was left out have it.
	texts = append(texts, "Windows Registry Editor Version 5.00\r\n\r\n[-HKEY_LOCAL_MACHINE\\"+blankNetworkItem+"]\r\n")
	// Prefixes made before these shell classes were included need them too.
	// In particular, XP's Start menu Run item is registered as a shell class;
	// without it, clicking Run... tries to create a shortcut instead.
	texts = append(texts, XPRegistrations(assets))
	shimgvw := filepath.Join(assets, "shell/shimgvw.dll")
	if pyshutil.IsFile(shimgvw) {
		native := filepath.Join(prefix, "drive_c/xp/native")
		must(pyshutil.CopyFile(shimgvw, filepath.Join(native, "shimgvw.dll")))
		text := reginst(shimgvw, "")
		for _, root := range []string{"HKCR", "HKLM"} {
			texts = append(texts, xpreg.HiveEntries(text, root, []string{""}, xpreg.Options{Extra: module("shimgvw.dll")}))
		}
		r := NewReg()
		// XP's image handlers apply to files whose type is perceived as an image.
		for _, extension := range images {
			r.Add(`HKCR\`+extension, "PerceivedType", "image")
		}
		for _, program := range []string{"xp-explorer.exe", "rundll32.exe", "regsvr32.exe"} {
			r.Add(`HKCU\Software\Wine\AppDefaults\`+program+`\DllOverrides`, "shimgvw", "native,builtin")
		}
		texts = append(texts, r.Text())
		must(pyshutil.CopyFile(shimgvw, filepath.Join(prefix, "drive_c/windows/syswow64/shimgvw.dll")))
	}
	// Wine's Unix root folder is not one of XP's desktop items; XP's Explorer
	// reads these keys for its two Start menu styles (as win4wine's prefix).
	r := NewReg()
	for _, style := range []string{"NewStartPanel", "ClassicStartMenu"} {
		r.Add(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\`+style, unixRoot, "1", "REG_DWORD")
	}
	texts = append(texts, r.Text())
	// XP's system icons (IDI_APPLICATION and the message box icons) are read
	// from XP's user32.dll as data (win4wine patch 0146), under a name that is
	// not taken for the loaded user32.
	user32 := filepath.Join(assets, "resources/user32.dll")
	if pyshutil.IsFile(user32) {
		must(os.MkdirAll(filepath.Join(prefix, "drive_c/xp/res"), 0o777))
		must(pyshutil.CopyFile(user32, filepath.Join(prefix, "drive_c/xp/res/user32-xp.dll")))
	}
	env := wineEnv(prefix)
	xputil.Regedit(wine, env, "defaults.reg", nil, texts...)
	// shimgvw's image preview control ("Preview Class") is in its ATL registry
	// script, which only its DllRegisterServer applies, as XP's setup ran it.
	if pyshutil.IsFile(shimgvw) {
		// It writes a printto command only where there is none, and Wine before
		// patch 0165 stored half of it: those go first.
		var b strings.Builder
		b.WriteString("Windows Registry Editor Version 5.00\r\n\r\n")
		for _, progid := range imageProgID {
			b.WriteString(`[-HKEY_CLASSES_ROOT\` + progid + "\\shell\\printto]\r\n\r\n")
		}
		xputil.Regedit(wine, env, "image-printto.reg", nil, b.String())
		xputil.Run(env, false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s", `C:\windows\system32\shimgvw.dll`)
	}
	// XP's names and icons for My Pictures, My Music and My Recent Documents:
	// a desktop.ini (hidden, system) in a folder marked system. An existing
	// desktop.ini is left alone.
	home := filepath.Join(prefix, "drive_c/users", User())
	if folders {
		for _, f := range folderInis {
			path, err := pypath.Resolve(filepath.Join(home, f.folder))
			must(err)
			if !pyshutil.IsDir(path) {
				continue
			}
			ini := filepath.Join(path, "desktop.ini")
			index := f.iconIndex
			text := folderIni(f.name, f.iconFile, index)
			// Ours from an earlier version is updated; the user's own is left alone.
			var old []byte
			if pyshutil.Exists(ini) {
				old, err = os.ReadFile(ini)
				must(err)
			}
			if len(old) == 0 || strings.HasPrefix(string(old), "[.ShellClassInfo]\r\nLocalizedResourceName=@%SystemRoot%") ||
				strings.HasPrefix(string(old), "[.ShellClassInfo]\r\nIconResource=%SystemRoot%") {
				must(writeLatin1(ini, text))
			}
			setDosAttributes(ini, 0x6)
			setDosAttributes(path, 0x4)
		}
	}
	// XP's icon cache keeps the folders' old icons: it is rebuilt.
	must(pyshutil.Unlink(filepath.Join(home, "AppData/Local/IconCache.db")))
	SaveShortcut(wine, prefix, env, accessoryLink(assets, prefix, "communications", "Network Connections.lnk"),
		`C:\xp\bin\xptray.exe`, "connections", `C:\xp\bin`, `C:\xp\tray\netshell.dll`,
		"View and manage network connections")
	SaveShortcut(wine, prefix, env, accessoryLink(assets, prefix, "communications", "Wireless Network Connection.lnk"),
		`C:\xp\bin\xptray.exe`, "wireless", `C:\xp\bin`, `C:\xp\tray\netshell.dll`,
		"Choose an available wireless network")
	must(xputil.WriteText(filepath.Join(prefix, ".xp-defaults"), DefaultsVersion+"\n"))
}

// writeLatin1 is write_text(TEXT, encoding='latin-1'): the text is ASCII.
func writeLatin1(path, text string) error {
	data := make([]byte, 0, len(text))
	for _, r := range text {
		if r > 0xff {
			return fmt.Errorf("'latin-1' codec can't encode character %q", r)
		}
		data = append(data, byte(r))
	}
	return os.WriteFile(path, data, 0o666)
}

// InstallIE is install_ie(assets, prefix, wine): XP's Internet Explorer 6
// for the desktop's Internet icon: its files go to C:\xp\ie (stage() puts
// them beside the shell's iexplore.exe) and its engine registers itself,
// as XP's setup does (regsvr32).
func InstallIE(assets, prefix, wine string) {
	source := filepath.Join(assets, "ie")
	if !pyshutil.IsFile(filepath.Join(source, "iexplore.exe")) {
		return
	}
	ie := filepath.Join(prefix, "drive_c/xp/ie")
	must(os.MkdirAll(ie, 0o777))
	entries, err := pyshutil.ScanDir(source)
	must(err)
	for _, e := range entries {
		must(pyshutil.CopyFile(filepath.Join(source, e.Name()), filepath.Join(ie, e.Name())))
	}
	controls := filepath.Join(prefix, "drive_c/xp/comctl32.dll")
	if pyshutil.IsFile(controls) {
		must(pyshutil.CopyFile(controls, filepath.Join(ie, "comctl32.dll")))
	}
	env := wineEnv(prefix, "WINEDLLOVERRIDES=mscoree=")
	// Bring the prefix up to date with this Wine first.
	// Always: Wine's registrations come after those of XP's DLLs that the
	// additions made before this, where both write the same values.
	must(shellprefix.UpdateWine(prefix, wine, func(args ...string) error {
		xputil.Run(env, false, 0, append([]string{wine}, args...)...)
		return nil
	}))
	wineserver := filepath.Join(filepath.Dir(xputil.Which(wine)), "wineserver")
	// Then with the wineserver stopped (KnownDlls), XP's files go in place.
	xputil.Run(env, false, 0, wineserver, "-k")
	xputil.Run(env, false, 0, wineserver, "-w")
	Stage(prefix)
	folder := `C:\Program Files\Internet Explorer`
	xputil.Regedit(wine, env, "ie.reg", nil, IERegistry(NewReg()).Text(), XPRegistrations(assets))
	for _, dll := range IERegister {
		xputil.Run(env, false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s", folder+`\`+dll)
	}
	installWMP(assets, prefix, wine, env)
	// Wine's updates (wineboot) register Wine's own mshtml and wmp again: xp.sh
	// runs this again when the Wine build differs from the one recorded here.
	must(xputil.WriteText(filepath.Join(prefix, ".ie-installed"), WineBuild(wine)+"\n"))
}

var wmpRegister = []string{"wmp.dll", "wmpdxm.dll", "wmpshell.dll", "wmpasf.dll", "mpvis.dll", "wmpcore.dll",
	"qasf.dll", "wmvcore.dll"}

// installWMP is install_wmp: Windows Media Player 9 from the user's ISO,
// beside its wmplayer.exe, with what XP's setup did: wmp.inf's registry
// (InstallWMP7 and the per user PerUserStub), its DLLs' self-registration,
// Open With and Play verbs, and a Start menu shortcut. Wine's own
// DirectShow (quartz, with GStreamer) plays the media.
func installWMP(assets, prefix, wine string, env []string) {
	source := filepath.Join(assets, "wmp")
	if !pyshutil.IsFile(filepath.Join(source, "wmplayer.exe")) {
		return
	}
	entries, err := pyshutil.ScanDir(source)
	must(err)
	for _, folder := range []string{"Program Files", "Program Files (x86)"} {
		target := filepath.Join(prefix, "drive_c", folder, "Windows Media Player")
		must(os.MkdirAll(target, 0o777))
		for _, e := range entries {
			must(pyshutil.CopyFile(filepath.Join(source, e.Name()), filepath.Join(target, e.Name())))
		}
	}
	// wmplayer.exe looks for setup_wm.exe in the current directory and the system
	// directories (XP's setup puts it in system32), not beside itself, and quits
	// silently when it is not there. The 32-bit player's system directory is syswow64.
	must(pyshutil.CopyFile(filepath.Join(source, "setup_wm.exe"), filepath.Join(prefix, "drive_c/windows/syswow64/setup_wm.exe")))
	r := NewReg()
	var natives []string
	for _, p := range pyshutil.Glob(source, "*.dll") {
		natives = append(natives, strings.TrimSuffix(filepath.Base(p), pypath.Suffix(p)))
	}
	r.Add(`HKCU\Software\Wine\DllOverrides`, "wmplayer.exe", "native")
	for _, program := range []string{"wmplayer.exe", "setup_wm.exe", "unregmp2.exe", "mplayer2.exe", "regsvr32.exe"} {
		for _, dll := range natives {
			value := "native"
			// The decoders (wmadmod, wmvdmod, ...) that COM loads are Wine's, by
			// their path in system32: as "native" they were refused, and the
			// player asked for a codec for every WMV file.
			if program == "regsvr32.exe" || strings.HasSuffix(strings.ToLower(dll), "dmod") {
				value = "native,builtin"
			}
			r.Add(`HKCU\Software\Wine\AppDefaults\`+program+`\DllOverrides`, dll, value)
		}
	}
	// Its window is HTML: it needs IE6's engine, as iexplore.exe does (without it
	// the player starts, finds no mshtml and ends without a window).
	// urlmon and wininet also load for wmvcore.dll, beside the player and not in
	// IE's folder: Wine's own serve it there.
	for _, dll := range IENative {
		value := "native"
		if dll == "urlmon" || dll == "wininet" {
			value = "native,builtin"
		}
		r.Add(`HKCU\Software\Wine\AppDefaults\wmplayer.exe\DllOverrides`, dll, value)
	}
	texts := []string{r.Text()}
	inf := readINF(filepath.Join(source, "wmp.inf"))
	// The folders themselves, as XP's setup writes them: most of the values are
	// REG_SZ, which nobody expands. Among them is App Paths' Path, from which the
	// player's context menu handler starts it: "Play", the default of .wav and
	// .avi files, did nothing.
	folder := `C:\Program Files (x86)\Windows Media Player`
	// wmp.inf's system32 files are beside wmplayer.exe here.
	dirs := map[string]string{"11": folder, "16422": `C:\Program Files (x86)`, "49001": `C:\Program Files (x86)`, "49301": folder,
		"24": "C:", "10": "%SystemRoot%"}
	runonce := []string{`Software\Microsoft\Windows\CurrentVersion\RunOnce`}
	for _, root := range []string{"HKLM", "HKCR", "HKCU"} {
		texts = append(texts, xpreg.HiveEntries(inf, root, []string{""}, xpreg.Options{Exclude: runonce, Extra: dirs,
			Install: []string{"InstallWMP7", "PerUserStub"}}))
	}
	xputil.Regedit(wine, env, "wmp.reg", nil, texts...)
	for _, dll := range wmpRegister {
		xputil.Run(env, false, 0, wine, `C:\windows\syswow64\regsvr32.exe`, "/s",
			`C:\Program Files (x86)\Windows Media Player\`+dll)
	}
	r = NewReg()
	// No first-run wizard: XP set this up on the first logon. After wmp.inf's
	// PerUserStub, which writes AcceptedPrivacyStatement 0 and so starts setup_wm.
	preferences := `HKCU\Software\Microsoft\MediaPlayer\Preferences`
	r.Add(preferences, "AcceptedPrivacyStatement", "1", "REG_DWORD")
	r.Add(preferences, "FirstTime", "1", "REG_DWORD")
	player := `"%ProgramFiles%\Windows Media Player\wmplayer.exe"`
	r.Add(`HKCR\Applications\wmplayer.exe\shell\open\command`, Default, player+` /Open "%1"`, "REG_EXPAND_SZ")
	r.Add(`HKCR\Applications\wmplayer.exe\shell\play\command`, Default, player+` /Play "%1"`, "REG_EXPAND_SZ")
	for _, mediaType := range []string{"audio", "video"} {
		verb := `HKCR\SystemFileAssociations\` + mediaType + `\shell\play`
		r.Add(verb, "MUIVerb", "Play with Windows Media Player")
		r.Add(verb+`\command`, Default, player+` /Play "%1"`, "REG_EXPAND_SZ")
	}
	// wmp.inf's media icon.
	for _, key := range []string{`SystemFileAssociations\audio`, `SystemFileAssociations\video`, `Applications\wmplayer.exe`} {
		r.Add(`HKCR\`+key+`\DefaultIcon`, Default, `%ProgramFiles%\Windows Media Player\wmplayer.exe,-120`, "REG_EXPAND_SZ")
	}
	for _, extension := range wmpExtensions {
		r.Add(`HKCR\`+extension+`\OpenWithList\wmplayer.exe`, Default, "")
	}
	xputil.Regedit(wine, env, "wmp-shell.reg", nil, r.Text())
	playerPath := `C:\Program Files\Windows Media Player`
	SaveShortcut(wine, prefix, env, accessoryLink(assets, prefix, "entertainment", "Windows Media Player.lnk"),
		playerPath+`\wmplayer.exe`, "", playerPath, playerPath+`\wmplayer.exe`, "Windows Media Player")
}

// WineBuild is wine_build(wine): an identifier of the Wine build:
// win4wine's patch digest, or the version.
func WineBuild(wine string) string {
	install := filepath.Dir(filepath.Dir(xputil.Which(wine)))
	// "+media4": IE6, Windows Media Player 9 and its Start menu integration.
	if patches := filepath.Join(install, "win4wine-patches"); pyshutil.IsFile(patches) {
		text, err := xputil.ReadText(patches)
		must(err)
		return pystr.Strip(text) + "+media4"
	}
	out, _, _ := xputil.Capture(nil, 0, nil, false, wine, "--version")
	return pystr.Strip(out) + "+media4"
}

// wallpaper is wallpaper(assets, prefix, size): XP converts its JPEG
// wallpaper to Wallpaper1.bmp; do the same as GdkPixbuf did. Wine's desktop
// only centres the bitmap, so it is stretched here to SIZE.
func wallpaper(assets, prefix string, size []int) {
	source := filepath.Join(assets, "web/wallpaper/bliss.jpg")
	target := filepath.Join(prefix, "drive_c/users", User(), "AppData/Local/Microsoft/Wallpaper1.bmp")
	if !pyshutil.IsFile(source) {
		return
	}
	must(os.MkdirAll(filepath.Dir(target), 0o777))
	image, err := pixbuf.LoadJPEG(source)
	must(err)
	if size != nil {
		if len(size) < 2 {
			panic(fmt.Errorf("IndexError: tuple index out of range"))
		}
		image = image.Scale(size[0], size[1])
	}
	must(image.SaveBMP(target))
	bliss := filepath.Join(prefix, "drive_c/windows/Web/Wallpaper/Bliss.jpg")
	must(os.MkdirAll(filepath.Dir(bliss), 0o777))
	must(pyshutil.CopyFile(source, bliss))
	// XP's "Windows XP" theme (Luna.theme) names %WinDir%web\wallpaper\Bliss.bmp.
	bmp := strings.TrimSuffix(bliss, ".jpg") + ".bmp"
	if !pyshutil.IsFile(bmp) {
		image, err := pixbuf.LoadJPEG(source)
		must(err)
		must(image.SaveBMP(bmp))
	}
}

func create(assets, prefix, wine string) error {
	assets, err := pypath.ResolveStrict(assets)
	if err != nil {
		return err
	}
	prefix, err = pypath.Resolve(prefix)
	must(err)
	if pyshutil.Exists(prefix) {
		return exit.Fail("Refusing existing prefix: %s (./xp.sh reset to start over)", prefix)
	}
	if !pyshutil.IsFile(filepath.Join(assets, "windows/explorer.exe")) {
		return exit.Fail("Incomplete XP assets: run the extraction first")
	}
	for _, helper := range []string{"theme-settings.exe", "startmenu.exe", "xptray.exe", "linux-launch.exe", "linux-links.exe"} {
		if !pyshutil.IsFile(filepath.Join(bin(), helper)) {
			return exit.Fail("Missing %s: run helpers/build.sh first", helper)
		}
	}
	lang := language(assets)
	win4wine := patched(wine)
	locale, ok := xpmedia.Locales[lang]
	if !ok {
		panic(fmt.Errorf("KeyError: %q", lang))
	}
	wineserver := filepath.Join(filepath.Dir(xputil.Which(wine)), "wineserver")
	env := winerun.Env(nil, "WINEPREFIX="+prefix, "WINEARCH=win64", "LANG="+locale, "LC_ALL="+locale,
		"WINEDLLOVERRIDES=mscoree,mshtml=;winemenubuilder.exe=d", "WINEDEBUG=-all")
	wineRun := func(extra []string, args ...string) {
		xputil.Run(winerun.Env(env, extra...), true, 0, append([]string{wine}, args...)...)
	}

	fmt.Println("* Initialising the Wine prefix (a minute or two)...")
	must(shellprefix.UpdateWine(prefix, wine, func(args ...string) error {
		wineRun(nil, args...)
		return nil
	}))
	xputil.Run(env, true, 0, wineserver, "-w")
	windows := filepath.Join(prefix, "drive_c/windows")
	system := filepath.Join(windows, "syswow64")
	if !pyshutil.IsDir(system) {
		return exit.Fail("Expected a 64-bit (WoW64) prefix")
	}

	fmt.Println("* Copying the XP shell files...")
	xp := filepath.Join(prefix, "drive_c/xp")
	must(os.MkdirAll(filepath.Join(xp, "native"), 0o777))
	must(pyshutil.CopyTree(bin(), filepath.Join(xp, "bin"), false))
	must(pyshutil.CopyFile(filepath.Join(assets, "windows/explorer.exe"), filepath.Join(xp, "xp-explorer.exe")))
	if pyshutil.IsDir(filepath.Join(assets, "tray")) {
		must(pyshutil.CopyTree(filepath.Join(assets, "tray"), filepath.Join(xp, "tray"), false))
	}
	dlls := append(append(pyshutil.Glob(filepath.Join(assets, "system32"), "*.dll"),
		pyshutil.Glob(filepath.Join(assets, "cpl"), "*")...), pyshutil.Glob(filepath.Join(assets, "shell"), "*")...)
	for _, dll := range dlls {
		must(pyshutil.CopyFile(dll, filepath.Join(xp, "native", filepath.Base(dll))))
	}
	for _, font := range pyshutil.Glob(filepath.Join(assets, "fonts"), "*") {
		must(pyshutil.CopyFile(font, filepath.Join(windows, "Fonts", filepath.Base(font))))
	}
	if pyshutil.Exists(filepath.Join(assets, "themes")) {
		// Into Wine's own folder (windows/resources/themes, lower case): on Linux
		// a second "Resources/Themes" folder would hide one of the two from
		// XP's Display Properties, which list the folder.
		themes := filepath.Join(windows, "resources/themes")
		if !pyshutil.IsDir(themes) && pyshutil.IsDir(filepath.Join(windows, "Resources/Themes")) {
			themes = filepath.Join(windows, "Resources/Themes")
		}
		must(pyshutil.CopyTree(filepath.Join(assets, "themes"), themes, true))
	}
	// XP's common controls 6 (SP3's 6.0.2600.5512): XP's taskbar and toolbars need it.
	// With win4wine's Wine (patch 0154) XP Explorer takes it from beside itself and
	// the assembly goes in winsxs as win4wine does; with a stock Wine, XP's v6
	// replaces comctl32 in syswow64 for XP Explorer (stage() drops Wine's x86 v6).
	for _, manifest := range pyshutil.Rglob(filepath.Join(assets, "sxs"), "controls.man") {
		root, err := etree.Parse(manifest)
		must(err)
		identity := root.Find("{urn:schemas-microsoft-com:asm.v1}assemblyIdentity")
		dll := filepath.Join(filepath.Dir(manifest), "comctl32.dll")
		if identity == nil || !pyshutil.IsFile(dll) {
			continue
		}
		arch, _ := identity.Get("processorArchitecture")
		version, _ := identity.Get("version")
		name, _ := identity.Get("name")
		if arch != "x86" || version != "6.0.2600.5512" || name != "Microsoft.Windows.Common-Controls" {
			continue
		}
		must(pyshutil.CopyFile(dll, filepath.Join(xp, "comctl32.dll")))
		if win4wine {
			name := "x86_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.5512_none_deadbeef"
			must(os.MkdirAll(filepath.Join(windows, "winsxs", name), 0o777))
			must(pyshutil.CopyFile(dll, filepath.Join(windows, "winsxs", name, "comctl32.dll")))
			if err := os.Mkdir(filepath.Join(windows, "winsxs/manifests"), 0o777); err != nil && !pyshutil.IsDir(filepath.Join(windows, "winsxs/manifests")) {
				panic(err)
			}
			must(pyshutil.CopyFile(manifest, filepath.Join(windows, "winsxs/manifests", name+".manifest")))
		} else {
			must(pyshutil.CopyFile(dll, filepath.Join(xp, "native/comctl32.dll")))
		}
	}
	if win4wine {
		must(xputil.WriteText(filepath.Join(prefix, ".patched-wine"), "1\n"))
		lib := wineLib(wine)
		must(pyshutil.CopyFile(filepath.Join(lib, "x86_64-windows/win4wine-controls.dll"), filepath.Join(windows, "system32/win4wine-controls.dll")))
		must(pyshutil.CopyFile(filepath.Join(lib, "i386-windows/win4wine-controls.dll"), filepath.Join(system, "win4wine-controls.dll")))
	}
	home := filepath.Join(prefix, "dosdevices/h:")
	if !pyshutil.Exists(home) {
		userHome, err := os.UserHomeDir()
		must(err)
		must(os.Symlink(userHome, home))
	}
	pictures := filepath.Join(prefix, "drive_c/ProgramData/Microsoft/User Account Pictures")
	picture := filepath.Join(assets, "pictures/chess.bmp")
	if pyshutil.IsFile(picture) {
		must(os.MkdirAll(pictures, 0o777))
		must(pyshutil.CopyFile(picture, filepath.Join(pictures, User()+".bmp")))
	}
	wallpaper(assets, prefix, nil)

	fmt.Println("* Writing the registry profile...")
	texts := []string{registry().Text(), XPRegistrations(assets)}
	temp, err := os.MkdirTemp("", "tmp")
	must(err)
	reg := filepath.Join(temp, "xp.reg")
	windowsReg := winerun.WindowsPath(reg)
	func() {
		defer os.RemoveAll(temp)
		// The 32-bit regedit writes the view that the 32-bit XP shell reads.
		for _, text := range texts {
			must(writeUTF16(reg, text))
			wineRun(nil, `C:\windows\syswow64\regedit.exe`, "/S", windowsReg)
		}
		if lang != "ja" {
			fonts := NewReg()
			fonts.Add(`HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes`, "MS Shell Dlg", "Microsoft Sans Serif")
			must(writeUTF16(reg, fonts.Text()))
			wineRun(nil, "regedit", "/S", windowsReg)
		}
	}()
	xputil.Run(env, true, 0, wineserver, "-w")

	fmt.Println("* Applying the Luna theme and the XP Start menu...")
	wineRun([]string{"WINEDLLOVERRIDES=uxtheme=b;mscoree,mshtml=", "WIN4WINE_EXTERNAL_SHELL=1"},
		`C:\xp\bin\theme-settings.exe`, "luna")
	// The running wineserver keeps Wine's shell32 mapped; restart it so XP's is used.
	xputil.Run(env, false, 0, wineserver, "-k")
	// Then with the wineserver stopped (KnownDlls), XP's files go in place.
	xputil.Run(env, false, 0, wineserver, "-k")
	xputil.Run(env, false, 0, wineserver, "-w")
	Stage(prefix)
	wineRun(nil, `C:\xp\bin\startmenu.exe`, "panel")
	wineRun(nil, `C:\xp\bin\startmenu.exe`, "webview")
	config := pyjson.NewObject("assets", assets, "wine", wine, "language", lang)
	must(xputil.WriteText(filepath.Join(prefix, "xp-shell.json"), pyjson.DumpsIndent(config, 2)+"\n"))

	fmt.Println("* XP's sounds, Explorer settings and image previews...")
	XPDefaults(assets, prefix, wine, true)

	fmt.Println("* Installing Internet Explorer 6...")
	InstallIE(assets, prefix, wine)

	fmt.Println("* Adding the Linux applications to All Programs...")
	linuxApps(prefix, wine, env)
	if status := exit.Run("w4w pins", func() int { return pins.Run([]string{prefix, "--wine", wine}, env) }); status != 0 {
		panic(&winerun.CalledProcessError{Cmd: []string{"w4w", "pins", prefix, "--wine", wine}, Status: status})
	}
	xputil.Run(env, false, 0, wineserver, "-w")
	fmt.Printf("Prefix ready: %s\n", prefix)
	return nil
}

// linuxApps adds the Linux applications to the Start menu with the
// session's helper (.local/bridge/linux-apps), as scripts/setup.sh does.
func linuxApps(prefix, wine string, env []string) {
	xputil.Run(env, true, 0, filepath.Join(winerun.Root(), ".local/bridge/linux-apps"), prefix, "--wine", wine)
}

func writeUTF16(path, text string) error {
	return textenc.WriteUTF16(path, text)
}

func loadConfig(prefix string) *pyjson.Object {
	o, err := pyjson.LoadObject(filepath.Join(prefix, "xp-shell.json"))
	must(err)
	return o
}

func configString(o *pyjson.Object, key string) string {
	v, ok := o.Get(key)
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(key)))
	}
	s, ok := v.(string)
	if !ok {
		panic(fmt.Errorf("TypeError: %s is not a string", key))
	}
	return s
}

func arg(args []string, i int) string {
	if i >= len(args) {
		panic(fmt.Errorf("IndexError: list index out of range"))
	}
	return args[i]
}

// Main runs `w4w xp-prefix ARGS...` and returns the exit status.
func Main(args []string) int {
	defer samefile.Save()
	first := ""
	if len(args) > 0 {
		first = args[0]
	}
	switch first {
	case "--defaults-version":
		fmt.Println(DefaultsVersion)
		return 0
	case "--defaults":
		// --defaults PREFIX [--wine WINE]: XP's shell defaults on an existing prefix
		prefix, err := pypath.ResolveStrict(arg(args, 1))
		must(err)
		info := loadConfig(prefix)
		wine := ""
		if len(args) > 2 && args[2] == "--wine" {
			wine = arg(args, 3)
		} else {
			wine = configString(info, "wine")
		}
		XPDefaults(configString(info, "assets"), prefix, wine, true)
		return 0
	case "--wine-build":
		fmt.Println(WineBuild(arg(args, 1)))
		return 0
	case "--ie":
		// --ie PREFIX [--wine WINE]: add Internet Explorer 6 to an existing prefix
		prefix, err := pypath.ResolveStrict(arg(args, 1))
		must(err)
		info := loadConfig(prefix)
		wine := ""
		if len(args) > 2 && args[2] == "--wine" {
			wine = arg(args, 3)
		} else {
			wine = configString(info, "wine")
		}
		InstallIE(configString(info, "assets"), prefix, wine)
		return 0
	case "--stage":
		// --stage PREFIX [WxH]: before each start of the desktop
		prefix, err := pypath.ResolveStrict(arg(args, 1))
		must(err)
		Stage(prefix)
		if len(args) > 2 {
			info := loadConfig(prefix)
			var size []int
			for _, v := range strings.Split(args[2], "x") {
				size = append(size, int(pyint.Must(v, 10)))
			}
			wallpaper(configString(info, "assets"), prefix, size)
		}
		return 0
	}
	parser := argparse.New("w4w xp-prefix", description)
	parser.Positional("assets", argparse.Arg{})
	parser.Positional("prefix", argparse.Arg{})
	wineDefault := "wine"
	if w, ok := os.LookupEnv("WINE"); ok {
		wineDefault = w
	}
	parser.Option(argparse.Arg{Default: wineDefault}, "--wine")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	return exit.Report("w4w xp-prefix", create(ns.String("assets"), ns.String("prefix"), ns.String("wine")))
}
