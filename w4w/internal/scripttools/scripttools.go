// Package scripttools holds the small jobs the shell scripts used to do with
// inline Python: reading a value from a JSON file, writing the session
// settings, the greeter's DPI, the extended attribute probe, and the
// extractors' versions.
package scripttools

import (
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract9x"
	"win4wine/w4w/internal/extractnt4"
	"win4wine/w4w/internal/extractwfw"
	"win4wine/w4w/internal/extractwin2"
	"win4wine/w4w/internal/extractwin2k"
	"win4wine/w4w/internal/extractwin7"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/xattr"
)

func usage(format string) *exit.Error {
	return &exit.Error{Code: 2, Msg: "usage: " + format}
}

// show prints a JSON value as Python's print() does for strings and numbers.
func show(v any) {
	if s, ok := v.(string); ok {
		fmt.Println(s)
		return
	}
	fmt.Println(pyjson.Dumps(v))
}

// JSONGet is `w4w json-get FILE KEY [DEFAULT]`: the value of KEY in the JSON
// object in FILE, or DEFAULT when KEY is missing. A missing or broken FILE,
// or a missing KEY without DEFAULT, is status 1.
func JSONGet(args []string) int {
	if len(args) != 2 && len(args) != 3 {
		panic(usage("w4w json-get FILE KEY [DEFAULT]"))
	}
	object, err := pyjson.LoadObject(args[0])
	if err != nil {
		panic(exit.Fail("%s: %v", args[0], err))
	}
	if value, ok := object.Get(args[1]); ok {
		show(value)
	} else if len(args) == 3 {
		fmt.Println(args[2])
	} else {
		panic(exit.Fail("%s: no %q", args[0], args[1]))
	}
	return 0
}

func writeConfig(path string, settings *pyjson.Object) {
	if err := os.WriteFile(path, []byte(pyjson.DumpsIndent(settings, 2)+"\n"), 0o644); err != nil {
		panic(exit.Fail("%v", err))
	}
}

// SessionConfig is `w4w session-config FILE WINE PREFIX SHELL LOCALE [AERO]`, what
// scripts/setup.sh writes for the session: a new FILE with these settings,
// or an existing one with its Wine and locale brought up to date (a new
// prefix may be made with another Wine, or in another language). AERO, true
// or false, turns desktop composition (glass) on or off; without it, it stays.
func SessionConfig(args []string) int {
	if len(args) != 5 && (len(args) != 6 || args[5] != "true" && args[5] != "false") {
		panic(usage("w4w session-config FILE WINE PREFIX SHELL LOCALE [true|false]"))
	}
	aero := len(args) == 6 && args[5] == "true"
	path, wine, prefix, shell, locale := args[0], args[1], args[2], args[3], args[4]
	if _, err := os.Stat(path); err != nil {
		if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
			panic(exit.Fail("%v", err))
		}
		settings := pyjson.NewObject("wine", wine, "prefix", prefix, "locale", locale)
		if strings.HasPrefix(locale, "ja") {
			settings.Set("input_method", "fcitx5")
		}
		switch shell {
		case "reactos", "win7", "vista", "win8", "win81", "win10", "win1507", "win2k", "nt4", "winme", "win98", "win95", "nt351", "wfw311", "win211", "win101":
			settings.Set("shell", shell)
			settings.Set("cursor_theme", "win4wine-"+shell)
		}
		if aero {
			settings.Set("aero", true)
		}
		writeConfig(path, settings)
		fmt.Printf("Wrote %s\n", path)
		return 0
	}
	settings, err := pyjson.LoadObject(path)
	if err != nil {
		panic(exit.Fail("%s: %v", path, err))
	}
	var changes []string
	if value, ok := settings.Get("wine"); !ok || value != wine {
		settings.Set("wine", wine)
		changes = append(changes, "Wine "+wine)
	}
	if value, ok := settings.Get("locale"); !ok || value != locale {
		settings.Set("locale", locale)
		if strings.HasPrefix(locale, "ja") {
			settings.Set("input_method", "fcitx5")
		} else {
			settings.Delete("input_method")
		}
		changes = append(changes, "locale "+locale)
	}
	if value, ok := settings.Get("cursor_theme"); ok && value == "" && settings.String("shell") == "win7" {
		// Made before the Windows 7 shell had its cursors
		settings.Set("cursor_theme", "win4wine-win7")
		changes = append(changes, "Windows 7 cursors")
	}
	if value, ok := settings.Get("aero"); len(args) == 6 && (ok && value == true) != aero {
		settings.Set("aero", aero)
		changes = append(changes, fmt.Sprintf("aero %v", aero))
	}
	if len(changes) > 0 {
		writeConfig(path, settings)
		fmt.Printf("Updated %s: %s\n", path, strings.Join(changes, ", "))
	} else {
		fmt.Printf("Keeping %s\n", path)
	}
	return 0
}

