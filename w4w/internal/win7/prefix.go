package win7

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"time"
	"unicode/utf8"

	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

const (
	marker = "win7-shell.json"
	// shellPath: the session's shell, Windows 7's explorer.exe.
	shellPath = `C:\w7\w7-explorer.exe`
	// VERSION: bump when the registry settings below change; stage then applies them again.
	VERSION = 30
	// Wine's own Common Controls 6 (which an earlier version of this prefix replaced).
	sxs        = "amd64_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.2982_none_deadbeef"
	tempPrefix = ".w7-stage-"
)

var locales = map[string]string{"ja": "ja_JP.UTF-8", "en": "en_US.UTF-8"}

// Windows 7's names of shell items whose registration wine.inf writes with Wine's own string.
var names = [][2]string{
	{"{20D04FE0-3AEA-1069-A2D8-08002B30309D}", `@%SystemRoot%\system32\shell32.dll,-9216`},
	{"{21EC2020-3AEA-1069-A2DD-08002B30309D}", `@%SystemRoot%\system32\shell32.dll,-4161`},
	{"{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}", `@%SystemRoot%\system32\shell32.dll,-9217`},
	{"{2559a1f1-21d7-11d4-bdaf-00c04f60b9f0}", `@C:\w7\w7-explorer.exe,-7021`},
}

// Windows 7's shell DLLs native in every program but Wine's own.
var native = []string{"explorerframe", "shell32", "shlwapi", "propsys", "shdocvw", "dui70", "duser", "profapi",
	"thumbcache", "linkinfo", "winbrand"}

// Those of native that Wine has no DLL of.
var noBuiltin = []string{"dui70", "duser", "thumbcache", "linkinfo"}

// Native in the shell only.
var shellOnly = []string{"sndvolsso", "shacct", "authui", "printui", "compstui"}

// Wine's programs that keep Wine's shell DLLs.
var winePrograms = []string{"explorer.exe", "winemenubuilder.exe", "winebrowser.exe", "wineboot.exe", "services.exe",
	"plugplay.exe", "winedevice.exe", "rpcss.exe", "svchost.exe", "conhost.exe", "start.exe",
	"control.exe", "rundll32.exe", "winecfg.exe", "uninstaller.exe", "winefile.exe"}

// Read only for their resources: placed in system32, no override.
var resources = []string{"imageres", "sud", "DeviceCenter"}

// Windows 7's interface proxies, under another name.
const (
	proxySource = "actxprxy"
	proxyName   = "w7actxprxy"
	proxyClsid  = "{C90250F3-4D7D-4991-9B69-A5C5BC1C2AE6}"
)

// Japanese Windows 7's font links and dialog fonts.
var fontLinks = [][2]string{
	{"Segoe UI", `TAHOMA.TTF\0MEIRYO.TTC,Meiryo,128,85\0MEIRYO.TTC,Meiryo\0MSGOTHIC.TTC,MS UI Gothic`},
	{"Tahoma", "MSGOTHIC.TTC,MS UI Gothic"},
	{"Microsoft Sans Serif", "MSGOTHIC.TTC,MS UI Gothic"},
	{"Lucida Sans Unicode", "MSGOTHIC.TTC,MS UI Gothic"},
	{"Meiryo", `SEGOEUI.TTF,133,83\0SEGOEUI.TTF\0MSGOTHIC.TTC,MS UI Gothic`},
	{"Meiryo UI", `SEGOEUI.TTF,133,83\0SEGOEUI.TTF\0MSGOTHIC.TTC,MS UI Gothic`},
	{"Meiryo Bold", `SEGOEUIB.TTF,133,83\0SEGOEUIB.TTF\0MSGOTHIC.TTC,MS UI Gothic`},
	{"Meiryo UI Bold", `SEGOEUIB.TTF,133,83\0SEGOEUIB.TTF\0MSGOTHIC.TTC,MS UI Gothic`},
	{"MS UI Gothic", `MICROSS.TTF,128,142\0MICROSS.TTF`},
}
var fontSubstitutes = [][2]string{{"MS Shell Dlg", "MS UI Gothic"}, {"MS Shell Dlg 2", "Tahoma"}}

