package setuptool

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/exit"
)

// Job is an update or a new shell, and how far it is: .local/setup-tool/job.json.
// It runs on its own, whether or not the window is open, and holds job.lock
// for its life, for which a log off waits (session/supervisor.c).
type Job struct {
	Kind     string `json:"kind"` // update or add
	Shell    string `json:"shell,omitempty"`
	Media    string `json:"media,omitempty"`
	Switch   bool   `json:"switch,omitempty"`
	Session  string `json:"session,omitempty"` // of the new shell, once it is there
	Japanese bool   `json:"japanese"`

	Status  string `json:"status"` // running, done, failed or cancelled
	Target  string `json:"target,omitempty"`
	Stage   int    `json:"stage"`
	Percent int    `json:"percent"`          // of the whole
	Detail  int    `json:"detail,omitempty"` // of a download or a build in this stage
	Built   bool   `json:"built,omitempty"`  // Wine is built here, not downloaded
	Error   string `json:"error,omitempty"`
	Seen    bool   `json:"seen,omitempty"`
}

// The stages, as the window lists them.
const (
	stageFetch = iota
	stagePackages
	stageWine
	stageShell
	stageLogin
	stages
)

// weights are the parts of the bar.
var weights = [stages]int{5, 10, 45, 35, 5}

// headings are scripts/setup.sh's steps ("=== NAME") by stage; the others
// belong to the shell.
var headings = map[string]int{"Packages": stagePackages, "Tools": stageWine, "Wine": stageWine, "Bridge": stageWine,
	"Wayland compositor": stageWine, "Login screen and cursors": stageLogin,
	"The other logon screens": stageLogin, "Done": stageLogin}

func (t *Tool) lock(wait bool) (*os.File, bool) {
	path := t.state("job.lock")
	os.MkdirAll(filepath.Dir(path), 0o755)
	f, err := os.OpenFile(path, os.O_RDWR|os.O_CREATE, 0o644)
	if err != nil {
		return nil, false
	}
	for end := time.Now().Add(5 * time.Second); ; time.Sleep(50 * time.Millisecond) {
		if syscall.Flock(int(f.Fd()), syscall.LOCK_EX|syscall.LOCK_NB) == nil {
			return f, true
		}
		if !wait || time.Now().After(end) {
			f.Close()
			return nil, false
		}
	}
}

func (t *Tool) busy() bool {
	f, free := t.lock(false)
	if free {
		f.Close()
	}
	return !free
}

func (t *Tool) saveJob(j *Job) {
	if err := save(t.state("job.json"), j); err != nil {
		fmt.Fprintln(os.Stderr, "setup-tool:", err)
	}
}

// start starts the job J, in a process of its own; the problem, or "".
func (t *Tool) start(w words, j Job) string {
	if t.nix() {
		return t.nixText(w)
	}
	if t.owner != nil {
		return t.ownerText(w)
	}
	if t.busy() {
		return w.say("別の更新か追加が進行中です。", "Another update or addition is running.")
	}
	if j.Kind == "update" && t.changed() {
		return t.changedText(w)
	}
	if _, err := os.Stat(t.helper()); err != nil {
		return w.say("更新の準備ができていません。scripts/setup.sh を 1 度実行してください。",
			"This is not set up for updates yet: run scripts/setup.sh once.")
	}
	if j.Kind == "add" {
		j.Stage = stagePackages
	}
	j.Status = "running"
	t.saveJob(&j)
	log, err := os.Create(t.state("job.log"))
	if err != nil {
		return err.Error()
	}
	defer log.Close()
	self, err := os.Executable()
	if err != nil {
		return err.Error()
	}
	c := t.command(self, "setup-tool", "job")
	c.Env = session()
	c.Stdout, c.Stderr = log, log
	c.SysProcAttr = &syscall.SysProcAttr{Setsid: true}
	if err := c.Start(); err != nil {
		return err.Error()
	}
	// Until it has its lock, it would look like one that broke off.
	for end := time.Now().Add(5 * time.Second); !t.busy() && time.Now().Before(end); {
		var now Job
		if load(t.state("job.json"), &now) && now.Status != "running" {
			break
		}
		time.Sleep(20 * time.Millisecond)
	}
	return ""
}

