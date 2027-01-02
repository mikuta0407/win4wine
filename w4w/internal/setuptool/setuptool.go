// Package setuptool is the Linux side of win4wine's settings window
// (session/setup-window.c): what is installed and what is newer, the update,
// another shell, and the shell of the next login.
//
//	w4w setup-tool FILE           a request of the window: "key=value" lines, the
//	                              answer in the file its result= names
//	                              (xp-explorer/helpers/linuxhelper.h)
//	w4w setup-tool OP [KEY=VALUE...]
//	                              the same on the command line, answered on stdout
//	w4w setup-tool job            the update or the new shell itself (job.go),
//	                              which the window's request starts
//	w4w setup-tool daily          the session's daily look for a newer version
//
// An answer is lines of "key=value" too; "error" is a text for the user, and so
// is "notice" about something that was done.
package setuptool

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/exit"
)

// Tool is a checkout and the system around it.
type Tool struct {
	Root   string // the checkout
	System string // "" for the running system; tests have their own
	Config string // ~/.config/win4wine
	Home   string
	env    []string
	inAll  bool           // started from an installation for all users
	owner  *systemInstall // whose installation for all users this is, for the other users
}

// systemInstall is a shell's .local/session.json (or win7-session.json, ...) of an
// installation for all users (scripts/system-install.sh): the checkout that it
// was copied from, the same for each shell, and the shell's locale.
type systemInstall struct {
	Checkout string `json:"checkout"`
	User     string `json:"user"`
	Version  string `json:"version"`
	Locale   string `json:"locale"`
}

const systemRoot = "/opt/win4wine"

type shell struct {
	key, name, session, config, assets, prefix string
}

var shells = []shell{
	{"xp", "Windows XP", "xp-shell", "session.json", "assets", "prefix"},
	{"win7", "Windows 7", "windows7-shell", "win7-session.json", "assets-win7", "prefix-win7"},
	{"win2k", "Windows 2000", "win2k-shell", "win2k-session.json", "assets-win2k", "prefix-win2k"},
	{"reactos", "ReactOS", "reactos-shell", "reactos-session.json", "assets-reactos", "prefix-reactos"},
}

const (
	rootHelper = "/usr/local/libexec/win4wine-setup-root"
	seat       = "/etc/lightdm/lightdm.conf.d/95-xp-greeter.conf"
	chosen     = "/etc/win4wine/login-session"
)

func find(key string) *shell {
	for i := range shells {
		if shells[i].key == key {
			return &shells[i]
		}
	}
	return nil
}

func open() (*Tool, error) {
	self, err := os.Executable()
	if err != nil {
		return nil, err
	}
	if self, err = filepath.EvalSymlinks(self); err != nil {
		return nil, err
	}
	// .local/bin/w4w -> the checkout
	root := filepath.Dir(filepath.Dir(filepath.Dir(self)))
	home, err := os.UserHomeDir()
	if err != nil {
		return nil, err
	}
	config := os.Getenv("XDG_CONFIG_HOME")
	if config == "" {
		config = filepath.Join(home, ".config")
	}
	t := &Tool{Root: root, System: os.Getenv("WIN4WINE_TEST_ROOT"), Config: filepath.Join(config, "win4wine"), Home: home, env: environment(home)}
	if system := anyOf(root); system != nil {
		t.inAll = true
		// Its files are root's. Who made it updates their checkout, and it with that.
		if owns(filepath.Join(system.Checkout, ".local/bin/w4w")) {
			t.Root = system.Checkout
		} else {
			t.owner = system
		}
	}
	return t, nil
}

func owns(path string) bool {
	info, err := os.Stat(path)
	if err != nil {
		return false
	}
	st, ok := info.Sys().(*syscall.Stat_t)
	return ok && int(st.Uid) == os.Getuid()
}

// installOf is what the installation for all users in ROOT says of S, or nil.
func installOf(root string, s *shell) *systemInstall {
	var system systemInstall
	if load(filepath.Join(root, ".local", s.config), &system) {
		return &system
	}
	return nil
}

