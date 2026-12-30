// Package win2k is `w4w win2k`: create or
// stage a dedicated 64-bit (WoW64) prefix for Windows 2000's shell.
//
// ASSETS comes from `w4w extract-win2k`. Windows 2000's explorer runs as
// C:\win2k\w2k-explorer.exe, a 32-bit process; it loads Windows 2000's
// shell DLLs, which are placed in syswow64 (several are KnownDlls, so the
// explorer's own directory is not searched). The prefix keeps Wine's DLLs
// for every other program (DllOverrides builtin) and gives w2k-explorer.exe
// the native ones (AppDefaults). Windows 2000 has no visual styles and no
// side-by-side assemblies: its Common Controls are version 5.81, in
// syswow64 like the rest of the shell family. The session runs "stage"
// before each start: a Wine update of the prefix replaces the DLLs and the
// shell's registrations, and Wine rewrites the font links when the prefix
// starts under another locale.
package win2k

import (
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"
	"unicode"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

const description = `Create or stage a dedicated 64-bit (WoW64) prefix for Windows 2000's shell.

  w4w win2k create ASSETS PREFIX [--home DIR] [--wine WINE] [--lang ja|en]
  w4w win2k stage PREFIX [--wine WINE]

ASSETS comes from w4w extract-win2k. Windows 2000's explorer runs as
C:\win2k\w2k-explorer.exe, a 32-bit process; it loads Windows 2000's shell
DLLs, which are placed in syswow64 (several are KnownDlls, so the explorer's
own directory is not searched). The prefix keeps Wine's DLLs for every other
program (DllOverrides builtin) and gives w2k-explorer.exe the native ones
(AppDefaults), as w4w create does for XP's explorer and w4w reactos
for ReactOS's. Windows 2000 has no visual styles and no side-by-side
assemblies: its Common Controls are version 5.81, in syswow64 like the rest
of the shell family. The session runs "stage" before each start: a Wine
update of the prefix replaces the DLLs and the shell's registrations, and
Wine rewrites the font links when the prefix starts under another locale.`

// Main runs `w4w win2k create|stage ...`.
func Main(args []string) int {
	parser := argparse.New("w4w win2k", description)
	commands := parser.Subparsers("command", true)
	home, _ := os.UserHomeDir()
	if h, ok := os.LookupEnv("HOME"); ok {
		home = h
	}
	wine, ok := os.LookupEnv("WINE")
	if !ok {
		wine = "wine"
	}
	p := commands.AddParser("create", "")
	p.Positional("assets", argparse.Arg{})
	p.Positional("prefix", argparse.Arg{})
	p.Option(argparse.Arg{Default: home}, "--home")
	p.Option(argparse.Arg{Default: wine}, "--wine")
	p.Option(argparse.Arg{Choices: []string{"en", "ja"}, Default: "en"}, "--lang")
	p = commands.AddParser("stage", "")
	p.Positional("prefix", argparse.Arg{})
	p.Option(argparse.Arg{}, "--wine")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	if ns.String("command") == "create" {
		create(pypath.Clean(ns.String("assets")), pypath.Clean(ns.String("prefix")),
			pypath.Clean(ns.String("home")), ns.String("wine"), ns.String("lang"))
		return 0
	}
	path, err := pypath.ResolveStrict(pypath.Clean(ns.String("prefix")))
	must(err)
	if !isFile(filepath.Join(path, marker)) {
		return exit.Report("", exit.Fail("Not a Windows 2000 shell prefix"))
	}
	stage(path, ns.String("wine"))
	return 0
}

func create(assets, dest, home, wine, lang string) {
	var err error
	assets, err = pypath.ResolveStrict(assets)
	must(err)
	dest, err = pypath.Resolve(dest)
	must(err)
	home, err = pypath.ResolveStrict(home)
	must(err)
	if exists(dest) {
		panic(exit.Fail("Refusing existing prefix: %s", dest))
	}
	media := object(loadJSON(filepath.Join(assets, "media.json")), "media")
	checkAssets(assets, "") // H59: refuse an incomplete extract up front
	p := newPrefix(dest, wine, lang)
	mkdirs(filepath.Dir(dest))
	p.updateWine(runOpts{timeout: 900 * time.Second, env: winerun.Env(p.env, "WINEARCH=win64")})
	// A new prefix's own first update may still be writing the 32-bit
	// system directory. The first update's wine.inf install is
	// single-threaded registry work: on the test VM it ran for minutes, so
	// the wait gets the same 900 seconds the wineboot step itself allows.
	p.wait(900 * time.Second)
	if !isDir(p.system()) {
		panic(exit.Fail("Expected a 64-bit prefix: use the WoW64 build of the patched Wine"))
	}
	w2k := filepath.Join(dest, "drive_c/win2k")
	native := filepath.Join(w2k, "native")
	must(os.MkdirAll(filepath.Dir(native), 0o777))
	must(os.Mkdir(native, 0o777))
	copyFile(filepath.Join(assets, "windows/explorer.exe"), filepath.Join(w2k, "w2k-explorer.exe"))
	for _, name := range append(append([]string{}, shellDlls...), extraDlls...) {
		copyFile(filepath.Join(assets, "system32", name+".dll"), filepath.Join(native, name+".dll"))
	}
	// The genuine user32.dll is data only: Wine's user32 reads the system
	// icons (the Start flag among them) from it there, never loading it.
	res := filepath.Join(w2k, "res")
	if err := os.Mkdir(res, 0o777); err != nil && !isDir(res) {
		panic(err)
	}
	copyFile(filepath.Join(assets, "resources/user32.dll"), filepath.Join(res, "user32-win2k.dll"))
	// The control panel applets and the logon screen saver are not the
	// shell's, but a Windows 2000 desktop has them in its system directory.
	var applets []string
	for _, stem := range cpls {
		applets = append(applets, stem+".cpl")
	}
	for _, name := range append(applets, "logon.scr") {
		source := filepath.Join(assets, "cpl", name)
		if isFile(source) {
			copyFile(source, filepath.Join(p.system(), name))
			// Stashed as well, so stage() can place them into prefixes this
			// version did not create.
			copyFile(source, filepath.Join(native, name))
		}
	}
	for _, name := range append(append([]string{}, cplDlls...), panelDlls...) {
		source := filepath.Join(assets, "system32", name+".dll")
		if isFile(source) {
			copyFile(source, filepath.Join(p.system(), name+".dll"))
			copyFile(source, filepath.Join(native, name+".dll"))
		}
	}
	fontsDir := filepath.Join(dest, "drive_c/windows/Fonts")
	for _, name := range []string{"tahoma.ttf", "tahomabd.ttf"} {
		copyFile(filepath.Join(assets, "fonts", name), filepath.Join(fontsDir, name))
	}
	if lang == "ja" {
		copyFile(filepath.Join(assets, "fonts/msgothic.ttc"), filepath.Join(fontsDir, "msgothic.ttc"))
	}
	// Wine has a Marlett of its own; Windows 2000's has the glyphs its menus use.
	copyFile(filepath.Join(assets, "fonts/marlett.ttf"), filepath.Join(fontsDir, "w2k-marlett.ttf"))
	quickLaunch(dest)
	must(os.Symlink(home, filepath.Join(dest, "dosdevices/h:")))
	func() {
		defer p.stop()
		p.sz(`HKCU\Software\Wine`, "Version", "win2000")
		for _, suffix := range []string{"Shell Folders", "User Shell Folders"} {
			p.sz(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\`+suffix, "Personal", `H:\`)
		}
		p.sz(`HKCU\Software\Wine\X11 Driver`, "Managed", "Y")
		p.sz(`HKCU\Software\Wine\X11 Driver`, "Decorated", "N")
		p.reg(`HKCU\Control Panel\Desktop`, "LogPixels", "96", "REG_DWORD")
		p.wait(120 * time.Second)
		healApplets(dest, assets)
		p.placeFiles()
		stageComponents(dest, assets)
		p.registrations(assets)
		p.webview(assets, true, false)
		p.linuxConsole(assets)
		p.shortcuts(assets)
		p.desktopPatterns(assets)
		p.deactivateTheme(true)
		p.appearance()
	}()
	checkAssets(assets, "")   // H59: no completion on an incomplete extract
	checkAssets(assets, dest) // Verify placement before either completion record
	p.seedQuickLaunch()
	update := pystr.Strip(readText(filepath.Join(dest, ".update-timestamp")))
	writeFile(filepath.Join(dest, ".w2k-registry-version"), []byte(fmt.Sprintf("%d %s\n", Version, update)))
	extractVersion, ok := media.Get("extract_version")
	if !ok {
		panic(fmt.Errorf("KeyError: 'extract_version'"))
	}
	config := pyjson.NewObject("assets", assets, "home", home, "wine", p.wine, "lang", lang,
		"extract_version", extractVersion)
	writeFile(filepath.Join(dest, marker), []byte(pyjson.DumpsIndent(config, 2)+"\n"))
	fmt.Printf("Prefix ready: %s\n", dest)
}

// localeCurrent is locale_current: whether Wine's fonts are still set up
// for the prefix's language. Wine rewrites the font links when the prefix
// starts under other code pages, its record of which is
// HKCU\Software\Wine\Fonts "Codepages". The next start in the prefix's own
// locale rewrites them again to Wine's, so the links themselves are
// checked too.
func localeCurrent(dest, lang string) bool {
	fonts := registryValues(filepath.Join(dest, "user.reg"), `Software\\Wine\\Fonts`)
	codepages, ok := codepages[lang]
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(lang)))
	}
	if v, ok := fonts["Codepages"]; !ok || v != `"`+codepages+`"` {
		return false
	}
	if lang == "ja" {
		links := registryValues(filepath.Join(dest, "system.reg"),
			`Software\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink`)
		for _, face := range linkedFonts {
			if !strings.Contains(links[face], "MSGOTHIC") {
				return false
			}
		}
	}
	return true
}

// legacyCommonFolders is legacy_common_folders: Wine can repopulate its
// Public folders without changing the prefix version.
func legacyCommonFolders(dest string) bool {
	registry := filepath.Join(dest, "system.reg")
	for _, root := range []string{`Software`, `Software\\Wow6432Node`} {
		folders := registryValues(registry, root+`\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders`)
		for _, name := range []string{"Common Desktop", "Common AppData"} {
			if strings.HasPrefix(pystr.Lower(folders[name]), `"c:\\users\\public\\`) {
				return true
			}
		}
	}
	return false
}

// isDigit is str.isdigit().
func isDigit(s string) bool {
	if s == "" {
		return false
	}
	for _, r := range s {
		if !unicode.IsDigit(r) && !unicode.Is(unicode.No, r) {
			return false
		}
	}
	return true
}

func stage(dest, wineArg string) {
	samefile.Use(dest)
	defer samefile.Save()
	config := object(loadJSON(filepath.Join(dest, marker)), "config")
	wine := wineArg
	if wine == "" {
		v, ok := config.Get("wine")
		if !ok {
			panic(fmt.Errorf("KeyError: 'wine'"))
		}
		wine = pyStr(v)
	}
	lang := "en"
	if v, ok := config.Get("lang"); ok {
		lang = pyStr(v)
	}
	p := newPrefix(dest, wine, lang)
	inf := filepath.Join(filepath.Dir(filepath.Dir(p.wine)), "share/wine/wine.inf")
	timestamp := filepath.Join(dest, ".update-timestamp")
	version := filepath.Join(dest, ".w2k-registry-version")
	current := ""
	if isFile(timestamp) {
		current = pystr.Strip(readText(timestamp))
	}
	wineCurrent := false
	if info, err := os.Stat(inf); err == nil && info.Mode().IsRegular() {
		mtime := info.ModTime()
		seconds := mtime.Unix()
		if seconds < 0 && mtime.Nanosecond() > 0 {
			seconds++ // int() truncates toward zero
		}
		wineCurrent = current == strconv.FormatInt(seconds, 10)
	}
	var applied []string
	if isFile(version) {
		applied = pystr.Fields(readText(version))
	}
	assetsValue, ok := config.Get("assets")
	if !ok {
		panic(fmt.Errorf("KeyError: 'assets'"))
	}
	assets := pypath.Clean(pyStr(assetsValue))
	checkAssets(assets, "") // H59: every stage, before any change
	if !wineCurrent {
		// Before any other Wine program, which would start an update by itself.
		defer p.stop()
		p.updateWine(runOpts{timeout: 900 * time.Second})
		p.wait(120 * time.Second)
	}
	quickLaunch(dest)
	overrides := registryValues(filepath.Join(dest, "user.reg"), `Software\\Wine\\DllOverrides`)
	if overrides["desk.cpl"] == `"builtin"` {
		p.sz(`HKCU\Software\Wine\DllOverrides`, "desk.cpl", "native")
	}
	// Prefixes created before the system icons were staged lack the data
	// file Wine's user32 reads them from; the assets still have it.
	resIcon := filepath.Join(dest, "drive_c/win2k/res/user32-win2k.dll")
	if !isFile(resIcon) {
		source := assets + "/resources/user32.dll"
		if isFile(source) {
			mkdirs(filepath.Dir(resIcon))
			copyFile(source, resIcon)
		}
	}
	healApplets(dest, assets)
	// An earlier stage mirrored the system directory's rundll32.exe into the
	// windows directory because applet launching checked that exact path
	// and failed without it. The check was the genuine shell32 launcher
	// reading Wine's planted SharedDir value (see registrations()); with the
	// value deleted the launcher finds the system directory's copy, as on a
	// genuine install. Remove a mirror an earlier stage left (identified by
	// content: it is a copy of the prefix's own rundll32).
	rundll := filepath.Join(dest, "drive_c/windows/rundll32.exe")
	rundllSource := filepath.Join(dest, "drive_c/windows/syswow64/rundll32.exe")
	if isFile(rundll) && isFile(rundllSource) && sameFile(rundllSource, rundll) {
		must(os.Remove(rundll))
	}
	if wineCurrent && len(applied) == 2 && applied[0] == strconv.Itoa(Version) && applied[1] == current &&
		(shellprefix.OtherLocale(locales[lang]) || localeCurrent(dest, lang)) {
		// Nothing changed, but a first wineboot or an update may have replaced files.
		p.placeFiles()
		// The session's own prefix update makes them as well.
		dropVistaFolders(filepath.Join(dest, "drive_c/Documents and Settings"), winerun.LoginName())
		if legacyCommonFolders(dest) {
			fmt.Println("Restoring the Windows 2000 common profile folders")
			func() {
				defer p.stop()
				p.profileLayout()
			}()
		}
		stageComponents(dest, assets)
		p.webview(assets, false, false)
		p.desktopPatterns(assets)
		checkAssets(assets, "")   // H59, as in create()
		checkAssets(assets, dest) // Check actual installed locations
		return
	}
	fmt.Println("Updating the Windows 2000 shell prefix")
	defer p.stop()
	p.placeFiles()
	stageComponents(dest, assets)
	// Prefixes recorded by version 20 or earlier were planted with a
	// StartMenuLogoff value a genuine install does not have (its Start menu
	// shows no logoff item). Delete it once; the version record this stage
	// leaves behind keeps it from running again.
	if len(applied) > 0 && isDigit(applied[0]) && pyint.Must(applied[0], 10) < 21 {
		p.runUnchecked("reg", "delete", `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`,
			"/v", "StartMenuLogoff", "/f")
	}
	p.registrations(assets)
	p.webview(assets, false, true)
	p.linuxConsole(assets)
	p.shortcuts(assets)
	p.desktopPatterns(assets)
	checkAssets(assets, "")   // H59, as in create()
	checkAssets(assets, dest) // Check actual installed locations
	current = ""
	if isFile(timestamp) {
		current = pystr.Strip(readText(timestamp))
	}
	replaceText(version, fmt.Sprintf("%d %s\n", Version, current))
}