func (t *Tool) progress(w words, a *answer) {
	var j Job
	if !load(t.state("job.json"), &j) || j.Seen {
		a.add("job", "")
		return
	}
	if j.Status == "running" && !t.busy() {
		// Read again: it may have ended between the two.
		if load(t.state("job.json"), &j); j.Status == "running" {
			j.Status = "failed"
			j.Error = w.say("処理が途中で止まりました。もう一度実行してください。", "It stopped halfway. Please run it again.")
		}
	}
	a.add("job", j.Kind)
	a.add("jobstatus", j.Status)
	name := j.Target
	if s := find(j.Shell); s != nil {
		name = s.name
	}
	a.add("target", name)
	a.add("jobshell", j.Shell)
	a.add("jobswitch", flag(j.Switch))
	a.add("percent", j.Percent)
	if j.Error != "" {
		a.add("joberror", j.Error)
	}
	if j.Status == "done" && t.waits() {
		a.add("notice", w.say("すべてのユーザー用の XP は、まだ前のバージョンです。ログオフしてからログオンし直し、もう一度更新してください。",
			"XP for all users is still the version from before. Log off, log on again and update once more."))
	}
	a.add("log", t.state("job.log"))
	wine := w.say("Wine を取得", "Get Wine")
	if j.Built {
		wine = w.say("Wine をビルド", "Build Wine")
	}
	if j.Detail > 0 && j.Stage == stageWine && j.Status == "running" {
		wine += fmt.Sprintf(w.say("（%d%%）", " (%d%%)"), j.Detail)
	}
	texts := [stages]string{w.say("新しいバージョンを取得", "Get the new version"),
		w.say("必要なパッケージを確認", "Check the packages it needs"), wine,
		w.say("シェルのファイルを準備", "Prepare the shell's files"), w.say("ログイン画面を更新", "Update the login screen")}
	for i, text := range texts {
		if i == stageFetch && j.Kind == "add" {
			continue
		}
		state := "waiting"
		if i < j.Stage || j.Status == "done" {
			state = "done"
		} else if i == j.Stage && j.Status == "running" {
			state = "running"
		} else if i == j.Stage {
			state = j.Status
		}
		a.add("step", state+"|"+text)
	}
}

func (t *Tool) seen() {
	var j Job
	if load(t.state("job.json"), &j) && !t.busy() {
		j.Seen = true
		t.saveJob(&j)
	}
}

var errCancelled = errors.New("cancelled")

// broker is win4wine-setup-root (session/setup-root.c), which runs as root what
// scripts/setup.sh gives sudo.
type broker struct {
	socket  *os.File // the end that the programs started here inherit
	command *exec.Cmd
}

func (t *Tool) broker() (*broker, error) {
	fds, err := syscall.Socketpair(syscall.AF_UNIX, syscall.SOCK_SEQPACKET|syscall.SOCK_CLOEXEC, 0)
	if err != nil {
		return nil, err
	}
	ours, theirs := os.NewFile(uintptr(fds[0]), "broker"), os.NewFile(uintptr(fds[1]), "broker's")
	defer theirs.Close()
	c := t.asked("broker")
	c.Stdin, c.Stdout, c.Stderr = theirs, os.Stdout, os.Stderr
	if err := c.Start(); err != nil {
		ours.Close()
		return nil, err
	}
	theirs.Close()
	ready := make([]byte, 16)
	n, _ := syscall.Read(fds[0], ready) // "ready" after the password; nothing when it is refused
	if n > 0 && string(ready[:n]) == "ready" {
		return &broker{ours, c}, nil
	}
	ours.Close()
	err = c.Wait()
	var status *exec.ExitError
	if errors.As(err, &status) && status.ExitCode() == 126 {
		return nil, errCancelled
	}
	return nil, fmt.Errorf("pkexec: %v", err)
}

func (b *broker) end() {
	syscall.Write(int(b.socket.Fd()), nil) // an empty message
	b.socket.Close()
	b.command.Wait()
}

// brokerFD is the socket's number in the programs started here; those below
// are left to them.
const brokerFD = 9

// asRoot gives C the broker: the sudo that it finds first.
func (t *Tool) asRoot(b *broker, c *exec.Cmd) error {
	bin := t.state("bin")
	if err := os.MkdirAll(bin, 0o755); err != nil {
		return err
	}
	link := filepath.Join(bin, "sudo")
	os.Remove(link)
	if err := os.Symlink(t.helper(), link); err != nil {
		return err
	}
	env := []string{fmt.Sprintf("WIN4WINE_ROOT_FD=%d", brokerFD)}
	for _, v := range c.Env {
		if rest, ok := strings.CutPrefix(v, "PATH="); ok {
			v = "PATH=" + bin + ":" + rest
		}
		env = append(env, v)
	}
	c.Env = env
	c.ExtraFiles = make([]*os.File, brokerFD-3+1)
	c.ExtraFiles[brokerFD-3] = b.socket
	return nil
}