// anyOf is installOf for the first shell that is in ROOT.
func anyOf(root string) *systemInstall {
	for i := range shells {
		if system := installOf(root, &shells[i]); system != nil {
			return system
		}
	}
	return nil
}

// forAll is the installation for all users that was made from this checkout, or nil.
func (t *Tool) forAll() *systemInstall {
	if system := anyOf(t.System + systemRoot); t.owner == nil && system != nil && system.Checkout == t.Root {
		return system
	}
	return nil
}

// shellForAll is S in that installation, or nil; the other users have it too.
func (t *Tool) shellForAll(s *shell) *systemInstall {
	if t.owner == nil && t.forAll() == nil {
		return nil
	}
	return installOf(t.System+systemRoot, s)
}

// personal is the prefix of this user's sessions from an installation for all
// users (w4w shared personal).
func (t *Tool) personal() string {
	data := os.Getenv("XDG_DATA_HOME")
	if !filepath.IsAbs(data) {
		data = filepath.Join(t.Home, ".local/share")
	}
	return filepath.Join(data, "win4wine/prefix")
}

func (t *Tool) ownerText(w words) string {
	if t.owner.User == "" {
		return w.say("更新は、win4wine をインストールした人が行います", "Whoever installed win4wine updates it")
	}
	return fmt.Sprintf(w.say("更新は、インストールした %s が行います", "%s, who installed win4wine, updates it"), t.owner.User)
}

// environment is what the programs started here get: the login's variables
// without Wine's and the session's own, which a build or a new prefix must
// not see.
func environment(home string) []string {
	keep := map[string]bool{"USER": true, "LOGNAME": true, "SHELL": true, "LANG": true, "LANGUAGE": true,
		"XDG_RUNTIME_DIR": true, "DBUS_SESSION_BUS_ADDRESS": true, "DISPLAY": true, "WAYLAND_DISPLAY": true,
		"XAUTHORITY": true, "XDG_CONFIG_HOME": true, "XDG_STATE_HOME": true, "XDG_DATA_HOME": true,
		"XDG_CACHE_HOME": true, "http_proxy": true, "https_proxy": true, "no_proxy": true, "all_proxy": true,
		"HTTPS_PROXY": true, "NO_PROXY": true, "ALL_PROXY": true,
		"SSH_AUTH_SOCK": true}
	env := []string{"HOME=" + home,
		"PATH=" + home + "/.local/bin:/usr/local/bin:/usr/bin:/bin:/usr/local/sbin:/usr/sbin:/sbin"}
	runtime := false
	for _, v := range os.Environ() {
		name, _, _ := strings.Cut(v, "=")
		if os.Getenv("WIN4WINE_TEST_ROOT") != "" && name == "WIN4WINE_TEST_ROOT" {
			env = append(env, v)
		}
		if keep[name] || strings.HasPrefix(name, "LC_") || strings.HasPrefix(name, "XDG_SESSION") {
			env = append(env, v)
			runtime = runtime || name == "XDG_RUNTIME_DIR"
		}
	}
	if !runtime {
		env = append(env, fmt.Sprintf("XDG_RUNTIME_DIR=/run/user/%d", os.Getuid()))
	}
	return env
}

// session is the environment of the session itself, for the windows and the
// job that opens one: without it, win4wine-wine would not know that it is in
// the session, and a window could not log off. Wine's loader's own variables
// are of the program that asked.
func session() []string {
	var env []string
	for _, v := range os.Environ() {
		switch name, _, _ := strings.Cut(v, "="); name {
		case "WINESERVERSOCKET", "WINELOADERNOEXEC", "WINEPRELOADRESERVE":
		default:
			env = append(env, v)
		}
	}
	return env
}

// nix says that NixOS made this checkout (nix/sync.sh): the configuration of
// the system updates it, and win4wine-setup adds shells.
func (t *Tool) nix() bool { return t.exists(filepath.Join(t.Root, ".win4wine-nix")) }

func (t *Tool) nixText(w words) string {
	return w.say("NixOS では、更新はシステムの構成(nixos-rebuild)で、シェルの追加は端末の win4wine-setup で行います。",
		"On NixOS, the configuration of the system (nixos-rebuild) updates win4wine, and win4wine-setup in a terminal adds a shell.")
}

