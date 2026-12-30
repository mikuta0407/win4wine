// Package pins is `w4w pins`:
// the left column of XP's Start menu.
//
//	w4w pins PREFIX [--wine WINE]
package pins

import (
	"encoding/binary"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"
	"unicode/utf8"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pyshutil"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xputil"
)

const description = `Fill the left column of XP's Start menu.

On XP the top of the left column holds "Internet" and "E-mail": the Start
Menu Internet Applications registered under Software\Clients\StartMenuInternet
and Software\Clients\Mail (https://learn.microsoft.com/windows/win32/shell/start-menu-reg).
They are registered here as the Linux desktop's web browser (xdg-settings) and
mailto handler (xdg-mime), started through linux-launch.exe with their own
icons. Below them, as on XP, come the most used programs, XP's own list: a
new user's starts with a few KDE essentials, recorded as used once in XP's
usage data. To pin programs of your own, list desktop file IDs in pins.txt
(one per line, at the project root). The Start menu keeps the height of its
right column, which has XP's full set of items.
Run with the session stopped.
`

// root is the script's ROOT: the checkout's xp-explorer folder.
func root() string { return filepath.Join(winerun.Root(), "xp-explorer") }

const (
	programs = `C:\ProgramData\Microsoft\Windows\Start Menu\Programs`
	state    = `C:\xp\linux-apps`
	launch   = state + `\linux-launch.exe`
	// Where startmenu.exe recent kept the programs it pinned in place of XP's
	// most used programs, which XP Explorer left empty before version 57 of
	// w4w extras.
	recent = `HKEY_CURRENT_USER\Software\XP Explorer\Recent`
	// XP's usage data, whose names are ROT13 coded.
	userAssist = `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\UserAssist\` +
		`{75048700-EF1F-11D0-9888-006097DEACF9}\Count`
	icons = `C:\xp\linux-apps\icons`
	// Our stand-in (helpers/iexplore.c), which opens the Linux browser; the real
	// Internet Explorer 6 stays in Program Files for the desktop's Internet icon.
	iexplore = `C:\xp\bin\iexplore.exe`
)

var (
	// A new user's most used programs: file manager, terminal, text editor, settings.
	defaults = [][]string{
		{"org.kde.dolphin.desktop", "org.gnome.Nautilus.desktop", "thunar.desktop"},
		{"org.kde.konsole.desktop", "org.gnome.Console.desktop", "xterm.desktop"},
		{"org.kde.kate.desktop", "org.kde.kwrite.desktop", "org.gnome.TextEditor.desktop"},
		{"systemsettings.desktop", "kdesystemsettings.desktop"},
	}
	browsers = []string{"firefox.desktop", "chromium.desktop", "google-chrome.desktop", "org.kde.falkon.desktop"}
	mailers  = []string{"org.mozilla.Thunderbird.desktop", "thunderbird.desktop", "org.kde.kmail2.desktop",
		"org.gnome.Evolution.desktop", "geary.desktop"}
)

func must(err error) { xputil.Must(err) }

func xdgDefault(env []string, args ...string) string {
	var b strings.Builder
	o := winerun.Opts{Env: env, Timeout: 10 * time.Second, Stdout: &b, Stderr: winerun.Discard}
	if _, err := winerun.Run(o, args...); err != nil {
		return "" // OSError, SubprocessError (TimeoutExpired)
	}
	return pystr.Strip(decode(b.String()))
}

// decode is text=True's strict UTF-8 decoding, universal newlines.
func decode(s string) string {
	if !utf8.ValidString(s) {
		panic(&textenc.DecodeError{Codec: "utf-8", End: 1, Reason: "invalid utf-8"})
	}
	return textenc.Universal(s)
}

func contains(links *pyjson.Object, id string) bool {
	_, ok := links.Get(id)
	return ok
}

func pick(links *pyjson.Object, preferred string, fallbacks []string) string {
	for _, i := range append([]string{preferred}, fallbacks...) {
		if i != "" && contains(links, i) {
			return i
		}
	}
	return ""
}

func pinned() []string {
	path := filepath.Join(root(), "pins.txt")
	if !pyshutil.IsFile(path) {
		return nil
	}
	text, err := xputil.ReadText(path)
	must(err)
	var out []string
	for _, line := range pystr.SplitLines(text) {
		if pystr.Strip(line) != "" && !strings.HasPrefix(line, "#") {
			out = append(out, pystr.Strip(line))
		}
	}
	return out
}

func entry(links *pyjson.Object, id string) *pyjson.Object {
	v, ok := links.Get(id)
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(id)))
	}
	o, ok := v.(*pyjson.Object)
	if !ok {
		panic(fmt.Errorf("TypeError: the entry of %s is not an object", pystr.Repr(id)))
	}
	return o
}

func field(o *pyjson.Object, key string) string {
	v, ok := o.Get(key)
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(key)))
	}
	s, ok := v.(string)
	if !ok {
		panic(fmt.Errorf("TypeError: %s is not a string", pystr.Repr(key)))
	}
	return s
}

// windowsStem is PureWindowsPath(LINK).stem.
func windowsStem(link string) string {
	name := link
	if i := strings.LastIndexAny(name, `\/`); i >= 0 {
		name = name[i+1:]
	} else if len(name) >= 2 && name[1] == ':' {
		name = name[2:]
	}
	if i := strings.LastIndex(name, "."); 0 < i && i < len(name)-1 {
		return name[:i]
	}
	return name
}

func nameOf(e *pyjson.Object, fileID string) string {
	if e != nil && e.Len() > 0 {
		return windowsStem(field(e, "link"))
	}
	return fileID
}

// clientKeys are the registry lines of one Start Menu Internet Application.
func clientKeys(root, key string, e *pyjson.Object, fileID, command string) []string {
	name := strings.ReplaceAll(nameOf(e, fileID), `"`, "")
	icon := icons + `\` + fileID + ".ico,0"
	base := "[" + root + `\` + key + "]"
	command = strings.ReplaceAll(strings.ReplaceAll(command, `\`, `\\`), `"`, `\"`)
	return []string{base, `@="` + name + `"`, `"LocalizedString"="` + name + `"`, "",
		"[" + root + `\` + key + `\DefaultIcon]`, `@="` + strings.ReplaceAll(icon, `\`, `\\`) + `"`, "",
		"[" + root + `\` + key + `\shell\open\command]`, `@="` + command + `"`, "",
		// Set Program Access and Computer Defaults: the icons are shown.
		"[" + root + `\` + key + `\InstallInfo]`, `"IconsVisible"=dword:00000001`, ""}
}

func contains2(list []string, s string) bool {
	for _, x := range list {
		if x == s {
			return true
		}
	}
	return false
}

func registerClients(base []string, prefix, wine string, links *pyjson.Object) (string, string) {
	browser := pick(links, xdgDefault(base, "xdg-settings", "get", "default-web-browser"), browsers)
	mailer := pick(links, xdgDefault(base, "xdg-mime", "query", "default", "x-scheme-handler/mailto"), mailers)
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	clients := `HKEY_LOCAL_MACHINE\Software\Clients`
	// Start over: earlier registrations (Wine's winebrowser.exe among them).
	lines = append(lines, "[-"+clients+`\StartMenuInternet]`, "", "[-"+clients+`\Mail]`, "")
	if browser != "" {
		// XP's explorer realigns the Internet item with the program that opens
		// http links; both are our stand-in (also named iexplore.exe), which
		// opens this browser.
		lines = append(lines, "["+clients+`\StartMenuInternet]`, `@="IEXPLORE.EXE"`, "")
		lines = append(lines, clientKeys(clients+`\StartMenuInternet`, "IEXPLORE.EXE", entry(links, browser), browser,
			`"`+iexplore+`"`)...)
		for _, protocol := range []string{"http", "https", "ftp"} {
			lines = append(lines, `[HKEY_CLASSES_ROOT\`+protocol+`\shell\open\command]`,
				`@="\"`+strings.ReplaceAll(iexplore, `\`, `\\`)+`\" \"%1\""`, "")
		}
	}
	if mailer != "" {
		key := strings.TrimSuffix(mailer, ".desktop")
		lines = append(lines, "["+clients+`\Mail]`, `@="`+key+`"`, "")
		// A mail client opens its inbox; a browser handling mailto opens a new message.
		// Through the mailer's own launcher, so that it is not also counted as
		// a most used program.
		e := entry(links, mailer)
		program := launch
		if v, ok := e.Get("launcher"); ok && truthy(v) {
			program = state + `\apps\` + fmt.Sprint(v)
		}
		var command string
		if contains2(mailers, mailer) || mailer != browser {
			command = `"` + program + `" ` + field(e, "arguments")
		} else {
			command = `"` + launch + `" xdg-open mailto:`
		}
		lines = append(lines, clientKeys(clients+`\Mail`, key, e, mailer, command)...)
	}
	// XP's full right column. StartMenuInit: XP's first logon would clear the
	// usage data and the pins.
	advanced := `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`
	lines = append(lines, "["+advanced+"]", `"Start_ShowNetPlaces"=dword:00000001`,
		`"StartMenuInit"=dword:00000002`, "")
	// The user's choice wins over the machine's on XP: leave none behind.
	lines = append(lines, `[-HKEY_CURRENT_USER\Software\Clients\StartMenuInternet]`, "",
		`[-HKEY_CURRENT_USER\Software\Clients\Mail]`, "")
	env := winerun.Env(base, "WINEPREFIX="+prefix, "WINEDEBUG=-all")
	// The 32-bit view, which XP Explorer reads.
	xputil.Regedit(wine, env, "clients.reg", nil, strings.Join(lines, "\r\n")+"\r\n")
	return browser, mailer
}

func truthy(v any) bool {
	switch x := v.(type) {
	case nil:
		return false
	case string:
		return x != ""
	case bool:
		return x
	}
	return true
}

func or(s, def string) string {
	if s == "" {
		return def
	}
	return s
}

// Run is main() with BASE as os.environ (nil: this process's).
func Run(args []string, base []string) int {
	if base == nil {
		base = os.Environ()
	}
	parser := argparse.New("w4w pins", description)
	parser.Positional("prefix", argparse.Arg{})
	wineDefault := "wine"
	if w, ok := winerun.Getenv(base, "WINE"); ok {
		wineDefault = w
	}
	parser.Option(argparse.Arg{Default: wineDefault}, "--wine")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	wine := ns.String("wine")
	prefix, err := pypath.ResolveStrict(ns.String("prefix"))
	if err != nil {
		return exit.Report("w4w pins", err)
	}
	var links *pyjson.Object
	if o, err := pyjson.LoadObject(filepath.Join(prefix, "drive_c/xp/linux-apps/state.json")); err == nil {
		if v, ok := o.Get("links"); ok {
			links, _ = v.(*pyjson.Object)
			if links == nil {
				panic(fmt.Errorf("TypeError: links is not an object"))
			}
		}
	}
	if links == nil {
		return exit.Report("", exit.Fail("Run .local/bridge/linux-apps first"))
	}
	browser, mailer := registerClients(base, prefix, wine, links)
	fmt.Printf("Internet: %s, E-mail: %s\n", or(browser, "none"), or(mailer, "none"))
	env := winerun.Env(base, "WINEPREFIX="+prefix, "WINEDEBUG=-all")
	out, _, _ := xputil.Capture(env, 0, nil, false, wine, `C:\xp\bin\startmenu.exe`, "list")
	current := pystr.Lower(out)
	var seeds []string
	for _, choices := range defaults {
		i := ""
		for _, c := range choices {
			if contains(links, c) {
				i = c
				break
			}
		}
		if i != "" {
			seeds = append(seeds, programs+`\`+field(entry(links, i), "link"))
		}
	}
	var own []string
	for _, i := range pinned() {
		if contains(links, i) {
			own = append(own, programs+`\`+field(entry(links, i), "link"))
		}
	}
	// What startmenu.exe recent pinned goes, unless pins.txt lists it.
	old, stood := recentPins(env, wine)
	var stale []string
	for _, p := range old {
		if strings.Contains(current, pystr.Lower(p)) && !containsFold(own, p) && !containsFold(stale, p) {
			stale = append(stale, p)
		}
	}
	if stale != nil {
		xputil.Run(env, false, 0, append([]string{wine, `C:\xp\bin\startmenu.exe`, "unpin"}, stale...)...)
	}
	// XP's own Internet and E-mail items stay first; the others follow them.
	var missing []string
	for _, p := range own {
		if !strings.Contains(current, pystr.Lower(p)) {
			missing = append(missing, p)
		}
	}
	if missing != nil {
		xputil.Run(env, false, 0, append([]string{wine, `C:\xp\bin\startmenu.exe`, "pin"}, missing...)...)
	}
	if stood {
		// Its settings, and the room it left for XP's list (none).
		advanced := `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`
		xputil.Regedit(wine, env, "recent.reg", nil, "Windows Registry Editor Version 5.00\r\n\r\n[-"+recent+
			"]\r\n\r\n["+advanced+"]\r\n\"Start_MinMFU\"=-\r\n\r\n")
	}
	seed(env, wine, seeds)
	return 0
}

func containsFold(list []string, s string) bool {
	for _, x := range list {
		if strings.EqualFold(x, s) {
			return true
		}
	}
	return false
}

// recentPins is what startmenu.exe recent pinned (its Pins list), and
// whether it ran in this prefix. From regedit's export: reg query writes
// the console's code page.
func recentPins(env []string, wine string) ([]string, bool) {
	// Not in a new prefix: regedit would show an error there and wait for its OK.
	if !hasKey(env, wine, recent) {
		return nil, false
	}
	temp, err := os.MkdirTemp("", "tmp")
	must(err)
	defer os.RemoveAll(temp)
	export := filepath.Join(temp, "recent.reg")
	xputil.Run(env, false, 0, wine, `C:\windows\syswow64\regedit.exe`, "/E", winerun.WindowsPath(export), recent)
	data, err := os.ReadFile(export)
	if err != nil {
		return nil, false
	}
	text := strings.TrimPrefix(textenc.UTF16LEReplace(data), "\ufeff")
	if !strings.Contains(text, "["+recent+"]") {
		return nil, false
	}
	var pins []string
	if _, after, ok := strings.Cut(text, `"Pins"=hex(7):`); ok {
		var hex strings.Builder
		for _, line := range pystr.SplitLines(after) {
			line = pystr.Strip(line)
			hex.WriteString(strings.TrimSuffix(line, `\`))
			if !strings.HasSuffix(line, `\`) {
				break
			}
		}
		var raw []byte
		for _, h := range strings.Split(hex.String(), ",") {
			var b byte
			if _, err := fmt.Sscanf(h, "%02x", &b); err == nil {
				raw = append(raw, b)
			}
		}
		for _, p := range strings.Split(textenc.UTF16LEReplace(raw), "\x00") {
			if p != "" {
				pins = append(pins, p)
			}
		}
	}
	return pins, true
}

func rot13(s string) string {
	return strings.Map(func(r rune) rune {
		switch {
		case r >= 'a' && r <= 'z':
			return 'a' + (r-'a'+13)%26
		case r >= 'A' && r <= 'Z':
			return 'A' + (r-'A'+13)%26
		}
		return r
	}, s)
}

// hasKey is whether the key KEY of HKEY_CURRENT_USER is there.
func hasKey(env []string, wine, key string) bool {
	status, err := winerun.Run(winerun.Opts{Env: env, Stdout: winerun.Discard, Stderr: winerun.Discard}, wine,
		"reg", "query", strings.Replace(key, "HKEY_CURRENT_USER", "HKCU", 1))
	return err == nil && status == 0
}

// used is whether XP's usage data has a shortcut. reg query writes the
// console's code page (a Japanese program's name in Shift_JIS), so its
// output is searched as it is, not decoded.
func used(env []string, wine string) bool {
	var out strings.Builder
	winerun.Run(winerun.Opts{Env: env, Stdout: &out, Stderr: winerun.Discard}, wine, "reg", "query",
		strings.Replace(userAssist, "HKEY_CURRENT_USER", "HKCU", 1))
	return strings.Contains(out.String(), rot13("UEME_RUNPIDL:"))
}

// seed records the shortcuts SEEDS as used once in XP's usage data, where
// XP's list of most used programs comes from, while no shortcut has been used
// yet: a new user's list is not empty, and the programs the user runs soon
// take its place.
func seed(env []string, wine string, seeds []string) {
	if seeds == nil || used(env, wine) {
		return
	}
	// The session, the uses plus 5 (XP's count), the time of the last use.
	data := make([]byte, 16)
	binary.LittleEndian.PutUint32(data[4:], 6)
	binary.LittleEndian.PutUint64(data[8:], uint64(time.Now().Unix()+11644473600)*10000000)
	// Without its version XP Explorer starts the data over.
	lines := []string{"Windows Registry Editor Version 5.00", "", "[" + strings.TrimSuffix(userAssist, `\Count`) + "]",
		`"Version"=dword:00000003`, "", "[" + userAssist + "]"}
	for _, p := range seeds {
		// XP names a shortcut of the common Programs folder after the user's (CSIDL_PROGRAMS).
		name := rot13(`UEME_RUNPIDL:%csidl2%\` + strings.TrimPrefix(p, programs+`\`))
		lines = append(lines, `"`+strings.ReplaceAll(name, `\`, `\\`)+`"=hex:`+winerun.HexBytes(data))
	}
	xputil.Regedit(wine, env, "seeds.reg", nil, strings.Join(lines, "\r\n")+"\r\n\r\n")
}

// Main runs `w4w pins ARGS...` and returns the exit status.
func Main(args []string) int { return Run(args, nil) }