var (
	percentage = regexp.MustCompile(`(\d+)(?:\.\d+)?%`)
	// curl's --progress-bar, which a message may follow on the same line
	bar = regexp.MustCompile(`^[# ]*(\d+)\.\d+%`)
)

// follow reads the output of scripts/setup.sh for the shell number K of N: its
// steps and percentages into J, all of it into the log. The last line that is
// not a percentage is what a failure is about.
func (t *Tool) follow(out io.Reader, j *Job, k, n int) (last string) {
	r := bufio.NewReader(out)
	var line []byte
	part := 0
	for {
		c, err := r.ReadByte()
		if err == nil && c != '\n' && c != '\r' {
			line = append(line, c)
			continue
		}
		text := strings.TrimSpace(string(line))
		line = line[:0]
		if m := bar.FindStringSubmatch(text); m != nil {
			if p, _ := strconv.Atoi(m[1]); p <= 100 && p != j.Detail && j.Stage == stageWine {
				j.Detail = p
				t.advance(j, k, n, p)
			}
			text = strings.TrimSpace(text[len(m[0]):])
		}
		if name, ok := strings.CutPrefix(text, "=== "); ok {
			fmt.Println(text)
			stage, known := headings[name]
			if !known {
				stage = stageShell
			}
			// The later shells find the packages and Wine done.
			if k < n-1 && stage > stageShell {
				stage = stageShell
			}
			if stage > j.Stage {
				j.Stage = stage
			}
			j.Detail, part = 0, 0
			if stage == stageShell {
				part = 50
			}
			t.advance(j, k, n, part)
		} else if text != "" {
			fmt.Println(text)
			last = text
			if strings.HasPrefix(text, "Building Wine") {
				j.Built = true
				t.saveJob(j)
			}
			if m := percentage.FindStringSubmatch(text); m != nil && j.Built && j.Stage == stageWine {
				j.Detail, _ = strconv.Atoi(m[1])
				t.advance(j, k, n, j.Detail)
			}
		}
		if err != nil {
			return last
		}
	}
}

// advance moves the bar, never back: PART percent of the stage, for the shell K of N.
func (t *Tool) advance(j *Job, k, n, part int) {
	done := 0
	for i := 0; i < j.Stage; i++ {
		done += weights[i]
	}
	if j.Stage == stageShell {
		part = (k*100 + part) / n
	}
	done = done + weights[j.Stage]*part/100
	if done > j.Percent {
		j.Percent = done
	}
	t.saveJob(j)
}

// setup runs scripts/setup.sh for S; the problem, or "".
func (t *Tool) setup(b *broker, j *Job, s *shell, k, n int) error {
	args := []string{"--shell", s.key}
	add := j.Kind == "add"
	if add && s.key == "reactos" {
		language := "en"
		if j.Japanese {
			language = "ja"
		}
		args = append(args, "--lang", language)
	}
	if add && j.Media != "" {
		args = append(args, "--media", j.Media)
	}
	if add {
		// As large as the other shells
		if dpi := t.dpi(); dpi != 0 && dpi != 96 {
			args = append(args, "--dpi", strconv.Itoa(dpi))
		}
	}
	// The login screen of this shell too, where win4wine's are used: also of a
	// shell set up without one, which could not be switched to with its screen.
	// The one shown stays (the end of run changes it). And its Wayland session
	// where it has one, or the new shell's when others do.
	if t.exists(seat) {
		args = append(args, "--greeter-keep")
	}
	for _, other := range shells {
		if (add || other.key == s.key) && t.exists("/usr/share/wayland-sessions/"+other.session+"-wayland.desktop") {
			args = append(args, "--wayland")
			break
		}
	}
	fmt.Printf("setup.sh %s\n", strings.Join(args, " "))
	c := t.command(filepath.Join(t.Root, "scripts/setup.sh"), args...)
	if err := t.asRoot(b, c); err != nil {
		return err
	}
	out, in, err := os.Pipe()
	if err != nil {
		return err
	}
	c.Stdout, c.Stderr = in, in
	err = c.Start()
	in.Close()
	if err != nil {
		return err
	}
	// Programs that it leaves behind may keep the pipe: its end is the script's.
	said := make(chan string, 1)
	go func() { said <- t.follow(out, j, k, n) }()
	err = c.Wait()
	var last string
	select {
	case last = <-said:
	case <-time.After(time.Second):
	}
	out.Close()
	if err != nil {
		if last == "" {
			last = err.Error()
		}
		return errors.New(last)
	}
	return nil
}