func (t *Tool) state(name string) string {
	if t.owner != nil {
		dir := os.Getenv("XDG_STATE_HOME")
		if dir == "" {
			dir = filepath.Join(t.Home, ".local/state")
		}
		return filepath.Join(dir, "win4wine/setup-tool", name)
	}
	return filepath.Join(t.Root, ".local/setup-tool", name)
}

func (t *Tool) command(name string, args ...string) *exec.Cmd {
	c := exec.Command(name, args...)
	c.Env, c.Dir = t.env, t.Root
	return c
}

func (t *Tool) exists(path string) bool {
	_, err := os.Stat(t.System + path)
	return err == nil
}

func (t *Tool) text(path string) string {
	data, _ := os.ReadFile(path)
	return strings.TrimSpace(string(data))
}

// write puts DATA into PATH in one piece.
func write(path string, data []byte) error {
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	temporary := fmt.Sprintf("%s.%d", path, os.Getpid())
	if err := os.WriteFile(temporary, data, 0o644); err != nil {
		return err
	}
	return os.Rename(temporary, path)
}

func load(path string, into any) bool {
	data, err := os.ReadFile(path)
	return err == nil && json.Unmarshal(data, into) == nil
}

func save(path string, from any) error {
	data, err := json.MarshalIndent(from, "", "  ")
	if err != nil {
		return err
	}
	return write(path, append(data, '\n'))
}

// settings are the check marks of the window's first page.
type settings struct {
	Daily  bool `json:"daily"`
	Master bool `json:"master"`
}

func (t *Tool) settings() settings {
	s := settings{Daily: true}
	load(t.state("settings.json"), &s)
	return s
}

// words are the messages for the user, in the language of the window.
type words struct{ ja bool }

func (w words) say(ja, en string) string {
	if w.ja {
		return ja
	}
	return en
}

type request map[string]string

type answer struct{ lines []string }

func (a *answer) add(key string, value any) {
	text := strings.NewReplacer("\n", " ", "\r", " ").Replace(fmt.Sprint(value))
	a.lines = append(a.lines, key+"="+text)
}

func flag(b bool) int {
	if b {
		return 1
	}
	return 0
}

// installed says whether the shell can be logged in to.
func (t *Tool) installed(s *shell) bool {
	_, err := os.Stat(filepath.Join(t.Config, s.config))
	// One for all users has no settings of this user before their first login.
	there := err == nil || t.shellForAll(s) != nil
	return there && (t.nix() || t.exists("/usr/share/xsessions/"+s.session+".desktop"))
}

// language is "ja" or "en" (or the media's own), "" for a shell that is not there.
func (t *Tool) language(s *shell) string {
	var config struct {
		Locale string `json:"locale"`
	}
	if !load(filepath.Join(t.Config, s.config), &config) {
		system := t.shellForAll(s)
		if system == nil {
			return ""
		}
		config.Locale = system.Locale
	}
	language, _, _ := strings.Cut(config.Locale, "_")
	return language
}

// current is the shell of the running session, or the one used last.
func (t *Tool) current() string {
	if name := os.Getenv("WIN4WINE_SHELL"); find(name) != nil {
		return name
	}
	var state struct {
		Active string `json:"active"`
	}
	if t.inAll || t.forAll() != nil {
		load(filepath.Join(t.personal(), ".win4wine/state.json"), &state)
	}
	if state.Active == "" {
		load(filepath.Join(t.Root, ".local/shared/.win4wine/state.json"), &state)
	}
	if state.Active == "" && t.inAll {
		for i := range shells {
			if t.installed(&shells[i]) {
				return shells[i].key
			}
		}
	}
	return state.Active
}

// loginSession is the session that the login screen starts, "" where that is
// not win4wine's.
func (t *Tool) loginSession() string {
	if !t.exists(seat) {
		return ""
	}
	if name := t.text(t.System + chosen); name != "" {
		return name
	}
	for _, line := range strings.Split(t.text(t.System+seat), "\n") {
		if name, ok := strings.CutPrefix(line, "user-session="); ok {
			return strings.TrimSpace(name)
		}
	}
	return ""
}

