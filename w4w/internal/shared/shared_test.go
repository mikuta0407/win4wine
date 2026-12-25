package shared

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func put(t *testing.T, root string, files map[string]string) {
	t.Helper()
	for name, body := range files {
		path := filepath.Join(root, name)
		if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(body), 0o644); err != nil {
			t.Fatal(err)
		}
	}
}

func hive(keys string) string { return "WINE REGISTRY Version 2\n;; x\n\n#arch=win64\n" + keys }

func check(t *testing.T, root, name, want string) {
	t.Helper()
	got, err := os.ReadFile(filepath.Join(root, name))
	if err != nil {
		got = []byte("(none)")
	}
	if string(got) != want {
		t.Errorf("%s: %q, not %q", name, got, want)
	}
}

func value(t *testing.T, root, key, name string) string {
	t.Helper()
	r, err := ReadRegistry(filepath.Join(root, "user.reg"))
	if err != nil {
		t.Fatal(err)
	}
	v, ok := r.get(strings.ToLower(key), strings.ToLower(name))
	if !ok {
		return "(none)"
	}
	return v.Data
}

func use(t *testing.T, p Prefix, shell, template string) {
	t.Helper()
	if err := p.Use(shell, template); err != nil {
		t.Fatal(err)
	}
}

func templates(t *testing.T) (p Prefix, a, b string) {
	dir := t.TempDir()
	a, b = filepath.Join(dir, "a"), filepath.Join(dir, "b")
	put(t, a, map[string]string{
		"system.reg": hive(""), "userdef.reg": hive(""),
		"user.reg":              hive("\n[Same] 1\n#time=1\n\"v\"=\"1\"\n\n[Look] 1\n\"c\"=\"a\"\n\"onlya\"=dword:00000001\n"),
		"drive_c/windows/s.dll": "same", "drive_c/windows/x.dll": "a", "drive_c/a/only.txt": "a", "drive_c/a/gone.txt": "a",
		"dosdevices/.keep": "",
	})
	put(t, b, map[string]string{
		"system.reg": hive(""), "userdef.reg": hive(""),
		"user.reg":              hive("\n[Same] 1\n\"v\"=\"1\"\n\n[Look] 1\n\"c\"=\"b\"\n"),
		"drive_c/windows/s.dll": "same", "drive_c/windows/x.dll": "b", "drive_c/b/only.txt": "b",
		"dosdevices/.keep": "",
	})
	return Prefix{filepath.Join(dir, "p")}, a, b
}

func edit(t *testing.T, root, old, new string) {
	t.Helper()
	path := filepath.Join(root, "user.reg")
	data, _ := os.ReadFile(path)
	if !strings.Contains(string(data), old) {
		t.Fatalf("no %q in %s", old, data)
	}
	put(t, root, map[string]string{"user.reg": strings.Replace(string(data), old, new, 1)})
}

func TestSwitch(t *testing.T) {
	p, a, b := templates(t)
	use(t, p, "a", a)
	check(t, p.Dir, "drive_c/windows/x.dll", "a")
	// A program is installed, the look is changed, files are changed and deleted.
	put(t, p.Dir, map[string]string{"drive_c/Program Files/App/app.exe": "app", "drive_c/a/only.txt": "mine", "drive_c/b/only.txt": "user"})
	os.Remove(filepath.Join(p.Dir, "drive_c/a/gone.txt"))
	edit(t, p.Dir, "\"c\"=\"a\"\n", "\"c\"=\"mine\"\n")
	edit(t, p.Dir, "\"onlya\"=dword:00000001\n", "")
	edit(t, p.Dir, "\"v\"=\"1\"", "\"v\"=\"2\"")
	edit(t, p.Dir, "\n[Same]", "\n[Software\\\\App] 1\n\"x\"=\"[\\\"]=\"\n\n[Same]")

	use(t, p, "b", b)
	check(t, p.Dir, "drive_c/Program Files/App/app.exe", "app")
	check(t, p.Dir, "drive_c/windows/x.dll", "b")
	check(t, p.Dir, "drive_c/windows/s.dll", "same")
	check(t, p.Dir, "drive_c/a/only.txt", "(none)")
	check(t, p.Dir, "drive_c/b/only.txt", "b")
	for _, c := range [][3]string{{`Look`, `"c"`, `"b"`}, {`Look`, `"onlya"`, "(none)"}, {`Same`, `"v"`, `"2"`}, {`Software\\App`, `"x"`, `"[\"]="`}} {
		if got := value(t, p.Dir, c[0], c[1]); got != c[2] {
			t.Errorf("in b: %s %s is %s, not %s", c[0], c[1], got, c[2])
		}
	}

	// The template of the shell that is away gets an update meanwhile.
	put(t, a, map[string]string{"drive_c/windows/x.dll": "a, new"})
	use(t, p, "a", a)
	check(t, p.Dir, "drive_c/windows/x.dll", "a, new")
	check(t, p.Dir, "drive_c/a/only.txt", "mine")
	check(t, p.Dir, "drive_c/a/gone.txt", "(none)")
	check(t, p.Dir, "drive_c/b/only.txt", "user")
	check(t, p.Dir, "drive_c/Program Files/App/app.exe", "app")
	for _, c := range [][3]string{{`Look`, `"c"`, `"mine"`}, {`Look`, `"onlya"`, "(none)"}, {`Same`, `"v"`, `"2"`}} {
		if got := value(t, p.Dir, c[0], c[1]); got != c[2] {
			t.Errorf("back in a: %s %s is %s, not %s", c[0], c[1], got, c[2])
		}
	}
}

