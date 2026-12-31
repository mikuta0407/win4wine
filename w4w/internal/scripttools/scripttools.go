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
	"win4wine/w4w/internal/extractwin2k"
	"win4wine/w4w/internal/extractwin7"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/xattr"
)

func usage(format string) *exit.Error {
	return &exit.Error{Code: 2, Msg: "usage: " + format}
}

// JSONGet is `w4w json-get FILE KEY [DEFAULT]`: the value of KEY in the JSON
// object in FILE, or DEFAULT when KEY is missing. A missing or broken FILE,
// or a missing KEY without DEFAULT, is status 1.
func JSONGet(args []string) int {
	if len(args) != 2 && len(args) != 3 {
		panic(usage("w4w json-get FILE KEY [DEFAULT]"))
	}
	object, err := jsonfile.Load[jsonfile.Object](args[0])
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	if value, ok := object[args[1]]; ok {
		fmt.Println(jsonfile.Show(value))
	} else if len(args) == 3 {
		fmt.Println(args[2])
	} else {
		panic(exit.Fail("%s: no %q", args[0], args[1]))
	}
	return 0
}

func writeConfig(path string, settings jsonfile.Object) {
	if err := os.WriteFile(path, []byte(jsonfile.Text(settings)), 0o644); err != nil {
		panic(exit.Fail("%v", err))
	}
}

// SessionConfig is `w4w session-config FILE WINE PREFIX SHELL LOCALE`, what
// scripts/setup.sh writes for the session: a new FILE with these settings,
// or an existing one with its Wine and locale brought up to date (a new
// prefix may be made with another Wine, or in another language).
func SessionConfig(args []string) int {
	if len(args) != 5 && len(args) != 7 {
		panic(usage("w4w session-config FILE WINE PREFIX SHELL LOCALE [TEMPLATE OLD]"))
	}
	path, wine, prefix, shell, locale := args[0], args[1], args[2], args[3], args[4]
	if _, err := os.Stat(path); err != nil {
		if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
			panic(exit.Fail("%v", err))
		}
		settings := jsonfile.Object{"wine": wine, "prefix": prefix, "locale": locale}
		if strings.HasPrefix(locale, "ja") {
			settings["input_method"] = "fcitx5"
		}
		switch shell {
		case "reactos", "win7", "win2k":
			settings["shell"] = shell
			settings["cursor_theme"] = "win4wine-" + shell
		}
		if len(args) == 7 {
			settings["template"] = args[5]
		}
		writeConfig(path, settings)
		fmt.Printf("Wrote %s\n", path)
		return 0
	}
	settings, err := jsonfile.Load[jsonfile.Object](path)
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	var changes []string
	if value, ok := settings["wine"]; !ok || value != wine {
		settings["wine"] = wine
		changes = append(changes, "Wine "+wine)
	}
	// The shell's own prefix gives way to the one that all shells share; a
	// prefix that the user chose stays.
	if len(args) == 7 && settings["prefix"] == args[6] {
		settings["prefix"] = prefix
		settings["template"] = args[5]
		changes = append(changes, "prefix "+prefix)
	}
	if value, ok := settings["locale"]; !ok || value != locale {
		settings["locale"] = locale
		if strings.HasPrefix(locale, "ja") {
			settings["input_method"] = "fcitx5"
		} else {
			delete(settings, "input_method")
		}
		changes = append(changes, "locale "+locale)
	}
	if value, ok := settings["cursor_theme"]; ok && value == "" && settings["shell"] == "win7" {
		// Made before the Windows 7 shell had its cursors
		settings["cursor_theme"] = "win4wine-win7"
		changes = append(changes, "Windows 7 cursors")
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
	settings := jsonfile.Object{"wine": args[1], "prefix": args[2], "state": args[3], "debug": args[5], "locale": locale, "shutdown_command": []any{"true"}, "reboot_command": []any{"true"}}
	if args[4] == "ja" {
		settings["input_method"] = "fcitx5"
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
	config, err := jsonfile.Load[jsonfile.Object](args[0])
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	config["dpi"] = dpi
	writeConfig(args[0], config)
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

// ExtractVersion is `w4w extract-version win7|win2k`: the EXTRACT_VERSION
// of that extractor, which media.json records.
func ExtractVersion(args []string) int {
	if len(args) != 1 {
		panic(usage("w4w extract-version win7|win2k"))
	}
	switch args[0] {
	case "win7":
		fmt.Println(extractwin7.ExtractVersion)
	case "win2k":
		fmt.Println(extractwin2k.ExtractVersion)
	default:
		panic(usage("w4w extract-version win7|win2k"))
	}
	return 0
}
