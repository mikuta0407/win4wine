package shared

import (
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"win4wine/w4w/internal/winerun"
)

// A template for all users: links to its larger files, the name of the user
// who logs on, and the user's Linux folders.
func TestSystemTemplate(t *testing.T) {
	root := t.TempDir()
	home, template := filepath.Join(root, "home"), filepath.Join(root, "opt")
	t.Setenv("HOME", home)
	t.Setenv("XDG_CONFIG_HOME", "")
	SharedDocuments = filepath.Join(root, "srv")
	big, me := strings.Repeat("x", linkFrom+1), winerun.LoginName()
	put(t, root, map[string]string{"srv/.keep": "", "home/.config/user-dirs.dirs": "XDG_PICTURES_DIR=\"$HOME/Bilder\"\nXDG_MUSIC_DIR=\"$HOME/\"\n"})
	files := map[string]string{
		"system.reg":                       hive("[A] 1\n\"P\"=\"C:\\\\users\\\\maker\"\n"),
		"user.reg":                         hive("[E] 1\n\"Personal\"=\"H:\\\\\"\n\"Name\"=\"maker\"\n\"D\"=\"C:\\\\users\\\\maker\\\\Desktop\"\n\"O\"=\"C:\\\\users\\\\makers\"\n"),
		"userdef.reg":                      hive(""),
		"drive_c/windows/system32/big.dll": big, "drive_c/windows/win.ini": "small", "drive_c/windows/big.ini": big,
		"drive_c/users/maker/Pictures/desktop.ini": "Owner=maker\r\n", "drive_c/users/maker/AppData/a": big,
		"drive_c/ProgramData/Microsoft/User Account Pictures/maker.bmp": "bmp",
	}
	put(t, template, files)
	if err := os.MkdirAll(filepath.Join(template, "dosdevices"), 0o755); err != nil {
		t.Fatal(err)
	}
	// First a copy, as a checkout makes it, in which the user has files.
	old := filepath.Join(root, "checkout")
	put(t, old, files)
	os.MkdirAll(filepath.Join(old, "dosdevices"), 0o755)
	for k := range files {
		if strings.Contains(k, "maker") {
			os.RemoveAll(filepath.Join(old, k))
			put(t, old, map[string]string{strings.ReplaceAll(k, "maker", me): files[k]})
		}
	}
	os.RemoveAll(filepath.Join(old, "drive_c/users/maker"))
	copied := Prefix{filepath.Join(root, "copied")}
	os.MkdirAll(copied.Dir, 0o755)
	use(t, copied, "xp", old)
	put(t, copied.Dir, map[string]string{
		"drive_c/users/" + me + "/Pictures/mine/cat.png": "cat",
		"drive_c/windows/system32/new.dll":               big,
	})

	put(t, template, map[string]string{systemFile: `{"user": "maker", "home": "/home/maker", "dir": "` + template + `"}`})
	fresh := Prefix{filepath.Join(root, "fresh")}
	os.MkdirAll(fresh.Dir, 0o755)
	for _, p := range []Prefix{fresh, copied} {
		for range 2 { // the second changes nothing
			use(t, p, "xp", template)
			link := func(name, want string) {
				t.Helper()
				if got, _ := os.Readlink(filepath.Join(p.Dir, name)); got != want {
					t.Errorf("%s: %q, not %q", name, got, want)
				}
			}
			link("drive_c/windows/system32/big.dll", filepath.Join(template, "drive_c/windows/system32/big.dll"))
			link("drive_c/windows/win.ini", "")
			link("drive_c/windows/big.ini", "")
			link("drive_c/users/"+me+"/AppData/a", "")
			link("drive_c/users/"+me+"/Pictures", filepath.Join(home, "Bilder"))
			link("drive_c/users/"+me+"/Music", filepath.Join(home, "Music"))
			link("drive_c/users/"+me+"/Documents", filepath.Join(home, "Documents"))
			link("drive_c/users/Public/Documents", SharedDocuments)
			link("dosdevices/h:", home)
			check(t, p.Dir, "drive_c/windows/win.ini", "small")
			check(t, p.Dir, "drive_c/ProgramData/Microsoft/User Account Pictures/"+me+".bmp", "bmp")
			if got := value(t, p.Dir, "E", `"Personal"`); got != `"C:\\users\\`+me+`\\Documents"` {
				t.Errorf("Personal: %s", got)
			}
			if got := value(t, p.Dir, "E", `"Name"`); got != `"`+me+`"` {
				t.Errorf("Name: %s", got)
			}
			if got := value(t, p.Dir, "E", `"O"`); got != `"C:\\users\\makers"` {
				t.Errorf("O: %s", got)
			}
		}
	}
	check(t, home, "Bilder/mine/cat.png", "cat")
	check(t, copied.Dir, "drive_c/windows/system32/new.dll", big)
	check(t, home, "Bilder/desktop.ini", "Owner="+me+"\r\n")
}

