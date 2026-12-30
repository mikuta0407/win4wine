// Package winerun runs Wine and other programs as the Python scripts did
// with subprocess.run, and has the helpers they shared: the checkout's
// root, the user's login name, environments, and .reg files for regedit.
package winerun

import (
	"context"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"os/user"
	"path/filepath"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

// Root is the checkout the w4w binary belongs to: $W4W_ROOT if set, else
// two folders above the executable (CHECKOUT/.local/bin/w4w). It stands for
// Python's Path(__file__).resolve().parents[1].
func Root() string {
	if root := os.Getenv("W4W_ROOT"); root != "" {
		return root
	}
	exe, err := os.Executable()
	if err == nil {
		if real, err := filepath.EvalSymlinks(exe); err == nil {
			exe = real
		}
		return filepath.Dir(filepath.Dir(filepath.Dir(exe)))
	}
	return "."
}

// LoginName is pwd.getpwuid(os.getuid()).pw_name ($USER when the account
// is not in /etc/passwd).
func LoginName() string {
	if u, err := user.Current(); err == nil && u.Username != "" {
		return u.Username
	}
	return os.Getenv("USER")
}

// Env is dict(BASE, **SET) as an environment: SET is "NAME=VALUE" items
// that replace or add variables; BASE nil is os.Environ().
func Env(base []string, set ...string) []string {
	if base == nil {
		base = os.Environ()
	}
	out := make([]string, 0, len(base)+len(set))
	replaced := map[string]bool{}
	for _, kv := range set {
		name, _, _ := strings.Cut(kv, "=")
		replaced[name] = true
	}
	for _, kv := range base {
		name, _, _ := strings.Cut(kv, "=")
		if !replaced[name] {
			out = append(out, kv)
		}
	}
	// Keep the order of SET (a later item wins over an earlier one).
	seen := map[string]int{}
	for _, kv := range set {
		name, _, _ := strings.Cut(kv, "=")
		if i, ok := seen[name]; ok {
			out[i] = kv
			continue
		}
		seen[name] = len(out)
		out = append(out, kv)
	}
	return out
}

// LeaveSession removes the variables of a win4wine session from this
// process's environment. w4w may be started from a terminal in one: its Wine
// would then take the other prefix for that session's shell (from the Windows
// 2000 desktop, XP's prefix got Windows 2000's All Users folders, and XP's
// Start menu no programs).
func LeaveSession() {
	if _, inside := os.LookupEnv("WIN4WINE_EXTERNAL_SHELL"); !inside {
		return
	}
	for _, kv := range os.Environ() {
		name, _, _ := strings.Cut(kv, "=")
		if strings.HasPrefix(name, "WIN4WINE_") && name != "WIN4WINE_PROGRESS" || name == "WINEDLLOVERRIDES" {
			os.Unsetenv(name)
		}
	}
}

// Unset is env.pop(NAME) for each NAME.
func Unset(env []string, names ...string) []string {
	out := make([]string, 0, len(env))
	for _, kv := range env {
		name, _, _ := strings.Cut(kv, "=")
		drop := false
		for _, n := range names {
			if n == name {
				drop = true
			}
		}
		if !drop {
			out = append(out, kv)
		}
	}
	return out
}

// Getenv is ENV's value of NAME.
func Getenv(env []string, name string) (string, bool) {
	for i := len(env) - 1; i >= 0; i-- {
		if n, v, ok := strings.Cut(env[i], "="); ok && n == name {
			return v, true
		}
	}
	return "", false
}

// CalledProcessError is subprocess.CalledProcessError (check=True).
type CalledProcessError struct {
	Cmd    []string
	Status int // negative: killed by that signal
}

func (e *CalledProcessError) Error() string {
	if e.Status < 0 {
		return fmt.Sprintf("Command %s died with signal %d.", cmdRepr(e.Cmd), -e.Status)
	}
	return fmt.Sprintf("Command %s returned non-zero exit status %d.", cmdRepr(e.Cmd), e.Status)
}

// TimeoutError is subprocess.TimeoutExpired.
type TimeoutError struct {
	Cmd     []string
	Timeout time.Duration
}

func (e *TimeoutError) Error() string {
	return fmt.Sprintf("Command %s timed out after %g seconds", cmdRepr(e.Cmd), e.Timeout.Seconds())
}

func cmdRepr(cmd []string) string {
	items := make([]string, len(cmd))
	for i, c := range cmd {
		items[i] = pystr.Repr(c)
	}
	return "'[" + strings.Join(items, ", ") + "]'"
}

// Opts are subprocess.run's keywords.
type Opts struct {
	Env     []string      // nil: os.Environ()
	Check   bool          // check=True: a nonzero status is a *CalledProcessError
	Timeout time.Duration // 0: none; on expiry the program is killed (*TimeoutError)
	Quiet   bool          // stdout and stderr to /dev/null
	Stdin   io.Reader     // nil: inherited; use strings.NewReader for input=
	Stdout  io.Writer     // nil: inherited (or /dev/null when Quiet)
	Stderr  io.Writer     // nil: inherited (or /dev/null when Quiet)
	Dir     string        // cwd
	NoStdin bool          // stdin=DEVNULL
}

// Discard is a writer for stdout=DEVNULL alone (Quiet covers both).
var Discard = io.Discard

// wineTries is how often Run starts a Wine program that a signal ends.
const wineTries = 3

// Run is subprocess.run(CMD, ...): the exit status (negative for a signal),
// and an error when the program could not run, timed out, or (Check)
// failed.
//
// A Wine program that SIGKILL or SIGSEGV ends is started again. wineserver
// kills a program that is not gone half a second after its last thread, which
// a slow disk or Box64 (ARM64) can take: its work was done, but not its exit
// status. Programs whose input or output is kept here are not run again.
func Run(o Opts, cmd ...string) (int, error) {
	kept := o.Stdin != nil || o.Stdout != nil && o.Stdout != io.Discard || o.Stderr != nil && o.Stderr != io.Discard
	for try := 1; ; try++ {
		status, err := runOnce(o, cmd...)
		killed := status == -int(syscall.SIGKILL) || status == -int(syscall.SIGSEGV)
		if !killed || kept || filepath.Base(cmd[0]) != "wine" || try == wineTries {
			return status, err
		}
		fmt.Fprintf(os.Stderr, "Signal %d ended %s; running it again\n", -status, cmdRepr(cmd))
	}
}

func runOnce(o Opts, cmd ...string) (int, error) {
	ctx := context.Background()
	if o.Timeout > 0 {
		var cancel context.CancelFunc
		ctx, cancel = context.WithTimeout(ctx, o.Timeout)
		defer cancel()
	}
	c := exec.CommandContext(ctx, cmd[0], cmd[1:]...)
	c.Env = o.Env
	c.Dir = o.Dir
	switch {
	case o.Stdin != nil:
		c.Stdin = o.Stdin
	case o.NoStdin:
		c.Stdin = nil
	default:
		c.Stdin = os.Stdin
	}
	c.Stdout, c.Stderr = os.Stdout, os.Stderr
	if o.Quiet {
		c.Stdout, c.Stderr = nil, nil
	}
	if o.Stdout != nil {
		c.Stdout = o.Stdout
		if o.Stdout == io.Discard {
			c.Stdout = nil
		}
	}
	if o.Stderr != nil {
		c.Stderr = o.Stderr
		if o.Stderr == io.Discard {
			c.Stderr = nil
		}
	}
	err := c.Run()
	if ctx.Err() == context.DeadlineExceeded {
		return 0, &TimeoutError{cmd, o.Timeout}
	}
	status := 0
	if err != nil {
		var ee *exec.ExitError
		if !errors.As(err, &ee) {
			return 0, err
		}
		status = ee.ExitCode()
		if ws, ok := ee.Sys().(syscall.WaitStatus); ok && ws.Signaled() {
			status = -int(ws.Signal())
		}
	}
	if o.Check && status != 0 {
		return status, &CalledProcessError{cmd, status}
	}
	return status, nil
}

// Output is subprocess.run(CMD, capture_output=True): stdout, the status.
func Output(o Opts, cmd ...string) ([]byte, int, error) {
	var out strings.Builder
	o.Stdout = &out
	status, err := Run(o, cmd...)
	return []byte(out.String()), status, err
}

// Wine runs one wine program with one environment.
type Wine struct {
	Path string   // the wine program, a path or a name looked up in PATH
	Env  []string // its environment; nil is os.Environ()
}

// Run is subprocess.run([wine, *ARGS], env=env, check=True), the output
// inherited.
func (w *Wine) Run(args ...string) error {
	_, err := Run(Opts{Env: w.Env, Check: true}, append([]string{w.Path}, args...)...)
	return err
}

// RunOpts runs wine with ARGS and O (O.Env defaults to the Wine's).
func (w *Wine) RunOpts(o Opts, args ...string) (int, error) {
	if o.Env == nil {
		o.Env = w.Env
	}
	return Run(o, append([]string{w.Path}, args...)...)
}

// Server is Path(wine).with_name('wineserver').
func (w *Wine) Server() string {
	dir := filepath.Dir(w.Path)
	if !strings.Contains(w.Path, "/") {
		return "wineserver"
	}
	return filepath.Join(dir, "wineserver")
}

// ResolvedServer is Path(shutil.which(wine) or wine).resolve().with_name('wineserver').
func (w *Wine) ResolvedServer() string {
	path := w.Path
	if !strings.Contains(path, "/") {
		if found, err := exec.LookPath(path); err == nil {
			path = found
		}
	}
	if abs, err := filepath.Abs(path); err == nil {
		path = abs
	}
	if real, err := filepath.EvalSymlinks(path); err == nil {
		path = real
	}
	return filepath.Join(filepath.Dir(path), "wineserver")
}

// ServerWait is `wineserver -w` (check as given, TIMEOUT 0 for none).
func (w *Wine) ServerWait(check bool, timeout time.Duration) error {
	_, err := Run(Opts{Env: w.Env, Check: check, Timeout: timeout}, w.Server(), "-w")
	return err
}

// ServerKill is `wineserver -k`.
func (w *Wine) ServerKill(check bool, timeout time.Duration) error {
	_, err := Run(Opts{Env: w.Env, Check: check, Timeout: timeout}, w.Server(), "-k")
	return err
}

// WindowsPath is 'Z:' + str(path).replace('/', '\\'): a Unix path as Wine's Z: drive has it.
func WindowsPath(path string) string {
	return "Z:" + strings.ReplaceAll(path, "/", "\\")
}

// Regedit imports the .reg TEXT with each of PROGRAMS (`wine PROGRAM /S
// FILE`, check=True), from a UTF-16 file in a temporary folder. No
// PROGRAMS: the 32-bit regedit.
func (w *Wine) Regedit(text string, programs ...string) error {
	if len(programs) == 0 {
		programs = []string{`C:\windows\syswow64\regedit.exe`}
	}
	temp, err := os.MkdirTemp("", "tmp")
	if err != nil {
		return err
	}
	defer os.RemoveAll(temp)
	reg := filepath.Join(temp, "extras.reg")
	if err := textenc.WriteUTF16(reg, text); err != nil {
		return err
	}
	for _, program := range programs {
		if err := w.Run(program, "/S", WindowsPath(reg)); err != nil {
			return err
		}
	}
	return nil
}

// RegFile is the text of a .reg file of KEYS in order, each with its value
// lines: "Windows Registry Editor Version 5.00", a blank line, then
// "[KEY]", its lines and a blank line for each, joined with \r\n and
// ending in \r\n, as the Python modules wrote them.
func RegFile(keys []string, values func(key string) []string) string {
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for _, k := range keys {
		lines = append(lines, "["+k+"]")
		lines = append(lines, values(k)...)
		lines = append(lines, "")
	}
	return strings.Join(lines, "\r\n") + "\r\n"
}

// RegQuote is a .reg string: in quotes, backslashes and quotes escaped.
func RegQuote(s string) string {
	return `"` + strings.ReplaceAll(strings.ReplaceAll(s, `\`, `\\`), `"`, `\"`) + `"`
}

// HexBytes is ','.join(f'{b:02x}' for b in data).
func HexBytes(data []byte) string {
	var b strings.Builder
	for i, c := range data {
		if i > 0 {
			b.WriteByte(',')
		}
		fmt.Fprintf(&b, "%02x", c)
	}
	return b.String()
}
