package progress

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// The terminal drawing on the same lines and the same clock (a terminal is
// not needed: the status is told it has one), against what the Python
// version drew (testdata/terminal-COLUMNS.txt).
func TestTerminal(t *testing.T) {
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
		want, err := os.ReadFile(filepath.Join("testdata", "terminal-"+width+".txt"))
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
			t.Errorf("COLUMNS=%s: output differs\ngot:  %q\nwant: %q", width, got.String(), want)
		}
	}
}
