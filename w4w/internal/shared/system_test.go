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
	if text, _ := os.ReadFile(filepath.Join(root, "old.json.before-system")); !strings.Contains(string(text), `"/w"`) {
		t.Error("the old settings are not kept")
	}
}
