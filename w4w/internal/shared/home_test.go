package shared

import (
	"io/fs"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"

	"win4wine/w4w/internal/winerun"
)

// contents is all that is below ROOT, with the contents.
func contents(t *testing.T, root string) map[string]string {
	t.Helper()
	all := map[string]string{}
	err := filepath.WalkDir(root, func(path string, d fs.DirEntry, err error) error {
		if err == nil {
			all[path], err = identify(path)
		}
		return err
	})
	if err != nil {
		t.Fatal(err)
	}
	return all
}

// The profile is the Linux home, and no switch, update or return of a shell
// changes anything in there.
func TestHome(t *testing.T) {
	p, a, b := templates(t)
	k, dir, me := filepath.Join(filepath.Dir(a), "k"), t.TempDir(), winerun.LoginName()
	t.Setenv("HOME", dir)
	t.Setenv("XDG_CONFIG_HOME", "")
	const folders = "\n[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Explorer\\\\Shell Folders] 1\n"
	const userFolders = "\n[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Explorer\\\\User Shell Folders] 1\n"
	wine := hive(folders + `"AppData"="C:\\users\\` + me + `\\AppData\\Roaming"` + "\n" + `"Personal"="H:\\"` + "\n" +
		`"Desktop"="C:\\Users\\` + me + `\\Desktop"` + "\n" + userFolders + `"Favorites"=str(2):"%USERPROFILE%\\Favorites"` + "\n" +
		"\n[Volatile Environment] 1\n" + `"USERPROFILE"="C:\\users\\` + me + "\"\n")
	profile := "drive_c/users/" + me + "/"
	for _, template := range []string{a, b} {
		put(t, template, map[string]string{"user.reg": wine, profile + "Desktop/desktop.ini": "ini", profile + "Pictures/desktop.ini": "ini",
			profile + "AppData/Roaming/" + filepath.Base(template): "shell", profile + "Favorites/f.url": filepath.Base(template),
			profile + "notes.txt": "the template's"})
	}
	settings := `C:\\Documents and Settings\\`
	put(t, k, map[string]string{
		"userdef.reg": hive(""), "dosdevices/.keep": "",
		"user.reg": hive(folders + `"AppData"="` + settings + me + `\\Application Data"` + "\n" + `"Personal"="H:\\"` + "\n" +
			`"Desktop"="` + settings + me + `\\\x30c7\x30b9"` + "\n"),
		"system.reg": hive(folders + `"Common AppData"="` + settings + `All Users\\Application Data"` + "\n"),
		"drive_c/Documents and Settings/" + me + "/デス/shell.lnk":           "k",
		"drive_c/Documents and Settings/" + me + "/Favorites/f.url":        "k",
		"drive_c/Documents and Settings/" + me + "/Application Data/k.ini": "k",
	})
	put(t, dir, map[string]string{
		".config/user-dirs.dirs": "XDG_DESKTOP_DIR=\"$HOME/デスクトップ\"\nXDG_DOCUMENTS_DIR=\"$HOME/書類\"\nXDG_MUSIC_DIR=\"$HOME/\"\n",
		"デスクトップ/memo.txt":        "memo", "notes.txt": "mine", "Favorites/f.url": "mine", "AppData/Roaming/a": "mine", "書類/desktop.ini": "mine",
		"デスクトップ/desktop.ini": "mine", ".ssh/id": "key"})
	put(t, p.Dir, map[string]string{".win4wine/home": ""})
	use(t, p, "a", a)
	if was, err := os.Readlink(filepath.Join(p.Dir, profile[:len(profile)-1])); err != nil || was != dir {
		t.Fatalf("%s, %v", was, err)
	}
	for name, want := range map[string]string{"AppData": `"C:\\users\\` + me + `.WIN4WINE\\AppData\\Roaming"`,
		"Personal": `"C:\\users\\` + me + `\\\x66f8\x985e"`, "Desktop": `"C:\\users\\` + me + `\\\x30c7\x30b9\x30af\x30c8\x30c3\x30d7"`} {
		if got := value(t, p.Dir, `Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders`, `"`+name+`"`); got != want {
			t.Errorf("%s is %s", name, got)
		}
	}
	if got := value(t, p.Dir, `Volatile Environment`, `"USERPROFILE"`); got != `"C:\\users\\`+me+`"` {
		t.Errorf("USERPROFILE is %s", got)
	}
	before := contents(t, dir)
	store := "drive_c/users/" + me + ".WIN4WINE/"
	put(t, p.Dir, map[string]string{store + "AppData/Roaming/App/set.ini": "set"})
	for i := 0; i < 2; i++ {
		for _, s := range []struct{ shell, template, favorite string }{{"b", b, "b"}, {"win2k", k, "k"}, {"a", a, "a"}, {"a", a, "a"}} {
			put(t, s.template, map[string]string{"drive_c/new" + s.shell: strings.Repeat("x", i+1), profile + "notes.txt": strings.Repeat("t", i+1)})
			use(t, p, s.shell, s.template)
			check(t, p.Dir, store+"AppData/Roaming/App/set.ini", "set")
			check(t, p.Dir, store+"Favorites/f.url", s.favorite)
			check(t, p.Dir, profile+"notes.txt", "mine")
			check(t, p.Dir, store+"Desktop/memo.txt", "memo")
			if now := contents(t, dir); !reflect.DeepEqual(now, before) {
				t.Fatalf("%s changed the home folder: %v, not %v", s.shell, now, before)
			}
		}
	}
	check(t, p.Dir, ".win4wine/folders/a/Pictures/desktop.ini", "ini")
	check(t, p.Dir, ".win4wine/folders/win2k/Pictures/desktop.ini", "(none)")
	if text, _ := os.ReadFile(p.in("folders", "map")); !strings.Contains(string(text), dir+"/デスクトップ\t"+p.in("folders", "a", "Desktop", "desktop.ini")+"\n") {
		t.Errorf("map: %s", text)
	}
	if got := personalized([]byte("[x]\r\nPersonalizedName=Music\r\n"), "音"); string(got) !=
		"\xff\xfe[\x00x\x00]\x00\r\x00\n\x00"+wide("PersonalizedName=")+"\xf3\x97\r\x00\n\x00" {
		t.Errorf("%q", got)
	}
	h, _ := p.home()
	if h.outsideHome(&plan{Steps: []step{{Path: strings.ToUpper(profile) + "x"}}}) == nil {
		t.Error("a step in the home folder is allowed")
	}
}

func wide(s string) string {
	var out strings.Builder
	for i := range s {
		out.WriteString(s[i:i+1] + "\x00")
	}
	return out.String()
}
