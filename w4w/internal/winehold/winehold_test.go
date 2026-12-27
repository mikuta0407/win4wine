package winehold

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"win4wine/w4w/internal/shared"
	"win4wine/w4w/internal/shellprefix"
)

const infTime = "1700000000"

// The shell's registration that Wine's update writes its own over.
const (
	shells = `@="C:\\ros\\shell32.dll"`
	wines  = `@="C:\\windows\\system32\\shell32.dll"`
)

// wine is a stand-in that does what Wine does when a program starts in a
// prefix: unless .update-timestamp is its wine.inf's time or says "disable",
// it updates the prefix, which registers its own shell32 and writes the time.
const wine = `#!/bin/sh
inf=$(dirname "$(dirname "$0")")/share/wine/wine.inf
now=$(stat -c %Y "$inf")
case $(cat "$WINEPREFIX/.update-timestamp" 2>/dev/null) in
disable*|"$now") ;;
*)  sed -i 's|^@="C:.*shell32.dll"$|@="C:\\\\windows\\\\system32\\\\shell32.dll"|' "$WINEPREFIX/system.reg"
    echo "$now" > "$WINEPREFIX/.update-timestamp" ;;
esac
`

type rig struct {
	t                      *testing.T
	wine, template, prefix string
}

// newRig is a Wine, a shell's template that its stage updated and registered
// (RECORD in .update-timestamp, "" for none), and the prefix of all shells
// with the template's part.
func newRig(t *testing.T, record string) *rig {
	t.Helper()
	root := t.TempDir()
	r := &rig{t, filepath.Join(root, "wine/bin/wine"), filepath.Join(root, "template"), filepath.Join(root, "shared")}
	inf := filepath.Join(root, "wine/share/wine/wine.inf")
	hive := "WINE REGISTRY Version 2\n;; x\n\n#arch=win64\n"
	files := map[string]string{
		r.wine: wine, inf: "",
		filepath.Join(r.template, "system.reg"): hive + "\n[Software\\\\Classes\\\\CLSID\\\\{00bb2763-6a77-11d0-a535-00c04fd7d062}\\\\InProcServer32] 1\n" +
			shells + "\n",
		filepath.Join(r.template, "user.reg"):         hive,
		filepath.Join(r.template, "userdef.reg"):      hive,
		filepath.Join(r.template, "dosdevices/.keep"): "",
	}
	if record != "" {
		files[filepath.Join(r.template, ".update-timestamp")] = record
	}
	for path, text := range files {
		if err := os.MkdirAll(filepath.Dir(path), 0o777); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(text), 0o777); err != nil {
			t.Fatal(err)
		}
	}
	when := time.Unix(1700000000, 0)
	if err := os.Chtimes(inf, when, when); err != nil {
		t.Fatal(err)
	}
	r.login()
	if got := r.registration(); got != shells {
		t.Fatalf("the prefix starts with %s", got)
	}
	return r
}

// login is what the session does before its first Wine program: `w4w shared
// use`, and `w4w wine-hold` (session/supervisor.c).
func (r *rig) login() {
	r.t.Helper()
	if err := (shared.Prefix{Dir: r.prefix}).Use("ros", r.template); err != nil {
		r.t.Fatal(err)
	}
	if _, err := Hold(r.prefix, r.wine); err != nil {
		r.t.Fatal(err)
	}
}

// program is the session's first Wine program.
func (r *rig) program() {
	r.t.Helper()
	c := exec.Command(r.wine, "explorer.exe")
	c.Env = append(os.Environ(), "WINEPREFIX="+r.prefix)
	if out, err := c.CombinedOutput(); err != nil {
		r.t.Fatalf("%v: %s", err, out)
	}
}

func (r *rig) read(name string) string {
	r.t.Helper()
	data, err := os.ReadFile(filepath.Join(r.prefix, name))
	if err != nil {
		r.t.Fatal(err)
	}
	return string(data)
}

func (r *rig) registration() string {
	r.t.Helper()
	for _, line := range strings.Split(r.read("system.reg"), "\n") {
		if strings.HasPrefix(line, "@=") {
			return line
		}
	}
	return "(none)"
}

func (r *rig) record() string { return strings.TrimSpace(r.read(".update-timestamp")) }

func (r *rig) stale() {
	r.t.Helper()
	if err := os.WriteFile(filepath.Join(r.prefix, ".update-timestamp"), []byte("12345\n"), 0o666); err != nil {
		r.t.Fatal(err)
	}
}

// What goes wrong without the login's steps: the stand-in does as Wine.
func TestWineUpdatesByItself(t *testing.T) {
	r := newRig(t, infTime+"\n")
	r.stale()
	r.program()
	if got := r.registration(); got != wines {
		t.Fatalf("the stand-in Wine left %s", got)
	}
}

// A record in the shared prefix that is not the template's: the login puts
// the template's there, Wine does not update, the shell's registration stays.
func TestStaleRecord(t *testing.T) {
	r := newRig(t, infTime+"\n")
	r.stale()
	r.login()
	if got := r.record(); got != infTime {
		t.Errorf("the record is %q after the login, want %s", got, infTime)
	}
	r.program()
	if got := r.registration(); got != shells {
		t.Errorf("the registration is %s, want the template's %s", got, shells)
	}
	if got := r.record(); got != infTime {
		t.Errorf("the record is %q, want %s", got, infTime)
	}
}

// The template cannot say (it has no record, or one of another Wine): the
// prefix is held, Wine does not update, the shell's registration stays; and
// the login after the template's stage has the template's record.
func TestHeld(t *testing.T) {
	for _, record := range []string{"", "1600000000\n"} {
		r := newRig(t, record)
		r.stale()
		r.login()
		if got := r.record(); got != shellprefix.Updating {
			t.Errorf("template %q: the record is %q, want %q", record, got, shellprefix.Updating)
		}
		r.program()
		if got := r.registration(); got != shells {
			t.Errorf("template %q: the registration is %s, want the template's %s", record, got, shells)
		}
		if err := os.WriteFile(filepath.Join(r.template, ".update-timestamp"), []byte(infTime+"\n"), 0o666); err != nil {
			t.Fatal(err)
		}
		r.login()
		if got := r.record(); got != infTime {
			t.Errorf("template %q: the record is %q after the stage, want %s", record, got, infTime)
		}
	}
}

func TestLeavesAlone(t *testing.T) {
	r := newRig(t, infTime+"\n")
	for _, text := range []string{infTime, "disable", shellprefix.Updating} {
		if err := os.WriteFile(filepath.Join(r.prefix, ".update-timestamp"), []byte(text+"\n"), 0o666); err != nil {
			t.Fatal(err)
		}
		held, err := Hold(r.prefix, r.wine)
		if err != nil || held != (text == shellprefix.Updating) {
			t.Errorf("%q: Hold: %v, %v", text, held, err)
		}
		if got := r.record(); got != text {
			t.Errorf("%q became %q", text, got)
		}
	}
	if _, err := Hold(t.TempDir(), r.wine); err == nil {
		t.Error("a folder without system.reg was taken for a prefix")
	}
}
