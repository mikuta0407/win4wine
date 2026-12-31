package win2k

import (
	"encoding/binary"
	"encoding/hex"
	"errors"
	"fmt"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/win2kdefaults"
	"win4wine/w4w/internal/winerun"
)

// ve stands for a name of None: the default value (/ve).
const ve = "\x00"

// space is Python's \s for str patterns (str.isspace).
const space = `[\t\n\v\f\r\x1c-\x1f \x{85}\x{a0}\x{1680}\x{2000}-\x{200a}\x{2028}\x{2029}\x{202f}\x{205f}\x{3000}]`

// prefix is Python's Prefix: one Windows 2000 prefix and its Wine.
type prefix struct {
	path  string
	wine  string
	lang  string
	env   []string
	queue regQueue
}

func newPrefix(path, wine, lang string) *prefix {
	found := wine
	if p, err := exec.LookPath(wine); err == nil {
		found = p
	}
	resolved := files.ResolveExisting(found)
	locale, ok := locales[lang]
	if !ok {
		panic(fmt.Errorf("unknown: %q", lang))
	}
	debug, ok := os.LookupEnv("WINEDEBUG")
	if !ok {
		debug = "-all"
	}
	env := winerun.Env(nil, "WINEPREFIX="+path, "WINEDEBUG="+debug, "WINEDLLOVERRIDES=mscoree,mshtml=",
		"LANG="+locale, "LC_ALL="+locale, "WIN4WINE_EXTERNAL_SHELL=1", "WIN4WINE_SHELL=win2k")
	// Every Wine process setup runs -- wineboot included -- must already run
	// under the external shell's semantics: wineboot builds the session
	// environment from the shell folders it resolves, and an ungated boot
	// writes the Vista layout's values (a LOCALAPPDATA variable, a HOMEPATH
	// below the drive) into the volatile key, where later sessions keep
	// reading them. Installers run during setup also depend on the profile
	// Wine uses to expand TEMP.
	env = winerun.Unset(env, "WINEARCH")
	return &prefix{path: path, wine: resolved, lang: lang, env: env}
}

func (p *prefix) system() string { return filepath.Join(p.path, "drive_c/windows/syswow64") }

func (p *prefix) server() string { return filepath.Join(filepath.Dir(p.wine), "wineserver") }

// runOpts is Prefix.run: wine ARGS with the output discarded.
type runOpts struct {
	timeout time.Duration // 0: 300 seconds
	noCheck bool
	env     []string
}

func (p *prefix) runWith(o runOpts, args ...string) int {
	if o.env == nil && p.queue.add(args) {
		return 0
	}
	p.flush()
	if o.timeout == 0 {
		o.timeout = 300 * time.Second
	}
	if o.env == nil {
		o.env = p.env
	}
	status, err := winerun.Run(winerun.Opts{Env: o.env, Check: !o.noCheck, Timeout: o.timeout, Quiet: true},
		append([]string{p.wine}, args...)...)
	must(err)
	return status
}

func (p *prefix) run(args ...string) { p.runWith(runOpts{}, args...) }

// updateWine is the prefix's Wine update, once (shellprefix.UpdateWine); O
// is for the wineboot it runs.
func (p *prefix) updateWine(o runOpts) {
	must(shellprefix.UpdateWine(p.path, p.wine, func(args ...string) error {
		p.runWith(o, args...)
		return nil
	}))
}

// runUnchecked is Prefix.run(..., check=False).
func (p *prefix) runUnchecked(args ...string) { p.runWith(runOpts{noCheck: true}, args...) }

// regArgs are reg's arguments for NAME (ve: the default value).
func regArgs(name string) []string {
	if name == ve {
		return []string{"/ve"}
	}
	return []string{"/v", name}
}

func viewArgs(view int) []string {
	if view == 0 {
		return nil
	}
	return []string{fmt.Sprintf("/reg:%d", view)}
}

// regView is Prefix.reg(key, name, value, kind, view): VIEW 0 is None.
func (p *prefix) regView(key, name, value, kind string, view int) {
	args := append([]string{"reg", "add", key}, regArgs(name)...)
	args = append(args, "/t", kind, "/d", value, "/f")
	p.run(append(args, viewArgs(view)...)...)
}