// Prefixes of extracted files without MS UI Gothic and Tahoma: Meiryo UI stands in.
var oldFontLinks = []string{"Segoe UI", "Tahoma", "MS Shell Dlg", "MS Shell Dlg 2", "Microsoft Sans Serif", "MS UI Gothic"}
var oldFontSubstitutes = []string{"MS Shell Dlg", "MS Shell Dlg 2", "MS UI Gothic"}
var x11Driver = [][2]string{{"Managed", "Y"}, {"Decorated", "N"}}
var hiddenDesktopItems = []string{"{450D8FBA-AD25-11D0-98A8-0800361B1103}", "{9D20AAE8-0625-44B0-9CA7-71889C2254D9}",
	"{871C5380-42A0-1069-A2EA-08002B30309D}"}

func contains(list []string, s string) bool {
	for _, x := range list {
		if x == s {
			return true
		}
	}
	return false
}

type prefix struct {
	shellprefix.Prefix
	theme string
	// The session runs in the prefix (set_theme): its server must stay.
	live bool
}

func newPrefix(path, wine, lang string) *prefix {
	resolved := shellprefix.ResolveWine(wine)
	theme := "basic"
	if data, err := os.ReadFile(filepath.Join(path, marker)); err == nil && utf8.Valid(data) {
		if v, err := pyjson.Loads([]byte(textenc.Universal(string(data)))); err == nil {
			o, ok := v.(*pyjson.Object)
			if !ok {
				panic(fmt.Errorf("AttributeError: the configuration has no 'get'"))
			}
			if t, ok := o.Get("theme"); ok {
				s, _ := t.(string)
				theme = s
			}
		}
	}
	locale, ok := locales[lang]
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(lang)))
	}
	return &prefix{Prefix: shellprefix.Prefix{Path: path, Wine: resolved, Lang: lang, Env: shellprefix.Env(path, locale)},
		theme: theme}
}

func (p *prefix) system() string { return filepath.Join(p.Path, "drive_c/windows/system32") }
func (p *prefix) driveC() string { return filepath.Join(p.Path, "drive_c") }

func (p *prefix) reg(key, name, value string) { p.regKind(key, name, value, "REG_SZ") }
func (p *prefix) regKind(key, name, value, kind string) {
	p.Run("reg", "add", key, "/v", name, "/t", kind, "/d", value, "/f")
}
func (p *prefix) regDword(key, name string, value int64) {
	p.regKind(key, name, fmt.Sprint(value), "REG_DWORD")
}
func (p *prefix) regDefault(key, value, kind string) {
	p.Run("reg", "add", key, "/ve", "/t", kind, "/d", value, "/f")
}

// timed runs wine with ARGS, check=True and TIMEOUT seconds.
func (p *prefix) timed(seconds int, args ...string) {
	p.Call(shellprefix.Call{Timeout: time.Duration(seconds) * time.Second}, args...)
}

func (p *prefix) wait() {
	if p.live {
		return
	}
	p.Wait()
}

func (p *prefix) stop() {
	if p.live {
		return
	}
	p.Kill()
}

func (p *prefix) place(source, target string) { shellprefix.Place(source, target, tempPrefix) }

// copy copies DLL to TARGET, and its MUI file (MUI, if any) to the language's folder beside it.
func (p *prefix) copy(dll, mui, target string) {
	shellprefix.Must(os.MkdirAll(filepath.Dir(target), 0o777))
	shellprefix.CopyFile(dll, target)
	if shellprefix.IsFile(mui) {
		folder := filepath.Join(filepath.Dir(target), filepath.Base(filepath.Dir(mui)))
		if err := os.Mkdir(folder, 0o777); err != nil && !shellprefix.IsDir(folder) {
			panic(err)
		}
		shellprefix.CopyFile(mui, filepath.Join(folder, filepath.Base(target)+".mui"))
	}
}