func TestPersonal(t *testing.T) {
	root := t.TempDir()
	t.Setenv("HOME", filepath.Join(root, "home"))
	t.Setenv("XDG_DATA_HOME", "")
	put(t, root, map[string]string{
		"opt.json":          `{"wine": "/opt/wine", "locale": "en_US.UTF-8", "template": "/opt/xp"}`,
		"shared/system.reg": "registry",
		"old.json":          `{"wine": "/w", "prefix": "` + root + `/shared", "template": "/t", "dpi": 120}`,
		"chosen.json":       `{"wine": "/w", "prefix": "/p"}`,
	})
	run := func(name string) string {
		t.Helper()
		if err := Personal(filepath.Join(root, "opt.json"), filepath.Join(root, name)); err != nil {
			t.Fatal(err)
		}
		text, _ := os.ReadFile(filepath.Join(root, name))
		return string(text)
	}
	prefix := filepath.Join(root, "home/.local/share/win4wine/prefix")
	if got := run("sub/new.json"); !strings.Contains(got, prefix) || !strings.Contains(got, "/opt/xp") {
		t.Error(got)
	}
	if got := run("chosen.json"); strings.Contains(got, "opt") {
		t.Error(got)
	}
	for range 2 {
		if got := run("old.json"); !strings.Contains(got, prefix) || !strings.Contains(got, "/opt/wine") || !strings.Contains(got, "120") {
			t.Error(got)
		}
	}
	check(t, prefix, "system.reg", "registry")
	check(t, root, "shared/system.reg", "registry")
	// Another shell's settings that still name the prefix copied: it is not imported again.
	put(t, root, map[string]string{
		"shared/.win4wine/state.json": `{"active": "xp"}`, "templates/xp/system.reg": "registry",
		"win7.json":  `{"wine": "/opt/wine", "locale": "en_US.UTF-8", "template": "` + root + `/templates/win7"}`,
		"again.json": `{"wine": "/w", "prefix": "` + root + `/shared", "template": "/t"}`,
	})
	if err := Personal(filepath.Join(root, "win7.json"), filepath.Join(root, "again.json")); err != nil {
		t.Fatal(err)
	}
	var noted []pending
	if err := readJSON(filepath.Join(prefix, ".win4wine/import.json"), &noted); err != nil || len(noted) != 1 || !noted[0].Done {
		t.Errorf("%v %v", noted, err)
	}
	if text, _ := os.ReadFile(filepath.Join(root, "old.json.before-system")); !strings.Contains(string(text), `"/w"`) {
		t.Error("the old settings are not kept")
	}

	put(t, root, map[string]string{"win2k.json": `{"wine": "/opt/wine", "locale": "en_US.UTF-8", "template": "/opt/win2k", "shell": "win2k"}`})
	if err := Personal(filepath.Join(root, "win2k.json"), filepath.Join(root, "win2k-session.json")); err != nil {
		t.Fatal(err)
	}
	var made map[string]string
	if err := readJSON(filepath.Join(root, "win2k-session.json"), &made); err != nil {
		t.Fatal(err)
	}
	if made["shell"] != "win2k" || made["cursor_theme"] != "win4wine-win2k" {
		t.Error(made)
	}
}

// Another shell for all users has made the user's prefix: what the shells of a
// checkout share is taken over into it at the next switch.
func TestPersonalTakesLater(t *testing.T) {
	root := t.TempDir()
	t.Setenv("HOME", filepath.Join(root, "home"))
	t.Setenv("XDG_DATA_HOME", "")
	shared, opt := filepath.Join(root, "shared"), filepath.Join(root, "opt")
	prefix := filepath.Join(root, "home/.local/share/win4wine/prefix")
	put(t, root, map[string]string{
		"opt.json":                    `{"wine": "/opt/wine", "template": "` + opt + `/xp"}`,
		"session.json":                `{"wine": "/w", "prefix": "` + shared + `", "template": "/t"}`,
		"shared/system.reg":           "old",
		"shared/.win4wine/state.json": `{"active": "win7"}`,
		"opt/win7/system.reg":         "win7",
	})
	put(t, prefix, map[string]string{"system.reg": "mine"})
	var first []byte
	for range 2 {
		if err := Personal(filepath.Join(root, "opt.json"), filepath.Join(root, "session.json")); err != nil {
			t.Fatal(err)
		}
		var list []pending
		if err := readJSON(Prefix{prefix}.in("import.json"), &list); err != nil {
			t.Fatal(err)
		}
		if want := (pending{Shell: "win7", Template: filepath.Join(opt, "win7"), Old: shared}); len(list) != 1 || list[0] != want {
			t.Fatalf("%+v", list)
		}
		text, _ := os.ReadFile(filepath.Join(root, "session.json"))
		if first == nil {
			first = text
		} else if string(text) != string(first) {
			t.Errorf("changed again: %s", text)
		}
	}
	if !strings.Contains(string(first), prefix) {
		t.Errorf("%s", first)
	}
	check(t, prefix, "system.reg", "mine")
	check(t, shared, "system.reg", "old")
}