// reg is Prefix.reg with view None.
func (p *prefix) reg(key, name, value, kind string) { p.regView(key, name, value, kind, 0) }

// sz is a REG_SZ value with view None.
func (p *prefix) sz(key, name, value string) { p.regView(key, name, value, "REG_SZ", 0) }

// sz32 is a REG_SZ value in the 32-bit view.
func (p *prefix) sz32(key, name, value string) { p.regView(key, name, value, "REG_SZ", 32) }

func dec(n int64) string { return strconv.FormatInt(n, 10) }

// regValuePresent is reg_value_present: whether the named value exists in
// the live registry. Read through Wine's reg tool rather than the prefix's
// registry files, so a stage pass sees the state as the last session left
// it even before the server has flushed anything. Used to plant first-run
// state without putting a lived-in prefix's own settings back.
func (p *prefix) regValuePresent(key, name string, view int) bool {
	p.flush()
	args := append([]string{p.wine, "reg", "query", key}, regArgs(name)...)
	args = append(args, viewArgs(view)...)
	status, err := winerun.Run(winerun.Opts{Env: p.env, Timeout: 60 * time.Second, Quiet: true}, args...)
	must(err)
	return status == 0
}

// wait is `wineserver -w` (check=False).
func (p *prefix) wait(timeout time.Duration) {
	p.flush()
	_, err := winerun.Run(winerun.Opts{Env: p.env, Timeout: timeout}, p.server(), "-w")
	must(err)
}

// stop is `wineserver -k`, then the wait.
func (p *prefix) stop() {
	p.flush()
	_, err := winerun.Run(winerun.Opts{Env: p.env, Timeout: 15 * time.Second}, p.server(), "-k")
	must(err)
	p.wait(120 * time.Second)
}

// seedQuickLaunch is seed_quick_launch: save the initial taskbar through
// the shell in a private setup display.
func (p *prefix) seedQuickLaunch() {
	streams := `Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Streams\\Desktop`
	registry := filepath.Join(p.path, "user.reg")
	if _, ok := registryValues(registry, streams)["Taskbar"]; ok {
		return
	}
	helper := filepath.Join(winerun.Root(), ".local/bridge/win2k-defaults.exe")
	env := winerun.Env(p.env, "WINEDLLOVERRIDES=explorer=b;w2k-explorer=n;mscoree,mshtml=;uxtheme=b")
	env = winerun.Unset(env, "WIN4WINE_SESSION_REQUEST")
	p.flush()
	func() {
		defer p.stop()
		_, err := winerun.Run(winerun.Opts{Env: env, Timeout: 60 * time.Second, Check: true},
			"xvfb-run", "-a", "-s", "-screen 0 1280x800x24",
			"sh", "-ec", `"$1" "$2" --quick-launch; "$1" wineboot -e -s`,
			"win4wine-quick-launch", p.wine, helper)
		must(err)
	}()
	if _, ok := registryValues(registry, streams)["Taskbar"]; !ok {
		panic(errors.New("Windows 2000 did not save the initial taskbar layout."))
	}
}

// placeFiles is place_files.
func (p *prefix) placeFiles() {
	win2k := filepath.Join(p.path, "drive_c/win2k")
	bridge := filepath.Join(winerun.Root(), ".local/bridge")
	if files.IsFile(filepath.Join(bridge, "xptray.exe")) {
		place(filepath.Join(bridge, "xptray.exe"), filepath.Join(win2k, "xptray.exe"))
	}
	// Users and Passwords over the Linux users, as XP's User Accounts:
	// Wine's netapi32 passes them to the provider (Wine patch netapi32-local-accounts), which
	// asks the "account" helper beside it. The applet runs in the 32-bit
	// rundll32, so the provider is the 32-bit build.
	for _, h := range binHelpers {
		if files.IsFile(filepath.Join(bridge, h[0])) {
			place(filepath.Join(bridge, h[0]), filepath.Join(win2k, "bin", h[1]))
		}
	}
	for _, name := range []string{"account", "smb-connect", "smb-share"} {
		if path := filepath.Join(win2k, "bin", name); files.IsFile(path) {
			must(os.Chmod(path, 0o755))
		}
	}
	// Not hosted on its own any more: rundll32 runs the applets in
	// win2k-rundll32.exe (Wine patch rundll32-shell32-entry-points).
	files.Remove(filepath.Join(win2k, "win2k-system.exe"))
	if rundll := filepath.Join(p.system(), "rundll32.exe"); files.IsFile(rundll) {
		place(rundll, filepath.Join(win2k, "win2k-rundll32.exe"))
	}
	native := filepath.Join(win2k, "native")
	for _, name := range append(append([]string{}, shellDlls...), extraDlls...) {
		place(filepath.Join(native, name+".dll"), filepath.Join(p.system(), name+".dll"))
	}
	// The applets and the screen saver ride the same stash, but a prefix
	// created before they were added has none of them; its stage must not
	// fail for their absence (it did once, and the session died with it).
	var names []string
	for _, stem := range cpls {
		names = append(names, stem+".cpl")
	}
	names = append(append(names, "logon.scr"), screenSavers...)
	for _, name := range names {
		if files.IsFile(filepath.Join(native, name)) {
			place(filepath.Join(native, name), filepath.Join(p.system(), name))
		}
	}
	for _, name := range moduleStems() {
		if files.IsFile(filepath.Join(native, name+".dll")) {
			place(filepath.Join(native, name+".dll"), filepath.Join(p.system(), name+".dll"))
		}
	}
}

