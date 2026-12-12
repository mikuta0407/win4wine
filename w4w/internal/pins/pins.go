// Package pins is `w4w pins`, the port of xp-explorer/scripts/pins.py:
// the left column of XP's Start menu.
//
//	w4w pins PREFIX [--wine WINE]
package pins

import (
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
icons. Below them, as on XP, come the most used programs: XP Explorer leaves
its own list empty under Wine, so startmenu.exe recent (run by xpstart.exe at
each logon) keeps them pinned, counted from XP's usage data. Until programs
have been used, a few KDE essentials fill the list. To pin programs of your
own instead, list desktop file IDs in pins.txt (one per line, at the project
root); the most used programs then follow them. The Start menu keeps the
height of its right column, which has XP's full set of items.
Run with the session stopped.
`

// root is the script's ROOT: the checkout's xp-explorer folder.
func root() string { return filepath.Join(winerun.Root(), "xp-explorer") }

const (
	programs = `C:\ProgramData\Microsoft\Windows\Start Menu\Programs`
	state    = `C:\xp\linux-apps`
	launch   = state + `\linux-launch.exe`
	recent   = `HKEY_CURRENT_USER\Software\XP Explorer\Recent`
	icons    = `C:\xp\linux-apps\icons`
	// Our stand-in (helpers/iexplore.c), which opens the Linux browser; the real
	// Internet Explorer 6 stays in Program Files for the desktop's Internet icon.
	iexplore = `C:\xp\bin\iexplore.exe`
)

var (
	// The seeds of the most used programs: file manager, terminal, text editor, settings.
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
	// Room for two most used programs under the pins (XP: 6), and XP's full
	// right column, so the menu is no taller than on XP.
	advanced := `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`
	// No empty rows for XP's own list of most used programs, which stays empty
	// (our pins stand in for it), and XP's full right column. StartMenuInit:
	// XP's first logon would clear the usage data and the pins.
	lines = append(lines, "["+advanced+"]", `"Start_MinMFU"=dword:00000000`, `"Start_ShowNetPlaces"=dword:00000001`,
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
	// Earlier versions pinned the KDE essentials; they are seeds now.
	if !pyshutil.IsFile(filepath.Join(root(), "pins.txt")) {
		var old []string
		for _, p := range seeds {
			if strings.Contains(current, pystr.Lower(p)) && !managed(env, wine, p) {
				old = append(old, p)
			}
		}
		if old != nil {
			xputil.Run(env, false, 0, append([]string{wine, `C:\xp\bin\startmenu.exe`, "unpin"}, old...)...)
		}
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
	writeSeeds(env, wine, seeds)
	return 0
}

// managed is whether startmenu.exe recent pinned PATH (its Pins list).
func managed(env []string, wine, path string) bool {
	out, _, _ := xputil.Capture(env, 0, nil, false, wine, "reg", "query",
		strings.Replace(recent, "HKEY_CURRENT_USER", "HKCU", -1), "/v", "Pins")
	return strings.Contains(pystr.Lower(out), pystr.Lower(path))
}

// writeSeeds writes the shortcuts that fill the most used programs until
// programs are used.
func writeSeeds(env []string, wine string, seeds []string) {
	var b strings.Builder
	for _, s := range seeds {
		b.WriteString(s + "\x00")
	}
	data := append(textenc.UTF16LEBytes(b.String()), 0, 0)
	lines := []string{"Windows Registry Editor Version 5.00", "", "[" + recent + "]",
		`"Seeds"=hex(7):` + winerun.HexBytes(data), ""}
	xputil.Regedit(wine, env, "seeds.reg", nil, strings.Join(lines, "\r\n")+"\r\n")
}

// Main runs `w4w pins ARGS...` and returns the exit status.
func Main(args []string) int { return Run(args, nil) }
