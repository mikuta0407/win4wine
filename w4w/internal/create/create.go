// Package create is `w4w create`, the port of prefix/create.py: a
// dedicated 64-bit (WoW64) prefix from locally extracted XP files. migrate
// calls Create, as migrate.py imported create.
//
//	w4w create ASSETS PREFIX [--home HOME] [--wine WINE]
package create

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/etree"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pyshutil"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/registry"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/stage"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xputil"
)

const description = "Create a dedicated 64-bit (WoW64) prefix from locally extracted XP files."

func must(err error) { xputil.Must(err) }

// Create is create(assets, dest, home, wine). WINE is the program as given
// (a name on PATH or a path); xp-shell.json records it so.
func Create(assets, dest, home, wine string) error {
	var err error
	if assets, err = pypath.ResolveStrict(assets); err != nil {
		panic(err)
	}
	if dest, err = pypath.Resolve(dest); err != nil {
		panic(err)
	}
	if home, err = pypath.ResolveStrict(home); err != nil {
		panic(err)
	}
	if pyshutil.Exists(dest) {
		return exit.Fail("Refusing existing prefix: %s", dest)
	}
	found := wine
	if !strings.Contains(wine, "/") {
		if p, err := exec.LookPath(wine); err == nil {
			found = p
		}
	}
	winePath, err := pypath.ResolveStrict(found)
	if err != nil {
		panic(err)
	}
	lib := filepath.Join(filepath.Dir(filepath.Dir(winePath)), "lib/wine")
	for _, arch := range []string{"i386-windows", "x86_64-windows"} {
		if !pyshutil.IsFile(filepath.Join(lib, arch, "win4wine-controls.dll")) {
			return exit.Fail("Build the patched WoW64 Wine first: missing self-built themed controls modules")
		}
	}
	themeHelper := filepath.Join(winerun.Root(), ".local/bridge/theme-settings.exe")
	if !pyshutil.IsFile(themeHelper) {
		return exit.Fail("Run bridge-wm/build.sh first: missing self-built theme settings helper")
	}
	text, err := xputil.ReadText(filepath.Join(assets, "manifest.json"))
	must(err)
	records, err := pyjson.Loads([]byte(text))
	must(err)
	if !truthy(records) || !pyshutil.IsFile(filepath.Join(assets, "windows/explorer.exe")) {
		return exit.Fail("Incomplete XP assets")
	}
	for _, name := range []string{"browselc.dll", "shdoclc.dll"} {
		if !pyshutil.IsFile(filepath.Join(assets, "system32", name)) {
			return exit.Fail("Missing %s: re-extract your local XP media", name)
		}
	}
	// The prefix takes the media's language.
	language, err := media.Language(assets)
	if err != nil {
		return err
	}
	var needed []string
	if language == "ja" {
		needed = append(needed, "fonts/msgothic.ttc")
	}
	for _, name := range append(needed, "themes/Luna/luna.msstyles") {
		if !pyshutil.IsFile(filepath.Join(assets, name)) {
			return exit.Fail("Missing %s: re-extract local media for the classic baseline", name)
		}
	}
	must(os.MkdirAll(filepath.Dir(dest), 0o777))
	// The XP shell runs as a 32-bit process; 64-bit applications use Wine's own DLLs.
	// Wine names the prefix's folders and sets its code page from the Unix
	// locale, which is the session's (session.json "locale").
	locale, ok := media.Locales[language]
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(language)))
	}
	env := winerun.Env(nil, "WINEPREFIX="+dest, "WINEARCH=win64", "LANG="+locale, "LC_ALL="+locale,
		"WINEDLLOVERRIDES=mscoree,mshtml=;uxtheme=b", "WINEDEBUG="+getenv("WINEDEBUG", "-all"))
	run := func(args ...string) error {
		xputil.Run(env, true, 0, append([]string{wine}, registry.ShellView(args)...)...)
		return nil
	}
	exists := func(key, name string) bool {
		return xputil.RunQuiet(env, false, 0, append([]string{wine},
			registry.ShellView([]string{"reg", "query", key, "/v", name})...)...) == 0
	}
	server := filepath.Join(filepath.Dir(winePath), "wineserver")
	// Disable optional runtime installers: never obtain Microsoft binaries.
	must(run("wineboot", "-u"))
	// A new prefix also runs Wine's own initial wineboot, which may still be
	// writing the 32-bit system directory; wait until every process ends.
	xputil.Run(env, true, 0, server, "-w")
	system := stage.ShellSystem(dest)
	if filepath.Base(system) != "syswow64" {
		return exit.Fail("Expected a 64-bit prefix: use the WoW64 build of the patched Wine")
	}
	xp := filepath.Join(dest, "drive_c/xp")
	must(os.Mkdir(xp, 0o777))
	for _, t := range stage.ControlsTargets(dest, winePath) {
		must(pyshutil.CopyFile(filepath.Join(t.Lib, "win4wine-controls.dll"), filepath.Join(t.Dir, "win4wine-controls.dll")))
	}
	must(pyshutil.CopyFile(filepath.Join(assets, "windows/explorer.exe"), filepath.Join(xp, "xp-explorer.exe")))
	native := filepath.Join(xp, "native")
	must(os.Mkdir(native, 0o777))
	for _, dll := range pyshutil.Glob(filepath.Join(assets, "system32"), "*.dll") {
		must(pyshutil.CopyFile(dll, filepath.Join(native, filepath.Base(dll))))
	}
	for _, font := range pyshutil.Glob(filepath.Join(assets, "fonts"), "*") {
		must(pyshutil.CopyFile(font, filepath.Join(dest, "drive_c/windows/Fonts", filepath.Base(font))))
	}
	if pyshutil.Exists(filepath.Join(assets, "themes")) {
		must(pyshutil.CopyTree(filepath.Join(assets, "themes"), filepath.Join(dest, "drive_c/windows/Resources/Themes"), true))
	}
	for _, manifest := range pyshutil.Rglob(filepath.Join(assets, "sxs"), "controls.man") {
		root, err := etree.Parse(manifest)
		must(err)
		identity := root.Find("{urn:schemas-microsoft-com:asm.v1}assemblyIdentity")
		dll := filepath.Join(filepath.Dir(manifest), "comctl32.dll")
		if identity == nil || !pyshutil.IsFile(dll) {
			continue
		}
		arch, _ := identity.Get("processorArchitecture")
		name, _ := identity.Get("name")
		if arch != "x86" || name != "Microsoft.Windows.Common-Controls" {
			continue
		}
		version, ok := identity.Get("version")
		if !ok {
			panic(fmt.Errorf("KeyError: 'version'"))
		}
		if version == "6.0.0.0" {
			continue // Prefer the SP3 assembly; avoid an exact-version legacy match.
		}
		for _, ch := range version {
			if !strings.ContainsRune("0123456789.", ch) {
				return exit.Fail("Invalid SxS version")
			}
		}
		assemblyName := "x86_microsoft.windows.common-controls_6595b64144ccf1df_" + version + "_none_deadbeef"
		assembly := filepath.Join(dest, "drive_c/windows/winsxs", assemblyName)
		must(os.MkdirAll(assembly, 0o777))
		must(pyshutil.CopyFile(dll, filepath.Join(assembly, "comctl32.dll")))
		// Native XP toolbars depend on private messages absent from builtin controls.
		if version == "6.0.2600.5512" {
			must(pyshutil.CopyFile(dll, filepath.Join(xp, "comctl32.dll")))
		}
		must(pyshutil.CopyFile(manifest, filepath.Join(filepath.Dir(assembly), "manifests", assemblyName+".manifest")))
	}
	must(os.Symlink(home, filepath.Join(dest, "dosdevices/h:")))
	// Preserve Wine's generated namespace registrations. Add only explicit XP settings.
	reg := func(key, name, value string, kind ...string) {
		k := "REG_SZ"
		if len(kind) > 0 {
			k = kind[0]
		}
		must(run("reg", "add", key, "/v", name, "/t", k, "/d", value, "/f"))
	}
	reg(`HKCU\Software\Wine`, "Version", "winxp")
	for _, dll := range []string{"mscoree", "mshtml"} {
		reg(`HKCU\Software\Wine\DllOverrides`, dll, "")
	}
	for _, dll := range []string{"shell32", "shdocvw", "browseui", "shlwapi", "comctl32", "linkinfo", "browselc", "shdoclc"} {
		reg(`HKCU\Software\Wine\DllOverrides`, dll, "builtin")
		reg(`HKCU\Software\Wine\AppDefaults\xp-explorer.exe\DllOverrides`, dll, "native")
		must(pyshutil.CopyFile(filepath.Join(native, dll+".dll"), filepath.Join(system, dll+".dll")))
	}
	reg(`HKCU\Software\Wine\DllOverrides`, "win4wine-controls", "builtin")
	must(registry.Install(run, exists, language))
	must(registry.InstallClassicFonts(run, exists, language))
	// Let the font's GASP policy apply to synthetic bold/italic too. This is a
	// prefix-wide Wine setting; preserve any existing explicit preference.
	if !exists(`HKCU\Software\Wine\Fonts`, "AntialiasFakeBoldOrItalic") {
		reg(`HKCU\Software\Wine\Fonts`, "AntialiasFakeBoldOrItalic", "N")
	}
	reg(`HKCU\Software\Wine\X11 Driver`, "Managed", "Y")
	reg(`HKCU\Software\Wine\X11 Driver`, "Decorated", "N")
	for _, suffix := range []string{"Shell Folders", "User Shell Folders"} {
		reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\`+suffix, "Personal", `H:\`)
	}
	// Restore Wine's saved classic metrics too; ThemeActive alone leaves Luna's
	// taller caption metrics installed after wineboot's default theme.
	xputil.Run(winerun.Env(env, "WIN4WINE_EXTERNAL_SHELL=1"), true, 0, wine, themeHelper, "classic-initialize")
	reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Policies\Explorer`, "NoSimpleStartMenu", "1", "REG_DWORD")
	reg(`HKCU\Control Panel\Desktop`, "LogPixels", "96", "REG_DWORD")
	reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`, "WebView", "0", "REG_DWORD")
	// The profile follows this Wine update of the prefix (see stage.py).
	update, err := xputil.ReadText(filepath.Join(dest, ".update-timestamp"))
	must(err)
	must(xputil.WriteText(filepath.Join(dest, ".xp-registry-version"), fmt.Sprintf("%d %s\n", registry.Version, pystr.Strip(update))))
	config := pyjson.NewObject("assets", assets, "home", home, "wine", wine, "profile", "shell", "language", language)
	must(xputil.WriteText(filepath.Join(dest, "xp-shell.json"), pyjson.DumpsIndent(config, 2)+"\n"))
	// The running wineserver keeps the system DLLs it mapped at its start as
	// KnownDlls: Wine's own shell32 and shlwapi, not the XP ones copied above.
	// Let it end, so the next program (the Start menu setting) gets XP's.
	xputil.Run(env, true, 0, server, "-w")
	fmt.Printf("Prefix ready: %s\n", dest)
	return nil
}

// truthy is Python's bool() of a JSON value.
func truthy(v any) bool {
	switch x := v.(type) {
	case nil:
		return false
	case bool:
		return x
	case string:
		return x != ""
	case []any:
		return len(x) > 0
	case *pyjson.Object:
		return len(x.Keys()) > 0
	case float64:
		return x != 0
	case int64:
		return x != 0
	}
	return true
}

func getenv(name, def string) string {
	if v, ok := os.LookupEnv(name); ok {
		return v
	}
	return def
}

// Home is Path.home().
func Home() string {
	if h := os.Getenv("HOME"); h != "" {
		return h
	}
	h, _ := os.UserHomeDir()
	return h
}

// Main runs `w4w create ARGS...` and returns the exit status.
func Main(args []string) int {
	defer samefile.Save()
	parser := argparse.New("w4w create", description)
	parser.Positional("assets", argparse.Arg{})
	parser.Positional("prefix", argparse.Arg{})
	parser.Option(argparse.Arg{Default: Home()}, "--home")
	parser.Option(argparse.Arg{Default: getenv("WINE", "wine")}, "--wine")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	return exit.Report("w4w create", Create(ns.String("assets"), ns.String("prefix"), ns.String("home"), ns.String("wine")))
}