// next is the shell of the next login, "" when nothing says so, and whether
// its session is the Wayland one.
func (t *Tool) next() (key string, wayland bool) {
	name := t.loginSession()
	if name == "" {
		name = t.text(t.state("next"))
	}
	name, wayland = strings.CutSuffix(name, "-wayland")
	for _, s := range shells {
		if s.session == name {
			return s.key, wayland
		}
	}
	return "", false
}

// onWayland tells whether the running session is a Wayland one.
func onWayland() bool { return os.Getenv("XDG_SESSION_TYPE") == "wayland" }

// hasWayland tells whether SH has a Wayland session beside its X11 one.
func (t *Tool) hasWayland(sh *shell) bool {
	if t.owner != nil {
		return false // it runs from the checkout, which is not this user's
	}
	file := "wayland-sessions/" + sh.session + "-wayland.desktop"
	if t.nix() { // a folder of the display manager's, which the session has in its data folders
		for _, dir := range filepath.SplitList(os.Getenv("XDG_DATA_DIRS")) {
			if t.exists(filepath.Join(dir, file)) {
				return true
			}
		}
	}
	return t.exists("/usr/share/" + file)
}

func display(wayland bool) string {
	if wayland {
		return "Wayland"
	}
	return "X11"
}

func (t *Tool) status(w words, a *answer) {
	s := t.settings()
	a.add("version", t.inUse())
	a.add("daily", flag(s.Daily))
	a.add("master", flag(s.Master))
	if t.owner != nil {
		a.add("managed", t.ownerText(w))
	}
	current := t.current()
	next, wayland := t.next()
	a.add("current", current)
	a.add("display", strings.ToLower(display(onWayland())))
	for i := range shells {
		if t.installed(&shells[i]) && t.hasWayland(&shells[i]) {
			a.add("wayland", shells[i].key)
		}
	}
	for i := range shells {
		sh := &shells[i]
		state := ""
		switch {
		case !t.installed(sh):
		case sh.key == current && sh.key == next && wayland != onWayland():
			state = fmt.Sprintf(w.say("使用中（次回は %s）", "In use (next: %s)"), display(wayland))
		case sh.key == current:
			state = w.say("使用中", "In use")
			if t.hasWayland(sh) {
				state = fmt.Sprintf(w.say("使用中（%s）", "In use (%s)"), display(onWayland()))
			}
		case sh.key == next:
			state = w.say("次回から使用", "From the next login")
			if t.hasWayland(sh) {
				state = fmt.Sprintf(w.say("次回から使用（%s）", "Next login (%s)"), display(wayland))
			}
		default:
			state = w.say("導入済み", "Installed")
		}
		language := ""
		switch t.language(sh) {
		case "ja":
			language = w.say("日本語", "Japanese")
		case "en":
			language = w.say("英語", "English")
		case "de":
			language = w.say("ドイツ語", "German")
		}
		if state == "" {
			language = ""
		}
		a.add("shell", strings.Join([]string{sh.key, sh.name, language, state, t.text(filepath.Join(t.Root, ".local/media", sh.key))}, "|"))
	}
	t.progress(w, a)
}

// noScreen is the root helper's status for a shell without a login screen
// (session/setup-root.c NO_SCREEN): the session is chosen, the screen stays.
const noScreen = 3

func isNoScreen(err error) bool {
	var status *exec.ExitError
	return errors.As(err, &status) && status.ExitCode() == noScreen
}

