// Package stage is `w4w stage`: restore the
// native shell DLLs atomically after Wine prefix updates. create and
// migrate call its functions.
//
//	w4w stage PREFIX [--wine WINE]
package stage

import (
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extras"
	"win4wine/w4w/internal/fontreg"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pyshutil"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/registry"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xattr"
	"win4wine/w4w/internal/xpschemes"
	"win4wine/w4w/internal/xputil"
)

const description = "Restore native shell DLLs atomically after Wine prefix updates."

func must(err error) { xputil.Must(err) }

// ShellSystem is the system directory of the 32-bit XP shell: syswow64 in
// a 64-bit prefix.
func ShellSystem(prefix string) string {
	wow64 := filepath.Join(prefix, "drive_c/windows/syswow64")
	if pyshutil.IsDir(wow64) {
		return wow64
	}
	return filepath.Join(prefix, "drive_c/windows/system32")
}

// Target is one controls_targets pair: Wine's library folder and the
// prefix's system folder.
type Target struct{ Lib, Dir string }

// ControlsTargets is our themed controls module per architecture of the
// prefix (WINE: the resolved wine program).
func ControlsTargets(prefix, wine string) []Target {
	windows := filepath.Join(prefix, "drive_c/windows")
	lib := filepath.Join(filepath.Dir(filepath.Dir(wine)), "lib/wine")
	if pyshutil.IsDir(filepath.Join(windows, "syswow64")) {
		return []Target{{filepath.Join(lib, "x86_64-windows"), filepath.Join(windows, "system32")},
			{filepath.Join(lib, "i386-windows"), filepath.Join(windows, "syswow64")}}
	}
	return []Target{{filepath.Join(lib, "i386-windows"), filepath.Join(windows, "system32")}}
}

// Language is the language of the prefix's XP media; prefixes made before
// English XP was supported are Japanese.
func Language(prefix string) string {
	v, err := pyjson.Load(filepath.Join(prefix, "xp-shell.json"))
	if err != nil {
		return "ja" // OSError, ValueError
	}
	o, ok := v.(*pyjson.Object)
	if !ok {
		panic(fmt.Errorf("AttributeError: xp-shell.json has no get"))
	}
	if l, ok := o.Get("language"); ok {
		if s, ok := l.(string); ok {
			return s
		}
		panic(fmt.Errorf("TypeError: language is not a string"))
	}
	return "ja"
}

func readStrip(path string) string {
	text, err := xputil.ReadText(path)
	must(err)
	return pystr.Strip(text)
}

