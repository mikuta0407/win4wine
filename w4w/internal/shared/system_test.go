package shared

import (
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
	for drive, target := range map[string]string{"c:": "../drive_c", "h:": "/home/maker"} {
		if err := os.Symlink(target, filepath.Join(template, "dosdevices", drive)); err != nil {
			t.Fatal(err)
		}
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
	// The Linux home as the profile, for a new user.
	p := Prefix{filepath.Join(root, "profile")}
	for range 2 {
		if err := p.Prepare("xp", template); err != nil {
			t.Fatal(err)
		}
		if got, _ := os.Readlink(filepath.Join(p.Dir, "drive_c/users/"+me)); got != home {
			t.Errorf("the profile is %q", got)
		}
		if _, err := os.Lstat(filepath.Join(p.Dir, "dosdevices/h:")); err == nil {
			t.Error("H: is there")
		}
		if got, _ := os.Readlink(filepath.Join(p.Dir, "dosdevices/c:")); got != "../drive_c" {
			t.Errorf("C: is %q", got)
		}
		check(t, p.Dir, "drive_c/users/"+me+".WIN4WINE/AppData/a", big)
		if got, _ := os.Readlink(filepath.Join(p.Dir, "drive_c/users/"+me+".WIN4WINE/Pictures")); got != filepath.Join(home, "Bilder") {
			t.Errorf("Pictures is %q", got)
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
	if text, _ := os.ReadFile(filepath.Join(root, "old.json.before-system")); !strings.Contains(string(text), `"/w"`) {
		t.Error("the old settings are not kept")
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
