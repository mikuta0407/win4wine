package win2k

import (
	"os"
	"path/filepath"
	"testing"

	"win4wine/w4w/internal/files"
)

func TestDropVistaFolders(t *testing.T) {
	root := t.TempDir()
	profiles := filepath.Join(root, "drive_c/Documents and Settings")
	dir := func(parts ...string) string {
		t.Helper()
		path := filepath.Join(append([]string{profiles}, parts...)...)
		if err := os.MkdirAll(path, 0o777); err != nil {
			t.Fatal(err)
		}
		return path
	}
	file := func(parts ...string) {
		t.Helper()
		path := filepath.Join(append([]string{profiles}, parts...)...)
		dir(filepath.Dir(filepath.Join(parts...)))
		if err := os.WriteFile(path, []byte("x"), 0o666); err != nil {
			t.Fatal(err)
		}
	}
	// What a prefix update of Wine leaves, in a profile that is in use.
	for _, name := range vistaCommonFolders {
		dir("All Users", name)
	}
	for _, name := range vistaUserFolders {
		dir("me", name)
	}
	// The genuine folders, empty too.
	kept := []string{"All Users/Favorites", "All Users/Documents", "All Users/Application Data/Microsoft",
		"me/Favorites", "me/My Documents/My Pictures", "me/Local Settings/Temp", "me/Application Data/Microsoft"}
	for _, name := range kept {
		dir(name)
	}
	// The user's own: a file, a folder in a folder, a link, and a folder of
	// another profile.
	file("All Users", "Music", "song.mid")
	dir("All Users", "Microsoft", "Crypto")
	file("me", "Downloads", "setup.exe")
	file("me", "AppData", "Local", "Program", "settings.ini")
	target := filepath.Join(root, "home-videos")
	if err := os.Mkdir(target, 0o777); err != nil {
		t.Fatal(err)
	}
	if err := os.Remove(filepath.Join(profiles, "me/Videos")); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(target, filepath.Join(profiles, "me/Videos")); err != nil {
		t.Fatal(err)
	}
	kept = append(kept, "All Users/Music/song.mid", "All Users/Microsoft/Crypto", "me/Downloads/setup.exe",
		"me/AppData/Local/Program/settings.ini", "me/Videos", dir("other", "Contacts")[len(profiles)+1:],
		dir("Default User", "Music")[len(profiles)+1:])

	for range 2 { // a second time changes nothing
		dropVistaFolders(profiles, "me")
		for _, name := range kept {
			if _, err := os.Lstat(filepath.Join(profiles, name)); err != nil {
				t.Errorf("%s is gone: %v", name, err)
			}
		}
		if _, err := os.Stat(target); err != nil {
			t.Errorf("the link's target is gone: %v", err)
		}
		for _, name := range []string{"All Users/Pictures", "All Users/Videos", "me/Contacts", "me/Links",
			"me/Saved Games", "me/Searches", "me/Music", "me/AppData/LocalLow", "me/AppData/Local/Temp",
			"me/AppData/Roaming"} {
			if _, err := os.Lstat(filepath.Join(profiles, name)); !os.IsNotExist(err) {
				t.Errorf("%s is still there (%v)", name, err)
			}
		}
	}
}

// An AppData that holds nothing goes whole.
func TestDropVistaFoldersEmptyTree(t *testing.T) {
	profiles := t.TempDir()
	for _, name := range vistaUserFolders {
		if err := os.MkdirAll(filepath.Join(profiles, "me", name), 0o777); err != nil {
			t.Fatal(err)
		}
	}
	dropVistaFolders(profiles, "me")
	if names := files.List(filepath.Join(profiles, "me")); len(names) != 0 {
		t.Errorf("left: %q", names)
	}
	dropVistaFolders(profiles, "nobody") // no such profile, no All Users
}

