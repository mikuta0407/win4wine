package winerun

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// program writes a script NAME that counts its runs and ends itself with
// SIGNAL ("": with status 1) for the first FAILS of them; it returns the script and the counter.
func program(t *testing.T, name, signal string, fails string) (string, func() int) {
	t.Helper()
	dir := t.TempDir()
	path, runs := filepath.Join(dir, name), filepath.Join(dir, "runs")
	end := "kill -" + signal + " $$"
	if signal == "" {
		end = "exit 1"
	}
	script := "#!/bin/sh\necho run >> '" + runs + "'\n" +
		"[ $(wc -l < '" + runs + "') -gt " + fails + " ] || " + end + "\n"
	if err := os.WriteFile(path, []byte(script), 0o755); err != nil {
		t.Fatal(err)
	}
	return path, func() int {
		data, _ := os.ReadFile(runs)
		return strings.Count(string(data), "\n")
	}
}

func TestRunAgain(t *testing.T) {
	for _, c := range []struct {
		name, signal, fails string
		kept                bool
		runs, status        int
	}{
		{"wine", "KILL", "0", false, 1, 0},
		{"wine", "KILL", "1", false, 2, 0},
		{"wine", "SEGV", "2", false, 3, 0},
		{"wine", "KILL", "9", false, 3, -9},  // not for ever
		{"wine", "TERM", "1", false, 1, -15}, // someone stopped it
		{"wine", "KILL", "1", true, 1, -9},   // its output would come twice
		{"wineserver", "KILL", "1", false, 1, -9},
		{"7z", "SEGV", "1", false, 1, -11},
	} {
		path, runs := program(t, c.name, c.signal, c.fails)
		o := Opts{Check: true, Quiet: true}
		if c.kept {
			o.Stdout = &strings.Builder{}
		}
		status, err := Run(o, path)
		if status != c.status || (err != nil) != (c.status != 0) || runs() != c.runs {
			t.Errorf("%+v: status %d, %d runs, error %v", c, status, runs(), err)
		}
	}
}

// An import into the registry that fails is run again; other programs are not.
func TestImportAgain(t *testing.T) {
	importPause = 0
	for _, c := range []struct {
		args         string
		fails        string
		runs, status int
	}{
		{`C:\windows\syswow64\regedit.exe /s Z:\a.reg`, "1", 2, 0},
		{`regedit /S Z:\a.reg`, "1", 2, 0},
		{`regedit /s Z:\a.reg`, "9", 3, 1}, // not for ever
		{`regedit /E Z:\a.reg`, "1", 1, 1},
		{`reg add HKCU\A`, "1", 1, 1},
	} {
		path, runs := program(t, "wine", "", c.fails)
		status, err := Run(Opts{Check: true, Quiet: true}, append([]string{path}, strings.Fields(c.args)...)...)
		if status != c.status || (err != nil) != (c.status != 0) || runs() != c.runs {
			t.Errorf("%+v: status %d, %d runs, error %v", c, status, runs(), err)
		}
	}
}

// Wine writes no file types into the user's Linux desktop.
func TestWithoutMenuBuilder(t *testing.T) {
	for _, c := range [][2]string{
		{"", "winemenubuilder.exe=d"},
		{"mscoree=", "mscoree=;winemenubuilder.exe=d"},
		{"mscoree=;winemenubuilder.exe=d", "mscoree=;winemenubuilder.exe=d"},
	} {
		if got, _ := Getenv(withoutMenuBuilder([]string{"A=1", "WINEDLLOVERRIDES=" + c[0]}), "WINEDLLOVERRIDES"); got != c[1] {
			t.Errorf("%q: %q, want %q", c[0], got, c[1])
		}
	}
}
