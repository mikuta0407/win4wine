package shared

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"win4wine/w4w/internal/xattr"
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

// Wine's record of its update is the template's, whatever was in the prefix,
// and none comes back with a shell; only the user's "disable" stays.
func TestUpdateRecord(t *testing.T) {
	p, a, b := templates(t)
	const record = ".update-timestamp"
	put(t, a, map[string]string{record: "1\n"})
	put(t, b, map[string]string{record: "2\n"})
	use(t, p, "a", a)
	check(t, p.Dir, record, "1\n")
	put(t, a, map[string]string{record: "3\n"})
	use(t, p, "a", a)
	check(t, p.Dir, record, "3\n")
	put(t, p.Dir, map[string]string{record: "9\n"}) // another Wine, or a session that updated by itself
	use(t, p, "a", a)
	check(t, p.Dir, record, "3\n")
	put(t, p.Dir, map[string]string{record: "9\n"})
	use(t, p, "b", b)
	check(t, p.Dir, record, "2\n")
	put(t, a, map[string]string{record: "disable:w4w-update\n"}) // its stage was cut off
	use(t, p, "a", a)
	check(t, p.Dir, record, "disable:w4w-update\n")
	put(t, a, map[string]string{record: "4\n"})
	use(t, p, "a", a)
	check(t, p.Dir, record, "4\n")
	for _, shell := range []string{"a", "b"} {
		if _, err := os.Lstat(p.stash(shell, record)); err == nil {
			t.Errorf("the %s shell's %s was kept", shell, record)
		}
	}
	put(t, p.Dir, map[string]string{record: "disable\n"})
	use(t, p, "b", b)
	check(t, p.Dir, record, "disable\n")
	put(t, p.Dir, map[string]string{record: "5\n"})
	put(t, a, map[string]string{record: "disable\n"})
	use(t, p, "a", a)
	check(t, p.Dir, record, "5\n")
}