// moduleStems is CPL_DLLS + PANEL_DLLS + PRINTER_DLLS + CLASS_DLLS + NETWORK_DLLS.
func moduleStems() []string {
	var out []string
	for _, group := range [][]string{cplDlls, panelDlls, printerDlls, classDlls, networkDlls} {
		out = append(out, group...)
	}
	return out
}

// deactivateTheme is deactivate_theme. Windows 2000 has no visual styles.
// In an external shell Wine's uxtheme renderer paints every window's
// frame, and wineboot leaves Wine's own Light style active in a new
// prefix, which would paint the frames in that style. Apply no theme, as
// the XP prefix's creation does for its classic look; the renderer then
// paints the classic frame from the system colours and metrics. The helper
// is setup's bridge build (prefix/theme-settings.c).
//
// Deactivating a theme makes uxtheme restore the unthemed snapshot it saved
// when a theme was first applied to the prefix over the live metrics. A
// Windows 2000 prefix never applies a theme, so that snapshot has no
// legitimate content; it is deleted first, and with no snapshot the
// deactivation restores nothing and the live metrics stand (H50).
func (p *prefix) deactivateTheme(check bool) {
	manager := `HKCU\Software\Microsoft\Windows\CurrentVersion\ThemeManager`
	for _, name := range []string{"NonClientMetrics", "IconTitleFont", "GradientCaption", "FlatMenu"} {
		p.runUnchecked("reg", "delete", manager, "/v", name, "/f")
	}
	p.runUnchecked("reg", "delete", manager+`\Control Panel\Colors`, "/f")
	helper := filepath.Join(winerun.Root(), ".local/bridge/theme-settings.exe")
	if !files.IsFile(helper) {
		if check {
			panic(exit.Fail("Missing %s: run the bridge build first", helper))
		}
		return
	}
	p.runWith(runOpts{env: winerun.Env(p.env, "WIN4WINE_EXTERNAL_SHELL=1"), noCheck: !check}, helper, "classic")
}

// logfont is logfont(height, weight, face) as hex.
func logfont(height, weight int32, face string) string {
	b := make([]byte, 0, 92)
	for _, v := range []int32{height, 0, 0, 0, weight} {
		b = binary.LittleEndian.AppendUint32(b, uint32(v))
	}
	b = append(b, 0, 0, 0, 1, 0, 0, 0, 0)
	name := textenc.UTF16LEBytes(face)
	if len(name) > 64 {
		name = name[:64]
	}
	b = append(b, name...)
	b = append(b, make([]byte, 64-len(name))...)
	return hex.EncodeToString(b)
}