func TestUpdate(t *testing.T) {
	p, a, _ := templates(t)
	use(t, p, "a", a)
	put(t, p.Dir, map[string]string{"drive_c/a/only.txt": "mine"})
	edit(t, p.Dir, "\"c\"=\"a\"", "\"c\"=\"mine\"")
	put(t, a, map[string]string{"drive_c/a/only.txt": "a, new", "drive_c/windows/x.dll": "a, new", "drive_c/windows/n.dll": "n"})
	edit(t, a, "\"c\"=\"a\"\n", "\"c\"=\"a2\"\n\"d\"=\"new\"\n")
	use(t, p, "a", a)
	check(t, p.Dir, "drive_c/a/only.txt", "mine")
	check(t, p.Dir, "drive_c/windows/x.dll", "a, new")
	check(t, p.Dir, "drive_c/windows/n.dll", "n")
	if c, d := value(t, p.Dir, "Look", `"c"`), value(t, p.Dir, "Look", `"d"`); c != `"mine"` || d != `"new"` {
		t.Errorf("c is %s, d is %s", c, d)
	}
}

// The power goes at any step of a change: the next start completes it.
func TestInterrupted(t *testing.T) {
	for stop := 1; ; stop++ {
		p, a, b := templates(t)
		use(t, p, "a", a)
		put(t, p.Dir, map[string]string{"drive_c/a/only.txt": "mine", "drive_c/windows/x.dll": "patched"})
		edit(t, p.Dir, "\"c\"=\"a\"", "\"c\"=\"mine\"")
		n := 0
		interrupt = func() bool { n++; return n == stop }
		err := p.Use("b", b)
		interrupt = nil
		done := err == nil
		use(t, p, "b", b)
		check(t, p.Dir, "drive_c/windows/x.dll", "b")
		check(t, p.Dir, "drive_c/b/only.txt", "b")
		use(t, p, "a", a)
		check(t, p.Dir, "drive_c/a/only.txt", "mine")
		check(t, p.Dir, "drive_c/windows/x.dll", "patched")
		if c := value(t, p.Dir, "Look", `"c"`); c != `"mine"` {
			t.Errorf("stopped at %d: c is %s", stop, c)
		}
		if done {
			if stop < 8 {
				t.Errorf("only %d steps were interrupted", stop-1)
			}
			return
		}
	}
}

// Windows 2000's profiles are in Documents and Settings, with names in its
// language; the desktop and the programs are the same as the other shells'.
func TestProfiles(t *testing.T) {
	p, a, _ := templates(t)
	k := filepath.Join(filepath.Dir(a), "k")
	const folders = "\n[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Explorer\\\\Shell Folders] 1\n"
	const home = `C:\\Documents and Settings\\me\\`
	const all = `C:\\Documents and Settings\\All Users\\`
	put(t, k, map[string]string{
		"userdef.reg": hive(""), "dosdevices/.keep": "",
		"user.reg": hive(folders + `"AppData"="` + home + "Application Data\"\n\"Local AppData\"=\"" + home +
			"Local Settings\\\\Application Data\"\n\"Desktop\"=\"" + home + "\\x30c7\\x30b9\"\n\"Programs\"=\"" + home + "Menu\\\\Prog\"\n"),
		"system.reg": hive(folders + `"Common AppData"="` + all + "Application Data\"\n\"Common Desktop\"=\"" + all +
			"\\x30c7\\x30b9\"\n\"Common Programs\"=\"" + all + "Menu\\\\Prog\"\n"),
		"drive_c/Documents and Settings/me/デス/shell.lnk":           "k",
		"drive_c/Documents and Settings/All Users/Menu/Prog/x.lnk": "x",
		"drive_c/Documents and Settings/me/Menu/top.lnk":           "top",
	})
	use(t, p, "a", a)
	put(t, p.Dir, map[string]string{"drive_c/users/me/Desktop/memo.txt": "memo"})
	use(t, p, "win2k", k)
	check(t, p.Dir, "drive_c/Documents and Settings/me/デス/memo.txt", "memo")
	check(t, p.Dir, "drive_c/users/me/Desktop/shell.lnk", "k")
	check(t, p.Dir, "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs/x.lnk", "x")
	check(t, p.Dir, "drive_c/Documents and Settings/All Users/Menu/Prog/x.lnk", "x")
	check(t, p.Dir, "drive_c/users/me/Menu/top.lnk", "top")
	put(t, p.Dir, map[string]string{"drive_c/Documents and Settings/me/Application Data/App/set.ini": "set"})
	use(t, p, "a", a)
	check(t, p.Dir, "drive_c/users/me/AppData/Roaming/App/set.ini", "set")
	check(t, p.Dir, "drive_c/Documents and Settings/me/Application Data/App/set.ini", "set")
	check(t, p.Dir, "drive_c/users/me/Desktop/memo.txt", "memo")
	check(t, p.Dir, "drive_c/users/me/Desktop/shell.lnk", "(none)")
}