// XPSessionConfig is `w4w xp-session-config FILE WINE PREFIX STATE LANGUAGE
// DEBUG`, the settings of xp.sh's nested XP session: Turn Off Computer ends
// that window's session, never the machine.
func XPSessionConfig(args []string) int {
	if len(args) != 6 {
		panic(usage("w4w xp-session-config FILE WINE PREFIX STATE LANGUAGE DEBUG"))
	}
	locale := "en_US.UTF-8"
	if args[4] == "ja" {
		locale = "ja_JP.UTF-8"
	}
	settings := pyjson.NewObject("wine", args[1], "prefix", args[2], "state", args[3], "debug", args[5],
		"locale", locale, "shutdown_command", []any{"true"}, "reboot_command", []any{"true"})
	if args[4] == "ja" {
		settings.Set("input_method", "fcitx5")
	}
	writeConfig(args[0], settings)
	return 0
}

// GreeterDPI is `w4w greeter-dpi FILE DPI`: the XP Welcome screen's DPI in
// the greeter's settings (/etc/win4wine/greeter.json).
func GreeterDPI(args []string) int {
	if len(args) != 2 {
		panic(usage("w4w greeter-dpi FILE DPI"))
	}
	dpi, err := strconv.Atoi(args[1])
	if err != nil {
		panic(exit.Fail("not a DPI: %q", args[1]))
	}
	config, err := pyjson.LoadObject(args[0])
	if err != nil {
		panic(exit.Fail("%s: %v", args[0], err))
	}
	config.Set("dpi", dpi)
	if err := os.WriteFile(args[0], []byte(pyjson.Dumps(config)+"\n"), 0o644); err != nil {
		panic(exit.Fail("%v", err))
	}
	return 0
}

// XattrProbe is `w4w xattr-probe DIR`: status 0 when the file system of DIR
// keeps an 8000-byte extended attribute (ext4 needs ea_inode for the long
// access lists of shared folders), else 1. Checked with a temporary file.
func XattrProbe(args []string) int {
	if len(args) != 1 {
		panic(usage("w4w xattr-probe DIR"))
	}
	file, err := os.CreateTemp(args[0], ".w4w-probe-")
	if err != nil {
		return 1
	}
	name := file.Name()
	file.Close()
	defer os.Remove(name)
	if err := xattr.Set(name, "user.win4wine-probe", []byte(strings.Repeat("x", 8000)), true); err != nil {
		return 1
	}
	return 0
}

// ExtractVersion is `w4w extract-version win7|...|win101`: the EXTRACT_VERSION
// of that extractor, which media.json records.
func ExtractVersion(args []string) int {
	if len(args) != 1 {
		panic(usage("w4w extract-version win7|vista|win8|win81|win10|win1507|win2k|nt4|winme|win98|win95|nt351|wfw311|win211|win101"))
	}
	switch args[0] {
	case "win7":
		fmt.Println(extractwin7.ExtractVersion)
	case "vista":
		fmt.Println(extractwin7.VistaExtractVersion)
	case "win8":
		fmt.Println(extractwin7.Win8ExtractVersion)
	case "win10", "win1507":
		fmt.Println(extractwin7.Win10ExtractVersion)
	case "win81":
		fmt.Println(extractwin7.Win81ExtractVersion)
	case "win2k":
		fmt.Println(extractwin2k.ExtractVersion)
	case "nt4":
		fmt.Println(extractnt4.ExtractVersion)
	case "nt351":
		fmt.Println(extractnt4.ExtractVersion351)
	case "winme", "win98", "win95":
		fmt.Println(extract9x.ExtractVersion)
	case "wfw311":
		fmt.Println(extractwfw.ExtractVersion)
	case "win211", "win101":
		fmt.Println(extractwin2.ExtractVersion)
	default:
		panic(usage("w4w extract-version win7|vista|win8|win81|win10|win1507|win2k|nt4|winme|win98|win95|nt351|wfw311|win211|win101"))
	}
	return 0
}