// A manifest of an earlier version has the record as a file of the shell's:
// it is not taken away or kept with it.
func TestUpdateRecordOfOldManifest(t *testing.T) {
	p, a, b := templates(t)
	const record = ".update-timestamp"
	put(t, a, map[string]string{record: "1\n"})
	put(t, b, map[string]string{record: "2\n"})
	use(t, p, "a", a)
	var m Manifest
	if err := readJSON(p.layer("a", "files.json"), &m); err != nil {
		t.Fatal(err)
	}
	id, _ := identify(filepath.Join(a, record))
	m[record] = Entry{Path: record, ID: id}
	if err := writeJSON(p.layer("a", "files.json"), m); err != nil {
		t.Fatal(err)
	}
	use(t, p, "b", b)
	check(t, p.Dir, record, "2\n")
	if _, err := os.Lstat(p.stash("a", record)); err == nil {
		t.Error("the record was kept for the shell's return")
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

// Wine makes the desktop a link to the one in the user's home, where that is.
// It stays in Windows 2000, whose own shortcuts do not go to the home.
func TestDesktopAtHome(t *testing.T) {
	p, a, _ := templates(t)
	k, home := filepath.Join(filepath.Dir(a), "k"), t.TempDir()
	const folders = "\n[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Explorer\\\\Shell Folders] 1\n"
	const me = `C:\\Documents and Settings\\me\\`
	const all = `C:\\Documents and Settings\\All Users\\`
	for _, own := range []string{"\\x30c7\\x30b9", "Aaa"} { // after and before Wine's Desktop
		name := map[string]string{"Aaa": "Aaa"}[own]
		if name == "" {
			name = "デス"
		}
		put(t, k, map[string]string{
			"userdef.reg": hive(""), "dosdevices/.keep": "",
			"user.reg":   hive(folders + `"AppData"="` + me + "Application Data\"\n\"Desktop\"=\"" + me + own + "\"\n"),
			"system.reg": hive(folders + `"Common AppData"="` + all + "Application Data\"\n\"Common Desktop\"=\"" + all + own + "\"\n"),
			"drive_c/Documents and Settings/me/" + name + "/shell.lnk":   "k",
			"drive_c/Documents and Settings/me/" + name + "/desktop.ini": "ini",
		})
		put(t, a, map[string]string{"drive_c/users/me/a.txt": "a"})
		put(t, home, map[string]string{"memo.txt": "memo"})
		for _, dir := range []string{a + "/drive_c/users/me", k + "/drive_c/Documents and Settings/me"} {
			os.Remove(dir + "/Desktop")
			if err := os.Symlink(home, dir+"/Desktop"); err != nil {
				t.Fatal(err)
			}
		}
		for i := 0; i < 2; i++ {
			use(t, p, "a", a)
			check(t, p.Dir, "drive_c/users/me/Desktop/memo.txt", "memo")
			check(t, p.Dir, "drive_c/users/Public/Desktop/shell.lnk", "(none)")
			use(t, p, "win2k", k)
			check(t, p.Dir, "drive_c/Documents and Settings/me/"+name+"/memo.txt", "memo")
			check(t, p.Dir, "drive_c/users/Public/Desktop/shell.lnk", "k")
			if entries, _ := os.ReadDir(home); len(entries) != 1 {
				t.Errorf("%d files at home", len(entries))
			}
		}
		if err := os.RemoveAll(k); err != nil {
			t.Fatal(err)
		}
	}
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

// The mark of the registered Linux commands goes with a switch, and only then.
func TestShellVerbs(t *testing.T) {
	p, a, b := templates(t)
	mark := linuxAppsDir + "/shell-verbs.json"
	use(t, p, "a", a)
	put(t, p.Dir, map[string]string{mark: "{}"})
	put(t, a, map[string]string{"drive_c/windows/x.dll": "a, new"})
	use(t, p, "a", a)
	check(t, p.Dir, mark, "{}")
	use(t, p, "b", b)
	check(t, p.Dir, mark, "(none)")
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

func TestNoRoom(t *testing.T) {
	p, a, b := templates(t)
	if err := p.Use("a", a); err != nil {
		t.Fatal(err)
	}
	was := available
	defer func() { available = was }()
	available = func(string) (int64, bool) { return 1 << 20, true }
	before := tree(t, p.Dir)
	if err := p.ready("b", p.Use("b", b)); err == nil {
		t.Error("changed the shell without room")
	}
	if got := tree(t, p.Dir); got != before {
		t.Errorf("changed:\n%s\nnot:\n%s", got, before)
	}
	put(t, a, map[string]string{"drive_c/new.dll": "new"})
	if err := p.ready("a", p.Use("a", a)); err != nil {
		t.Errorf("the same shell: %v", err)
	}
	available = was
	if err := p.Use("b", b); err != nil {
		t.Fatal(err)
	}
}

// tree is what is in DIR but for this package's own files.
func tree(t *testing.T, dir string) string {
	var out strings.Builder
	filepath.WalkDir(dir, func(path string, d fs.DirEntry, err error) error {
		if d.Name() == stateDir {
			return filepath.SkipDir
		}
		if id, _ := identify(path); !strings.HasSuffix(path, ".win4wine") {
			fmt.Fprintln(&out, path, id)
		}
		return nil
	})
	return out.String()
}

// A program takes over an extension in one shell and is removed in another.
func TestExtension(t *testing.T) {
	const ext, class = `software\\classes\\.txt`, `software\\classes\\app.file`
	reg := func(classes ...string) *Registry {
		r := NewRegistry()
		for _, c := range classes {
			r.set(`software\\classes\\`+c, exists, Value{exists, ""}, &Key{Path: `Software\\Classes\\` + c})
		}
		r.set(ext, "@", Value{"@", `"` + classes[0] + `"`}, &Key{Path: `Software\\Classes\\.txt`})
		return r
	}
	a, b, none := reg("atext"), reg("btext"), NewRegistry()
	now := reg("App.File", "atext", `app.file\\shell\\open\\command`)
	delete(now.Keys, class) // Wine leaves out a key without values above others
	expect := func(where, want string) {
		t.Helper()
		if v, _ := now.get(ext, "@"); v.Data != want {
			t.Errorf("%s: %s, not %s", where, v.Data, want)
		}
	}
	now, _ = (&Merge{Current: now, Old: a, New: a, Same: true}).Run()
	expect("at the next login", `"App.File"`)
	now, _ = (&Merge{Current: now, Old: a, New: b}).Run()
	expect("in b", `"App.File"`)
	now, _ = (&Merge{Current: now, Old: b, New: a}).Run()
	expect("back in a", `"App.File"`)
	now, _ = (&Merge{Current: now, Old: a, New: none}).Run()
	expect("where the shell has no such extension", `"App.File"`)
	now, _ = (&Merge{Current: now, Old: none, New: b}).Run()
	// Its uninstaller puts back what it found in a.
	delete(now.Keys, class+`\\shell\\open\\command`)
	now.set(ext, "@", Value{"@", `"atext"`}, now.Keys[ext])
	again, _ := (&Merge{Current: now, Old: b, New: b, Same: true}).Run()
	now, _ = (&Merge{Current: now, Old: b, New: a}).Run()
	expect("in a without it", `"atext"`)
	now = again
	expect("in b without it", `"btext"`)
}

// Wine's own registrations of its shell DLLs, from an update by itself, give
// way to the shell's; what a program registered stays.
func TestWineClasses(t *testing.T) {
	class := `software\\classes\\clsid\\{20d04fe0-3aea-1069-a2d8-08002b30309d}`
	registry := func(name, server, other, model, proxy string) *Registry {
		return ParseRegistry([]byte("WINE REGISTRY Version 2\n\n" +
			"[Software\\\\Classes\\\\CLSID\\\\{20D04FE0-3AEA-1069-A2D8-08002B30309D}] 1\n\"LocalizedString\"=" + name + "\n\n" +
			"[Software\\\\Classes\\\\CLSID\\\\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\\\InProcServer32] 1\n@=" + server + "\n\"x\"=" + other + "\n\"ThreadingModel\"=" + model + "\n\n" +
			"[Software\\\\Classes\\\\Interface\\\\{2C1C7E2E-2D0E-4059-831E-1E6F82335C2E}\\\\ProxyStubClsid32] 1\n@=" + proxy + "\n"))
	}
	name, server := `str(2):"@%SystemRoot%\\system32\\shell32.dll,-9216"`, `str(2):"%SystemRoot%\\system32\\shell32.dll"`
	mine := `"C:\\windows\\system32\\mine.dll"`
	shell := registry(name, server, `"1"`, `"Both"`, `"{C90250F3-4D7D-4991-9B69-A5C5BC1C2AE6}"`)
	wine := registry(`"@C:\\windows\\system32\\shell32.dll,-21"`, `"C:\\windows\\system32\\browseui.dll"`, mine, `"Apartment"`, `"{B8DA6310-E19B-11D0-933C-00A0C90DCAA9}"`)
	other := registry(`"@xp"`, `"xp"`, `"2"`, `"xp"`, `"xp"`)
	check := func(got *Registry, x string) {
		t.Helper()
		for _, c := range [][3]string{{class, `"localizedstring"`, name}, {class + `\\inprocserver32`, "@", server}, {class + `\\inprocserver32`, `"x"`, x},
			{class + `\\inprocserver32`, `"threadingmodel"`, `"Both"`},
			{`software\\classes\\interface\\{2c1c7e2e-2d0e-4059-831e-1e6f82335c2e}\\proxystubclsid32`, "@", `"{C90250F3-4D7D-4991-9B69-A5C5BC1C2AE6}"`}} {
			if v, _ := got.get(c[0], c[1]); v.Data != c[2] {
				t.Errorf("%s %s = %s, want %s", c[0], c[1], v.Data, c[2])
			}
		}
	}
	m := &Merge{Current: wine, Old: shell, New: shell, Same: true}
	got, _ := m.Run()
	check(got, mine)
	again := &Merge{Current: got, Old: shell, New: shell, Same: true}
	if again.Run(); !m.repaired || again.repaired {
		t.Errorf("repaired: %v, then %v", m.repaired, again.repaired)
	}
	_, saved := (&Merge{Current: wine, Old: shell, New: other}).Run()
	got, _ = (&Merge{Current: other, Old: other, New: shell, Saved: saved}).Run()
	check(got, mine)
	// Saved so by an earlier version
	got, _ = (&Merge{Current: other, Old: other, New: shell, Saved: wine}).Run()
	check(got, mine)
	// Where the shell has Wine's registration, it stays.
	got, _ = (&Merge{Current: wine, Old: wine, New: wine, Same: true}).Run()
	if v, _ := got.get(class, `"localizedstring"`); !strings.Contains(v.Data, "-21") {
		t.Errorf("Wine's own is %s", v.Data)
	}
}

func TestPinned(t *testing.T) {
	const pin = "drive_c/users/me/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch/User Pinned/TaskBar/x.lnk"
	p, a, b := templates(t)
	use(t, p, "a", a)
	put(t, p.Dir, map[string]string{pin: "in a"})
	for i := 0; i < 2; i++ {
		use(t, p, "b", b)
		check(t, p.Dir, pin, "(none)")
		use(t, p, "a", a)
		check(t, p.Dir, pin, "in a")
	}
	use(t, p, "b", b)
	put(t, p.Dir, map[string]string{pin: "in b"})
	use(t, p, "a", a)
	check(t, p.Dir, pin, "in a")
	use(t, p, "b", b)
	check(t, p.Dir, pin, "in b")
}

func TestFolderAttributes(t *testing.T) {
	p, a, b := templates(t)
	const dir = "drive_c/users/me/Pictures"
	put(t, a, map[string]string{dir + "/desktop.ini": "a"})
	put(t, b, map[string]string{dir + "/desktop.ini": "b"})
	if xattr.Set(filepath.Join(a, dir), dosAttributes, []byte("0x4"), false) != nil {
		t.Skip("no extended attributes here")
	}
	for i := 0; i < 2; i++ {
		use(t, p, "a", a)
		if got := attributes(filepath.Join(p.Dir, dir)); got != "0x4" {
			t.Errorf("in a: %q", got)
		}
		use(t, p, "b", b)
		if got := attributes(filepath.Join(p.Dir, dir)); got != "" {
			t.Errorf("in b: %q", got)
		}
	}
}

func TestCase(t *testing.T) {
	p, a, b := templates(t)
	put(t, a, map[string]string{"drive_c/windows/resources/Themes/a.txt": "a"})
	put(t, b, map[string]string{"drive_c/windows/Resources/themes/A.TXT": "b"})
	for i := 0; i < 2; i++ {
		use(t, p, "a", a)
		put(t, p.Dir, map[string]string{"drive_c/windows/resources/Themes/mine.txt": "mine"})
		check(t, p.Dir, "drive_c/windows/resources/Themes/a.txt", "a")
		use(t, p, "b", b)
		check(t, p.Dir, "drive_c/windows/Resources/themes/A.TXT", "b")
		check(t, p.Dir, "drive_c/windows/Resources/themes/mine.txt", "(none)") // a's: TestThemes
		check(t, p.Dir, "drive_c/windows/resources/Themes/a.txt", "(none)")
		use(t, p, "a", a)
		check(t, p.Dir, "drive_c/windows/resources/Themes/mine.txt", "mine")
	}
}

// A visual style that the user added is there in the shell that it was added
// in: another shell would list it as one of its own. A wallpaper is everywhere.
func TestThemes(t *testing.T) {
	const dir = "drive_c/windows/Resources/Themes/"
	p, a, b := templates(t)
	put(t, a, map[string]string{dir + "Luna/luna.msstyles": "luna", dir + "luna.theme": "luna"})
	put(t, b, map[string]string{dir + "Aero/aero.msstyles": "aero"})
	use(t, p, "a", a)
	put(t, p.Dir, map[string]string{dir + "Water/Water.msstyles": "water", dir + "Water.theme": "water",
		dir + "Both.theme": "of a", "drive_c/windows/Web/Wallpaper/mine.jpg": "mine"})
	for i := 0; i < 2; i++ {
		use(t, p, "b", b)
		check(t, p.Dir, dir+"Water/Water.msstyles", "(none)")
		check(t, p.Dir, dir+"Water.theme", "(none)")
		check(t, p.Dir, dir+"Aero/aero.msstyles", "aero")
		check(t, p.Dir, "drive_c/windows/Web/Wallpaper/mine.jpg", "mine")
		if i == 0 {
			check(t, p.Dir, dir+"Both.theme", "(none)")
			put(t, p.Dir, map[string]string{dir + "Glass/Glass.msstyles": "glass", dir + "Both.theme": "of b"})
		}
		check(t, p.Dir, dir+"Both.theme", "of b")
		use(t, p, "a", a)
		check(t, p.Dir, dir+"Water/Water.msstyles", "water")
		check(t, p.Dir, dir+"Water.theme", "water")
		check(t, p.Dir, dir+"Both.theme", "of a")
		check(t, p.Dir, dir+"Glass/Glass.msstyles", "(none)")
		check(t, p.Dir, dir+"luna.theme", "luna")
	}
	use(t, p, "b", b)
	check(t, p.Dir, dir+"Glass/Glass.msstyles", "glass")
}

// The visual styles and wallpapers of an old prefix come too, also from one
// that was imported when they were left out.
func TestImportLooks(t *testing.T) {
	const dir = "drive_c/windows/Resources/Themes/"
	p, a, b := templates(t)
	put(t, a, map[string]string{dir + "luna.theme": "luna"})
	old := filepath.Join(filepath.Dir(a), "old")
	put(t, old, map[string]string{"system.reg": hive(""), "user.reg": hive("\n[Look] 1\n\"c\"=\"old\"\n"),
		dir + "luna.theme": "an old luna", dir + "Water/Water.msstyles": "water", "drive_c/windows/Web/Wallpaper/mine.jpg": "mine",
		// Wine's own folder beside XP's, as v0.20's prefixes have them
		"drive_c/windows/resources/themes/Whistler.theme": "whistler", "drive_c/windows/resources/themes/both.theme": "used",
		dir + "both.theme": "not used", "drive_c/windows/resources/themes/luna.theme": "wine's luna",
		"drive_c/App/app.exe": "app"})
	use(t, p, "a", a)
	use(t, p, "b", b)
	if err := writeJSON(p.in("import.json"), []pending{{Shell: "a", Template: a, Old: old, Done: true}}); err != nil {
		t.Fatal(err)
	}
	for i := 0; i < 2; i++ {
		if err := p.Prepare("b", b); err != nil {
			t.Fatal(err)
		}
		check(t, p.Dir, dir+"Water/Water.msstyles", "(none)")
		check(t, p.Dir, "drive_c/App/app.exe", "(none)") // uninstalled since
		if i == 0 {
			check(t, p.Dir, "drive_c/windows/Web/Wallpaper/mine.jpg", "mine")
			os.Remove(filepath.Join(p.Dir, "drive_c/windows/Web/Wallpaper/mine.jpg")) // deleted: it does not come back
		}
	}
	check(t, p.Dir, "drive_c/windows/Web/Wallpaper/mine.jpg", "(none)")
	use(t, p, "a", a)
	check(t, p.Dir, dir+"Water/Water.msstyles", "water")
	check(t, p.Dir, dir+"luna.theme", "luna")
	check(t, p.Dir, dir+"Whistler.theme", "whistler")
	check(t, p.Dir, dir+"both.theme", "used")
	if c := value(t, p.Dir, "Look", `"c"`); c != `"a"` {
		t.Errorf("c is %s", c)
	}
	// A new import takes them with the rest.
	q := Prefix{filepath.Join(filepath.Dir(a), "q")}
	if _, err := q.Import("a", a, old); err != nil {
		t.Fatal(err)
	}
	check(t, q.Dir, dir+"Water/Water.msstyles", "water")
	check(t, q.Dir, dir+"Whistler.theme", "whistler")
	check(t, q.Dir, dir+"both.theme", "used")
	check(t, q.Dir, "drive_c/App/app.exe", "app")
	// One without any is left alone: the shell stays.
	put(t, old, map[string]string{"system.reg": hive("")})
	os.RemoveAll(filepath.Join(old, "drive_c/windows"))
	if err := writeJSON(p.in("import.json"), []pending{{Shell: "b", Template: b, Old: old, Done: true}}); err != nil {
		t.Fatal(err)
	}
	if got, err := p.importLooks("b", b, old); err != nil || got.Files != 0 {
		t.Errorf("%+v, %v", got, err)
	}
	if active, _ := p.Active(); active != "a" {
		t.Errorf("%s is active", active)
	}
}

// A template with the same folder twice, in another case.
func TestTwice(t *testing.T) {
	p, a, b := templates(t)
	put(t, a, map[string]string{"drive_c/windows/Resources/Themes/Luna/l": "luna", "drive_c/windows/resources/themes/Luna/l": "luna",
		"drive_c/windows/resources/themes/light/w": "wine"})
	put(t, b, map[string]string{"drive_c/windows/resources/themes/light/w": "wine"})
	for i := 0; i < 2; i++ {
		use(t, p, "b", b)
		check(t, p.Dir, "drive_c/windows/resources/themes/light/w", "wine")
		check(t, p.Dir, "drive_c/windows/Resources/Themes/Luna/l", "(none)")
		use(t, p, "a", a)
		check(t, p.Dir, "drive_c/windows/Resources/Themes/light/w", "wine")
		check(t, p.Dir, "drive_c/windows/Resources/Themes/Luna/l", "luna")
		check(t, p.Dir, "drive_c/windows/resources/themes/light/w", "(none)")
	}
}

// An old prefix larger than what is free is taken over: its large files are not copied.
func TestImportLarge(t *testing.T) {
	p, a, _ := templates(t)
	old := filepath.Join(filepath.Dir(a), "old")
	big := strings.Repeat("game", 1<<20)
	put(t, old, map[string]string{
		"system.reg": hive(""), "user.reg": hive(""),
		"drive_c/Games/data.pak": big, "drive_c/Games/save.ini": "one",
	})
	defer func(was func(string) (int64, bool)) { available = was }(available)
	available = func(string) (int64, bool) { return 257 << 20, true }
	if _, err := p.Import("a", a, old); err != nil {
		t.Fatal(err)
	}
	put(t, p.Dir, map[string]string{"drive_c/Games/save.ini": "two"})
	check(t, old, "drive_c/Games/save.ini", "one") // a copy
	was, _ := os.Stat(filepath.Join(old, "drive_c/Games/data.pak"))
	is, err := os.Stat(filepath.Join(p.Dir, "drive_c/Games/data.pak"))
	if err != nil {
		t.Fatal(err)
	}
	in, _ := os.Open(filepath.Join(old, "drive_c/Games/data.pak"))
	defer in.Close()
	out, _ := os.Create(filepath.Join(old, "clone"))
	defer out.Close()
	if !os.SameFile(was, is) && !clone(out, in) {
		t.Error("data.pak was copied")
	}
	if err := os.RemoveAll(old); err != nil {
		t.Fatal(err)
	}
	check(t, p.Dir, "drive_c/Games/data.pak", big)
}