// Prepare is prepare(prefix, wine): the Wine update and the registry
// profile, when the prefix's Wine or the profile changed (WINE: resolved).
func Prepare(prefix, wine string) {
	inf := filepath.Join(filepath.Dir(filepath.Dir(wine)), "share/wine/wine.inf")
	timestamp := filepath.Join(prefix, ".update-timestamp")
	current := ""
	if pyshutil.IsFile(timestamp) {
		current = readStrip(timestamp)
	}
	version := filepath.Join(prefix, ".xp-registry-version")
	wineCurrent := false
	if info, err := os.Stat(inf); err == nil && info.Mode().IsRegular() {
		wineCurrent = current == fmt.Sprint(info.ModTime().Unix())
	}
	// The profile is recorded with the Wine update it followed. Any Wine
	// program, not only this script, updates an outdated prefix on start
	// and rewrites the shell's registrations; the profile must follow again.
	var applied []string
	if pyshutil.IsFile(version) {
		text, err := xputil.ReadText(version)
		must(err)
		applied = pystr.Fields(text)
	}
	if wineCurrent && len(applied) == 2 && applied[0] == fmt.Sprint(registry.Version) && applied[1] == current {
		return
	}
	env := winerun.Env(nil, "WINEPREFIX="+prefix,
		"WINEDLLOVERRIDES=explorer,shell32,shdocvw,browseui,shlwapi,comctl32,uxtheme=b;mscoree,mshtml=",
		"WINEDEBUG="+getenv("WINEDEBUG", "-all"))
	env = winerun.Unset(env, "WINEARCH") // The existing prefix decides.
	runT := func(timeout time.Duration, args ...string) error {
		_, err := winerun.Run(winerun.Opts{Env: env, Check: true, Timeout: timeout, Stdout: winerun.Discard},
			append([]string{wine}, registry.ShellView(args)...)...)
		return err
	}
	run := func(args ...string) error { return runT(120*time.Second, args...) }
	exists := func(key, name string) bool {
		status, err := winerun.Run(winerun.Opts{Env: env, Timeout: 120 * time.Second, Quiet: true},
			append([]string{wine}, registry.ShellView([]string{"reg", "query", key, "/v", name})...)...)
		must(err)
		return status == 0
	}
	// Wine upgrades may replace both DLL images and shell COM registrations.
	// Complete that update before restoring the native shell profile.
	fmt.Println("Updating dedicated prefix Wine/XP registry profile")
	defer func() {
		server := filepath.Join(filepath.Dir(wine), "wineserver")
		xputil.Run(env, true, 15*time.Second, server, "-k")
		xputil.Run(env, true, 15*time.Second, server, "-w")
	}()
	if !wineCurrent {
		// After a Wine install changes, the update installs every DLL
		// again; on a slow or busy machine it takes minutes. Once, and
		// again at the next stage when it does not get to its end.
		must(shellprefix.UpdateWine(prefix, wine, func(args ...string) error {
			return runT(600*time.Second, args...)
		}))
	}
	if disablesMscoree(prefix) {
		must(run("reg", "delete", `HKCU\Software\Wine\DllOverrides`, "/v", "mscoree", "/f"))
	}
	must(registry.Install(run, exists, Language(prefix)))
	current = ""
	if pyshutil.IsFile(timestamp) {
		current = readStrip(timestamp)
	}
	temp := version + ".tmp"
	must(xputil.WriteText(temp, fmt.Sprintf("%d %s\n", registry.Version, current)))
	must(os.Rename(temp, version))
}

// disablesMscoree tells whether the prefix still disables mscoree for every
// program, as registry profiles before 30 did: .NET 5 and later need Wine's.
// Another value ("native") is the user's own.
func disablesMscoree(prefix string) bool {
	overrides := shellprefix.RegistryValues(filepath.Join(prefix, "user.reg"), `Software\\Wine\\DllOverrides`)
	return overrides["mscoree"] == `""`
}

func getenv(name, def string) string {
	if v, ok := os.LookupEnv(name); ok {
		return v
	}
	return def
}

// replaceAtomic copies SOURCE over TARGET through a temporary file in DIR
// named PREFIX..., as NamedTemporaryFile(delete=False) made it (mode 0600).
func replaceAtomic(dir, prefix, source, target string) {
	temp, err := os.CreateTemp(dir, prefix+"*")
	must(err)
	path := temp.Name()
	temp.Close()
	defer func() { _ = pyshutil.Unlink(path) }()
	must(pyshutil.CopyFile(source, path))
	must(os.Rename(path, target))
}