// The shared prefix has Windows 2000's profiles as links into C:\users, where
// these folders are the other shells'.
func TestDropVistaFoldersLinkedProfiles(t *testing.T) {
	root := t.TempDir()
	users := filepath.Join(root, "users")
	for _, name := range []string{"Public/Music", "Public/Videos", "me/Contacts", "me/AppData/Local/Temp"} {
		if err := os.MkdirAll(filepath.Join(users, name), 0o777); err != nil {
			t.Fatal(err)
		}
	}
	check := func() {
		t.Helper()
		for _, name := range []string{"Public/Music", "Public/Videos", "me/Contacts", "me/AppData/Local/Temp"} {
			if !files.IsDir(filepath.Join(users, name)) {
				t.Errorf("%s is gone", name)
			}
		}
	}
	// Documents and Settings itself is the link.
	profiles := filepath.Join(root, "Documents and Settings")
	if err := os.Symlink("users", profiles); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("Public", filepath.Join(users, "All Users")); err != nil {
		t.Fatal(err)
	}
	dropVistaFolders(profiles, "me")
	check()
	// A real Documents and Settings whose profiles are links.
	real := filepath.Join(root, "real")
	if err := os.Mkdir(real, 0o777); err != nil {
		t.Fatal(err)
	}
	for name, to := range map[string]string{"All Users": "Public", "me": "me"} {
		if err := os.Symlink(filepath.Join(users, to), filepath.Join(real, name)); err != nil {
			t.Fatal(err)
		}
	}
	dropVistaFolders(real, "me")
	check()
}

func TestDropVistaFoldersTreeAndDesktop(t *testing.T) {
	profiles := filepath.Join(t.TempDir(), "Documents and Settings")
	all, me := filepath.Join(profiles, "All Users"), filepath.Join(profiles, "me")
	for _, d := range []string{
		filepath.Join(all, "Microsoft/Windows/Start Menu/Programs/Administrative Tools"),
		filepath.Join(me, "Desktop"), filepath.Join(me, "デスクトップ"),
	} {
		if err := os.MkdirAll(d, 0o777); err != nil {
			t.Fatal(err)
		}
	}
	dropVistaFolders(profiles, "me")
	for _, gone := range []string{filepath.Join(all, "Microsoft"), filepath.Join(me, "Desktop")} {
		if _, err := os.Stat(gone); err == nil {
			t.Errorf("%s stays", gone)
		}
	}
	if _, err := os.Stat(filepath.Join(me, "デスクトップ")); err != nil {
		t.Error("the Japanese desktop folder went")
	}
	// An English Windows 2000 has Desktop itself, and a file anywhere keeps the tree.
	other := filepath.Join(profiles, "you")
	os.MkdirAll(filepath.Join(other, "Desktop"), 0o777)
	os.MkdirAll(filepath.Join(all, "Microsoft/Windows"), 0o777)
	os.WriteFile(filepath.Join(all, "Microsoft/Windows/kept.txt"), nil, 0o666)
	dropVistaFolders(profiles, "you")
	for _, stays := range []string{filepath.Join(other, "Desktop"), filepath.Join(all, "Microsoft/Windows/kept.txt")} {
		if _, err := os.Stat(stays); err != nil {
			t.Errorf("%s went", stays)
		}
	}
}

// A file of C:\users that is the same as the profile's goes; one that cannot be read is kept beside it.
func TestRetireUnreadable(t *testing.T) {
	if os.Getuid() == 0 {
		t.Skip("root reads every file")
	}
	source, dest := filepath.Join(t.TempDir(), "users"), t.TempDir()
	if err := os.Mkdir(source, 0o777); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"same", "unreadable"} {
		for _, dir := range []string{source, dest} {
			if err := os.WriteFile(filepath.Join(dir, name), []byte("x"), 0o666); err != nil {
				t.Fatal(err)
			}
		}
	}
	if err := os.Chmod(filepath.Join(source, "unreadable"), 0); err != nil {
		t.Fatal(err)
	}
	retire(source, dest)
	if files.Exists(source) || files.Exists(filepath.Join(dest, "same.pre-win2k")) || !files.Exists(filepath.Join(dest, "unreadable.pre-win2k")) {
		t.Error(files.List(dest))
	}
}
