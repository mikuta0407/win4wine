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

// EnvOr is this process's variable NAME, or FALLBACK when it is not set.
func EnvOr(name, fallback string) string {
	if value, ok := os.LookupEnv(name); ok {
		return value
	}
	return fallback
}

// CalledProcessError is subprocess.CalledProcessError (check=True).
type CalledProcessError struct {
	Cmd    []string
	Status int // negative: killed by that signal
}

func (e *CalledProcessError) Error() string {
	if e.Status < 0 {
		return fmt.Sprintf("Command %s died with signal %d.", fmt.Sprintf("%q", e.Cmd), -e.Status)
	}
	return fmt.Sprintf("Command %s returned non-zero exit status %d.", fmt.Sprintf("%q", e.Cmd), e.Status)
}

// TimeoutError is subprocess.TimeoutExpired.
type TimeoutError struct {
	Cmd     []string
	Timeout time.Duration
}

func (e *TimeoutError) Error() string {
	return fmt.Sprintf("Command %s timed out after %g seconds", fmt.Sprintf("%q", e.Cmd), e.Timeout.Seconds())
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
// status. So is an import into the registry ("regedit /s") that fails: it once
// did at a login on ARM64, and ended the session, while the same import
// worked at the next login. Doing it twice changes nothing.
// Programs whose input or output is kept here are not run again.
func Run(o Opts, cmd ...string) (int, error) {
	kept := o.Stdin != nil || o.Stdout != nil && o.Stdout != io.Discard || o.Stderr != nil && o.Stderr != io.Discard
	for try := 1; ; try++ {
		status, err := runOnce(o, cmd...)
		killed := status == -int(syscall.SIGKILL) || status == -int(syscall.SIGSEGV)
		failed := status > 0 && imports(cmd)
		if !killed && !failed || kept || filepath.Base(cmd[0]) != "wine" || try == wineTries {
			return status, err
		}
		if failed {
			fmt.Fprintf(os.Stderr, "Status %d from %s; running it again\n", status, fmt.Sprintf("%q", cmd))
			time.Sleep(importPause)
			continue
		}
		fmt.Fprintf(os.Stderr, "Signal %d ended %s; running it again\n", -status, fmt.Sprintf("%q", cmd))
	}
}

// importPause is the time before a failed import is run again.
var importPause = time.Second

// imports tells whether CMD is "wine regedit /s FILE": regedit by any path.
func imports(cmd []string) bool {
	if len(cmd) < 4 || !strings.EqualFold(cmd[2], "/s") {
		return false
	}
	program := strings.ToLower(cmd[1][strings.LastIndex(cmd[1], `\`)+1:])
	return program == "regedit" || program == "regedit.exe"
}

// withoutMenuBuilder is ENV (nil: os.Environ()) without winemenubuilder, which
// writes a prefix's file types and Start menu into the user's Linux desktop
// (~/.local/share/applications): a Linux program that opened a file by them
// started another shell's prefix, with a "wine" that need not exist.
func withoutMenuBuilder(env []string) []string {
	const name, off = "WINEDLLOVERRIDES", "winemenubuilder.exe=d"
	if env == nil {
		env = os.Environ()
	}
	overrides, _ := Getenv(env, name)
	if strings.Contains(overrides, "winemenubuilder.exe=") {
		return env
	}
	if overrides != "" {
		overrides += ";"
	}
	return Env(env, name+"="+overrides+off)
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
	if filepath.Base(cmd[0]) == "wine" {
		c.Env = withoutMenuBuilder(o.Env)
	}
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

// WindowsPath is 'Z:' + str(path).replace('/', '\\'): a Unix path as Wine's Z: drive has it.
func WindowsPath(path string) string {
	return "Z:" + strings.ReplaceAll(path, "/", "\\")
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