// Windows 2000's profiles, which are elsewhere, also get the name of the user
// who logs on.
func TestSystemProfiles(t *testing.T) {
	root := t.TempDir()
	home, template := filepath.Join(root, "home"), filepath.Join(root, "opt")
	t.Setenv("HOME", home)
	t.Setenv("XDG_CONFIG_HOME", "")
	SharedDocuments = filepath.Join(root, "srv")
	me := winerun.LoginName()
	const folders = "\n[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Explorer\\\\Shell Folders] 1\n"
	const own = `C:\\Documents and Settings\\maker\\`
	const all = `C:\\Documents and Settings\\All Users\\`
	put(t, root, map[string]string{"srv/.keep": ""})
	put(t, template, map[string]string{
		systemFile:    `{"user": "maker", "home": "/home/maker", "dir": "` + template + `"}`,
		"userdef.reg": hive(""), "dosdevices/.keep": "",
		"user.reg": hive(folders + `"AppData"="` + own + "Application Data\"\n\"Local AppData\"=\"" + own +
			"Local Settings\\\\Application Data\"\n\"Desktop\"=\"" + own + "\\x30c7\\x30b9\"\n\"Programs\"=\"" + own + "Menu\\\\Prog\"\n"),
		"system.reg": hive(folders + `"Common AppData"="` + all + "Application Data\"\n\"Common Desktop\"=\"" + all +
			"\\x30c7\\x30b9\"\n\"Common Programs\"=\"" + all + "Menu\\\\Prog\"\n"),
		"drive_c/Documents and Settings/maker/デス/shell.lnk":                 "k",
		"drive_c/Documents and Settings/maker/Application Data/App/set.ini": "set",
		"drive_c/Documents and Settings/maker/Menu/top.lnk":                 "top",
		"drive_c/Documents and Settings/All Users/Menu/Prog/x.lnk":          "x",
	})
	p := Prefix{filepath.Join(root, "prefix")}
	if err := os.MkdirAll(p.Dir, 0o755); err != nil {
		t.Fatal(err)
	}
	for range 2 {
		use(t, p, "win2k", template)
		check(t, p.Dir, "drive_c/users/"+me+"/AppData/Roaming/App/set.ini", "set")
		check(t, p.Dir, "drive_c/Documents and Settings/"+me+"/Application Data/App/set.ini", "set")
		check(t, p.Dir, "drive_c/users/"+me+"/Menu/top.lnk", "top")
		check(t, p.Dir, "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs/x.lnk", "x")
		check(t, p.Dir, "drive_c/users/Public/Desktop/shell.lnk", "k")
		err := filepath.WalkDir(p.Dir, func(path string, d fs.DirEntry, err error) error {
			if err != nil || d.Name() == stateDir {
				return filepath.SkipDir
			}
			rel, _ := filepath.Rel(p.Dir, path)
			target, _ := os.Readlink(path)
			if strings.Contains(rel, "maker") || strings.Contains(target, "maker") {
				t.Errorf("%s -> %q has the maker's name", rel, target)
			}
			return nil
		})
		if err != nil {
			t.Fatal(err)
		}
		const key = `Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders`
		want := `"C:\\Documents and Settings\\` + me + `\\Application Data"`
		if got := value(t, p.Dir, key, `"AppData"`); got != want {
			t.Errorf("AppData: %s, not %s", got, want)
		}
	}
}

