// Package display is `w4w display`: set
// classic/Luna, the Start menu, the DPI and the font smoothing of a
// dedicated prefix; only what is given changes.
package display

import (
	"fmt"
	"os"
	"strconv"
	"strings"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/stage"
	"win4wine/w4w/internal/winerun"
)

const description = `Set classic/Luna, the Start menu, the DPI and the font smoothing of a dedicated prefix; only what is given changes.

Restart the session afterwards.`

func isFile(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}

// blissPath is the bitmap of Bliss that luna.theme names, in the XP's language
// (`w4w stage` makes it). Not the user's Wallpaper1.bmp unless there is no
// other: XP writes there what it makes of any JPEG chosen as wallpaper.
func blissPath(prefix string) string {
	names := []string{"Bliss.bmp"}
	if o, err := pyjson.LoadObject(pypath.Join(prefix, "xp-shell.json")); err == nil {
		if v, ok := o.Get("assets"); ok {
			if assets, ok := v.(string); ok {
				names = []string{stage.ThemeWallpaper(assets), "Bliss.bmp"}
			}
		}
	}
	for _, name := range names {
		if isFile(pypath.Join(prefix, "drive_c/windows/Web/Wallpaper", name)) && (ascii(name) || utf8Locale()) {
			return `C:\windows\Web\Wallpaper\` + name
		}
	}
	return `C:\users\` + winerun.LoginName() + `\AppData\Local\Microsoft\Wallpaper1.bmp`
}

func ascii(text string) bool {
	return !strings.ContainsFunc(text, func(r rune) bool { return r > 0x7e })
}

// utf8Locale is whether Wine takes a program's arguments as UTF-8.
func utf8Locale() bool {
	for _, name := range []string{"LC_ALL", "LC_CTYPE", "LANG"} {
		if value := strings.ToLower(os.Getenv(name)); value != "" {
			return strings.Contains(value, "utf-8") || strings.Contains(value, "utf8")
		}
	}
	return false
}

// Main runs `w4w display [--theme ...] [--menu ...] [--dpi N] [--font-rendering ...] [--font-smoothing ...]`.
func Main(args []string) int {
	parser := argparse.New("w4w display", description)
	parser.Option(argparse.Arg{Choices: []string{"classic", "luna"}}, "--theme")
	parser.Option(argparse.Arg{Choices: []string{"classic", "xp"}, Help: "Start menu layout, independent of theme"}, "--menu")
	parser.Option(argparse.Arg{
		Help:     "96, 120, 144, 192 or any value from 19 to 480",
		TypeName: "dpi",
		// XP offers 96 (normal) and 120 (large); its custom setting takes 20% to 500% of 96.
		Type: func(s string) (any, error) {
			n, err := pyint.Parse(s, 10)
			if err != nil {
				return nil, err
			}
			if n < 19 || n > 480 {
				return nil, &argparse.TypeError{Msg: "DPI must be between 19 and 480, as XP allows"}
			}
			return strconv.FormatInt(n, 10), nil
		}}, "--dpi")
	parser.Option(argparse.Arg{Choices: []string{"xp", "wine"},
		Help: "Prefix-wide Wine synthetic bold/italic antialiasing policy"}, "--font-rendering")
	parser.Option(argparse.Arg{Choices: []string{"standard", "cleartype"},
		Help: "XP's screen font smoothing (Display Properties, Effects): standard, the default, or ClearType"}, "--font-smoothing")
	args2, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	theme, menu, dpi := args2.String("theme"), args2.String("menu"), args2.String("dpi")
	rendering, smoothing := args2.String("font_rendering"), args2.String("font_smoothing")

	winePrefix, ok := os.LookupEnv("WINEPREFIX")
	if !ok {
		panic(fmt.Errorf("KeyError: 'WINEPREFIX'"))
	}
	prefix, err := pypath.ResolveStrict(winePrefix)
	if err != nil {
		panic(err)
	}
	reactos := isFile(pypath.Join(prefix, "reactos-shell.json"))
	win7 := isFile(pypath.Join(prefix, "win7-shell.json")) || isFile(pypath.Join(prefix, "vista-shell.json")) ||
		isFile(pypath.Join(prefix, "win8-shell.json")) || isFile(pypath.Join(prefix, "win81-shell.json")) ||
		isFile(pypath.Join(prefix, "win10-shell.json")) || isFile(pypath.Join(prefix, "win1507-shell.json"))
	// Those that run as Windows 2000's, with their WIN4WINE_SHELL_VERSION (session/shells.c)
	version := ""
	for _, older := range [][2]string{{"nt4", "nt4"}, {"winme", "me"}, {"win98", "98"}, {"win95", "95"}, {"nt351", "nt351"},
		{"wfw311", "wfw311"}, {"win211", "win211"}, {"win101", "win101"}} {
		if isFile(pypath.Join(prefix, older[0]+"-shell.json")) {
			version = older[1]
		}
	}
	win2k := version != "" || isFile(pypath.Join(prefix, "win2k-shell.json"))
	if !reactos && !win7 && !win2k && !isFile(pypath.Join(prefix, "xp-shell.json")) {
		return exit.Report("", exit.Fail("Not a dedicated XP prefix"))
	}
	if reactos && (theme != "" || menu != "" || smoothing != "") {
		return exit.Report("", exit.Fail("The ReactOS shell has the classic look and Start menu only; give --dpi alone"))
	}
	if win7 && (theme != "" || menu != "" || smoothing != "") {
		return exit.Report("", exit.Fail("The Windows 7, Vista and 8 shells have their own look, Start menu and ClearType; give --dpi alone"))
	}
	if win2k && (theme != "" || menu != "" || smoothing != "" || rendering != "") {
		return exit.Report("", exit.Fail("For a prefix of Windows 2000 or an older one, give --dpi alone"))
	}
	if theme == "luna" && !isFile(pypath.Join(prefix, "drive_c/windows/Resources/Themes/Luna/luna.msstyles")) {
		return exit.Report("", exit.Fail("Luna must be extracted from your local XP media first"))
	}
	root := winerun.Root()
	themeHelper := pypath.Join(root, ".local/bridge/theme-settings.exe")
	if theme != "" && !isFile(themeHelper) {
		return exit.Report("", exit.Fail("Build bridge-wm before selecting a theme"))
	}
	wine := os.Getenv("WINE")
	if _, ok := os.LookupEnv("WINE"); !ok {
		wine = "wine"
	}
	env := winerun.Env(nil, "WINEDLLOVERRIDES=explorer,shell32,shdocvw,browseui,shlwapi,uxtheme=b;mscoree,mshtml=")
	if win2k {
		env = winerun.Env(env, "WIN4WINE_EXTERNAL_SHELL=1", "WIN4WINE_SHELL=win2k")
	}
	if version != "" {
		env = winerun.Env(env, "WIN4WINE_SHELL_VERSION="+version)
	}
	run := func(e []string, cmd ...string) {
		if _, err := winerun.Run(winerun.Opts{Env: e, Check: true}, cmd...); err != nil {
			panic(err)
		}
	}
	reg := func(key, name, value, kind string) {
		run(env, wine, "reg", "add", key, "/v", name, "/t", kind, "/d", value, "/f")
	}
	// The first Wine program in a prefix of another Wine build has Wine
	// update it (setup.sh changes the settings before the stage): once.
	if shellprefix.WineOutdated(prefix, wine) {
		if err := shellprefix.UpdateWine(prefix, wine, func(args ...string) error {
			run(env, append([]string{wine}, args...)...)
			return nil
		}); err != nil {
			panic(err)
		}
	}
	if rendering != "" {
		value := "Y"
		if rendering == "xp" {
			value = "N"
		}
		reg(`HKCU\Software\Wine\Fonts`, "AntialiasFakeBoldOrItalic", value, "REG_SZ")
	}
	if menu != "" {
		helper := pypath.Join(root, ".local/bridge/menu-settings.exe")
		if !isFile(helper) {
			return exit.Report("", exit.Fail("Build bridge-wm before selecting a Start menu"))
		}
		classic := "0"
		if menu == "classic" {
			classic = "1"
		}
		reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Policies\Explorer`, "NoSimpleStartMenu", classic, "REG_DWORD")
		// n,b: in a 64-bit prefix Wine starts the 32-bit helper through the 64-bit
		// start.exe, which has no native shell32 and must keep the builtin one.
		menuEnv := winerun.Env(env, "WINEDLLOVERRIDES=shell32,shlwapi=n,b;explorer=b;mscoree,mshtml=")
		run(menuEnv, wine, helper, menu)
	}
	if dpi != "" {
		reg(`HKCU\Control Panel\Desktop`, "LogPixels", dpi, "REG_DWORD")
		// Where XP keeps it, and its Display Properties shows it (Settings, Advanced).
		reg(`HKLM\System\CurrentControlSet\Hardware Profiles\Current\Software\Fonts`, "LogPixels", dpi, "REG_DWORD")
		reg(`HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontDPI`, "LogPixels", dpi, "REG_DWORD")
	}
	if smoothing != "" {
		// What XP's Display Properties write (SPI_SETFONTSMOOTHING and
		// SPI_SETFONTSMOOTHINGTYPE): ClearType with XP's RGB order. The shell's
		// session reads them when it starts (Wine patch 0062, session/dpi.c).
		desktop := `HKCU\Control Panel\Desktop`
		reg(desktop, "FontSmoothing", "2", "REG_SZ")
		kind := "1"
		if smoothing == "cleartype" {
			kind = "2"
		}
		reg(desktop, "FontSmoothingType", kind, "REG_DWORD")
		reg(desktop, "FontSmoothingOrientation", "1", "REG_DWORD")
	}
	if theme != "" {
		run(winerun.Env(env, "WIN4WINE_EXTERNAL_SHELL=1"), wine, themeHelper, theme)
		// The wallpaper of XP's themes: none over the classic theme's blue-grey
		// (Windows Classic.theme), Bliss with Windows XP's (luna.theme).
		wallpaper := ""
		if theme != "classic" {
			wallpaper = blissPath(prefix)
		}
		reg(`HKCU\Control Panel\Desktop`, "Wallpaper", wallpaper, "REG_SZ")
		reg(`HKCU\Control Panel\Desktop`, "WallpaperStyle", "2", "REG_SZ")
		reg(`HKCU\Control Panel\Desktop`, "TileWallpaper", "0", "REG_SZ")
	}
	fmt.Println("Display settings saved. Restart the dedicated Wine session to apply.")
	return 0
}