func (p *prefix) placeFiles() {
	for _, fs := range [][2]string{{"native", p.system()}, {"wow64", filepath.Join(p.Path, "drive_c/windows/syswow64")}} {
		folder, system := fs[0], fs[1]
		nativeDir := filepath.Join(p.Path, "drive_c/w7", folder)
		for _, source := range shellprefix.Glob(nativeDir, "*.dll") {
			if pystr.Lower(filepath.Base(source)) == "comctl32.dll" {
				continue
			}
			p.place(source, filepath.Join(system, filepath.Base(source)))
		}
		for _, source := range shellprefix.Glob(nativeDir, "*/*.mui") {
			p.place(source, filepath.Join(system, filepath.Base(filepath.Dir(source)), filepath.Base(source)))
		}
	}
	// The name that the shell gets for itself (Wine patch kernelbase-xp-shell-module-alias): Windows 7's
	// Start menu lists frequently used programs only in explorer.exe. A
	// folder of its own, so that no program finds it instead of Wine's.
	shell := filepath.Join(p.Path, "drive_c/w7/w7-explorer.exe")
	if shellprefix.IsFile(shell) {
		alias := filepath.Join(p.Path, "drive_c/w7/explorer")
		p.place(shell, filepath.Join(alias, "explorer.exe"))
		for _, mui := range shellprefix.Glob(filepath.Join(p.Path, "drive_c/w7"), "*/w7-explorer.exe.mui") {
			p.place(mui, filepath.Join(alias, filepath.Base(filepath.Dir(mui)), "explorer.exe.mui"))
		}
	}
	// Copies of Wine's rundll32 and control that get Windows 7's DLLs (Wine
	// patches rundll32-shell32-entry-points and shell32-win7-cp-item-commands): its rundll32 entry points, and its
	// Control Panel pages that Wine's shell32 cannot open (a .theme file's).
	for _, program := range []string{"rundll32", "control"} {
		source := filepath.Join(p.WineRoot(), "lib/wine/x86_64-windows", program+".exe")
		if shellprefix.IsFile(source) {
			p.place(source, filepath.Join(p.Path, "drive_c/w7/w7-"+program+".exe"))
		}
	}
	wineControls := filepath.Join(p.WineRoot(), "lib/wine/x86_64-windows/comctl32_v6.dll")
	assembly := filepath.Join(p.Path, "drive_c/windows/winsxs", sxs, "comctl32.dll")
	if shellprefix.IsFile(wineControls) && shellprefix.IsFile(assembly) {
		p.place(wineControls, assembly)
	}
}

