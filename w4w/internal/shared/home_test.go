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
	put(t, a, map[string]string{".folder-looks/Music/desktop.ini": "linked"})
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
	check(t, p.Dir, ".win4wine/folders/a/Music/desktop.ini", "linked") // a link in the template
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

// A prefix from before becomes one with the Linux home as its profile, also when
// that is interrupted, with no file lost or written over.
func TestConvert(t *testing.T) {
	p, a, b := templates(t)
	dir, me := t.TempDir(), winerun.LoginName()
	t.Setenv("HOME", dir)
	t.Setenv("XDG_CONFIG_HOME", "")
	old, store := "drive_c/users/"+me+"/", "drive_c/users/"+me+".WIN4WINE/"
	for _, template := range []string{a, b} {
		put(t, template, map[string]string{old + "AppData/Roaming/shell.ini": filepath.Base(template),
			old + "Pictures/sample.jpg": "sample", old + "Pictures/desktop.ini": "ini", old + "Favorites/f.url": "f"})
	}
	use(t, p, "b", b)
	put(t, p.Dir, map[string]string{old + "AppData/Roaming/shell.ini": "changed in b"})
	use(t, p, "a", a)
	put(t, p.Dir, map[string]string{
		old + "AppData/Roaming/App/set.ini": "set", old + "Pictures/cat.png": "cat", old + "Pictures/trip/1.png": "one",
		old + "Favorites/mine.url": "mine", old + ".app/conf": "conf", old + ".ssh/id": "windows", old + "note.txt": "note"})
	put(t, dir, map[string]string{"Pictures/cat.png": "linux cat", ".ssh/id": "linux", "notes/x": "x"})
	if err := os.Symlink(dir, filepath.Join(p.Dir, "dosdevices/h:")); err != nil {
		t.Fatal(err)
	}
	use(t, p, "a", a)
	check(t, p.Dir, old+"note.txt", "note") // nothing happens unasked
	if err := p.WantHome(); err != nil {
		t.Fatal(err)
	}
	// Once as if the power went after the profile's folder was renamed.
	if err := os.Rename(filepath.Join(p.Dir, old), filepath.Join(p.Dir, store)); err != nil {
		t.Fatal(err)
	}
	for range 2 {
		use(t, p, "a", a)
		for name, want := range map[string]string{"Pictures/cat.png": "linux cat", "Pictures/cat (2).png": "cat", "Pictures/trip/1.png": "one",
			".app/conf": "conf", ".ssh/id": "linux", "note.txt": "note", "notes/x": "x", "Pictures/sample.jpg": "(none)",
			"Pictures/desktop.ini": "(none)", "Favorites/mine.url": "(none)", "AppData/Roaming/shell.ini": "(none)"} {
			check(t, dir, name, want)
		}
		for name, want := range map[string]string{store + "AppData/Roaming/App/set.ini": "set", store + "AppData/Roaming/shell.ini": "a",
			store + "Favorites/mine.url": "mine", store + ".ssh/id": "windows", old + "note.txt": "note", store + "Pictures/cat.png": "linux cat"} {
			check(t, p.Dir, name, want)
		}
	}
	if _, err := os.Lstat(filepath.Join(p.Dir, "dosdevices/h:")); !os.IsNotExist(err) {
		t.Errorf("H: is there: %v", err)
	}
	before := contents(t, dir)
	use(t, p, "b", b)
	check(t, p.Dir, store+"AppData/Roaming/shell.ini", "changed in b") // what was put aside comes back
	check(t, p.Dir, store+"AppData/Roaming/App/set.ini", "set")
	use(t, p, "a", a)
	check(t, p.Dir, store+"AppData/Roaming/shell.ini", "a")
	if now := contents(t, dir); !reflect.DeepEqual(now, before) {
		t.Errorf("the home folder changed: %v, not %v", now, before)
	}
}

