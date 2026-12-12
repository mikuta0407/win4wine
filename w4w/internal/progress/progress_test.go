package progress

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"
)

// The terminal drawing, compared with scripts/progress.py's on the same
// lines and the same clock (a terminal is not needed: both are told they
// have one). Skipped without python3.
func TestTerminalMatchesPython(t *testing.T) {
	if _, err := exec.LookPath("python3"); err != nil {
		t.Skip("no python3")
	}
	_, file, _, _ := runtime.Caller(0)
	script := filepath.Join(filepath.Dir(file), "../../../scripts/progress.py")
	if _, err := os.Stat(script); err != nil {
		t.Skip("no scripts/progress.py")
	}
	var lines []string
	lines = append(lines, ">>> Configuring", "checking for gcc... gcc", "git 10%", "git done", ">>> Compiling 25 files")
	for i := 1; i <= 30; i++ {
		lines = append(lines, "gcc -c -o dlls/foo/obj"+strings.Repeat("x", i)+".o -O2 src.c")
		if i%7 == 0 {
			lines = append(lines, "winegcc -o dlls/foo/foo.dll \\", "  dlls/foo/a.o -lbar", "   ", "bad � utf8")
		}
	}
	lines = append(lines, ">>> Linking")
	for i := 1; i <= 12; i++ {
		lines = append(lines, "["+string(rune('0'+i%10))+"/12] Linking target lib.so")
	}
	lines = append(lines, "[3/7] x", "long "+strings.Repeat("y", 300), ">>> short", "z")
	// Steps of the fake clock, in milliseconds, per line (cycled).
	steps := []int{50, 250, 10, 900, 3000, 0, 199, 201, 70000, 4000000}
	for _, width := range []string{"70", "20", "200"} {
		py := `
import sys, importlib.util, io
spec = importlib.util.spec_from_file_location('progress', sys.argv[1])
p = importlib.util.module_from_spec(spec); spec.loader.exec_module(p)
steps = [int(x) for x in sys.argv[3].split(',')]
t = [1000.0]
p.time.monotonic = lambda: t[0]
lines = sys.stdin.read().split('\n')
s = p.Status('build', True)
for i, line in enumerate(lines):
    t[0] += steps[i % len(steps)] / 1000
    s.line(line)
t[0] += 1.5
s.finish(int(sys.argv[2]))
`
		cmd := exec.Command("python3", "-c", py, script, "3", joinInts(steps))
		cmd.Env = append(os.Environ(), "COLUMNS="+width)
		cmd.Stdin = strings.NewReader(strings.Join(lines, "\n"))
		want, err := cmd.Output()
		if err != nil {
			t.Fatal(err)
		}
		t.Setenv("COLUMNS", width)
		base := time.Unix(1000, 0)
		clock := base
		monotonic = func() time.Time { return clock }
		var got bytes.Buffer
		s := newStatus("build", true)
		s.out = &got
		for i, line := range lines {
			clock = clock.Add(time.Duration(steps[i%len(steps)]) * time.Millisecond)
			s.line(line)
		}
		clock = clock.Add(1500 * time.Millisecond)
		s.finish(3)
		monotonic = time.Now
		if !bytes.Equal(got.Bytes(), want) {
			t.Errorf("COLUMNS=%s: output differs\ngo:  %q\npy:  %q", width, got.String(), want)
		}
	}
}

func joinInts(v []int) string {
	var b strings.Builder
	for i, n := range v {
		if i > 0 {
			b.WriteByte(',')
		}
		b.WriteString(strings.TrimSpace(strings.Repeat(" ", 0) + itoa(n)))
	}
	return b.String()
}

func itoa(n int) string {
	if n == 0 {
		return "0"
	}
	var d []byte
	for ; n > 0; n /= 10 {
		d = append([]byte{byte('0' + n%10)}, d...)
	}
	return string(d)
}