// The user's files stay in sight when the prefix comes from an installation for
// one user, whichever shell was used last there.
func TestMoveOut(t *testing.T) {
	root := t.TempDir()
	home, template, reactos := filepath.Join(root, "home"), filepath.Join(root, "opt"), filepath.Join(root, "reactos")
	t.Setenv("HOME", home)
	t.Setenv("XDG_CONFIG_HOME", "")
	SharedDocuments = filepath.Join(root, "srv")
	put(t, root, map[string]string{"srv/.keep": ""})
	me := winerun.LoginName()
	user := "drive_c/users/" + me + "/"
	registry := map[string]string{"system.reg": hive(""), "user.reg": hive(""), "userdef.reg": hive("")}
	put(t, reactos, registry)
	put(t, reactos, map[string]string{user + "Desktop/shell.lnk": "ReactOS", user + "Pictures/desktop.ini": "ReactOS",
		"drive_c/users/Public/Documents/desktop.ini": "ReactOS"})
	put(t, template, registry)
	put(t, template, map[string]string{"drive_c/users/maker/Desktop/desktop.ini": "Owner=maker\r\n",
		systemFile: `{"user": "maker", "home": "/home/maker", "dir": "` + template + `"}`})
	for _, dir := range []string{template, reactos} {
		if err := os.MkdirAll(filepath.Join(dir, "dosdevices"), 0o755); err != nil {
			t.Fatal(err)
		}
	}
	p := Prefix{filepath.Join(root, "prefix")}
	if err := os.MkdirAll(p.Dir, 0o755); err != nil {
		t.Fatal(err)
	}
	places := map[string]string{user + "Desktop": filepath.Join(home, "Desktop"), user + "Pictures": filepath.Join(home, "Pictures"),
		"drive_c/users/Public/Documents": SharedDocuments}
	login := func(name string) {
		t.Helper()
		use(t, p, "xp", template)
		for path, target := range places {
			if got, _ := os.Readlink(filepath.Join(p.Dir, path)); got != target {
				t.Errorf("%s: %s is a link to %q, not %q", name, path, got, target)
			}
			check(t, p.Dir, path+"/mine/"+name, name)
			check(t, target, "mine/"+name, name)
		}
	}
	use(t, p, "reactos", reactos)
	for path := range places {
		put(t, p.Dir, map[string]string{path + "/mine/first": "first"})
	}
	login("first")
	login("first")
	if _, err := os.Lstat(filepath.Join(home, "Desktop/shell.lnk")); !os.IsNotExist(err) {
		t.Errorf("ReactOS's own shortcut is on the desktop: %v", err)
	}

	// As an earlier version left it: folders where the manifest has links.
	for path := range places {
		if err := os.Remove(filepath.Join(p.Dir, path)); err != nil {
			t.Fatal(err)
		}
		put(t, p.Dir, map[string]string{path + "/mine/second": "second"})
	}
	login("second")
}

// Windows 2000 has no account pictures: XP's goes aside for it and comes back.
func TestSystemPicture(t *testing.T) {
	root := t.TempDir()
	t.Setenv("HOME", filepath.Join(root, "home"))
	t.Setenv("XDG_CONFIG_HOME", "")
	SharedDocuments = filepath.Join(root, "srv")
	const pictures = "drive_c/ProgramData/Microsoft/User Account Pictures/"
	me := winerun.LoginName()
	xp, win2k := filepath.Join(root, "xp"), filepath.Join(root, "win2k")
	for _, template := range []string{xp, win2k} {
		put(t, template, map[string]string{
			systemFile:   `{"user": "maker", "home": "/home/maker", "dir": "` + template + `"}`,
			"system.reg": hive(""), "user.reg": hive(""), "userdef.reg": hive(""),
			"drive_c/users/maker/a": "a", "dosdevices/.keep": "",
		})
	}
	put(t, xp, map[string]string{pictures + "maker.bmp": "beach"})
	p := Prefix{filepath.Join(root, "prefix")}
	picture := filepath.Join(p.Dir, pictures+me+".bmp")
	use(t, p, "xp", xp)
	check(t, p.Dir, pictures+me+".bmp", "beach")
	put(t, p.Dir, map[string]string{pictures + me + ".bmp": "mine"})
	use(t, p, "win2k", win2k)
	if _, err := os.Lstat(picture); err == nil {
		t.Error("something is in the picture's place")
	}
	// An empty folder there, from whatever made it, does not stop the switch.
	if err := os.MkdirAll(picture, 0o755); err != nil {
		t.Fatal(err)
	}
	use(t, p, "xp", xp)
	check(t, p.Dir, pictures+me+".bmp", "mine")
	// One with files stays, and the picture waits until it is gone.
	use(t, p, "win2k", win2k)
	put(t, picture, map[string]string{"file": "user's"})
	use(t, p, "xp", xp)
	check(t, picture, "file", "user's")
	use(t, p, "win2k", win2k)
	if err := os.RemoveAll(picture); err != nil {
		t.Fatal(err)
	}
	use(t, p, "xp", xp)
	check(t, p.Dir, pictures+me+".bmp", "mine")
}
