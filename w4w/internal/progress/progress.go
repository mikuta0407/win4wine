// Package progress is `w4w progress`, the port of scripts/progress.py: run a
// build, keep its whole output in a log and show only how far it is.
//
//	w4w progress LOG NAME -- COMMAND [ARG...]
//
// On a terminal, a status line (step, bar, count, elapsed time and an
// estimate of the time left) and the build's last few lines are redrawn in
// place; elsewhere a line is printed for each step and every 10 percent. The
// exit status is the command's. The build scripts announce their steps with
// lines starting with ">>> "; ">>> Compiling N files" gives the number of
// compiler runs to count (WIN4WINE_PROGRESS is set for them, so they count
// only then), and ninja's own "[n/m]" counts are used as they are.
package progress

import (
	"fmt"
	"io"
	"os"
	"os/exec"
	"os/signal"
	"regexp"
	"strconv"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// monotonic is time.monotonic(); tests replace it.
var monotonic = time.Now

// tail is the number of lines of the build's output under the status line.
const tail = 4

// nonSpace is Python's \S for str patterns (not str.isspace()).
const nonSpace = `[^\t\n\v\f\r\x1c-\x1f \x{85}\x{a0}\x{1680}\x{2000}-\x{200a}\x{2028}\x{2029}\x{202f}\x{205f}\x{3000}]`

var (
	step    = regexp.MustCompile(`^>>> (.*)`)
	total   = regexp.MustCompile(`^Compiling (\d+) files`)
	ninja   = regexp.MustCompile(`^\[(\d+)/(\d+)\] (.*)`)
	compile = regexp.MustCompile(` -c -o (` + nonSpace + `+)`)
	output  = regexp.MustCompile(`^(` + nonSpace + `+)(?: .*)? -o (` + nonSpace + `+)`)
)

// clock is the script's clock(): int() truncates, // and % floor (a
// negative estimate shows as Python prints it).
func clock(seconds float64) string {
	s := int64(seconds)
	div := func(a, b int64) int64 {
		q := a / b
		if a%b != 0 && (a < 0) != (b < 0) {
			q--
		}
		return q
	}
	mod := func(a, b int64) int64 { return a - div(a, b)*b }
	if s >= 3600 {
		return fmt.Sprintf("%d:%02d:%02d", div(s, 3600), mod(div(s, 60), 60), mod(s, 60))
	}
	return fmt.Sprintf("%d:%02d", div(s, 60), mod(s, 60))
}

// short is a compiler run as the file it makes, another tool's run as the
// tool and the file it makes; other lines as they are.
func short(line string) string {
	if m := compile.FindStringSubmatch(line); m != nil {
		return "compile " + m[1]
	}
	if m := output.FindStringSubmatch(line); m != nil {
		return basename(m[1]) + " " + m[2]
	}
	return line
}

func basename(p string) string {
	if i := strings.LastIndex(p, "/"); i >= 0 {
		return p[i+1:]
	}
	return p
}

type status struct {
	name      string
	tty       bool
	step      string
	done      int64
	total     int64
	exact     bool
	tail      []string
	continued string
	start     time.Time
	stepStart time.Time
	drawn     int
	shown     int64
	last      time.Time
	out       io.Writer
}

func newStatus(name string, tty bool) *status {
	now := monotonic()
	return &status{name: name, tty: tty, step: "Starting", start: now, stepStart: now, shown: -1, out: os.Stdout}
}

// atoi is int() of a run of digits (int64: the counts are not bounded by
// the 32-bit int of 386).
func atoi(s string) int64 {
	n, _ := strconv.ParseInt(s, 10, 64)
	return n
}

func (s *status) line(text string) {
	if strings.HasSuffix(text, `\`) {
		s.continued += text[:len(text)-1]
		return
	}
	text, s.continued = s.continued+text, ""
	if m := step.FindStringSubmatch(text); m != nil {
		s.setStep(m[1])
		return
	}
	if m := ninja.FindStringSubmatch(text); m != nil {
		s.done, s.total, s.exact = atoi(m[1]), atoi(m[2]), true
		text = m[3]
	} else if s.total != 0 && strings.Contains(text, " -c -o ") {
		s.done++
	}
	if t := pystr.Strip(text); t != "" {
		s.tail = append(s.tail, short(t))
		if len(s.tail) > tail {
			s.tail = s.tail[len(s.tail)-tail:]
		}
	}
	s.update(false)
}

func (s *status) setStep(name string) {
	m := total.FindStringSubmatch(name)
	s.step, s.stepStart = name, monotonic()
	s.done, s.total, s.shown = 0, 0, -1
	if m != nil {
		s.total = atoi(m[1])
	}
	s.exact = false
	if !s.tty {
		fmt.Fprintf(s.out, "%s: %s\n", s.name, name)
	}
	s.update(true)
}

func (s *status) percent() (int64, bool) {
	if s.total == 0 {
		return 0, false
	}
	// make -n does not list every run exactly: hold at 99 until the step ends.
	limit := int64(99)
	if s.exact {
		limit = 100
	}
	p := floorDiv(s.done*100, s.total)
	if p > limit {
		p = limit
	}
	return p, true
}

func floorDiv(a, b int64) int64 {
	q := a / b
	if (a%b != 0) && ((a < 0) != (b < 0)) {
		q--
	}
	return q
}

func (s *status) update(force bool) {
	now := monotonic()
	if !s.tty {
		if p, ok := s.percent(); ok && floorDiv(p, 10) > s.shown {
			s.shown = floorDiv(p, 10)
			if p != 0 {
				fmt.Fprintf(s.out, "%s: %d%% (%d/%d), %s\n", s.name, p, s.done, s.total, clock(now.Sub(s.start).Seconds()))
			}
		}
		return
	}
	if !force && now.Sub(s.last) < 200*time.Millisecond {
		return
	}
	s.last = now
	width := terminalColumns()
	head := s.name + ": " + s.step
	if p, ok := s.percent(); ok {
		bar := int64(20)
		filled := floorDiv(p*bar, 100)
		head += fmt.Sprintf("  [%s%s] %3d%%  %d/%d", strings.Repeat("#", int(max(filled, 0))), strings.Repeat(".", int(max(bar-filled, 0))), p, s.done, s.total)
		elapsed := now.Sub(s.stepStart).Seconds()
		if s.done >= floorDiv(s.total, 20) && s.done != 0 {
			head += "  ~" + clock(elapsed*float64(s.total-s.done)/float64(s.done)) + " left"
		}
	}
	head += "  (" + clock(now.Sub(s.start).Seconds()) + ")"
	lines := []string{pystr.Slice(head, width-1)}
	for _, t := range s.tail {
		lines = append(lines, "  "+pystr.Slice(t, width-3))
	}
	var b strings.Builder
	if s.drawn > 0 {
		b.WriteString(strings.Repeat("\x1b[1A", s.drawn-1) + "\r")
	}
	for i, t := range lines {
		style := "\x1b[2m"
		if i == 0 {
			style = "\x1b[1m"
		}
		b.WriteString("\x1b[2K" + style + t + "\x1b[0m")
		if i < len(lines)-1 {
			b.WriteString("\n")
		}
	}
	// Clear what is left of a taller earlier drawing
	for i := 0; i < s.drawn-len(lines); i++ {
		b.WriteString("\n\x1b[2K")
	}
	if s.drawn > len(lines) {
		b.WriteString(strings.Repeat("\x1b[1A", s.drawn-len(lines)))
	}
	io.WriteString(s.out, b.String())
	s.drawn = len(lines)
}

func (s *status) finish(code int) {
	if s.tty && s.drawn > 0 {
		io.WriteString(s.out, strings.Repeat("\x1b[1A", s.drawn-1)+"\r\x1b[J")
	}
	result := "done"
	if code != 0 {
		result = fmt.Sprintf("failed (%d)", code)
	}
	fmt.Fprintf(s.out, "%s: %s in %s\n", s.name, result, clock(monotonic().Sub(s.start).Seconds()))
}

// stty runs stty with standard output as its terminal: the portable way to
// ask the terminal (tcgetattr, TIOCGWINSZ) without unsafe.
func stty(args ...string) (string, bool) {
	cmd := exec.Command("stty", args...)
	cmd.Stdin = os.Stdout
	out, err := cmd.Output()
	return string(out), err == nil
}

// terminalColumns is shutil.get_terminal_size((80, 24)).columns: COLUMNS,
// else the terminal's width, else 80.
func terminalColumns() int {
	// int(os.environ['COLUMNS']), as Python reads it; a width past what an
	// int holds on 386 cuts nothing either.
	if n, err := pyint.ParseBig(os.Getenv("COLUMNS"), 10); err == nil && n.Sign() > 0 {
		if !n.IsInt64() || n.Int64() > 1<<30 {
			return 1 << 30
		}
		return int(n.Int64())
	}
	if out, ok := stty("size"); ok {
		if f := strings.Fields(out); len(f) == 2 {
			if n, err := strconv.Atoi(f[1]); err == nil && n > 0 {
				return n
			}
		}
	}
	return 80
}

// isatty is sys.stdout.isatty(): stty -g succeeds where tcgetattr does.
func isatty() bool {
	_, ok := stty("-g")
	return ok
}

// splitLines splits PENDING at \r\n, \r and \n: the whole lines and the rest.
func splitLines(pending []byte) ([]string, []byte) {
	var lines []string
	start := 0
	for i := 0; i < len(pending); i++ {
		if pending[i] == '\n' || pending[i] == '\r' {
			lines = append(lines, string(pending[start:i]))
			if pending[i] == '\r' && i+1 < len(pending) && pending[i+1] == '\n' {
				i++
			}
			start = i + 1
		}
	}
	return lines, append([]byte(nil), pending[start:]...)
}

const usage = "w4w progress LOG NAME -- COMMAND [ARG...]"

// Main runs `w4w progress LOG NAME -- COMMAND [ARG...]`.
func Main(args []string) int {
	if len(args) < 4 || args[2] != "--" {
		fmt.Fprintln(os.Stderr, usage)
		return 1
	}
	log, name, command := args[0], args[1], args[3:]
	term, hasTerm := os.LookupEnv("TERM")
	tty := hasTerm && term != "" && term != "dumb" && isatty()
	st := newStatus(name, tty)
	out, err := os.Create(log)
	if err != nil {
		panic(err)
	}
	defer out.Close()
	cmd := exec.Command(command[0], command[1:]...)
	cmd.Env = winerun.Env(nil, "WIN4WINE_PROGRESS=1")
	pipe, err := cmd.StdoutPipe()
	if err != nil {
		panic(err)
	}
	cmd.Stderr = cmd.Stdout
	cmd.Stdin = nil
	if err := cmd.Start(); err != nil {
		panic(err)
	}
	// The terminal's Ctrl+C reaches the build too; wait for it to stop.
	signal.Ignore(os.Interrupt)
	var pending []byte
	buf := make([]byte, 65536)
	for {
		n, err := pipe.Read(buf)
		if n > 0 {
			chunk := buf[:n]
			out.Write(chunk)
			pending = append(pending, chunk...)
			// git's progress ends its lines with \r
			var lines []string
			lines, pending = splitLines(pending)
			for _, line := range lines {
				st.line(textenc.UTF8Replace([]byte(line)))
			}
		}
		if err != nil {
			break
		}
	}
	if len(pending) > 0 {
		st.line(textenc.UTF8Replace(pending))
	}
	code := 0
	if err := cmd.Wait(); err != nil {
		if ee, ok := err.(*exec.ExitError); ok {
			code = ee.ExitCode()
			if ws, ok := ee.Sys().(syscall.WaitStatus); ok && ws.Signaled() {
				code = -int(ws.Signal())
			}
		} else {
			panic(err)
		}
	}
	out.Close()
	st.finish(code)
	if code < 0 {
		return 128 - code
	}
	return code
}
