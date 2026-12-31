// Package display is `w4w display`: set
// classic/Luna, the Start menu, the DPI and the font smoothing of a
// dedicated prefix; only what is given changes.
package display

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"

	"win4wine/w4w/internal/cli"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/stage"
	"win4wine/w4w/internal/winerun"
)

const description = `Set classic/Luna, the Start menu, the DPI and the font smoothing of a dedicated prefix; only what is given changes.

Restart the session afterwards.`

// blissPath is the bitmap of Bliss that luna.theme names, in the XP's language
// (`w4w stage` makes it). Not the user's Wallpaper1.bmp unless there is no
// other: XP writes there what it makes of any JPEG chosen as wallpaper.
func blissPath(prefix string) string {
	names := []string{"Bliss.bmp"}
	if o, err := jsonfile.Load[jsonfile.Object](filepath.Join(prefix, "xp-shell.json")); err == nil {
		if v, ok := o["assets"]; ok {
			if assets, ok := v.(string); ok {
				names = []string{stage.ThemeWallpaper(assets), "Bliss.bmp"}
			}
		}
	}
	for _, name := range names {
		if files.IsFile(filepath.Join(prefix, "drive_c/windows/Web/Wallpaper", name)) && (ascii(name) || utf8Locale()) {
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

// Main runs `w4w display [--theme ...] [--menu ...] [--dpi N] [--scaling ... [--program FILE]] [--font-rendering ...] [--font-smoothing ...]`.
func Main(args []string) int {
	fs := cli.New("w4w display", "", description)
	themeOption := cli.Choice(fs, "theme", "", "the desktop's look", "classic", "luna")
	menuOption := cli.Choice(fs, "menu", "", "Start menu layout, independent of theme", "classic", "xp")
	dpi := ""
	fs.Func("dpi", "96, 120, 144, 192 or any value from 19 to 480", func(s string) error {
		// XP offers 96 (normal) and 120 (large); its custom setting takes 20% to 500% of 96.
		n, err := strconv.Atoi(s)
		if err != nil || n < 19 || n > 480 {
			return errors.New("DPI must be between 19 and 480, as XP allows")
		}
		dpi = strconv.Itoa(n)
		return nil
	})
	renderingOption := cli.Choice(fs, "font-rendering", "", "prefix-wide Wine synthetic bold/italic antialiasing policy", "xp", "wine")
	smoothingOption := cli.Choice(fs, "font-smoothing", "",
		"XP's screen font smoothing (Display Properties, Effects): standard, the default, or ClearType", "standard", "cleartype")
	scalingOption := cli.Choice(fs, "scaling", "",
		"stretching of the programs that do not follow the DPI: auto (the default), off, or on (with --program)", "auto", "off", "on")
	program := fs.String("program", "", "the program that --scaling is for, such as game.exe; without it, all")
	cli.Parse(fs, args, 0, 0)
	theme, menu, rendering, smoothing := *themeOption, *menuOption, *renderingOption, *smoothingOption

	if os.Getenv("WINEPREFIX") == "" {
		return exit.Report("", exit.Fail("WINEPREFIX is not set"))
	}
	prefix := files.ResolveExisting(os.Getenv("WINEPREFIX"))
	reactos := files.IsFile(filepath.Join(prefix, "reactos-shell.json"))
	win7 := files.IsFile(filepath.Join(prefix, "win7-shell.json"))
	win2k := files.IsFile(filepath.Join(prefix, "win2k-shell.json"))
	if !reactos && !win7 && !win2k && !files.IsFile(filepath.Join(prefix, "xp-shell.json")) {
		return exit.Report("", exit.Fail("Not a dedicated XP prefix"))
	}
	if reactos && (theme != "" || menu != "" || smoothing != "") {
		return exit.Report("", exit.Fail("The ReactOS shell has the classic look and Start menu only; give --dpi alone"))
	}
	if win7 && (theme != "" || menu != "" || smoothing != "") {
		return exit.Report("", exit.Fail("The Windows 7 shell has its own look, Start menu and ClearType; give --dpi alone"))
	}
	if win2k && (theme != "" || menu != "" || smoothing != "" || rendering != "") {
		return exit.Report("", exit.Fail("For a Windows 2000 prefix, give --dpi alone"))
	}
	scaling := *scalingOption
	if *program != "" && scaling == "" {
		return exit.Report("", exit.Fail("--program needs --scaling"))
	}
	if scaling == "on" && *program == "" {
		return exit.Report("", exit.Fail("--scaling on needs --program: the shell itself would be blurred"))
	}
	if theme == "luna" && !files.IsFile(filepath.Join(prefix, "drive_c/windows/Resources/Themes/Luna/luna.msstyles")) {
		return exit.Report("", exit.Fail("Luna must be extracted from your local XP media first"))
	}
	root := winerun.Root()
	themeHelper := filepath.Join(root, ".local/bridge/theme-settings.exe")
	if theme != "" && !files.IsFile(themeHelper) {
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
		helper := filepath.Join(root, ".local/bridge/menu-settings.exe")
		if !files.IsFile(helper) {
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
	if scaling != "" {
		// As Windows' "Disable display scaling on high DPI settings" does (Wine
		// takes the file's name, and the default value for all programs).
		const layers = `HKCU\Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers`
		value := []string{"/ve"}
		if *program != "" {
			value = []string{"/v", (*program)[strings.LastIndexAny(*program, `/\`)+1:]}
		}
		switch scaling {
		case "auto": // reg fails where there is none
			if _, err := winerun.Run(winerun.Opts{Env: env, Quiet: true}, append([]string{wine, "reg", "delete", layers, "/f"}, value...)...); err != nil {
				panic(err)
			}
		case "off":
			run(env, append([]string{wine, "reg", "add", layers, "/t", "REG_SZ", "/d", "~ HIGHDPIAWARE", "/f"}, value...)...)
		case "on":
			run(env, append([]string{wine, "reg", "add", layers, "/t", "REG_SZ", "/d", "~ DPIUNAWARE", "/f"}, value...)...)
		}
	}
	if smoothing != "" {
		// What XP's Display Properties write (SPI_SETFONTSMOOTHING and
		// SPI_SETFONTSMOOTHINGTYPE): ClearType with XP's RGB order. The shell's
		// session reads them when it starts (Wine patch win32u-external-cleartype, session/dpi.c).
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