var logPixels = regexp.MustCompile(`(?i)^"LogPixels"=dword:([0-9a-f]{8})`)

// dpi is the DPI of the shells' common prefix, or of XP's own where it is the
// only shell and installed for all users; 0 when it says nothing.
func (t *Tool) dpi() int {
	f, err := os.Open(filepath.Join(t.Root, ".local/shared/user.reg"))
	if err != nil && t.forAll() != nil {
		var config struct {
			Prefix string `json:"prefix"`
		}
		load(filepath.Join(t.Config, "session.json"), &config)
		f, err = os.Open(filepath.Join(config.Prefix, "user.reg"))
	}
	if err != nil {
		return 0
	}
	defer f.Close()
	in := false
	lines := bufio.NewScanner(f)
	lines.Buffer(nil, 16<<20)
	for lines.Scan() {
		line := lines.Text()
		if strings.HasPrefix(line, "[") {
			in = strings.HasPrefix(strings.ToLower(line), `[control panel\\desktop]`)
		} else if m := logPixels.FindStringSubmatch(line); in && m != nil {
			n, _ := strconv.ParseInt(m[1], 16, 32)
			return int(n)
		}
	}
	return 0
}

func (t *Tool) run(j *Job) error {
	w := words{ja: j.Japanese}
	login := t.loginSession()
	b, err := t.broker()
	if errors.Is(err, errCancelled) {
		return err
	} else if err != nil {
		fmt.Println(err)
		return errors.New(w.say("管理者の確認ができませんでした。", "The administrator could not be asked."))
	}
	defer b.end()
	var todo []*shell
	if j.Kind == "add" {
		todo = []*shell{find(j.Shell)}
	} else {
		to, problem := t.newest(w)
		if problem == "" {
			j.Target = to.name
			t.saveJob(j)
			problem = t.checkout(w, to)
		}
		if problem != "" {
			return errors.New(problem)
		}
		j.Stage = stagePackages
		t.advance(j, 0, 1, 0)
		for i := range shells {
			if t.installed(&shells[i]) {
				todo = append(todo, &shells[i])
			}
		}
	}
	for k, s := range todo {
		if err := t.setup(b, j, s, k, len(todo)); err != nil {
			return err
		}
	}
	// The login screen shown is still the one from before (and after a version
	// whose setup made each shell's the present one, it is again). The new
	// shell's session is chosen only now: its Wayland one came with the setup.
	if j.Kind == "add" && j.Switch {
		j.Session = t.session(todo[0])
		login = j.Session
		t.remember(j.Session)
		write(t.state("next"), []byte(j.Session+"\n"))
	}
	if login != "" {
		c := t.command("sudo", "/usr/bin/env", "WIN4WINE_TEST_ROOT="+t.System, t.helper(), "login-screen", login)
		if err := t.asRoot(b, c); err != nil {
			return err
		}
		c.Path = t.state("bin/sudo")
		if out, err := c.CombinedOutput(); err != nil && !isNoScreen(err) {
			fmt.Printf("login-screen %s: %v %s\n", login, err, out)
			return errors.New(w.say("ログイン画面を変更できませんでした。", "The login screen could not be changed."))
		}
	}
	return nil
}

func (t *Tool) job() int {
	held, ok := t.lock(true)
	if !ok {
		panic(exit.Fail("another job runs"))
	}
	defer held.Close()
	var j Job
	if !load(t.state("job.json"), &j) || j.Status != "running" {
		panic(exit.Fail("no job"))
	}
	err := t.run(&j)
	switch {
	case err == nil:
		j.Status, j.Percent, j.Stage = "done", 100, stageLogin
	case errors.Is(err, errCancelled):
		j.Status = "cancelled"
	default:
		j.Status, j.Error = "failed", err.Error()
		fmt.Println(err)
	}
	t.saveJob(&j)
	if j.Status != "cancelled" {
		t.window("/finished")
	}
	return flag(err != nil)
}