// Stage is stage(prefix, wine): XP's shell DLLs and our controls module
// back in place (WINE "": none given).
func Stage(prefix, wine string) error {
	if !pyshutil.IsFile(filepath.Join(prefix, "xp-shell.json")) {
		return exit.Fail("Not a dedicated XP prefix")
	}
	for _, name := range []string{"browselc", "shdoclc"} {
		if !pyshutil.IsFile(filepath.Join(prefix, "drive_c/xp/native", name+".dll")) {
			return exit.Fail(`Missing %s.dll: re-extract local XP media and add it to C:\xp\native`, name)
		}
	}
	system := ShellSystem(prefix)
	if wine != "" {
		for _, t := range ControlsTargets(prefix, wine) {
			source := filepath.Join(t.Lib, "win4wine-controls.dll")
			if !pyshutil.IsFile(source) {
				return exit.Fail("Rebuild patched Wine: missing self-built themed controls module")
			}
			target := filepath.Join(t.Dir, "win4wine-controls.dll")
			if !samefile.Same(source, target) {
				replaceAtomic(t.Dir, ".wine-controls-", source, target)
			}
		}
	}
	// msgina supplies XP's own shut down dialog and mydocs the icons of My
	// Documents and My Pictures; older extractions lack them. comctl32 is
	// XP's version 5 that `w4w create` places; a new prefix's own first wineboot
	// could still replace it (seen once in the WoW64 test VM).
	for _, name := range []string{"shell32", "shdocvw", "browseui", "shlwapi", "comctl32", "linkinfo", "browselc", "shdoclc",
		"msgina", "mydocs"} {
		source := filepath.Join(prefix, "drive_c/xp/native", name+".dll")
		target := filepath.Join(system, name+".dll")
		if (name == "msgina" || name == "mydocs") && !pyshutil.IsFile(source) {
			continue
		}
		if samefile.Same(source, target) {
			continue
		}
		// Never truncate an image that a running process may have mapped.
		replaceAtomic(system, ".xp-stage-", source, target)
	}
	return nil
}