// windowMetrics is window_metrics: the genuine window metrics and metric
// fonts. At creation (overwrite) they replace Wine's defaults. On a
// registrations() pass they are planted only where absent: a value the
// user changed in the appearance settings is theirs to keep (H50).
func (p *prefix) windowMetrics(overwrite bool) {
	key := `HKCU\Control Panel\Desktop\WindowMetrics`
	for _, m := range metrics {
		if overwrite || !p.regValuePresent(key, m[0], 0) {
			p.sz(key, m[0], m[1])
		}
	}
	// The DPI that the fonts below are for: themeui.dll scales them at logon
	// when the screen's DPI is another, and not at all without the value.
	if overwrite || !p.regValuePresent(key, "AppliedDPI", 0) {
		p.reg(key, "AppliedDPI", "96", "REG_DWORD")
	}
	face := uiFonts[p.lang]
	height := int32(-11)
	if p.lang == "ja" {
		height = -12
	}
	for _, f := range fonts {
		if overwrite || !p.regValuePresent(key, f.Name, 0) {
			p.reg(key, f.Name, logfont(height, f.Weight, face), "REG_BINARY")
		}
	}
}

var schemeLine = regexp.MustCompile(`^` + space + `+(.+?)` + space + `+REG_BINARY` + space + `+([0-9A-Fa-f]+)` + space + `*$`)

// fromhex is the bytes that the hexadecimal TEXT gives.
func fromhex(text string) []byte {
	data, err := hex.DecodeString(text)
	must(err)
	return data
}

// schemeFonts is scheme_fonts: the Japanese color schemes' fonts in the
// prefix's default font. Japanese HIVEDEF.INF's last AddReg section sets
// the window metrics fonts to MS UI Gothic -12 (window_metrics), but its
// schemes still name Tahoma with the Shift JIS character set at -11. Wine
// draws that with a smaller fallback face, so picking the default scheme in
// Display Properties shrank every menu, caption and icon title. Rewrite
// those fonts to MS UI Gothic, -11 to -12, leaving the larger sizes of the
// large-font schemes and the weights as they are. Idempotent: a rewritten
// font no longer names Tahoma.
func (p *prefix) schemeFonts() {
	if p.lang != "ja" {
		return
	}
	key := `HKCU\Control Panel\Appearance\Schemes`
	p.flush()
	// reg writes to a pipe in the console code page; the names are Japanese.
	out, _, err := winerun.Output(winerun.Opts{Env: p.env, Timeout: 60 * time.Second, Stderr: winerun.Discard},
		p.wine, "reg", "query", key)
	must(err)
	tahoma := append(textenc.UTF16LEBytes("Tahoma"), 0, 0)
	face := textenc.UTF16LEBytes(uiFonts["ja"])
	face = append(face, make([]byte, 64-len(face))...)
	for _, line := range textenc.Lines(textenc.Universal(textenc.CP932(out))) {
		m := schemeLine.FindStringSubmatch(line)
		if m == nil {
			continue
		}
		name, data := m[1], fromhex(m[2])
		changed := false
		at := indexFrom(data, tahoma, 0)
		for at >= 28 {
			font := at - 28
			if data[font+23] == 128 { // SHIFTJIS_CHARSET
				if int32(binary.LittleEndian.Uint32(data[font:font+4])) == -11 {
					binary.LittleEndian.PutUint32(data[font:font+4], uint32(0xfffffff4)) // -12
				}
				end := at + 64
				if end > len(data) {
					end = len(data)
				}
				data = append(append(append([]byte{}, data[:at]...), face...), data[end:]...)
				changed = true
			}
			at = indexFrom(data, tahoma, at+2)
		}
		if changed {
			p.reg(key, name, hex.EncodeToString(data), "REG_BINARY")
		}
	}
}

// indexFrom is bytearray.find(sub, start).
func indexFrom(data, sub []byte, start int) int {
	if start > len(data) {
		return -1
	}
	for i := start; i+len(sub) <= len(data); i++ {
		if string(data[i:i+len(sub)]) == string(sub) {
			return i
		}
	}
	return -1
}

var binaryValue = regexp.MustCompile(`REG_BINARY` + space + `+([0-9A-Fa-f]*)`)

// regBinary is reg_binary: the bytes of a REG_BINARY value in the live
// registry, or nil (None).
func (p *prefix) regBinary(key, name string) []byte {
	p.flush()
	out, status, err := winerun.Output(winerun.Opts{Env: p.env, Timeout: 60 * time.Second, Stderr: winerun.Discard},
		p.wine, "reg", "query", key, "/v", name)
	must(err)
	m := binaryValue.FindStringSubmatch(textenc.Universal(textenc.UTF8Replace(out)))
	if status == 0 && m != nil {
		data := fromhex(m[1])
		if data == nil {
			data = []byte{}
		}
		return data
	}
	return nil
}