// The Linux applications' shortcuts do not keep a folder of the shell that is left.
func TestLinuxApps(t *testing.T) {
	p, a, b := templates(t)
	programs := "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs/"
	put(t, a, map[string]string{programs + "Accessories/Tools/a.lnk": "a"})
	use(t, p, "a", a)
	put(t, p.Dir, map[string]string{
		programs + "Accessories/Tools/X (Linux).lnk": "x", programs + "Accessories/App.lnk": "app",
		"drive_c/xp/linux-apps/state.json": `{"links": {"x": {"link": "Accessories\\Tools\\X (Linux).lnk"}}, "folders": []}`,
	})
	use(t, p, "b", b)
	if _, err := os.Stat(filepath.Join(p.Dir, programs, "Accessories/Tools")); err == nil {
		t.Error("Accessories/Tools is still there")
	}
	check(t, p.Dir, programs+"Accessories/App.lnk", "app")
}

func TestImport(t *testing.T) {
	p, a, b := templates(t)
	old := filepath.Join(filepath.Dir(a), "old")
	put(t, old, map[string]string{
		"system.reg":                        hive("\n[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\App] 1\n\"DisplayName\"=\"My App\"\n"),
		"user.reg":                          hive("\n[Same] 1\n\"v\"=\"1\"\n\n[Look] 1\n\"c\"=\"mine\"\n\n[Software\\\\App] 1\n\"x\"=\"1\"\n"),
		"drive_c/Program Files/App/app.exe": "app", "drive_c/users/me/Desktop/memo.txt": "memo",
		"drive_c/windows/x.dll": "an old a", "drive_c/xp/own.txt": "the shell's",
	})
	got, err := p.Import("a", a, old)
	if err != nil {
		t.Fatal(err)
	}
	if got.Files != 2 || len(got.Programs) != 1 || got.Programs[0] != "My App" {
		t.Errorf("imported %+v", got)
	}
	// A second old prefix does not write over the first one's.
	put(t, old, map[string]string{"drive_c/Program Files/App/app.exe": "another", "drive_c/Program Files/Two/two.exe": "two"})
	if _, err := p.Import("b", b, old); err != nil {
		t.Fatal(err)
	}
	check(t, p.Dir, "drive_c/Program Files/App/app.exe", "app")
	check(t, p.Dir, "drive_c/Program Files/Two/two.exe", "two")
	check(t, p.Dir, "drive_c/users/me/Desktop/memo.txt", "memo")
	check(t, p.Dir, "drive_c/windows/x.dll", "b")
	check(t, p.Dir, "drive_c/xp/own.txt", "(none)")
	use(t, p, "a", a)
	if c, x := value(t, p.Dir, "Look", `"c"`), value(t, p.Dir, `Software\\App`, `"x"`); c != `"mine"` || x != `"1"` {
		t.Errorf("c is %s, x is %s", c, x)
	}
	check(t, p.Dir, "drive_c/windows/x.dll", "a")
}

func TestProgramVersion(t *testing.T) {
	r := NewRegistry()
	programVersion(r, Manifest{
		"drive_c/windows/system32/a.exe":              {Path: "drive_c/windows/system32/a.exe"},
		"drive_c/program files/windows nt/x/p.exe":    {Path: "drive_c/Program Files/Windows NT/x/p.exe"},
		"drive_c/program files/common files/ms/y.exe": {Path: "drive_c/Program Files/Common Files/MS/y.exe"},
		"drive_c/users/me/z.exe":                      {Path: "drive_c/users/me/z.exe"},
	})
	v, _ := r.get(`software\\wine`, `"shellpaths"`)
	want := `"C:\\Program Files\\Common Files\\MS;C:\\Program Files\\Windows NT;C:\\windows;`
	if !strings.HasPrefix(v.Data, want) {
		t.Errorf("%s, not %s", v.Data, want)
	}
}

func TestPrepare(t *testing.T) {
	p, a, b := templates(t)
	old := filepath.Join(filepath.Dir(a), "old")
	put(t, old, map[string]string{"system.reg": hive(""), "user.reg": hive(""), "drive_c/App/app.exe": "app"})
	for i := 0; i < 2; i++ {
		if err := p.Later("a", a, old); err != nil {
			t.Fatal(err)
		}
		if err := p.Prepare("b", b); err != nil {
			t.Fatal(err)
		}
		if i == 0 {
			check(t, p.Dir, "drive_c/App/app.exe", "app")
			os.RemoveAll(filepath.Join(p.Dir, "drive_c/App")) // uninstalled: it does not come back
		}
	}
	check(t, p.Dir, "drive_c/App/app.exe", "(none)")
	if active, _ := p.Active(); active != "b" {
		t.Errorf("%s is active", active)
	}
}