// switchTo makes KEY the shell of the next login: for the login screens that
// remember each user's session, and for win4wine's own. The problem, or "" and
// what the user should know about a switch that was done. WANTED is "x11" or
// "wayland", or "" for the kind of session that runs now.
func (t *Tool) switchTo(w words, key, wanted string) (problem, notice string) {
	sh := find(key)
	if sh == nil || !t.installed(sh) {
		return w.say("このシェルは導入されていません。", "This shell is not installed."), ""
	}
	session := t.session(sh)
	switch wanted {
	case "":
	case "x11":
		session = sh.session
	case "wayland":
		if !t.hasWayland(sh) {
			return fmt.Sprintf(w.say(
				"%[1]s の Wayland のセッションは入っていません。win4wine のフォルダーで scripts/setup.sh --shell %[2]s --wayland を実行すると入ります。",
				"%[1]s has no Wayland session. To add it, run scripts/setup.sh --shell %[2]s --wayland in win4wine's folder."),
				sh.name, sh.key), ""
		}
		session = sh.session + "-wayland"
	default:
		return "unknown display " + wanted, ""
	}
	if t.exists(seat) {
		out, err := t.asked("login-screen", session).CombinedOutput()
		if isNoScreen(err) {
			notice = fmt.Sprintf(w.say(
				"%[1]s のログイン画面が入っていないため、ログイン画面は今のままです（シェルは %[1]s に切り替わります）。"+
					"ログイン画面は、win4wine を更新するか、win4wine のフォルダーで scripts/setup.sh --shell %[2]s --greeter を実行すると入ります。",
				"The login screen of %[1]s is not installed, so the login screen stays as it is (the shell does change to %[1]s). "+
					"To add it, update win4wine, or run scripts/setup.sh --shell %[2]s --greeter in win4wine's folder."),
				sh.name, sh.key)
		} else if err != nil {
			fmt.Fprintf(os.Stderr, "setup-tool: %s: %v %s\n", session, err, out)
			return w.say("ログイン画面を変更できませんでした。", "The login screen could not be changed."), ""
		}
	}
	t.remember(session)
	if err := write(t.state("next"), []byte(session+"\n")); err != nil {
		return err.Error(), ""
	}
	return "", notice
}

// asked is the root helper through pkexec, whose question polkit's agent of the
// session shows; for tests without either.
func (t *Tool) asked(args ...string) *exec.Cmd {
	if t.System != "" {
		c := t.command(t.helper(), args...)
		c.Env = append(append([]string{}, t.env...), "WIN4WINE_TEST_ROOT="+t.System)
		return c
	}
	return t.command("pkexec", append([]string{"--disable-internal-agent", t.helper()}, args...)...)
}

func (t *Tool) helper() string {
	if t.System != "" {
		return t.System + rootHelper
	}
	return rootHelper
}

// session is the session of SH like the running one: Wayland or X11.
func (t *Tool) session(sh *shell) string {
	if onWayland() && t.hasWayland(sh) {
		return sh.session + "-wayland"
	}
	return sh.session
}

// remember records SESSION as the user's last one, where the login screens
// look: AccountsService, or ~/.dmrc without it.
func (t *Tool) remember(session string) {
	object := fmt.Sprintf("/org/freedesktop/Accounts/User%d", os.Getuid())
	done := false
	if t.System != "" {
		object = "/none"
	}
	for _, method := range []string{"SetXSession", "SetSession"} {
		c := t.command("busctl", "--system", "--timeout=10", "call", "org.freedesktop.Accounts", object,
			"org.freedesktop.Accounts.User", method, "s", session)
		done = c.Run() == nil || done
	}
	if done {
		return
	}
	path := filepath.Join(t.Home, ".dmrc")
	var lines []string
	found := false
	for _, line := range strings.Split(strings.TrimRight(t.text(path), "\n"), "\n") {
		if strings.HasPrefix(line, "Session=") {
			line, found = "Session="+session, true
		}
		if line != "" {
			lines = append(lines, line)
		}
	}
	if !found {
		lines = append(lines, "[Desktop]", "Session="+session)
	}
	if err := write(path, []byte(strings.Join(lines, "\n")+"\n")); err != nil {
		fmt.Fprintln(os.Stderr, "setup-tool:", err)
	}
}

