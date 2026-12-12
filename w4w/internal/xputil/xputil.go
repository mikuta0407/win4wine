// Package xputil has what the XP prefix commands (create, stage, extras,
// migrate, xp-prefix, pins) share beyond the phase 1 packages: Python's
// read_text/write_text, running programs as their subprocess.run calls
// did (raising on failure), and regedit imports from a named temporary
// file as their tempfile.TemporaryDirectory() blocks wrote them.
package xputil

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
	"unicode/utf8"

	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// Must panics with ERR (an uncaught Python exception).
func Must(err error) {
	if err != nil {
		panic(err)
	}
}

// ReadText is Path.read_text(): UTF-8, strict, universal newlines.
func ReadText(path string) (string, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	if !utf8.Valid(data) {
		return "", &textenc.DecodeError{Codec: "utf-8", Reason: "invalid utf-8 in " + path, End: 1}
	}
	return textenc.Universal(string(data)), nil
}

// ReadTextReplace is Path.read_text(errors='replace').
func ReadTextReplace(path string) (string, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	return textenc.Universal(textenc.UTF8Replace(data)), nil
}

// WriteText is Path.write_text(TEXT): UTF-8, no newline translation on Linux.
func WriteText(path, text string) error {
	return os.WriteFile(path, []byte(text), 0o666)
}

// Run is subprocess.run(CMD, env=ENV, check=CHECK, timeout=TIMEOUT) with
// inherited output; an error that Python raised panics.
func Run(env []string, check bool, timeout time.Duration, cmd ...string) int {
	status, err := winerun.Run(winerun.Opts{Env: env, Check: check, Timeout: timeout}, cmd...)
	Must(err)
	return status
}

// RunQuiet is Run with stdout and stderr to /dev/null.
func RunQuiet(env []string, check bool, timeout time.Duration, cmd ...string) int {
	status, err := winerun.Run(winerun.Opts{Env: env, Check: check, Timeout: timeout, Quiet: true}, cmd...)
	Must(err)
	return status
}

// RunNoStdout is Run with stdout=DEVNULL.
func RunNoStdout(env []string, check bool, timeout time.Duration, cmd ...string) int {
	status, err := winerun.Run(winerun.Opts{Env: env, Check: check, Timeout: timeout, Stdout: winerun.Discard}, cmd...)
	Must(err)
	return status
}

// Capture is subprocess.run(CMD, capture_output=True, text=True, ...):
// stdout and stderr as text (decoded with 'replace' when REPLACE, else
// strictly), and the status. INPUT, when not nil, is the program's stdin.
func Capture(env []string, timeout time.Duration, input *string, replace bool, cmd ...string) (string, string, int) {
	var out, errOut strings.Builder
	o := winerun.Opts{Env: env, Timeout: timeout, Stdout: &out, Stderr: &errOut}
	if input != nil {
		o.Stdin = strings.NewReader(*input)
	}
	status, err := winerun.Run(o, cmd...)
	Must(err)
	return decode(out.String(), replace), decode(errOut.String(), replace), status
}

func decode(s string, replace bool) string {
	if replace {
		s = textenc.UTF8Replace([]byte(s))
	} else if !utf8.ValidString(s) {
		panic(&textenc.DecodeError{Codec: "utf-8", Reason: "invalid utf-8", End: 1})
	}
	return textenc.Universal(s)
}

// Regedit writes each of TEXTS as UTF-16 to NAME in a new temporary folder
// and imports it with each of PROGRAMS (`wine PROGRAM /S Z:\...`,
// check=True), as the scripts' `with tempfile.TemporaryDirectory()` blocks
// did. No PROGRAMS: the 32-bit regedit.
func Regedit(wine string, env []string, name string, programs []string, texts ...string) {
	if len(programs) == 0 {
		programs = []string{`C:\windows\syswow64\regedit.exe`}
	}
	temp, err := os.MkdirTemp("", "tmp")
	Must(err)
	defer os.RemoveAll(temp)
	reg := filepath.Join(temp, name)
	for _, text := range texts {
		Must(textenc.WriteUTF16(reg, text))
		for _, program := range programs {
			Run(env, true, 0, wine, program, "/S", winerun.WindowsPath(reg))
		}
	}
}

// Which is shutil.which(NAME) or NAME, then Path.resolve() (not strict).
func Which(name string) string {
	path := name
	if !strings.Contains(name, "/") {
		if found, err := exec.LookPath(name); err == nil {
			path = found
		}
	}
	resolved, err := pypath.Resolve(path)
	Must(err)
	return resolved
}
