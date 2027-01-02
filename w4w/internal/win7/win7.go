// Package win7 is `w4w win7`: create and stage
// a dedicated 64-bit (WoW64) prefix for Windows 7's shell, switch its theme
// or give programs Wine's shell DLLs back.
package win7

import (
	"bytes"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strconv"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/cli"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/setuptool"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

const description = `Create and stage a dedicated 64-bit (WoW64) prefix for Windows 7's shell (experimental).

  w4w win7 create ASSETS PREFIX [--home HOME] [--wine WINE]
  w4w win7 stage PREFIX [--wine WINE]
  w4w win7 builtin PREFIX PROGRAM... [--undo] [--wine WINE]

ASSETS is the output of w4w extract-win7 (the image's language decides the
prefix's: Japanese or English).

Windows 7's x64 explorer runs as C:\w7\w7-explorer.exe, a 64-bit process.
Its shell DLLs are kept in C:\w7\native and placed in system32, each with
its MUI file in the language's folder (system32\ja-JP\shell32.dll.mui), as
Windows 7 keeps them; Wine reads MUI files (patch ntdll-mui-files). Windows 7's Common
Controls 6 is C:\w7\comctl32.dll, beside the shell (patch ntdll-external-win7-comctl32); Wine's own
assembly stays every other program's. The files are placed as they are on
the media, under the names the prefix uses. Every program of the prefix gets
the DLLs that a file dialog needs (DllOverrides native,builtin: Windows
applications open and save files with Windows 7's dialogs), and only
w7-explorer.exe the rest (AppDefaults). Wine's own programs keep Wine's DLLs,
and "builtin" gives them back to other programs that do not work with
Windows 7's.
DLLs that the shell only reads for their strings and icons (imageres) are
placed in system32 without overrides. The registry gets what the components
of these files register (their manifests, w4w manifests), not the
registry of an installed Windows.

The session runs "stage" before each start: a Wine update of the prefix
(wineboot -u, from a newer wine.inf) replaces DLLs and rewrites
registrations that Windows 7's shell reads, such as the name of Computer.
`

func create(assets, dest, home, wine, theme string) {
	assets = files.ResolveExisting(assets)
	dest = files.Resolve(dest)
	home = files.ResolveExisting(home)
	if files.Exists(dest) {
		panic(exit.Fail("Refusing existing prefix: %s", dest))
	}
	bridge := filepath.Join(winerun.Root(), ".local/bridge")
	for _, tool := range []string{"theme-fonts.exe", "theme-settings.exe", "wallpaper-convert.exe", "user-profile.exe"} {
		if !files.IsFile(filepath.Join(bridge, tool)) {
			panic(exit.Fail("Run bridge-wm/build.sh first: missing %s", tool))
		}
	}
	media := jsonfile.Read(filepath.Join(assets, "media.json"))
	lang, ui := jsonfile.String(media, "lang"), jsonfile.String(media, "ui_language")
	p := newPrefix(dest, wine, lang)
	shellprefix.Must(os.MkdirAll(filepath.Dir(dest), 0o777))
	p.UpdateWine(shellprefix.Call{Timeout: 900 * time.Second, Env: winerun.Env(p.Env, "WINEARCH=win64")})
	// The update is Wine's own first one, which may go on after wineboot.
	p.ServerRun("-w", 900*time.Second)
	if !files.IsDir(filepath.Join(dest, "drive_c/windows/syswow64")) {
		panic(exit.Fail("Expected a 64-bit prefix: use the WoW64 build of the patched Wine"))
	}
	c := filepath.Join(dest, "drive_c")
	nativeDir := filepath.Join(c, "w7/native")
	shellprefix.Must(os.MkdirAll(nativeDir, 0o777))
	user := winerun.LoginName()
	func() {
		defer p.stop()
		p.copy(filepath.Join(assets, "shell/explorer.exe"), filepath.Join(assets, "shell", ui, "explorer.exe.mui"),
			filepath.Join(c, "w7/w7-explorer.exe"))
		for _, name := range native {
			p.copy(filepath.Join(assets, "system32", name+".dll"), filepath.Join(assets, "system32", ui, name+".dll.mui"),
				filepath.Join(nativeDir, name+".dll"))
		}
		p.copy(filepath.Join(assets, "system32", proxySource+".dll"), filepath.Join(assets, "system32", ui, proxySource+".dll.mui"),
			filepath.Join(nativeDir, proxyName+".dll"))
		for _, name := range resources {
			p.copy(filepath.Join(assets, "system32", name+".dll"), filepath.Join(assets, "system32", ui, name+".dll.mui"),
				filepath.Join(p.system(), name+".dll"))
		}
		wow64Files(p, assets, ui)
		shellOnlyFiles(p, assets)
		classicStyle(p, assets)
		p.copy(filepath.Join(assets, "sxs/comctl32.dll"), filepath.Join(assets, "sxs", ui, "comctl32.dll.mui"),
			filepath.Join(c, "w7/comctl32.dll"))
		systemIcons(dest, assets)
		notepadStrings(dest, assets)
		for _, font := range files.List(filepath.Join(assets, "fonts")) {
			files.Copy(font, filepath.Join(c, "windows/Fonts", filepath.Base(font)))
		}
		themeFiles(p.Path, assets)
		files.CopyTree(filepath.Join(assets, "pictures"), filepath.Join(c, "ProgramData/Microsoft/User Account Pictures"))
		wallpaper := filepath.Join(c, "windows/Web/Wallpaper/Windows/img0.jpg")
		shellprefix.Must(os.MkdirAll(filepath.Dir(wallpaper), 0o777))
		files.Copy(filepath.Join(assets, "web/img0.jpg"), wallpaper)
		themes := filepath.Join(c, "users", user, "AppData/Roaming/Microsoft/Windows/Themes")
		shellprefix.Must(os.MkdirAll(themes, 0o777))
		p.Run(filepath.Join(bridge, "wallpaper-convert.exe"), windowsPath(wallpaper),
			windowsPath(filepath.Join(themes, "TranscodedWallpaper.bmp")))
		startMenu(p, assets, user)
		quickLaunch(p, assets, user)
		shellprefix.Must(os.Symlink(home, filepath.Join(dest, "dosdevices/h:")))
		p.timed(600, "regedit", "/s", windowsPath(filepath.Join(assets, "registry.reg")))
		p.wow64Registry(assets)
		p.wait()
		settings(p)
		p.wait()
		p.theme = theme
		appearance(p)
	}()
	p.placeFiles()
	func() {
		defer p.stop()
		userProfile(p, user)
		profileFoldersINI(p, user)
	}()
	shellprefix.MarkFolders(dest)
	update := strings.TrimSpace(shellprefix.ReadText(filepath.Join(dest, ".update-timestamp")))
	shellprefix.WriteText(filepath.Join(dest, ".w7-registry-version"), fmt.Sprintf("%d %s\n", VERSION, update))
	stageRegistrations(p)
	config := jsonfile.Object{"assets": assets, "home": home, "wine": p.Wine, "lang": lang, "edition": media["edition"], "theme": theme}
	shellprefix.WriteText(filepath.Join(dest, marker), jsonfile.Text(config))
	fmt.Printf("Prefix ready: %s\n", dest)
}

func stageRegistrations(p *prefix) {
	defer p.stop()
	p.registrations()
}

// setTheme switches an existing prefix to Windows 7 Basic or Windows Classic.
func setTheme(path, theme, wine string) {
	config := jsonfile.Read(filepath.Join(path, marker))
	if wine == "" {
		wine = sessionWine(path)
	}
	if wine == "" {
		wine = jsonfile.String(config, "wine")
	}
	p := newPrefix(path, wine, jsonfile.StringOr(config, "lang", "ja"))
	p.theme = theme
	if session := sessionEnviron(path); session != nil {
		p.live = true
		p.Env = winerun.Env(session, "WINEDEBUG=-all")
	}
	func() {
		defer p.stop()
		// The first Wine program in a prefix of another Wine build has Wine
		// update it (setup.sh sets the theme before the stage): once.
		if !p.live && shellprefix.WineOutdated(p.Path, p.Wine) {
			p.UpdateWine(shellprefix.Call{Timeout: 900 * time.Second})
		}
		p.wallpaper()
		appearance(p)
	}()
	config["theme"] = theme
	shellprefix.WriteText(filepath.Join(path, marker), jsonfile.Text(config))
}

// sessionEnviron is the environment of this user's Windows 7 shell running
// in the prefix at PATH, or nil.
func sessionEnviron(path string) []string {
	uid := uint32(os.Getuid())
	for _, proc := range files.List("/proc") {
		name := filepath.Base(proc)
		if _, err := strconv.Atoi(name); err != nil {
			continue
		}
		info, err := os.Stat(proc)
		if err != nil {
			continue
		}
		if st, ok := info.Sys().(*syscall.Stat_t); !ok || st.Uid != uid {
			continue
		}
		comm, err := os.ReadFile(filepath.Join(proc, "comm"))
		if err != nil || strings.TrimSpace(string(comm)) != "w7-explorer.exe" {
			continue
		}
		environ, err := os.ReadFile(filepath.Join(proc, "environ"))
		if err != nil {
			continue
		}
		items := bytes.Split(environ, []byte{0})
		found := false
		for _, it := range items {
			if string(it) == "WINEPREFIX="+path {
				found = true
			}
		}
		if found {
			var env []string
			for _, it := range items {
				if bytes.Contains(it, []byte("=")) {
					env = append(env, string(it))
				}
			}
			return env
		}
	}
	return nil
}

// windowsFonts tells whether the prefix has Windows 7's Tahoma.
func windowsFonts(dest string) bool {
	return files.IsFile(filepath.Join(dest, "drive_c/windows/Fonts/tahoma.ttf"))
}

// copyFonts copies the extracted fonts that the prefix does not have yet.
func copyFonts(dest, assets string) {
	fonts := filepath.Join(dest, "drive_c/windows/Fonts")
	for _, font := range files.Glob(filepath.Join(assets, "fonts"), "*") {
		name := filepath.Base(font)
		if !files.Exists(filepath.Join(fonts, name)) && !files.Exists(filepath.Join(fonts, strings.ToLower(name))) {
			files.Copy(font, filepath.Join(fonts, name))
		}
	}
}

// inputLanguages seeds the user's input languages from the Linux keyboard layouts, once.
func inputLanguages(p *prefix, assets string) {
	program := filepath.Join(winerun.Root(), ".local/bridge/keyboard")
	if !files.IsFile(filepath.Join(assets, "settings/input.dll")) || !files.IsFile(program) {
		return
	}
	if _, ok := shellprefix.RegistryValues(filepath.Join(p.Path, "user.reg"), `Software\\Win4Wine\\Profile`)["KeyboardLayout"]; ok {
		return
	}
	defer p.stop()
	_, err := winerun.Run(winerun.Opts{}, program, "seed", p.Path, "--wine", p.Wine)
	shellprefix.Must(err)
}

// registerFonts lists Windows 7's fonts under their names in the registry's Fonts key.
func registerFonts(p *prefix, assets string) {
	namesPath := filepath.Join(assets, "fonts.json")
	if !files.IsFile(namesPath) {
		return
	}
	fonts := filepath.Join(p.Path, "drive_c/windows/Fonts")
	registered := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"), fontsKey)
	all := jsonfile.Read(namesPath)
	var missing [][2]string
	for file := range all {
		name := jsonfile.String(all, file)
		if _, ok := registered[name]; files.IsFile(filepath.Join(fonts, file)) && !ok {
			missing = append(missing, [2]string{file, name})
		}
	}
	if len(missing) == 0 {
		return
	}
	defer p.stop()
	for _, m := range missing {
		p.reg(`HKLM\`+strings.ReplaceAll(fontsKey, `\\`, `\`), m[1], m[0])
	}
}

// fontsCurrent tells whether Japanese text still falls back to the right fonts.
func fontsCurrent(dest, lang string) bool {
	if lang != "ja" {
		return true
	}
	links := shellprefix.RegistryValues(filepath.Join(dest, "system.reg"),
		`Software\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink`)
	if windowsFonts(dest) {
		for _, kv := range fontLinks {
			first, _, _ := strings.Cut(kv[1], `\0`)
			if !strings.Contains(strings.ToUpper(links[kv[0]]), strings.ToUpper(first)) {
				return false
			}
		}
		return true
	}
	for _, face := range oldFontLinks {
		if !strings.Contains(links[face], "MEIRYO") {
			return false
		}
	}
	return true
}

// fontsSettled tells whether the fonts need no update before this login. In a
// session of another locale than the prefix's Wine clears the font links at
// each start, and an update here would only be undone, at every login.
func fontsSettled(dest, lang string) bool {
	return shellprefix.OtherLocale(locales[lang]) || fontsCurrent(dest, lang)
}

// mtime is the time of the file's last change in whole seconds.
func mtime(info os.FileInfo) string {
	t := info.ModTime()
	sec := t.Unix()
	if sec < 0 && t.Nanosecond() > 0 {
		sec++
	}
	return strconv.FormatInt(sec, 10)
}

func stage(dest, wine string) {
	samefile.Use(dest)
	defer samefile.Save()
	config := jsonfile.Read(filepath.Join(dest, marker))
	if wine == "" {
		wine = jsonfile.String(config, "wine")
	}
	p := newPrefix(dest, wine, jsonfile.StringOr(config, "lang", "ja"))
	inf := filepath.Join(p.WineRoot(), "share/wine/wine.inf")
	timestamp := filepath.Join(dest, ".update-timestamp")
	version := filepath.Join(dest, ".w7-registry-version")
	current := ""
	if files.IsFile(timestamp) {
		current = strings.TrimSpace(shellprefix.ReadText(timestamp))
	}
	wineCurrent := false
	if info, err := os.Stat(inf); err == nil && info.Mode().IsRegular() {
		wineCurrent = current == mtime(info)
	}
	if !wineCurrent {
		// Before any other Wine program, which would start an update by itself.
		fmt.Println("Updating the Windows 7 shell prefix to this Wine")
		func() {
			defer p.stop()
			p.UpdateWine(shellprefix.Call{Timeout: 900 * time.Second})
		}()
	}
	var applied []string
	if files.IsFile(version) {
		applied = strings.Fields(shellprefix.ReadText(version))
	}
	assets, _ := config["assets"].(string)
	haveAssets := assets != ""
	englishFolders(p)
	if haveAssets {
		assets = filepath.Clean(assets)
		systemIcons(dest, assets)
		notepadStrings(dest, assets)
		copyFonts(dest, assets)
		controlsStrings(p, assets)
		startPanelDefaults(p, assets)
		devices(p, assets)
		tray(p, assets)
		sounds(p, assets)
		pointerSchemes(p, assets)
		apps(p, assets)
		gadgets(p, assets, setuptool.Gadgets())
		settingsDialogs(p, assets)
		licenses(p, assets)
		registerFonts(p, assets)
		inputLanguages(p, assets)
		network(p, assets)
		branding(p, assets)
		classicStyle(p, assets)
		themeFiles(dest, assets)
		taskbarPins(p)
		countryTheme(p, assets)
		if !files.Exists(filepath.Join(dest, ".w7-quick-launch")) && files.IsDir(filepath.Join(assets, "quicklaunch")) {
			func() {
				defer p.stop()
				quickLaunch(p, assets, winerun.LoginName())
			}()
		}
		if shellOnlyFiles(p, assets) {
			p.placeFiles()
			func() {
				defer p.stop()
				markFolders(p, winerun.LoginName())
			}()
		}
	}
	accounts(p)
	shellprefix.MarkFolders(dest)
	versionString := strconv.Itoa(VERSION)
	if wineCurrent && len(applied) == 2 && applied[0] == versionString && applied[1] == current && fontsSettled(dest, p.Lang) {
		p.placeFiles()
		return
	}
	fmt.Println("Updating the Windows 7 shell prefix")
	firstIsVersion := len(applied) > 0 && applied[0] == versionString
	number, numbered := shellprefix.AppliedVersion(applied)
	func() {
		defer p.stop()
		if !firstIsVersion && haveAssets {
			if !(numbered && number >= 7) {
				p.wow64Registry(assets)
			}
			wow64Files(p, assets, uiLanguage(assets))
			p.overrides()
			zoneNames(p, assets)
		}
		p.registrations()
		if haveAssets && (!wineCurrent || !firstIsVersion) {
			p.proxies(assets)
		}
		if numbered && number < 9 {
			appearance(p)
		}
		if numbered && number < 10 {
			effects(p)
		}
	}()
	p.placeFiles()
	if numbered && number < 14 {
		func() {
			defer p.stop()
			userProfile(p, winerun.LoginName())
			profileFoldersINI(p, winerun.LoginName())
		}()
	}
	if numbered && number < 17 {
		func() {
			defer p.stop()
			markFolders(p, winerun.LoginName())
		}()
	}
	if numbered && number < 27 {
		// Once: Windows 7 seeds the list of frequently used programs at
		// the next logon, now that it finds them (englishFolders) and
		// shows the list (Wine patch kernelbase-xp-shell-module-alias).
		func() {
			defer p.stop()
			p.Try("reg", "delete", `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`, "/v", "StartMenuInit", "/f")
		}()
	}
	current = ""
	if files.IsFile(timestamp) {
		current = strings.TrimSpace(shellprefix.ReadText(timestamp))
	}
	temp := version + ".tmp"
	shellprefix.WriteText(temp, fmt.Sprintf("%d %s\n", VERSION, current))
	shellprefix.Must(os.Rename(temp, version))
}

// sessionWine is the Wine of the session that uses the prefix at PATH (its session.json), or "".
func sessionWine(path string) string {
	for _, config := range files.Glob(filepath.Join(shellprefix.Home(), ".config/win4wine"), "*.json") {
		session, _ := jsonfile.Load[struct{ Wine, Prefix string }](config)
		if session.Wine != "" && files.Resolve(session.Prefix) == path {
			return session.Wine
		}
	}
	return ""
}

// Main runs `w4w win7 create|theme|stage|builtin ...` and returns the exit status.
func Main(args []string) int {
	command, args := cli.Command("w4w win7", description, args, "create", "theme", "stage", "builtin")
	themes := []string{"basic", "classic"}
	if command == "create" {
		fs := cli.New("w4w win7 create", "ASSETS PREFIX", description)
		home := fs.String("home", shellprefix.Home(), "the folder that H: shows")
		wine := fs.String("wine", winerun.EnvOr("WINE", "wine"), "the patched Wine")
		theme := cli.Choice(fs, "theme", "basic", "Windows 7 Basic or Windows Classic", themes...)
		given := cli.Parse(fs, args, 2, 2)
		create(given[0], given[1], *home, *wine, *theme)
		return 0
	}
	arguments, least, most := "PREFIX", 1, 1
	switch command {
	case "theme":
		arguments, least, most = "PREFIX basic|classic", 2, 2
	case "builtin":
		arguments, least, most = "PREFIX PROGRAM.exe...", 2, -1
	}
	fs := cli.New("w4w win7 "+command, arguments, description)
	wineOption := fs.String("wine", "", "the Wine to use (default: the prefix's)")
	undo := new(bool)
	if command == "builtin" {
		undo = fs.Bool("undo", false, "give the programs Windows 7's DLLs again instead of Wine's")
	}
	given := cli.Parse(fs, args, least, most)
	if command == "theme" && !slices.Contains(themes, given[1]) {
		cli.Fail(fs, "no such theme: "+given[1])
	}
	path, wine := files.ResolveExisting(given[0]), *wineOption
	if !files.IsFile(filepath.Join(path, marker)) {
		return exit.Report("", exit.Fail("Not a Windows 7 shell prefix"))
	}
	switch command {
	case "theme":
		setTheme(path, given[1], wine)
	case "builtin":
		config := jsonfile.Read(filepath.Join(path, marker))
		if wine == "" {
			wine = sessionWine(path)
		}
		if wine == "" {
			wine = jsonfile.String(config, "wine")
		}
		pr := newPrefix(path, wine, jsonfile.StringOr(config, "lang", "ja"))
		for _, program := range given[1:] {
			program = strings.ToLower(program)
			if strings.ContainsAny(program, `\/`) || !strings.HasSuffix(program, ".exe") {
				return exit.Report("", exit.Fail("Expected the name of an executable, such as app.exe: %s", program))
			}
			pr.builtin(program, *undo)
		}
	case "stage":
		stage(path, wine)
	}
	return 0
}