// overrides gives Windows 7's shell DLLs to every program but Wine's own.
func (p *prefix) overrides() {
	for _, name := range append(append([]string{}, native...), "comctl32") {
		p.reg(`HKCU\Software\Wine\DllOverrides`, name, "native,builtin")
		p.reg(`HKCU\Software\Wine\AppDefaults\w7-explorer.exe\DllOverrides`, name, "native")
		for _, program := range winePrograms {
			if contains(noBuiltin, name) {
				p.Try("reg", "delete", `HKCU\Software\Wine\AppDefaults\`+program+`\DllOverrides`, "/v", name, "/f")
			} else {
				p.reg(`HKCU\Software\Wine\AppDefaults\`+program+`\DllOverrides`, name, "builtin")
			}
		}
	}
	for _, name := range shellOnly {
		p.Try("reg", "delete", `HKCU\Software\Wine\DllOverrides`, "/v", name, "/f")
		p.reg(`HKCU\Software\Wine\AppDefaults\w7-explorer.exe\DllOverrides`, name, "native")
	}
	p.reg(`HKCU\Software\Wine\AppDefaults\dllhost.exe\DllOverrides`, "comctl32", "builtin")
	for _, vs := range [][2]string{{"/reg:64", "system32"}, {"/reg:32", "syswow64"}} {
		p.Run("reg", "add", `HKCR\CLSID\`+proxyClsid+`\InProcServer32`, "/ve", "/t", "REG_EXPAND_SZ",
			"/d", `%SystemRoot%\`+vs[1]+`\`+proxyName+".dll", "/f", vs[0])
	}
}

// builtin gives PROGRAM Wine's shell DLLs instead of Windows 7's, or (UNDO) Windows 7's again.
func (p *prefix) builtin(program string, undo bool) {
	key := `HKCU\Software\Wine\AppDefaults\` + program + `\DllOverrides`
	for _, name := range append(append([]string{}, native...), "comctl32") {
		if undo {
			p.Try("reg", "delete", key, "/v", name, "/f")
		} else {
			p.reg(key, name, "builtin")
		}
	}
}

// wow64Registry imports the 32-bit view of the components' registrations.
func (p *prefix) wow64Registry(assets string) {
	reg := pypath.Join(assets, "registry-wow64.reg")
	if shellprefix.IsFile(reg) {
		p.timed(600, `C:\windows\syswow64\regedit.exe`, "/s", windowsPath(reg))
		p.wait()
	}
}

var interfacePattern = regexp.MustCompile(`(?mi)^\[HKEY_CLASSES_ROOT\\Interface\\(\{[0-9A-Fa-f-]+\})\\ProxyStubClsid32\\?\]\r?\n` +
	`@="` + regexp.QuoteMeta(proxyClsid) + `"`)

// decodeReg decodes a .reg file: UTF-16 with a byte order mark, else UTF-8 (errors replaced).
func decodeReg(data []byte) string {
	if len(data) >= 2 && (data[0] == 0xff && data[1] == 0xfe || data[0] == 0xfe && data[1] == 0xff) {
		return textenc.UTF16Replace(data)
	}
	return textenc.UTF8Replace(data)
}

// proxies registers Windows 7's interface proxies and class servers again
// where a Wine update registers Wine's.
func (p *prefix) proxies(assets string) {
	dlls := map[string]bool{}
	for _, folder := range []string{"system32", "syswow64", "devices"} {
		for _, path := range shellprefix.Glob(pypath.Join(assets, folder), "*.dll") {
			dlls[pystr.Lower(filepath.Base(path))] = true
		}
	}
	for _, set := range []struct {
		names   []string
		regedit string
	}{{[]string{"registry.reg", "registry-devices.reg"}, "regedit"},
		{[]string{"registry-wow64.reg"}, `C:\windows\syswow64\regedit.exe`}} {
		lines := []string{"Windows Registry Editor Version 5.00", ""}
		for _, name := range set.names {
			source := pypath.Join(assets, name)
			if !shellprefix.IsFile(source) {
				continue
			}
			data, err := os.ReadFile(source)
			shellprefix.Must(err)
			text := decodeReg(data)
			for _, m := range interfacePattern.FindAllStringSubmatch(text, -1) {
				lines = append(lines, `[HKEY_CLASSES_ROOT\Interface\`+m[1]+`\ProxyStubClsid32]`, `@="`+proxyClsid+`"`, "")
			}
			lines = append(lines, classServers(text, dlls, []string{proxyClsid})...)
		}
		if len(lines) == 2 {
			continue
		}
		file, err := os.CreateTemp("", "tmp*.reg")
		shellprefix.Must(err)
		_, err = file.Write(textenc.UTF16Bytes(strings.Join(lines, "\r\n") + "\r\n"))
		shellprefix.Must(err)
		shellprefix.Must(file.Close())
		func() {
			defer os.Remove(file.Name())
			p.timed(600, set.regedit, "/s", windowsPath(file.Name()))
			p.wait()
		}()
	}
}

// registrations writes what a Wine update of the prefix, or Wine's font setup, rewrites.
func (p *prefix) registrations() {
	for _, kv := range x11Driver {
		p.reg(`HKCU\Software\Wine\X11 Driver`, kv[0], kv[1])
	}
	nt := `HKLM\Software\Microsoft\Windows NT\CurrentVersion`
	// Whom the About dialogs name.
	if owner := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"),
		`Software\\Microsoft\\Windows NT\\CurrentVersion`)["RegisteredOwner"]; owner == "" || owner == `""` {
		for _, view := range []string{"/reg:64", "/reg:32"} {
			p.Run("reg", "add", nt, "/v", "RegisteredOwner", "/d", winerun.LoginName(), "/f", view)
		}
	}
	if p.Lang == "ja" && windowsFonts(p.Path) {
		for _, name := range []string{"MS Shell Dlg", "MS Shell Dlg 2"} {
			p.Try("reg", "delete", nt+`\FontLink\SystemLink`, "/v", name, "/f")
		}
		p.Try("reg", "delete", nt+`\FontSubstitutes`, "/v", "MS UI Gothic", "/f")
		for _, kv := range fontLinks {
			p.regKind(nt+`\FontLink\SystemLink`, kv[0], kv[1], "REG_MULTI_SZ")
		}
		for _, kv := range fontSubstitutes {
			p.reg(nt+`\FontSubstitutes`, kv[0], kv[1])
		}
		notepad := `HKCU\Software\Microsoft\Notepad`
		if p.Try("reg", "query", notepad, "/v", "lfFaceName") != 0 {
			p.reg(notepad, "lfFaceName", "\uff2d\uff33 \u30b4\u30b7\u30c3\u30af")
			p.regDword(notepad, "iPointSize", 120)
			p.regDword(notepad, "lfCharSet", 0)
		}
	} else if p.Lang == "ja" {
		for _, name := range oldFontLinks {
			p.regKind(nt+`\FontLink\SystemLink`, name, `MEIRYO.TTC,Meiryo UI\0MEIRYO.TTC,Meiryo`, "REG_MULTI_SZ")
		}
		for _, name := range oldFontSubstitutes {
			p.reg(nt+`\FontSubstitutes`, name, "Meiryo UI")
		}
	} else if windowsFonts(p.Path) {
		p.reg(nt+`\FontSubstitutes`, "MS Shell Dlg", "Microsoft Sans Serif")
		p.reg(nt+`\FontSubstitutes`, "MS Shell Dlg 2", "Tahoma")
	}
	// The pen input of Sticky Notes and the Snipping Tool: Wine 12 has a stub of
	// the same class, which an update of the prefix registers instead.
	ink := `Program Files/Common Files/Microsoft Shared/Ink/rtscom.dll`
	if shellprefix.IsFile(filepath.Join(p.Path, "drive_c", ink)) {
		for _, view := range []string{"/reg:64", "/reg:32"} {
			p.Run("reg", "add", `HKLM\Software\Classes\CLSID\{E26B366D-F998-43CE-836F-CB6D904432B0}\InprocServer32`, "/ve",
				"/t", "REG_EXPAND_SZ", "/d", `%CommonProgramFiles%\Microsoft Shared\Ink\rtscom.dll`, "/f", view)
		}
	}
	for _, kv := range names {
		for _, view := range []string{"/reg:64", "/reg:32"} {
			p.Run("reg", "add", `HKCR\CLSID\`+kv[0], "/v", "LocalizedString", "/t", "REG_EXPAND_SZ",
				"/d", kv[1], "/f", view)
		}
	}
	for _, view := range []string{"/reg:64", "/reg:32"} {
		p.Run("reg", "add", `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer`, "/v", "FileOpenDialog",
			"/t", "REG_SZ", "/d", "{DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7}", "/f", view)
	}
	if shellprefix.IsFile(filepath.Join(p.Path, "drive_c/w7/res/notepad.exe.mui")) {
		for _, view := range []string{"/reg:64", "/reg:32"} {
			p.Run("reg", "add", `HKCR\txtfile`, "/v", "FriendlyTypeName", "/t", "REG_EXPAND_SZ",
				"/d", `@C:\w7\res\notepad.exe.mui,-469`, "/f", view)
			p.Run("reg", "add", `HKCR\.txt\ShellNew`, "/v", "ItemName", "/t", "REG_EXPAND_SZ",
				"/d", `@C:\w7\res\notepad.exe.mui,-470`, "/f", view)
		}
	}
	p.Try("reg", "delete", `HKCR\CLSID\{9BA05972-F6A8-11CF-A442-00A0C90A8F39}\InprocServer32`, "/f", "/reg:64")
	p.reg(nt, "CSDVersion", "Service Pack 1")
	p.regDword(`HKLM\System\CurrentControlSet\Control\Windows`, "CSDVersion", 0x100)
	p.regDword(`HKLM\Software\Wine\LicenseInformation`, "TerminalServices-RemoteConnectionManager-AllowMultipleSessions", 1)
	p.regDword(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer`, "EnableAutoTray", 0)
	icons := `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel`
	for _, clsid := range hiddenDesktopItems {
		p.regDword(icons, clsid, 1)
	}
	// The desktop's Internet item, which parses URLs for Windows 7's shell32
	// (Wine patch dlls-win7-folder-window-modules): Windows 7's registration in both views. Wine's
	// (iexplore.inf) has the attributes as the key's default value and no
	// WantsParseDisplayName, so ShellExecute found no URL.
	internet := `HKCR\CLSID\{871C5380-42A0-1069-A2EA-08002B30309D}\ShellFolder`
	for _, view := range []string{"/reg:64", "/reg:32"} {
		p.Try("reg", "delete", internet, "/ve", "/f", view)
		p.Run("reg", "add", internet, "/v", "Attributes", "/t", "REG_DWORD", "/d", "36", "/f", view)
		for _, name := range []string{"HideAsDeletePerUser", "HideFolderVerbs", "WantsParseDisplayName", "HideOnDesktopPerUser"} {
			p.Run("reg", "add", internet, "/v", name, "/t", "REG_SZ", "/d", "", "/f", view)
		}
	}
	// Windows Search's version, which the Start menu reads before it shows
	// its search box (Windows 7 SP1's; its indexer is not part of the prefix,
	// Explorer searches the folders themselves).
	p.reg(`HKLM\Software\Microsoft\Windows Search`, "CurrentVersion", "6.1.7601.17514")
	p.wallpaper()
}

// wallpaper sets Windows 7's wallpaper; none in Windows Classic.
func (p *prefix) wallpaper() {
	wallpaper := "users/" + winerun.LoginName() + "/AppData/Roaming/Microsoft/Windows/Themes/TranscodedWallpaper.bmp"
	wallpaper = pypath.Clean(wallpaper)
	if shellprefix.IsFile(pypath.Join(p.Path, "drive_c", wallpaper)) && p.theme != "classic" {
		desktop := `HKCU\Control Panel\Desktop`
		path := `C:\` + strings.ReplaceAll(wallpaper, "/", `\`)
		p.reg(desktop, "Wallpaper", path)
		p.reg(desktop, "WallpaperStyle", "10")
		p.reg(desktop, "TileWallpaper", "0")
		if p.live {
			p.Run(pypath.Join(winerun.Root(), ".local/bridge/theme-settings.exe"), "wallpaper", path)
		}
	}
}

// windowsPath is 'Z:' + str(Path(path).resolve()).replace('/', '\\').
func windowsPath(path string) string {
	resolved, err := pypath.Resolve(path)
	shellprefix.Must(err)
	return winerun.WindowsPath(resolved)
}

// regString is the string of a .reg value: "text" or hex(2) (REG_EXPAND_SZ).
func regString(raw string) string {
	raw = pystr.Strip(raw)
	if strings.HasPrefix(raw, `"`) {
		inner := raw[1:]
		if inner == "" {
			return ""
		}
		_, size := utf8.DecodeLastRuneInString(inner)
		inner = inner[:len(inner)-size]
		return strings.ReplaceAll(strings.ReplaceAll(inner, `\\`, `\`), `\"`, `"`)
	}
	if strings.HasPrefix(pystr.Lower(raw), "hex(2):") {
		var data []byte
		for _, b := range strings.Split(strings.ReplaceAll(string([]rune(raw)[7:]), `\`, ""), ",") {
			if pystr.Strip(b) == "" {
				continue
			}
			n := pyint.Must(b, 16)
			if n < 0 || n > 255 {
				panic(fmt.Errorf("ValueError: bytes must be in range(0, 256)"))
			}
			data = append(data, byte(n))
		}
		s := textenc.UTF16LEReplace(data)
		head, _, _ := strings.Cut(s, "\x00")
		return head
	}
	return ""
}

var serverHead = regexp.MustCompile(`(?i)^\[HKEY_CLASSES_ROOT\\CLSID\\(\{[0-9A-Fa-f-]+\})\\InProcServer32\\?\]`)

// splitSections is re.split(r'\r?\n(?=\[)', text).
func splitSections(text string, cr bool) []string {
	var out []string
	start := 0
	for i := 0; i < len(text); i++ {
		if text[i] == '\n' && i+1 < len(text) && text[i+1] == '[' {
			end := i
			if cr && end > start && text[end-1] == '\r' {
				end--
			}
			out = append(out, text[start:end])
			start = i + 1
		}
	}
	return append(out, text[start:])
}

// classServers is the .reg lines of the in-process servers in TEXT (a .reg
// file) of classes whose DLL is one of DLLS (lower-case file names), but SKIP's.
func classServers(text string, dlls map[string]bool, skip []string) []string {
	var lines []string
	for _, section := range splitSections(text, true) {
		head, body, _ := strings.Cut(section, "\n")
		m := serverHead.FindStringSubmatchIndex(head)
		if m == nil || strings.TrimFunc(head[m[1]:], pystr.IsSpace) != "" {
			continue
		}
		clsid := head[m[2]:m[3]]
		skipped := false
		for _, s := range skip {
			if strings.ToUpper(clsid) == strings.ToUpper(s) {
				skipped = true
			}
		}
		if skipped {
			continue
		}
		var values []string
		for _, line := range strings.Split(body, "\n") {
			if pystr.Strip(line) != "" {
				values = append(values, strings.TrimRight(line, "\r"))
			}
		}
		server := ""
		for _, line := range values {
			if strings.HasPrefix(line, "@=") {
				server = regString(line[2:])
				break
			}
		}
		name := strings.ReplaceAll(server, "/", `\`)
		if i := strings.LastIndex(name, `\`); i >= 0 {
			name = name[i+1:]
		}
		if !dlls[pystr.Lower(name)] {
			continue
		}
		lines = append(lines, `[HKEY_CLASSES_ROOT\CLSID\`+clsid+`\InProcServer32]`)
		lines = append(lines, values...)
		lines = append(lines, "")
	}
	return lines
}
