// Package registry is the XP shell's
// registry profile (minimal native shell COM registrations absent from
// Wine's generated prefix), written through `wine reg` calls.
//
// Install and InstallClassicFonts take the caller's RUN (`wine ARGS...`,
// through ShellView; an error ends the install as check=True did) and
// EXISTS (whether `wine reg query KEY /v NAME` succeeds).
package registry

import (
	"encoding/binary"
	"encoding/hex"

	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// Version is the profile's version: a prefix that has another is updated.
const Version = 32

// FontProfile is the key of our opt-in Japanese XP Luna font profile.
const FontProfile = `HKCU\Software\Win4Wine\ThemeProfiles\JapaneseXPLuna`

// ClassicFontProfile holds the classic fonts of a new prefix
// (prefix/theme-settings.c classic-initialize).
const ClassicFontProfile = `HKCU\Software\Win4Wine\ThemeProfiles\XPClassic`

// RecycleBin is the Recycle Bin's namespace class, a shell extension of itself.
const RecycleBin = "{645FF040-5081-101B-9F08-00AA002F954E}"

// UnixRoot is Wine's Unix root folder, a desktop item of Wine's shell namespace.
const UnixRoot = "{9D20AAE8-0625-44B0-9CA7-71889C2254D9}"

// ClassicFont is a face and a LOGFONT height.
type ClassicFont struct {
	Face   string
	Height int32
}

// ClassicFonts are the classic theme's fonts per language of the XP media,
// read with public SPI calls on the reference machines: Japanese XP uses MS
// UI Gothic 9pt, English XP Tahoma 8pt (captions bold in both).
var ClassicFonts = map[string]ClassicFont{"ja": {"MS UI Gothic", -12}, "en": {"Tahoma", -11}, "de": {"Tahoma", -11}}

// RunFunc runs `wine ARGS...`; EXISTS tells whether a registry value exists.
type (
	RunFunc    func(args ...string) error
	ExistsFunc func(key, name string) bool
)

// ShellView addresses the XP shell's registry view in `wine reg ...`
// arguments.
//
// The XP shell is a 32-bit process. In a 64-bit (WoW64) prefix it sees the
// 32-bit view of HKCR\CLSID and HKLM\Software, while `wine reg` runs the
// 64-bit reg.exe; HKCU and the rest of HKCR are shared by both views. In a
// 32-bit prefix there is one view and the option changes nothing. Arguments
// that name a view already keep it.
func ShellView(args []string) []string {
	if len(args) == 0 || args[0] != "reg" {
		return args
	}
	for _, a := range args {
		if a == "/reg:32" || a == "/reg:64" {
			return args
		}
	}
	return append(append([]string(nil), args...), "/reg:32")
}

// logfont is struct.pack('<5l8B64s', ...) of a LOGFONTW without its face's
// last bytes beyond 64.
func logfont(height, weight int32, italic byte, face string) string {
	data := make([]byte, 20+8+64)
	binary.LittleEndian.PutUint32(data[0:], uint32(height))
	binary.LittleEndian.PutUint32(data[16:], uint32(weight))
	data[20] = italic
	data[23] = 1 // lfCharSet
	copy(data[28:], textenc.UTF16LEBytes(face))
	return hex.EncodeToString(data)
}

// Value is a registry value for `reg add`: its name, type and data.
type Value struct {
	Name, Kind, Data string
}

// FontProfileDefaults is our opt-in profile, measured with public APIs on
// the user's Japanese XP, in order. LOGFONTW has a documented 92-byte
// layout; heights are nominal 96 DPI pixels. These settings contain no font
// resources or Microsoft implementation code.
func FontProfileDefaults() []Value {
	values := []Value{
		{"Enabled", "REG_DWORD", "1"},
		{"Version", "REG_DWORD", "1"},
		{"ThemePath", "REG_SZ", `C:\windows\Resources\Themes\Luna\luna.msstyles`},
		{"ColorName", "REG_SZ", "NormalColor"},
		{"SizeName", "REG_SZ", "NormalSize"},
	}
	for _, f := range []struct {
		name           string
		height, weight int32
		italic         byte
	}{
		{"CaptionFont", -13, 700, 0},
		{"SmallCaptionFont", -12, 700, 0},
		{"MenuFont", -12, 400, 0},
		{"StatusFont", -12, 400, 0},
		{"MessageFont", -12, 400, 0},
		{"IconFont", -12, 400, 0},
		{"StartFont", -16, 700, 1},
		{"ClockFont", -12, 400, 0},
		{"TaskFont", -12, 400, 0},
		{"StartUserFont", -19, 700, 0},
		{"StartProgramsFont", -12, 700, 0},
	} {
		values = append(values, Value{f.name, "REG_BINARY", logfont(f.height, f.weight, f.italic, "MS UI Gothic")})
	}
	return values
}

// InstallClassicFonts is the fresh-prefix baseline only; existing-prefix
// migrations never call this. LANGUAGE "" is ja.
func InstallClassicFonts(run RunFunc, exists ExistsFunc, language string) error {
	if language == "" {
		language = "ja"
	}
	font, ok := ClassicFonts[language]
	if !ok {
		panic("unknown language: " + language)
	}
	for _, f := range []struct {
		name   string
		weight int32
	}{{"CaptionFont", 700}, {"SmallCaptionFont", 700}, {"MenuFont", 400}, {"StatusFont", 400},
		{"MessageFont", 400}, {"IconFont", 400}} {
		if !exists(ClassicFontProfile, f.name) {
			if err := run("reg", "add", ClassicFontProfile, "/v", f.name,
				"/t", "REG_BINARY", "/d", logfont(font.Height, f.weight, 0, font.Face), "/f"); err != nil {
				return err
			}
		}
	}
	return nil
}

// BrowseuiClasses are public class identifiers, cross-checked against the
// browseui assembly manifest:
// https://lists.reactos.org/hyperkitty/list/ros-diffs%40reactos.org/thread/ENB6UBPTHQSRZOG7GFIV2V4BJLWBTKYT/
// Execution logs require BandSite (ECD4FC4D) and ShellBrowser (AF604EFE).
var BrowseuiClasses = []string{
	"{DD313E04-FEFF-11D1-8ECD-0000F87A470C}",
	"{0BE35200-8F91-11CE-9DE3-00AA004BB851}",
	"{00BB2765-6A77-11D0-A535-00C04FD7D062}",
	"{01E04581-4EEE-11D0-BFE9-00AA005B4383}",
	"{A08C11D2-A228-11D0-825B-00AA005B4383}",
	"{F61FFEC1-754F-11D0-80CA-00AA005B4383}",
	"{ECD4FC4D-521C-11D0-B792-00A0C90312E1}",
	"{ECD4FC4E-521C-11D0-B792-00A0C90312E1}",
	"{ECD4FC4F-521C-11D0-B792-00A0C90312E1}",
	"{E13EF4E4-D2F2-11D0-9816-00C04FD91972}",
	"{22BF0C20-6DA7-11D0-B373-00A0C9034938}",
	"{AF604EFE-8897-11D1-B944-00A0C90312E1}",
	"{EF8AD2D1-AE36-11D1-B2D2-006097DF8C11}",
	"{5E6AB780-7743-11CF-A12B-00AA004AE837}",
	"{AF4F6510-F982-11D0-8595-00AA004CD6D8}",
}

// XPShell32 starts XP's resource references in shell32.
const XPShell32 = `@%SystemRoot%\system32\SHELL32.dll,`

// NamespaceString is a class with its display name and tip references.
type NamespaceString struct {
	CLSID, Name, Tip string
}

// NamespaceStrings are XP's own resource references for namespace display
// names and tips, read with tests/shell-names.c on the reference XP
// machine. Only the references are stored here; the strings stay in the
// user's local XP DLLs in system32.
var NamespaceStrings = []NamespaceString{
	{"{20D04FE0-3AEA-1069-A2D8-08002B30309D}", XPShell32 + "-9216", XPShell32 + "-22913"},
	{"{208D2C60-3AEA-1069-A2D7-08002B30309D}", XPShell32 + "-9217", XPShell32 + "-22912"},
	{RecycleBin, XPShell32 + "-8964", XPShell32 + "-22915"},
	{"{450D8FBA-AD25-11D0-98A8-0800361B1103}", XPShell32 + "-9227", XPShell32 + "-22914"},
	{"{2227A280-3AEA-1069-A2DE-08002B30309D}", XPShell32 + "-9319", XPShell32 + "-12696"},
	{"{871C5380-42A0-1069-A2EA-08002B30309D}", "@shdoclc.dll,-880", "@shdoclc.dll,-881"},
	// XP's registry leaves Control Panel's name to shell32 itself; its string
	// 4161 is that name, while Wine's reference selects an unrelated string.
	{"{21EC2020-3AEA-1069-A2DD-08002B30309D}", XPShell32 + "-4161", XPShell32 + "-31361"},
}

// Install writes the XP shell's registry profile. LANGUAGE is the XP
// media's (`w4w media`); "" is ja.
//
// English XP needs no font profile and keeps Wine's 75px icon spacing:
// Wine's reading of the English Luna theme and its defaults give the fonts
// and metrics that public calls report on the English reference machine.
func Install(run RunFunc, exists ExistsFunc, language string) (err error) {
	if language == "" {
		language = "ja"
	}
	// The Python version raised on the first failed command; so does this.
	defer func() {
		if r := recover(); r != nil {
			if e, ok := r.(runError); ok {
				err = e.err
				return
			}
			panic(r)
		}
	}()
	r := func(args ...string) {
		if e := run(args...); e != nil {
			panic(runError{e})
		}
	}
	japanese := language == "ja"
	// Seed defaults once. Migrations preserve disabled profiles, custom fonts,
	// and even unrecognized values: the builtin reader validates or falls back.
	if japanese {
		for _, v := range FontProfileDefaults() {
			if !exists(FontProfile, v.Name) {
				r("reg", "add", FontProfile, "/v", v.Name, "/t", v.Kind, "/d", v.Data, "/f")
			}
		}
	}
	advanced := `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`
	// Wine's Unix root folder ("/") is not one of XP's desktop items; XP's
	// Explorer reads these keys for its two Start menu styles. Only an absent
	// value is seeded, so a user's own choice stays.
	for _, style := range []string{"NewStartPanel", "ClassicStartMenu"} {
		hidden := `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons` + `\` + style
		if !exists(hidden, UnixRoot) {
			r("reg", "add", hidden, "/v", UnixRoot, "/t", "REG_DWORD", "/d", "1", "/f")
		}
	}
	// XP's default user draws desktop icon labels with drop shadows; without
	// the value XP fills the label background over the wallpaper.
	if !exists(advanced, "ListviewShadow") {
		r("reg", "add", advanced, "/v", "ListviewShadow", "/t", "REG_DWORD", "/d", "1", "/f")
	}
	// XP's default user profile starts with the taskbar locked: no grippers or
	// top sizing bar, 30px high at 96 DPI. Explorer writes this value when the
	// user changes the lock, so only an absent value is seeded.
	if !exists(advanced, "TaskbarSizeMove") {
		r("reg", "add", advanced, "/v", "TaskbarSizeMove", "/t", "REG_DWORD", "/d", "0", "/f")
	}
	// Japanese XP lays desktop icons out 78px apart (SPI_GETICONMETRICS on the
	// reference machine); Wine's 75px default wraps labels such as My Computer
	// that are 74px wide in MS UI Gothic. Seed once, then keep user changes.
	marker := `HKCU\Software\Win4Wine\Profile`
	if japanese && !exists(marker, "IconSpacing") {
		r("reg", "add", `HKCU\Control Panel\Desktop\WindowMetrics`, "/v", "IconSpacing",
			"/t", "REG_SZ", "/d", "-1170", "/f")
		r("reg", "add", marker, "/v", "IconSpacing", "/t", "REG_DWORD", "/d", "1", "/f")
	}
	// The DPI that the fonts of WindowMetrics are for. XP's themeui.dll scales
	// them at logon when the screen's DPI is another, and leaves them alone
	// without the value: after `w4w display --dpi` the captions and menus kept
	// their size at 96 DPI. themeui.dll writes it itself from then on.
	if metrics := `HKCU\Control Panel\Desktop\WindowMetrics`; !exists(metrics, "AppliedDPI") {
		r("reg", "add", metrics, "/v", "AppliedDPI", "/t", "REG_DWORD", "/d", "96", "/f")
	}
	// XP's default user desktop: Bliss stretched over the screen. `w4w stage`
	// copies the user's extracted Bliss.jpg and converts it to Wallpaper1.bmp
	// as XP does. Seed once and keep any later choice.
	if !exists(marker, "WallpaperBitmap") {
		user := winerun.LoginName()
		desktop := `HKCU\Control Panel\Desktop`
		for _, v := range [][2]string{{"Wallpaper", `C:\users\` + user + `\AppData\Local\Microsoft\Wallpaper1.bmp`},
			{"WallpaperStyle", "2"}, {"TileWallpaper", "0"}} {
			r("reg", "add", desktop, "/v", v[0], "/t", "REG_SZ", "/d", v[1], "/f")
		}
		r("reg", "add", marker, "/v", "WallpaperBitmap", "/t", "REG_DWORD", "/d", "1", "/f")
	}
	// XP's Welcome-screen logon type: the Start panel shows the account
	// picture and offers "Turn Off Computer", as on the reference XP machine.
	if !exists(marker, "LogonType") {
		r("reg", "add", `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon`,
			"/v", "LogonType", "/t", "REG_DWORD", "/d", "1", "/f")
		r("reg", "add", marker, "/v", "LogonType", "/t", "REG_DWORD", "/d", "1", "/f")
	}
	// XP's default visual effects, UserPreferencesMask read on the reference
	// machine: drop shadows under menus and tooltips, hot tracking and the
	// fades. Seed once and keep the user's later choice.
	if !exists(marker, "UserPreferences") {
		r("reg", "add", `HKCU\Control Panel\Desktop`, "/v", "UserPreferencesMask",
			"/t", "REG_BINARY", "/d", "be3e0780", "/f")
		r("reg", "add", marker, "/v", "UserPreferences", "/t", "REG_DWORD", "/d", "1", "/f")
	}
	// Japanese XP's console font. XP leaves HKCU\Console's values empty and
	// draws 8x18 cells (GetConsoleFontSize on the reference machine) with the
	// glyphs of MS Gothic at 16 pixels (pixel-equal; the half-width ones come
	// from its raster font vga932.fon). Wine's conhost would pick the first
	// fixed-pitch font, which has no Japanese glyphs; with these values and
	// Wine patch conhost-external-double-width-cells it lays the 16-pixel font out in 8x18 cells as XP does.
	// The English family name keeps reg.exe's command line ASCII. Seed once.
	// English XP's console draws 8x12 cells with its raster Terminal font
	// (vgaoem.fon, extracted for English media), as on the English reference
	// machine; Wine's conhost would take a TrueType fixed-pitch font instead.
	if !exists(marker, "ConsoleFont") {
		console := `HKCU\Console`
		font := [3]string{"Terminal", "0x000c0008", "0x30"}
		if japanese {
			font = [3]string{"MS Gothic", "0x00120008", "0x36"}
		}
		for _, v := range [][3]string{{"FaceName", "REG_SZ", font[0]}, {"FontSize", "REG_DWORD", font[1]},
			{"FontFamily", "REG_DWORD", font[2]}, {"FontWeight", "REG_DWORD", "400"}} {
			r("reg", "add", console, "/v", v[0], "/t", v[1], "/d", v[2], "/f")
		}
		r("reg", "add", marker, "/v", "ConsoleFont", "/t", "REG_DWORD", "/d", "1", "/f")
	}
	if !japanese {
		// English XP maps MS Shell Dlg to Microsoft Sans Serif (its micross.ttf,
		// extracted for English media); Wine's default for code page 1252 is
		// Tahoma. Wine reads the 64-bit view and rewrites the value only when
		// the prefix's code page changes, so it is set at every update.
		r("reg", "add", `HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes`,
			"/v", "MS Shell Dlg", "/t", "REG_SZ", "/d", "Microsoft Sans Serif", "/f", "/reg:64")
	}
	for _, ns := range NamespaceStrings {
		key := `HKCR\CLSID\` + ns.CLSID
		if ns.Name != "" {
			r("reg", "add", key, "/v", "LocalizedString", "/t", "REG_EXPAND_SZ", "/d", ns.Name, "/f")
		} else if exists(key, "LocalizedString") {
			r("reg", "delete", key, "/v", "LocalizedString", "/f")
		}
		r("reg", "add", key, "/v", "InfoTip", "/t", "REG_EXPAND_SZ", "/d", ns.Tip, "/f")
	}
	// Native My Computer defaults to explorer.exe's first icon. Our XP Explorer
	// has a separate name so Wine's explorer.exe can remain the desktop manager.
	r("reg", "add", `HKCR\CLSID\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\DefaultIcon`,
		"/ve", "/t", "REG_SZ", "/d", `C:\xp\xp-explorer.exe,0`, "/f")
	// The icon of Printers and Faxes, as XP's setup registers it (hivecls.inf).
	// Wine registers the folder without one.
	r("reg", "add", `HKCR\CLSID\{2227A280-3AEA-1069-A2DE-08002B30309D}\DefaultIcon`,
		"/ve", "/t", "REG_EXPAND_SZ", "/d", `%SystemRoot%\system32\shell32.dll,-138`, "/f")
	// Wine's Unix root folder ("/") is registered as an item of the desktop, which
	// XP does not have: empty to XP's shell, it showed in the Folders tree, in a
	// folder window of the desktop and in file dialogs (HideDesktopIcons above
	// hides it from the desktop only). Wine's updates register it again, and this
	// profile follows each one.
	unixRoot := `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\Desktop\Namespace` + `\` + UnixRoot
	for _, view := range []string{"/reg:32", "/reg:64"} {
		r("reg", "add", unixRoot, "/f", view) // deleting a missing key fails
		r("reg", "delete", unixRoot, "/f", view)
	}
	// XP's Recycle Bin handles its own context menu and property sheet: without
	// these keys its menu has no "Empty Recycle Bin", the folder window's task of
	// that name does nothing and Properties lacks the bin's settings.
	for _, kind := range []string{"ContextMenuHandlers", "PropertySheetHandlers"} {
		r("reg", "add", `HKCR\CLSID\`+RecycleBin+`\shellex\`+kind+`\`+RecycleBin, "/f")
	}
	// The icons XP's shell switches the Recycle Bin between, by writing one into
	// the user's DefaultIcon. Wine registers only the full one.
	for _, v := range [][2]string{{"empty", "-32"}, {"full", "-33"}} {
		r("reg", "add", `HKCR\CLSID\`+RecycleBin+`\DefaultIcon`, "/v", v[0], "/t", "REG_EXPAND_SZ",
			"/d", `%SystemRoot%\system32\shell32.dll,`+v[1], "/f")
	}
	// Publicly documented Pin to Start Menu handler; users choose their own pins.
	for _, fileType := range []string{"exefile", "lnkfile"} {
		r("reg", "add", `HKCR\`+fileType+`\shellex\ContextMenuHandlers\StartMenuPin`,
			"/ve", "/t", "REG_SZ", "/d", "{A2A9545D-A0C2-42B4-9708-A0B2BADD77C8}", "/f")
	}
	// This alias contains only our source-built Wine controls, never XP code.
	r("reg", "add", `HKCU\Software\Wine\DllOverrides`, "/v", "win4wine-controls",
		"/d", "builtin", "/f")
	var servers [][2]string
	for _, c := range BrowseuiClasses {
		servers = append(servers, [2]string{c, "browseui.dll"})
	}
	servers = append(servers, [2]string{"{A5E46E3A-8849-11D1-9D8C-00C04FC99D61}", "shdocvw.dll"})
	// Providers verified with DllGetClassObject on the user's local XP SP3 DLLs.
	servers = append(servers,
		[2]string{"{26FDC864-BE88-46E7-9235-032D8EA5162E}", "shell32.dll"},
		[2]string{"{7EB5FBE4-2100-49E6-8593-17E130122F91}", "shell32.dll"},
		[2]string{"{5B4DAE26-B807-11D0-9815-00C04FD91972}", "shell32.dll"},
		[2]string{"{4622AD11-FF23-11D0-8D34-00A0C90F2719}", "shell32.dll"},
		[2]string{"{A2A9545D-A0C2-42B4-9708-A0B2BADD77C8}", "shell32.dll"},
		[2]string{"{603D3800-BD81-11D0-A3A5-00C04FD706EC}", "browseui.dll"},
		[2]string{"{603D3801-BD81-11D0-A3A5-00C04FD706EC}", "browseui.dll"},
		[2]string{"{42AEDC87-2188-41FD-B9A3-0C966FEABEC1}", "shdocvw.dll"},
		// Explorer Band: the tree shown by the folder window's Folders button.
		[2]string{"{EFA24E64-B078-11D0-89E4-00C04FC9E26E}", "shdocvw.dll"},
		[2]string{"{7849596A-48EA-486E-8937-A2A3009F31A9}", "shell32.dll"},
		[2]string{"{D912F8CF-0396-4915-884E-FB425D32943B}", "shell32.dll"},
		[2]string{"{3F6953F0-5359-47FC-BD99-9F2CB95A62FD}", "shell32.dll"},
		// Folder Options' General and View pages; XP's registry names shell32.
		[2]string{"{6D5313C0-8C62-11D1-B2CD-006097DF8C11}", "shell32.dll"},
		// The taskbar's folder toolbars (Quick Launch, Desktop, New Toolbar):
		// ISFBand and QuickLinks, and the icons of Show Desktop's .scf file
		// (CmdFileIcon). XP's shell32 registers them (its [RegShellObjects]);
		// browseui's entries are for the Windows versions before XP.
		[2]string{"{D82BE2B0-5764-11D0-A96E-00C04FD705A2}", "shell32.dll"},
		[2]string{"{0E5CBF21-D15F-11D0-8301-00AA005B4383}", "shell32.dll"},
		[2]string{"{57651662-CE3E-11D0-8D77-00C04FC99D61}", "shell32.dll"},
	)
	for _, s := range servers {
		key := `HKCR\CLSID\` + s[0] + `\InprocServer32`
		r("reg", "add", key, "/ve", "/t", "REG_SZ", "/d", s[1], "/f")
		r("reg", "add", key, "/v", "ThreadingModel", "/t", "REG_SZ", "/d", "Apartment", "/f")
	}
	r("reg", "add", `HKCR\CLSID\{0E5CBF21-D15F-11D0-8301-00AA005B4383}`, "/v", "MenuTextPUI",
		"/t", "REG_SZ", "/d", "@browselc.dll,-13138", "/f")
	// Shell command files, as XP's shell32 registers them: Quick Launch's Show
	// Desktop. XP Explorer's DDE server runs their command; without a running
	// shell the file opens XP Explorer.
	command := `HKCR\SHCmdFile`
	r("reg", "add", `HKCR\.scf`, "/ve", "/t", "REG_SZ", "/d", "SHCmdFile", "/f")
	r("reg", "add", command, "/ve", "/t", "REG_SZ", "/d", "Windows Explorer Command", "/f")
	r("reg", "add", command, "/v", "NeverShowExt", "/t", "REG_SZ", "/d", "", "/f")
	r("reg", "add", command, "/v", "InfoTip", "/t", "REG_SZ", "/d", "prop:DocComments", "/f")
	for _, name := range []string{"CLSID", `shellex\IconHandler`} {
		r("reg", "add", command+`\`+name, "/ve", "/t", "REG_SZ",
			"/d", "{57651662-CE3E-11D0-8D77-00C04FC99D61}", "/f")
	}
	r("reg", "add", command+`\shell\open\command`, "/ve", "/t", "REG_SZ", "/d", `C:\xp\xp-explorer.exe`, "/f")
	r("reg", "add", command+`\shell\open\ddeexec`, "/ve", "/t", "REG_SZ", "/d", `[ShellFile("%1","%1",%S)]`, "/f")
	r("reg", "add", command+`\shell\open\ddeexec`, "/v", "NoActivateHandler", "/t", "REG_SZ", "/d", "", "/f")
	r("reg", "add", command+`\shell\open\ddeexec\Application`, "/ve", "/t", "REG_SZ", "/d", "Folders", "/f")
	r("reg", "add", command+`\shell\open\ddeexec\Topic`, "/ve", "/t", "REG_SZ", "/d", "AppProperties", "/f")
	// XP registers the New menu handler with flags=0. Without the value XP
	// shell32 puts the handler's New item at the start of the folder's
	// background menu instead of in the handler group, and its cleanup then
	// drops the separator after Paste Shortcut (tests/desktop-menu.c).
	r("reg", "add", `HKCR\CLSID\{D969A300-E7FF-11d0-A93B-00A0C90F2719}`, "/v", "flags",
		"/t", "REG_DWORD", "/d", "0", "/f")

	for _, dll := range []string{"browselc", "shdoclc"} {
		r("reg", "add", `HKCU\Software\Wine\DllOverrides`, "/v", dll, "/d", "builtin", "/f")
		r("reg", "add", `HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`,
			"/v", dll, "/d", "native", "/f")
	}
	// XP's own shut down dialog. Only XP Explorer loads it; Wine has no
	// builtin module of that name. Its log off entry names the user that
	// Winlogon records at logon.
	r("reg", "add", `HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`,
		"/v", "msgina", "/d", "native", "/f")
	r("reg", "add", `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer`,
		"/v", "Logon User Name", "/t", "REG_SZ", "/d", winerun.LoginName(), "/f")

	// XP's Folder class also has the explore verb that the Win+E hotkey and
	// the folder menu's Explore use; Wine registers only open. Like Wine's open
	// verb, it is served by the running shell's DDE server. XP's ShellExecute
	// also needs each verb's command, so Run could not open a folder; XP's
	// command starts Explorer, which is XP Explorer here, when no shell answers.
	r("reg", "add", `HKCR\Folder\shell\open\command`, "/ve", "/t", "REG_SZ",
		"/d", `C:\xp\xp-explorer.exe /idlist,%I,%L`, "/f")
	r("reg", "add", `HKCR\Folder\shell\explore\command`, "/ve", "/t", "REG_SZ",
		"/d", `C:\xp\xp-explorer.exe /e,/idlist,%I,%L`, "/f")
	explore := `HKCR\Folder\shell\explore`
	r("reg", "add", explore, "/v", "BrowserFlags", "/t", "REG_DWORD", "/d", "34", "/f")
	r("reg", "add", explore, "/v", "ExplorerFlags", "/t", "REG_DWORD", "/d", "33", "/f")
	r("reg", "add", explore+`\ddeexec`, "/ve", "/t", "REG_SZ", "/d", `[ExploreFolder("%l", %I, %S)]`, "/f")
	r("reg", "add", explore+`\ddeexec`, "/v", "NoActivateHandler", "/t", "REG_SZ", "/d", "", "/f")
	r("reg", "add", explore+`\ddeexec\application`, "/ve", "/t", "REG_SZ", "/d", "Folders", "/f")
	r("reg", "add", explore+`\ddeexec\topic`, "/ve", "/t", "REG_SZ", "/d", "AppProperties", "/f")

	// Folders (the Directory class) take their open verb from Folder's, but a
	// program's verbs under Directory\shell (Winamp's "Add to Winamp's Bookmark
	// list") make Wine pick the first verb by name when no default is set.
	// Directory\shell's default is open, with Folder's open command and DDE.
	r("reg", "add", `HKCR\Directory\shell`, "/ve", "/t", "REG_SZ", "/d", "open", "/f")
	opening := `HKCR\Directory\shell\open`
	r("reg", "add", opening+`\command`, "/ve", "/t", "REG_SZ",
		"/d", `C:\xp\xp-explorer.exe /idlist,%I,%L`, "/f")
	r("reg", "add", opening+`\ddeexec`, "/ve", "/t", "REG_SZ", "/d", `[ViewFolder("%l", %I, %S)]`, "/f")
	r("reg", "add", opening+`\ddeexec`, "/v", "NoActivateHandler", "/t", "REG_SZ", "/d", "", "/f")
	r("reg", "add", opening+`\ddeexec\application`, "/ve", "/t", "REG_SZ", "/d", "Folders", "/f")
	r("reg", "add", opening+`\ddeexec\topic`, "/ve", "/t", "REG_SZ", "/d", "AppProperties", "/f")

	// Wine's builtin ShellExecute handles executable extensions directly;
	// native XP ShellExecute requires their explicit association.
	for _, extension := range []string{".exe", ".com"} {
		r("reg", "add", `HKCR\`+extension, "/ve", "/t", "REG_SZ", "/d", "exefile", "/f")
	}
	return nil
}

type runError struct{ err error }