func (t *Tool) serve(r request) *answer {
	a, w := &answer{}, words{ja: r["lang"] == "ja"}
	fail := func(text string) {
		if text != "" {
			a.add("error", text)
		}
	}
	switch r["op"] {
	case "status":
		t.status(w, a)
	case "check":
		t.check(w, a)
	case "settings":
		s := t.settings()
		s.Daily, s.Master = r["daily"] == "1", r["master"] == "1"
		if err := save(t.state("settings.json"), s); err != nil {
			fail(err.Error())
		}
	case "probe":
		key, text := Probe(r["media"], w.ja)
		a.add("shell", key)
		a.add("text", text)
	case "update":
		fail(t.start(w, Job{Kind: "update", Japanese: w.ja}))
	case "add":
		sh := find(r["shell"])
		if sh == nil {
			fail(w.say("シェルを選んでください。", "Choose a shell."))
			break
		}
		if sh.key != "reactos" {
			if key, text := Probe(r["media"], w.ja); key != sh.key {
				fail(text)
				break
			}
		}
		fail(t.start(w, Job{Kind: "add", Shell: sh.key, Media: r["media"], Switch: r["switch"] == "1", Japanese: w.ja}))
	case "progress":
		t.progress(w, a)
	case "seen":
		t.seen()
	case "switch":
		problem, notice := t.switchTo(w, r["shell"], r["display"])
		fail(problem)
		if notice != "" {
			a.add("notice", notice)
		}
	default:
		fail("unknown operation " + r["op"])
	}
	return a
}

// serveFile answers the request in the file PATH, which goes at once.
func (t *Tool) serveFile(path string) int {
	data, err := os.ReadFile(path)
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	os.Remove(path)
	r := request{}
	for _, line := range strings.Split(string(data), "\n") {
		if key, value, ok := strings.Cut(line, "="); ok {
			r[key] = value
		}
	}
	a := t.serve(r)
	if r["result"] == "" {
		return 2
	}
	if err := write(r["result"], []byte("ok\n"+strings.Join(a.lines, "\n")+"\n")); err != nil {
		panic(exit.Fail("%v", err))
	}
	return 0
}

// daily looks for a newer version once a day and has the window tell of it,
// each version once a day at most.
func (t *Tool) daily() int {
	if t.nix() || t.owner != nil || !t.settings().Daily || t.busy() {
		return 0
	}
	var last struct {
		Time int64 `json:"time"`
	}
	load(t.state("daily.json"), &last)
	now := time.Now().Unix()
	if now >= last.Time && now-last.Time < 20*3600 {
		return 0
	}
	a := &answer{}
	t.check(words{}, a)
	found := map[string]string{}
	for _, line := range a.lines {
		key, value, _ := strings.Cut(line, "=")
		found[key] = value
	}
	if found["error"] != "" {
		fmt.Fprintln(os.Stderr, "setup-tool:", found["error"])
		return 0 // no network yet: again in an hour
	}
	last.Time = now
	if err := save(t.state("daily.json"), last); err != nil {
		panic(exit.Fail("%v", err))
	}
	if found["available"] == "1" && !t.busy() {
		t.seen() // the notice opens the window for this version, not for the last update
		t.window("/new", found["latest"])
	}
	return 0
}

// window starts the settings window in the running session.
func (t *Tool) window(args ...string) {
	program := os.Getenv("WIN4WINE_SETUP_WINDOW")
	if program == "" {
		program = filepath.Join(t.Root, ".local/bridge/win4wine-wine")
	}
	c := t.command(program, append([]string{`C:\xp\linux-apps\win4wine-settings.exe`}, args...)...)
	c.Env = session()
	c.SysProcAttr = &syscall.SysProcAttr{Setsid: true}
	if err := c.Start(); err != nil {
		fmt.Fprintln(os.Stderr, "setup-tool:", err)
	}
}

func Main(args []string) int {
	if len(args) == 0 {
		panic(exit.Fail("usage: w4w setup-tool FILE | job | daily | OP [KEY=VALUE...]"))
	}
	t, err := open()
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	switch {
	case args[0] == "job":
		return t.job()
	case args[0] == "daily":
		return t.daily()
	case strings.HasPrefix(args[0], "/"):
		return t.serveFile(args[0])
	}
	r := request{"op": args[0]}
	for _, v := range args[1:] {
		key, value, _ := strings.Cut(v, "=")
		r[key] = value
	}
	for _, line := range t.serve(r).lines {
		fmt.Println(line)
	}
	return 0
}