// visualEffects is visual_effects: Windows 2000's visual effects
// (USER_PREFERENCES). At creation they replace Wine's defaults. On a
// registrations() pass only a mask with XP's flat menus is replaced:
// Windows 2000 cannot set that bit, so the mask is not the user's, and with
// it Wine draws menu bars flat in XP's colour.
func (p *prefix) visualEffects(overwrite bool) {
	desktop := `HKCU\Control Panel\Desktop`
	if !overwrite {
		mask := p.regBinary(desktop, "UserPreferencesMask")
		if mask != nil {
			b := make([]byte, 4)
			copy(b, mask)
			if binary.LittleEndian.Uint32(b)&flatMenu == 0 {
				return
			}
		}
	}
	p.reg(desktop, "UserPreferencesMask", userPreferences, "REG_BINARY")
}

// screenSaver is screen_saver: the screen saver configuration, as a
// genuine install carries it. Wine plants no screen saver values at all.
// The reference install's user hive enables the machinery with no saver
// named, and its .DEFAULT hive -- the logon desktop -- names the logon
// screen saver, logon.scr, which the prefix stages as a genuine file beside
// the applets.
func (p *prefix) screenSaver() {
	desktop := `Control Panel\Desktop`
	// First-run state, planted only where missing: the timeout and the
	// security flag are the user's own settings in the user hive, and a
	// stage pass must not put a changed value back to the install default.
	for _, root := range []string{"HKCU", `HKEY_USERS\.DEFAULT`} {
		key := root + `\` + desktop
		for _, v := range [][2]string{{"ScreenSaveActive", "1"}, {"ScreenSaverIsSecure", "0"}, {"ScreenSaveTimeOut", "900"}} {
			if !p.regValuePresent(key, v[0], 0) {
				p.sz(key, v[0], v[1])
			}
		}
	}
	key := `HKEY_USERS\.DEFAULT` + `\` + desktop
	if !p.regValuePresent(key, "SCRNSAVE.EXE", 0) {
		p.sz(key, "SCRNSAVE.EXE", "logon.scr")
	}
}

// windowsSkeleton is windows_skeleton: drop the empty Windows directories
// Wine's prefix creation adds and a genuine install does not have
// (globalization, logs, performance, resources and twain_64). winsxs stays.
// Only an empty directory is removed.
func (p *prefix) windowsSkeleton() {
	windows := filepath.Join(p.path, "drive_c/windows")
	for _, name := range []string{"globalization", "logs", "performance", "resources", "twain_64"} {
		target := filepath.Join(windows, name)
		if files.IsDir(target) && len(files.List(target)) == 0 {
			must(os.Remove(target))
		}
	}
}

// classKeys is class_keys: the device setup classes' Icon, Installer32 and
// EnumPropPages32 values, as a genuine Windows 2000 install holds them
// under HKLM\SYSTEM\CurrentControlSet\Control\Class, planted only where
// absent; the two classes without any get their genuine Class value, so
// that the key exists (see CLASS_KEYS and CLASS_NAMES).
func (p *prefix) classKeys() {
	base := `HKLM\SYSTEM\CurrentControlSet\Control\Class`
	for _, c := range classKeys {
		key := base + `\` + c.GUID
		if c.Icon != "" && !p.regValuePresent(key, "Icon", 0) {
			p.sz(key, "Icon", c.Icon)
		}
		if c.Installer != "" && !p.regValuePresent(key, "Installer32", 0) {
			p.sz(key, "Installer32", c.Installer)
		}
		if c.Pages != "" && !p.regValuePresent(key, "EnumPropPages32", 0) {
			p.sz(key, "EnumPropPages32", c.Pages)
		}
		if c.Icon == "" && c.Installer == "" && c.Pages == "" && !p.regValuePresent(key, "Class", 0) {
			name, ok := classNames[c.GUID]
			if !ok {
				panic(fmt.Errorf("unknown: %q", c.GUID))
			}
			p.sz(key, "Class", name)
		}
	}
}

// fontKeys is font_keys.
func (p *prefix) fontKeys() {
	if p.lang != "ja" {
		return
	}
	link := `HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink`
	for _, face := range []string{"MS Shell Dlg", "MS Shell Dlg 2"} {
		for _, view := range []int{32, 64} {
			p.regView(link, face, "MSGOTHIC.TTC,MS Gothic", "REG_MULTI_SZ", view)
		}
	}
	// Japanese text in a font without it (the folder windows' address bar):
	// Wine's Uniscribe, which edit controls draw with, takes the characters
	// from SimSun, which the prefix lacks, and they showed as boxes. Take
	// them from the user interface font, as the rest of the window. The
	// scripts' tags: hani, kana (as `w4w extras`).
	for _, tag := range []string{"696e6168", "616e616b"} {
		p.sz(`HKCU\Software\Wine\Uniscribe\Fallback`, tag, uiFonts["ja"])
	}
}

var templateName = regexp.MustCompile(`^[0-9]{4,40}$`)

// webview installs the media's HTML engine beside the 32-bit Explorer
// executable.
func (p *prefix) webview(assets string, fresh, refresh bool) {
	webFiles := []string{filepath.Join(assets, "resources/mshtml.dll"), filepath.Join(assets, "webview/mshtml.tlb")}
	for _, name := range webviewDlls {
		webFiles = append(webFiles, filepath.Join(assets, "webview", name+".dll"))
	}
	for _, source := range webFiles {
		if !files.IsFile(source) {
			return
		}
	}
	templates, _ := jsonfile.Read(filepath.Join(assets, "media.json"))["webview_templates"].(jsonfile.Object)
	valid := len(templates) > 0
	for name, size := range templates {
		n, _ := size.(float64)
		valid = valid && templateName.MatchString(name) && n > 0 && n <= math.MaxUint32 && n == math.Trunc(n)
	}
	if !valid {
		panic(errors.New("Missing or invalid Web View template registry. Extract the Windows 2000 media again."))
	}

	folder := filepath.Join(p.path, "drive_c/win2k")
	stamp := filepath.Join(folder, ".webview-installed")
	pending := filepath.Join(folder, ".webview-pending")
	installed := files.IsFile(stamp)
	changed := false
	for _, source := range webFiles {
		target := filepath.Join(folder, filepath.Base(source))
		if !files.IsFile(target) || !samefile.Same(source, target) {
			changed = true
			break
		}
	}
	if installed && !(changed || refresh || files.IsFile(pending)) {
		return
	}

	touch(pending)
	for _, source := range webFiles {
		place(source, filepath.Join(folder, filepath.Base(source)))
	}
	// The COM registration belongs to this dedicated prefix. Only the
	// Explorer process can load its native HTML engine by default.
	options := `HKCU\Software\Wine\DllOverrides`
	app := `HKCU\Software\Wine\AppDefaults\w2k-explorer.exe\DllOverrides`
	modules := append([]string{"mshtml"}, webviewDlls...)
	for _, name := range modules {
		// Other Win4Wine helpers live beside Explorer, so their DLL search
		// would see these files before the system directory.
		if !p.regValuePresent(options, name, 0) {
			value := "builtin"
			if name == "mshtml" {
				value = ""
			}
			p.sz(options, name, value)
		}
		p.sz(app, name, "native,builtin")
	}
	tray := `HKCU\Software\Wine\AppDefaults\xptray.exe\DllOverrides`
	if !p.regValuePresent(tray, "shdocvw", 0) {
		p.sz(tray, "shdocvw", "native,builtin")
	}
	env := winerun.Env(p.env, "WINEDLLOVERRIDES=mscoree=;"+strings.Join(modules, ",")+"=n,b")
	for _, name := range []string{"urlmon", "mshtml", "mshtmled", "jscript", "vbscript"} {
		p.runWith(runOpts{env: env}, `C:\windows\syswow64\regsvr32.exe`, "/s", "C:/win2k/"+name+".dll")
	}
	p.run(`C:\windows\syswow64\regsvr32.exe`, "/s", `C:\windows\system32\webvw.dll`)
	key := `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\TemplateRegistry`
	for digest, size := range templates {
		p.regView(key, digest, jsonfile.Show(size), "REG_DWORD", 32)
	}
	// Register the native filter that supplies a folder's name and path to
	// its .htt template before the HTML engine reads the document.
	filterID := "{733AC4CB-F1A4-11D0-B951-00A0C90312E1}"
	key = `HKCR\CLSID` + `\` + filterID
	p.sz32(key, ve, "WebView MIME Filter")
	p.regView(key+`\InprocServer32`, ve, `%SystemRoot%\system32\shell32.dll`, "REG_EXPAND_SZ", 32)
	p.sz32(key+`\InprocServer32`, "ThreadingModel", "Apartment")
	key = `HKCR\PROTOCOLS\Filter\text/webviewhtml`
	p.sz32(key, ve, "WebView MIME Filter")
	p.sz32(key, "CLSID", filterID)
	key = `HKCR\MIME\Database\Content Type\text/html`
	p.sz32(key, "CLSID", "{25336920-03F9-11CF-8FD0-00AA00686F13}")
	p.sz32(key, "Extension", ".htm")
	p.sz32(`HKCR\.htt`, ve, "HTTfile")
	p.sz32(`HKCR\.htt`, "Content Type", "text/webviewhtml")
	p.sz32(`HKCR\.htt\PersistentHandler`, ve, "{EEC97550-47A9-11CF-B952-00AA0051FE20}")
	label := "HyperText Template"
	if p.lang == "ja" {
		label = "HyperText テンプレート"
	}
	p.sz32(`HKCR\HTTfile`, ve, label)
	p.regView(`HKCR\HTTfile`, "EditFlags", dec(0x00010000), "REG_DWORD", 32)
	p.regView(`HKCR\HTTfile\DefaultIcon`, ve, `%SystemRoot%\system32\shell32.dll,-178`, "REG_EXPAND_SZ", 32)
	// Restore the image preview template only in the desktop.ini files
	// generated by the previous integration candidate.
	withoutWebView := picturesINI(false)
	profiles := filepath.Join(p.path, "drive_c/Documents and Settings")
	if files.IsDir(profiles) {
		for _, path := range files.List(profiles) {
			name := filepath.Base(path)
			ini := filepath.Join(profiles, name, "My Documents/My Pictures/desktop.ini")
			if !files.Exists(ini) && !files.IsSymlink(ini) {
				continue
			}
			if files.IsFile(ini) && !files.IsSymlink(ini) {
				data, err := os.ReadFile(ini)
				must(err)
				if string(data) == string(withoutWebView) {
					writeFile(ini, picturesINI(true))
				}
			}
		}
	}
	if !installed {
		// The previous stage wrote Advanced\WebView=0. The native shell's
		// saved ShellState still records the user's choice.
		flag := "--restore-web-view"
		if fresh {
			flag = "--web-view"
		}
		p.runWith(runOpts{env: winerun.Env(p.env, "WINEDLLOVERRIDES=mscoree,mshtml=;shell32,shlwapi=n,b")},
			filepath.Join(winerun.Root(), ".local/bridge/win2k-defaults.exe"), flag)
	}
	touch(stamp)
	files.Remove(pending)
}

// installDefaults is win2k_defaults.install(self, assets).
func (p *prefix) installDefaults(assets string) {
	win2kdefaults.Install(p.path, p.lang, assets, func(args ...string) { p.run(args...) })
}

// appearance is Windows 2000's classic look, as a new Windows 2000 user
// gets it. Only a new prefix gets it; the user may change these settings
// later.
func (p *prefix) appearance() {
	for _, c := range colors {
		p.sz(`HKCU\Control Panel\Colors`, c.Name, fmt.Sprintf("%d %d %d", c.R, c.G, c.B))
	}
	p.windowMetrics(true)
	p.visualEffects(true)
	desktop := `HKCU\Control Panel\Desktop`
	p.sz(desktop, "Wallpaper", "")
	p.sz(desktop, "FontSmoothing", "0")
	explorer := `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer`
	// No StartMenuLogoff value: a genuine install does not have one, and
	// without it the Start menu shows no logoff item.
	p.reg(explorer+`\Advanced`, "HideFileExt", "0", "REG_DWORD")
	p.sz(explorer, "Logon User Name", winerun.LoginName())
	for _, clsid := range hiddenDesktopItems {
		p.reg(explorer+`\HideDesktopIcons\ClassicStartMenu`, clsid, "1", "REG_DWORD")
	}
}
