package extract9x

import (
	"fmt"
	"regexp"
	"strings"

	"win4wine/w4w/internal/pystr"
)

const regHeader = "Windows Registry Editor Version 5.00\r\n"

// skipped are the keys that are Setup's own, another system's (Windows 9x
// has its machine, drivers and services in them), or Wine's to fill.
var skipped = regexp.MustCompile(`(?i)^HKEY_LOCAL_MACHINE\\(` +
	`(?:hardware|config|enum|security|network|system|driver)(?:\\|$)|` +
	`software\\(?:clients|microsoft\\(?:` +
	`active setup|advanced inf setup|windows nt|cryptography|ole|rpc|directx|code store database|ie setup|mediaplayer\\setup|plus!\\system agent|internet account manager|netddle|dfrg|` +
	`windows\\currentversion\\(?:setup|renamefiles|deletefiles|run|runonce|runonceex|runservices|runservicesonce|uninstall|fontassoc|ms-dos emulation|mwc|` +
	`fonts|time zones|perfstats|nls|installlocationsmru|fs templates|network|app paths|syncmgr|telephony|winlogon|installedcomponents))(?:\\|$)))` +
	`|^HKEY_CLASSES_ROOT\\(?:interface|typelib|mime|protocols|component categories|installer)(?:\\|$)` +
	`|^HKEY_CURRENT_USER\\(?:installlocationsmru|keyboard layout|network|environment|software\\microsoft\\(?:active setup|windows nt)|` +
	`software\\microsoft\\windows\\currentversion\\(?:run|runonce)|control panel\\international)(?:\\|$)`)

var classKey = regexp.MustCompile(`(?i)^(HKEY_CLASSES_ROOT\\CLSID\\\{[0-9a-f-]+\})(?:\\(.*))?$`)

// module is the file name in a server's value: "C:\...\x.dll,-3", `"x.exe" /y`.
var module = regexp.MustCompile(`(?i)([^\\/"%]+\.(?:dll|exe|ocx|cpl|ax|acm))`)

func quote(s string) string {
	return `"` + strings.ReplaceAll(strings.ReplaceAll(s, `\`, `\\`), `"`, `\"`) + `"`
}

// registry is what the setup files' AddReg sections leave in the shell's
// part of the registry, as two .reg texts: the machine's and the user's.
// Classes come only with their server: HAVE has the extracted files' names.
func registry(values []value, have map[string]bool) (machine, user string) {
	served := map[string]bool{}
	for _, v := range values {
		m := classKey.FindStringSubmatch(v.key)
		if m == nil {
			continue
		}
		class := pystr.Lower(m[1])
		switch pystr.Lower(m[2]) {
		case "inprocserver32", "localserver32":
			if v.name != "" || v.text == "" {
				continue
			}
			file := module.FindString(v.text)
			served[class] = file != "" && have[pystr.Lower(file)]
		}
	}
	type entry struct {
		v     value
		place int
	}
	var order []string
	keys := map[string]map[string]value{}
	names := map[string][]string{}
	spelled := map[string]string{}
	for _, v := range values {
		if skipped.MatchString(v.key) {
			continue
		}
		if m := classKey.FindStringSubmatch(v.key); m != nil {
			if ok, known := served[pystr.Lower(m[1])]; known && !ok {
				continue
			}
		}
		v.text = shellPath(v.text)
		low := pystr.Lower(v.key)
		if _, ok := keys[low]; !ok {
			keys[low] = map[string]value{}
			order = append(order, low)
			spelled[low] = v.key
		}
		if v.bare {
			continue
		}
		name := pystr.Lower(v.name)
		if _, ok := keys[low][name]; ok {
			if v.keep {
				continue
			}
		} else {
			names[low] = append(names[low], name)
		}
		keys[low][name] = v
	}
	var texts [2]strings.Builder
	texts[0].WriteString(regHeader)
	texts[1].WriteString(regHeader)
	for _, low := range order {
		b := &texts[0]
		if strings.HasPrefix(low, "hkey_current_user") {
			b = &texts[1]
		}
		b.WriteString("\r\n[" + spelled[low] + "]\r\n")
		for _, name := range names[low] {
			v := keys[low][name]
			left := "@"
			if v.name != "" {
				left = quote(v.name)
			}
			if v.binary {
				parts := make([]string, len(v.data))
				for i, c := range v.data {
					parts[i] = fmt.Sprintf("%02x", c)
				}
				b.WriteString(left + "=hex:" + strings.Join(parts, ",") + "\r\n")
			} else {
				b.WriteString(left + "=" + quote(v.text) + "\r\n")
			}
		}
	}
	return texts[0].String(), texts[1].String()
}

var explorer = regexp.MustCompile(`(?i)C:\\windows\\explorer\.exe`)

// shellPath names this Windows' Explorer by its place in the prefix, whose
// C:\windows\explorer.exe is Wine's.
func shellPath(text string) string {
	return explorer.ReplaceAllLiteralString(text, `C:\win2k\w2k-explorer.exe`)
}