// ThemeWallpaper is the name of the Windows XP theme's wallpaper in
// %WinDir%\web\wallpaper: themeui's string 2036 (luna.theme's
// Wallpaper.MUI), which is in the language of the user's XP, as XP names
// the picture it makes from Bliss.jpg: Bliss.bmp in English XP, 草原.bmp in
// Japanese XP. Bliss.bmp without themeui.
func ThemeWallpaper(assets string) string {
	text := func() (text string) {
		defer func() {
			if r := recover(); r != nil {
				text = "" // ValueError, KeyError, IndexError
			}
		}()
		strs, err := xpschemes.Strings(filepath.Join(assets, "cpl/themeui.dll"))
		if err != nil {
			return ""
		}
		return strs[2036]
	}()
	name := strings.ReplaceAll(text, "/", `\`)
	if i := strings.LastIndex(name, `\`); i >= 0 {
		name = name[i+1:]
	}
	name = strings.TrimRight(name, "\x00")
	if strings.HasSuffix(pystr.Lower(name), ".bmp") && name != ".bmp" && name != "..bmp" {
		return name
	}
	return "Bliss.bmp"
}

// StageFonts lists XP's fonts in the registry (package fontreg).
func StageFonts(prefix, wine string) {
	missing := fontreg.Missing(prefix)
	if len(missing) == 0 {
		return
	}
	env := winerun.Unset(winerun.Env(nil, "WINEPREFIX="+prefix, "WINEDLLOVERRIDES=mscoree,mshtml=",
		"WINEDEBUG="+getenv("WINEDEBUG", "-all")), "WINEARCH")
	server := filepath.Join(filepath.Dir(wine), "wineserver")
	defer func() {
		xputil.Run(env, true, 15*time.Second, server, "-k")
		xputil.Run(env, true, 15*time.Second, server, "-w")
	}()
	for _, font := range missing {
		_, err := winerun.Run(winerun.Opts{Env: env, Check: true, Timeout: 120 * time.Second, Stdout: winerun.Discard},
			wine, "reg", "add", fontreg.Key, "/v", font.Name, "/t", "REG_SZ", "/d", font.File, "/f")
		must(err)
	}
}

// StageMedia copies XP's wallpapers and user picture from the local
// extraction. The files are copied unchanged to the places XP uses;
// existing files, including a user's own picture, are never replaced.
func StageMedia(prefix, wine string) {
	o, err := pyjson.LoadObject(filepath.Join(prefix, "xp-shell.json"))
	if err != nil {
		return
	}
	v, ok := o.Get("assets")
	if !ok {
		return
	}
	assets, ok := v.(string)
	if !ok {
		panic(fmt.Errorf("TypeError: assets is not a string"))
	}
	user := winerun.LoginName()
	pictures := filepath.Join(prefix, "drive_c/ProgramData/Microsoft/User Account Pictures")
	for _, pair := range [][2]string{
		{filepath.Join(assets, "web/wallpaper/bliss.jpg"), filepath.Join(prefix, "drive_c/windows/Web/Wallpaper/Bliss.jpg")},
		{filepath.Join(assets, "pictures/beach.bmp"), filepath.Join(pictures, "Default Pictures/beach.bmp")},
		{filepath.Join(assets, "pictures/beach.bmp"), filepath.Join(pictures, user+".bmp")}} {
		if pyshutil.IsFile(pair[0]) && !pyshutil.Exists(pair[1]) {
			must(os.MkdirAll(filepath.Dir(pair[1]), 0o777))
			must(pyshutil.CopyFile(pair[0], pair[1]))
		}
	}
	// XP's other wallpapers, under the names XP's setup gives them.
	for _, source := range pyshutil.Sorted(pyshutil.Glob(filepath.Join(assets, "web/wallpaper"), "*.jpg")) {
		target := filepath.Join(prefix, "drive_c/windows/Web/Wallpaper", filepath.Base(source))
		if filepath.Base(source) != "bliss.jpg" && !pyshutil.Exists(target) {
			must(os.MkdirAll(filepath.Dir(target), 0o777))
			must(pyshutil.CopyFile(source, target))
		}
	}
	// Fonts that a later extraction added (MS Mincho in Japanese XP's).
	fonts := filepath.Join(prefix, "drive_c/windows/Fonts")
	if pyshutil.IsDir(fonts) {
		for _, source := range pyshutil.Sorted(pyshutil.Glob(filepath.Join(assets, "fonts"), "*")) {
			if !pyshutil.Exists(filepath.Join(fonts, filepath.Base(source))) {
				must(pyshutil.CopyFile(source, filepath.Join(fonts, filepath.Base(source))))
			}
		}
	}
	// XP's system icons (IDI_APPLICATION and the message box icons) are read
	// from XP's user32.dll as data (Wine patch user32-external-xp-system-icons), under a name that is not taken
	// for the loaded user32.
	source, target := filepath.Join(assets, "resources/user32.dll"), filepath.Join(prefix, "drive_c/xp/res/user32-xp.dll")
	if pyshutil.IsFile(source) && !samefile.Same(source, target) {
		must(os.MkdirAll(filepath.Dir(target), 0o777))
		must(pyshutil.CopyFile(source, target))
	}
	// XP converts a JPEG wallpaper to Wallpaper1.bmp; without it, XP's desktop
	// switches to the HTML Active Desktop that this shell does not provide.
	// Display Properties' Windows XP theme (luna.theme) names
	// %WinDir%\web\wallpaper\Bliss.bmp, which XP's setup installs beside Bliss.jpg,
	// under the name of the XP's language (theme_wallpaper).
	jpeg := filepath.Join(prefix, "drive_c/windows/Web/Wallpaper/Bliss.jpg")
	var bitmaps []string
	for _, bitmap := range []string{filepath.Join(prefix, "drive_c/users", user, "AppData/Local/Microsoft/Wallpaper1.bmp"),
		filepath.Join(filepath.Dir(jpeg), ThemeWallpaper(assets))} {
		if !pyshutil.Exists(bitmap) {
			bitmaps = append(bitmaps, bitmap)
		}
	}
	converter := filepath.Join(winerun.Root(), ".local/bridge/wallpaper-convert.exe")
	if wine != "" && pyshutil.IsFile(jpeg) && pyshutil.IsFile(converter) && bitmaps != nil {
		env := winerun.Unset(winerun.Env(nil, "WINEPREFIX="+prefix, "WINEDEBUG=-all"), "WINEARCH")
		defer func() {
			// Do not leave a desktop started without the external shell flag.
			server := filepath.Join(filepath.Dir(wine), "wineserver")
			xputil.Run(env, false, 15*time.Second, server, "-k")
			xputil.Run(env, false, 15*time.Second, server, "-w")
		}()
		for _, bitmap := range bitmaps {
			must(os.MkdirAll(filepath.Dir(bitmap), 0o777))
			xputil.RunQuiet(env, false, 120*time.Second, wine, converter, winerun.WindowsPath(jpeg), winerun.WindowsPath(bitmap))
		}
	}
}

// XP's default user marks its special folders in desktop.ini, as read on the
// reference machine: [DeleteOnCopy] names a folder by its CSIDL while it keeps
// its created name, and [.ShellClassInfo] gives its icon and tip.
type entry struct {
	key, value string
	none       bool // the value is None
}
type section struct {
	name    string
	entries []entry
}
type specialFolder struct {
	relative string
	sections []section
}

func e(key, value string) entry { return entry{key: key, value: value} }
func eNone(key string) entry    { return entry{key: key, none: true} }

var specialFolders = func() []specialFolder {
	folders := []specialFolder{
		{"users/{user}/Pictures", []section{{"DeleteOnCopy", []entry{eNone("Owner"), e("Personalized", "39"), eNone("PersonalizedName")}},
			{".ShellClassInfo", []entry{e("InfoTip", "@Shell32.dll,-12688"),
				e("IconFile", `%SystemRoot%\system32\mydocs.dll`), e("IconIndex", "-101")}}}},
		{"users/{user}/Music", []section{{"DeleteOnCopy", []entry{eNone("Owner"), e("Personalized", "13"), eNone("PersonalizedName")}},
			{".ShellClassInfo", []entry{e("InfoTip", "@Shell32.dll,-12689"),
				e("IconFile", `%SystemRoot%\system32\SHELL32.dll`), e("IconIndex", "-237")}}}},
		{"users/{user}/AppData/Roaming/Microsoft/Windows/Recent",
			[]section{{".ShellClassInfo", []entry{e("InfoTip", "@Shell32.dll,-12692"), e("IconFile", `%SystemRoot%\system32\SHELL32.dll`),
				e("IconIndex", "-21"), e("LocalizedResourceName", "@shell32.dll,-12691")}}}},
		{"users/{user}/Favorites",
			[]section{{".ShellClassInfo", []entry{e("IconFile", `%SystemRoot%\system32\SHELL32.dll`), e("IconIndex", "-173"),
				e("LocalizedResourceName", "@shell32.dll,-12693")}}}},
		// Shared Documents, and the folders that are inside it on XP
		{"users/Public/Documents", []section{{".ShellClassInfo", []entry{e("LocalizedResourceName", "@shell32.dll,-21785")}}}},
		{"users/Public/Pictures", []section{{".ShellClassInfo", []entry{e("InfoTip", "@Shell32.dll,-12688"),
			e("IconFile", `%SystemRoot%\system32\mydocs.dll`), e("IconIndex", "-101"),
			e("LocalizedResourceName", "@shell32.dll,-28997")}}}},
		{"users/Public/Music", []section{{".ShellClassInfo", []entry{e("InfoTip", "@Shell32.dll,-12689"),
			e("IconFile", `%SystemRoot%\system32\SHELL32.dll`), e("IconIndex", "-237"),
			e("LocalizedResourceName", "@shell32.dll,-28995")}}}},
		{"users/Public/Videos", []section{{".ShellClassInfo", []entry{e("InfoTip", "@Shell32.dll,-12690"),
			e("IconFile", `%SystemRoot%\system32\SHELL32.dll`), e("IconIndex", "-238"),
			e("LocalizedResourceName", "@shell32.dll,-28996")}}}},
	}
	for _, root := range []string{"users/{user}/AppData/Roaming/", "ProgramData/"} {
		for _, m := range [][2]string{{"Microsoft/Windows/Start Menu", "@shell32.dll,-21786"},
			{"Microsoft/Windows/Start Menu/Programs", "@shell32.dll,-21782"},
			{"Microsoft/Windows/Start Menu/Programs/StartUp", `@%SystemRoot%\system32\shell32.dll,-21787`}} {
			folders = append(folders, specialFolder{root + m[0], []section{{".ShellClassInfo", []entry{e("LocalizedResourceName", m[1])}}}})
		}
	}
	return folders
}()

// hidden is whether Wine records the DOS hidden attribute of PATH.
func hidden(path string) bool {
	value, err := xattr.Get(path, "user.DOSATTRIB", true)
	if err != nil {
		return false
	}
	text := string(value)
	if i := strings.IndexByte(text, 0); i >= 0 {
		text = text[:i]
	}
	n, err := pyint.Parse(text, 16)
	if err != nil {
		return false
	}
	return n&2 != 0
}

// StageFolders gives the prefix's own special folders XP's names and icons.
// Only real directories inside the prefix are marked, never a link to the
// user's home, and a desktop.ini other than ours is kept as it is.
func StageFolders(prefix, wine string) {
	user := winerun.LoginName()
	mydocs := pyshutil.IsFile(filepath.Join(ShellSystem(prefix), "mydocs.dll"))
	var marked []string
	for _, f := range specialFolders {
		relative := strings.ReplaceAll(f.relative, "{user}", user)
		folder := filepath.Join(prefix, "drive_c", relative)
		ini := filepath.Join(folder, "desktop.ini")
		if !pyshutil.IsDir(folder) || pyshutil.IsSymlink(folder) || pyshutil.IsSymlink(ini) {
			continue
		}
		needsMydocs := false
		for _, s := range f.sections {
			for _, en := range s.entries {
				if !en.none && en.value != "" && strings.HasSuffix(en.value, "mydocs.dll") {
					needsMydocs = true
				}
			}
		}
		if needsMydocs && !mydocs {
			continue
		}
		var lines []string
		for _, s := range f.sections {
			lines = append(lines, "["+s.name+"]")
			for _, en := range s.entries {
				value := en.value
				if en.none || value == "" {
					if en.key == "Owner" {
						value = user
					} else {
						value = filepath.Base(folder)
					}
				}
				lines = append(lines, en.key+"="+value)
			}
		}
		content := strings.Join(lines, "\r\n") + "\r\n"
		if pyshutil.Exists(ini) {
			// Earlier versions left ours visible; repair only those.
			if hidden(ini) {
				continue
			}
			data, err := os.ReadFile(ini)
			must(err)
			must(asciiCheck(content))
			if string(data) != content {
				continue
			}
		} else {
			must(asciiCheck(content))
			must(os.WriteFile(ini, []byte(content), 0o666))
		}
		marked = append(marked, `C:\`+strings.ReplaceAll(relative, "/", `\`))
	}
	icon := filepath.Join(prefix, ".xp-mydocs-icon")
	if marked == nil && (!mydocs || pyshutil.IsFile(icon)) {
		return
	}
	env := winerun.Unset(winerun.Env(nil, "WINEPREFIX="+prefix, "WINEDEBUG=-all"), "WINEARCH")
	defer func() {
		server := filepath.Join(filepath.Dir(wine), "wineserver")
		xputil.Run(env, false, 15*time.Second, server, "-k")
		xputil.Run(env, false, 15*time.Second, server, "-w")
	}()
	// The shell reads desktop.ini only in system or read-only folders.
	for _, folder := range marked {
		xputil.RunQuiet(env, false, 120*time.Second, wine, "attrib", "+s", folder)
		// Wine's attrib applies only the last of several flags.
		for _, flag := range []string{"+h", "+s"} {
			xputil.RunQuiet(env, false, 120*time.Second, wine, "attrib", flag, folder+`\desktop.ini`)
		}
	}
	if mydocs {
		xputil.RunQuiet(env, false, 120*time.Second, append([]string{wine}, registry.ShellView([]string{
			"reg", "add", `HKCR\CLSID\{450D8FBA-AD25-11D0-98A8-0800361B1103}\DefaultIcon`,
			"/ve", "/t", "REG_EXPAND_SZ", "/d", `%SystemRoot%\system32\mydocs.dll,0`, "/f"})...)...)
		must(xputil.WriteText(icon, "1\n"))
	}
}

func asciiCheck(text string) error {
	for i, r := range text {
		if r > 0x7f {
			return fmt.Errorf("'ascii' codec can't encode character %q in position %d: ordinal not in range(128)", r, i)
		}
	}
	return nil
}

// Show Desktop in XP's Quick Launch: the names of XP's setup (shell.inf's
// ShowDesktop string of the Japanese, English and German media) and the command
// file's documented format. Its icon is XP Explorer's, whose fourth icon is
// Show Desktop's; "explorer.exe" would be Wine's own explorer.
var showDesktop = map[string]string{"ja": "デスクトップの表示.scf", "en": "Show Desktop.scf", "de": "Desktop anzeigen.scf"}
var showDesktopCommand = []string{"[Shell]", "Command=2", `IconFile=C:\xp\xp-explorer.exe,3`,
	"[Taskbar]", "Command=ToggleDesktop"}

// StageQuickLaunch makes XP's Quick Launch folder, with Show Desktop in it,
// as XP's setup makes it. Without the folder XP's taskbar cannot create the
// Quick Launch toolbar. Show Desktop is put only into a folder made here,
// so that a user's own choice of items stays.
func StageQuickLaunch(prefix string) {
	user := winerun.LoginName()
	folder := filepath.Join(prefix, "drive_c/users", user, "AppData/Roaming/Microsoft/Internet Explorer/Quick Launch")
	if pyshutil.Exists(folder) || pyshutil.IsSymlink(folder) {
		return
	}
	must(os.MkdirAll(folder, 0o777))
	filename, ok := showDesktop[Language(prefix)]
	if !ok {
		filename = showDesktop["en"]
	}
	must(os.WriteFile(filepath.Join(folder, filename), []byte(strings.Join(showDesktopCommand, "\r\n")+"\r\n"), 0o666))
}

// Main runs `w4w stage ARGS...` and returns the exit status.
func Main(args []string) int {
	defer samefile.Save()
	parser := argparse.New("w4w stage", description)
	parser.Positional("prefix", argparse.Arg{})
	parser.Option(argparse.Arg{}, "--wine")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	prefix, err := pypath.ResolveStrict(ns.String("prefix"))
	if err != nil {
		return exit.Report("w4w stage", err)
	}
	if !pyshutil.IsFile(filepath.Join(prefix, "xp-shell.json")) {
		return exit.Report("", exit.Fail("Not a dedicated XP prefix"))
	}
	samefile.Use(prefix)
	wine := ""
	if ns.IsSet("wine") { // a Path, true even when empty ('.')
		given := ns.String("wine")
		if given == "" {
			given = "."
		}
		wine, err = pypath.ResolveStrict(given)
		if err != nil {
			return exit.Report("w4w stage", err)
		}
		Prepare(prefix, wine)
	}
	if err := Stage(prefix, wine); err != nil {
		return exit.Report("w4w stage", err)
	}
	// XP Explorer's additions (`w4w extras`): IE6, Display Properties, DirectUser...
	if extras.State(prefix) != "" {
		extras.Stage(prefix)
	}
	StageMedia(prefix, wine)
	if wine != "" {
		StageFonts(prefix, wine)
	}
	StageQuickLaunch(prefix)
	if wine != "" {
		StageFolders(prefix, wine)
	}
	return 0
}
