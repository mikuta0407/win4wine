package display

import (
	"os"
	"path/filepath"
	"reflect"
	"testing"

	"win4wine/w4w/internal/testkit"
)

// run is `w4w display ARGS` in a prefix with MARKER and a stand-in wine:
// its status and the `reg add` values it wrote (name: data).
func run(t *testing.T, marker string, args ...string) (int, map[string]string, []string) {
	t.Helper()
	prefix := t.TempDir()
	if err := os.WriteFile(filepath.Join(prefix, marker), []byte("{}"), 0o666); err != nil {
		t.Fatal(err)
	}
	wine := testkit.Install(t, t.TempDir())
	t.Setenv("WINEPREFIX", prefix)
	t.Setenv("WINE", wine.Path)
	status := Main(args)
	values := map[string]string{}
	var order []string
	for _, call := range wine.Calls(t) {
		name := testkit.Value(call.Args, "/v")
		values[name] = testkit.Value(call.Args, "/d")
		order = append(order, name)
	}
	return status, values, order
}

// --font-rendering is written only when given.
func TestFontRenderingExplicitOnly(t *testing.T) {
	for _, c := range []struct {
		args []string
		want []string
	}{{nil, nil}, {[]string{"--font-rendering", "xp"}, []string{"N"}}, {[]string{"--font-rendering", "wine"}, []string{"Y"}}} {
		status, values, order := run(t, "xp-shell.json", c.args...)
		if status != 0 {
			t.Fatalf("%q: status %d", c.args, status)
		}
		var writes []string
		for _, name := range order {
			if name == "AntialiasFakeBoldOrItalic" {
				writes = append(writes, values[name])
			}
		}
		if !reflect.DeepEqual(writes, c.want) {
			t.Errorf("%q: %q", c.args, writes)
		}
		if _, ok := values["FontSmoothing"]; ok {
			t.Errorf("%q: FontSmoothing written", c.args)
		}
	}
}

// --font-smoothing writes what XP's Display Properties write.
func TestFontSmoothing(t *testing.T) {
	for _, c := range []struct {
		option, kind string
	}{{"", ""}, {"standard", "1"}, {"cleartype", "2"}} {
		var args []string
		if c.option != "" {
			args = []string{"--font-smoothing", c.option}
		}
		status, values, _ := run(t, "xp-shell.json", args...)
		if status != 0 {
			t.Fatalf("%q: status %d", args, status)
		}
		want := map[string]string{}
		if c.option != "" {
			want = map[string]string{"FontSmoothing": "2", "FontSmoothingType": c.kind, "FontSmoothingOrientation": "1"}
		}
		if !reflect.DeepEqual(values, want) {
			t.Errorf("%q: %v", args, values)
		}
	}
}

// Only XP's shell takes --font-smoothing.
func TestFontSmoothingXPOnly(t *testing.T) {
	for _, marker := range []string{"reactos-shell.json", "win7-shell.json", "win2k-shell.json"} {
		status, values, _ := run(t, marker, "--font-smoothing", "cleartype")
		if status == 0 || len(values) != 0 {
			t.Errorf("%s: status %d, %v", marker, status, values)
		}
	}
}

// --scaling writes the AppCompatFlags layers that Wine reads by the file's name.
func TestScaling(t *testing.T) {
	for _, c := range []struct {
		args []string
		want map[string]string
	}{
		{[]string{"--scaling", "off", "--program", `C:\Games\old.exe`}, map[string]string{"old.exe": "~ HIGHDPIAWARE"}},
		{[]string{"--scaling", "on", "--program", "/a/b/old.exe"}, map[string]string{"old.exe": "~ DPIUNAWARE"}},
		{[]string{"--scaling", "auto", "--program", "old.exe"}, map[string]string{"old.exe": ""}},
		{[]string{"--scaling", "off"}, map[string]string{"": "~ HIGHDPIAWARE"}},
	} {
		for _, marker := range []string{"xp-shell.json", "reactos-shell.json", "win7-shell.json", "win2k-shell.json"} {
			if status, values, _ := run(t, marker, c.args...); status != 0 || !reflect.DeepEqual(values, c.want) {
				t.Errorf("%s %q: status %d, %v", marker, c.args, status, values)
			}
		}
	}
	for _, args := range [][]string{{"--scaling", "on"}, {"--program", "old.exe"}} {
		if status, values, _ := run(t, "xp-shell.json", args...); status == 0 || len(values) != 0 {
			t.Errorf("%q: status %d, %v", args, status, values)
		}
	}
}