// Prepare gives only a new prefix the Linux home.
func TestFresh(t *testing.T) {
	t.Setenv("HOME", t.TempDir())
	t.Setenv("XDG_CONFIG_HOME", "")
	p, a, b := templates(t)
	for range 2 {
		if err := p.Prepare("a", a); err != nil {
			t.Fatal(err)
		}
		if h, err := p.home(); err != nil || h == nil {
			t.Fatalf("%v, %v", h, err)
		}
	}
	// The programs of an earlier version's prefix come into the store.
	me, old := winerun.LoginName(), t.TempDir()
	put(t, old, map[string]string{"system.reg": hive(""), "user.reg": hive(""), "drive_c/users/" + me + "/AppData/Roaming/x.ini": "x",
		"drive_c/users/" + me + "/Pictures/p.png": "p"})
	if err := p.Later("b", b, old); err != nil {
		t.Fatal(err)
	}
	if err := p.Prepare("b", b); err != nil {
		t.Fatal(err)
	}
	check(t, p.Dir, "drive_c/users/"+me+".WIN4WINE/AppData/Roaming/x.ini", "x")
	check(t, os.Getenv("HOME"), "Pictures/p.png", "p")
	if _, err := os.Stat(filepath.Join(os.Getenv("HOME"), "AppData")); err == nil {
		t.Error("AppData is in the home folder")
	}
	p, a, _ = templates(t)
	use(t, p, "a", a)
	if err := p.Prepare("a", a); err != nil {
		t.Fatal(err)
	}
	if h, _ := p.home(); h != nil {
		t.Error("a prefix from before has the Linux home")
	}
}

// A Linux folder on a disk that is not mounted does not end the login, and no
// file of the user's goes: what was to move there waits for the disk.
func TestUnreachableFolder(t *testing.T) {
	dir, me := t.TempDir(), winerun.LoginName()
	t.Setenv("HOME", dir)
	t.Setenv("XDG_CONFIG_HOME", "")
	disk := filepath.Join(t.TempDir(), "disk")
	if err := os.Symlink(disk, filepath.Join(dir, "Music")); err != nil {
		t.Fatal(err)
	}
	mount := func() {
		if err := os.Mkdir(disk, 0o755); err != nil {
			t.Fatal(err)
		}
	}
	unmount := func() {
		if err := os.RemoveAll(disk); err != nil {
			t.Fatal(err)
		}
	}
	old, store := "drive_c/users/"+me+"/", "drive_c/users/"+me+".WIN4WINE/"

	t.Run("new prefix", func(t *testing.T) {
		p, a, b := templates(t)
		if err := p.Prepare("a", a); err != nil {
			t.Fatal(err)
		}
		use(t, p, "b", b)
		mount()
		put(t, disk, map[string]string{"song": "song"})
		check(t, p.Dir, store+"Music/song", "song")
		unmount()
		use(t, p, "a", a)
	})
	t.Run("conversion", func(t *testing.T) {
		p, a, _ := templates(t)
		use(t, p, "a", a)
		put(t, p.Dir, map[string]string{old + "Music/mine": "mine"})
		if err := p.WantHome(); err != nil {
			t.Fatal(err)
		}
		use(t, p, "a", a)
		check(t, p.Dir, old+"Music/mine", "mine")
		mount()
		use(t, p, "a", a)
		check(t, disk, "mine", "mine")
		check(t, p.Dir, old+"Music/mine", "mine")
		unmount()
	})
	t.Run("installation for all users", func(t *testing.T) {
		p, a, _ := templates(t)
		put(t, a, map[string]string{"drive_c/users/maker/Music/desktop.ini": "ini", "dosdevices/.keep": "",
			"user.reg": hive(""), "system.reg": hive(""), "userdef.reg": hive("")})
		use(t, p, "a", a)
		put(t, p.Dir, map[string]string{old + "Music/mine": "mine"})
		put(t, a, map[string]string{systemFile: `{"user": "maker", "home": "/home/maker", "dir": "` + a + `"}`})
		use(t, p, "a", a)
		check(t, p.Dir, old+"Music/mine", "mine")
		mount()
		use(t, p, "a", a)
		check(t, disk, "mine", "mine")
		unmount()
	})
}
