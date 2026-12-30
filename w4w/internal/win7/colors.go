package win7

import (
	"bytes"
	"os"
	"path/filepath"
	"regexp"
	"strings"

	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

// windowColors is what the window manager of a new Windows 8.0, 8.1 and 10 has
// in the registry (read there): 8.0's and 8.1's is made from the default
// wallpaper, 10's is its theme's.
var windowColors = map[string]struct{ color, balance, blur int64 }{
	"win8":  {0xaf4ca0fe, 0x4e, 0xc},
	"win81": {0xaff6c34a, 0x4e, 0xc},
	"win10": {0xc40078d7, 0x59, 1},
}

// desktopColor is the background color of a new Windows 8.1 or 10 prefix.
const desktopColor = "0 99 177"

const colorsSection = "[Control Panel\\Colors]"

// windowColor sets the window color, unless there is one.
func (p *prefix) windowColor() {
	colors, ok := windowColors[windowsVersion]
	key := `Software\\Microsoft\\Windows\\DWM`
	if _, set := shellprefix.RegistryValues(filepath.Join(p.Path, "user.reg"), key)["ColorizationColor"]; !ok || set || shellVersion != "8" {
		return
	}
	dwm := `HKCU\Software\Microsoft\Windows\DWM`
	for _, value := range []struct {
		name string
		data int64
	}{{"ColorizationColor", colors.color}, {"ColorizationColorBalance", colors.balance},
		{"ColorizationAfterglow", colors.color}, {"ColorizationAfterglowBalance", 10},
		{"ColorizationBlurBalance", colors.blur}, {"EnableWindowColorization", 1}, {"ColorizationGlassAttribute", 1}} {
		p.regDword(dwm, value.name, value.data)
	}
	if windowsVersion == "win10" {
		p.Run("reg", "add", `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Accent`, "/v", "AccentPalette",
			"/t", "REG_BINARY", "/d", "A6D8FF0076B9ED00429CE3000078D700005A9E000042750000264200F7630C00", "/f")
	}
}

// userTheme gives a new Windows 8.1 or 10 desktop a theme of its own, the file
// that Windows itself writes once the user has changed something. Without
// Windows' licence policy, which Wine does not have, its shell keeps no
// wallpaper and shows the background color, which is black in the theme of the
// media; Windows 8.1 would also make the window color from that. The media's
// file stays as it is.
func (p *prefix) userTheme() {
	const current = "CurrentTheme"
	if (windowsVersion != "win81" && windowsVersion != "win10") || p.theme == "classic" {
		return
	}
	data, err := os.ReadFile(filepath.Join(p.Path, "drive_c/windows/resources/themes/aero.theme"))
	if err != nil {
		return
	}
	folder := pypath.Join("users", winerun.LoginName(), "AppData/Local/Microsoft/Windows/Themes")
	shellprefix.Must(os.MkdirAll(filepath.Join(p.Path, "drive_c", folder), 0o777))
	shellprefix.Must(os.WriteFile(filepath.Join(p.Path, "drive_c", folder, "Custom.theme"),
		customTheme(data, windowColors[windowsVersion].color), 0o644))
	p.reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Themes`, current,
		`C:\`+strings.ReplaceAll(folder, "/", `\`)+`\Custom.theme`)
	p.reg(`HKCU\Control Panel\Colors`, "Background", desktopColor)
	// as the file says: else the shell makes the color again, from no picture
	p.regDword(`HKCU\Control Panel\Desktop`, "AutoColorization", 0)
}

var themeColoring = regexp.MustCompile(`(?im)^(ThemeId|AutoColorization|ColorizationColor)=[^\r\n]*\r?\n`)

// customTheme is a media's theme file (cp1252) with the background and the window color.
func customTheme(data []byte, color int64) []byte {
	data = themeColoring.ReplaceAll(mediaTheme(data), nil)
	const styles = "[VisualStyles]\r\n"
	data = bytes.Replace(data, []byte(styles),
		[]byte(styles+"AutoColorization=0\r\nColorizationColor=0X"+strings.ToUpper(hex8(color))+"\r\n"), 1)
	return append(bytes.TrimRight(data, "\r\n"), "\r\n\r\n"+colorsSection+"\r\nBackground="+desktopColor+"\r\n"...)
}

// mediaTheme is a theme file without the background color that win4wine added
// to it until VERSION 29.
func mediaTheme(data []byte) []byte {
	if cut := bytes.Index(data, []byte("\r\n\r\n"+colorsSection+"\r\nBackground="+desktopColor)); cut >= 0 {
		return append(data[:cut:cut], "\r\n"...)
	}
	return data
}

func hex8(value int64) string {
	const digits = "0123456789abcdef"
	out := make([]byte, 8)
	for i := range out {
		out[i] = digits[value>>(28-4*i)&15]
	}
	return string(out)
}

// restoreTheme puts the media's theme file back where win4wine had changed it,
// and gives a desktop that still has that theme one of its own.
func (p *prefix) restoreTheme(assets string) {
	path := filepath.Join(p.Path, "drive_c/windows/resources/themes/aero.theme")
	data, err := os.ReadFile(path)
	if err == nil && len(mediaTheme(data)) != len(data) {
		source := filepath.Join(assets, "themes/aero.theme")
		original, err := os.ReadFile(source)
		if err != nil {
			original = mediaTheme(data)
		}
		shellprefix.Must(os.Remove(path))
		shellprefix.Must(os.WriteFile(path, original, 0o644))
	}
	key := `Software\\Microsoft\\Windows\\CurrentVersion\\Themes`
	theme := shellprefix.RegistryValues(filepath.Join(p.Path, "user.reg"), key)["CurrentTheme"]
	if strings.HasSuffix(strings.ToLower(strings.Trim(theme, `"`)), `\\resources\\themes\\aero.theme`) {
		p.userTheme()
	}
}

// classicColors is whether a Vista prefix with a visual style has the colors
// of Windows Classic, which its first logon left there: until VERSION 29 the
// setup that the logon runs came after them.
func classicColors(p *prefix) bool {
	user := filepath.Join(p.Path, "user.reg")
	return shellVersion == "vista" && p.theme != "classic" &&
		shellprefix.RegistryValues(user, `Software\\Microsoft\\Windows\\CurrentVersion\\ThemeManager`)["ThemeActive"] == `"1"` &&
		shellprefix.RegistryValues(user, `Control Panel\\Colors`)["ButtonFace"] == `"212 208 200"`
}
