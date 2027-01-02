package shared

import (
	"bufio"
	"bytes"
	"fmt"
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/wineinstall"
	"win4wine/w4w/internal/winerun"
)

// A template with this file serves all users of the computer
// (scripts/system-install.sh makes it, owned by root). A user's prefix then has
// links to its larger files instead of copies, so it takes some 20 MB, and the
// user's own Linux folders as Desktop, My Documents and so on.
const systemFile = ".win4wine-system.json"

type system struct {
	User string `json:"user"` // whom the template was made as
	Home string `json:"home"`
	Dir  string `json:"dir"` // the template by the name that stays when it is updated

	login, home string
}

// linkFrom is the size above which a file is linked. What programs write in
// place (win.ini and so on) is small, and copied.
const linkFrom = 4096

// SharedDocuments is the folder of all users (scripts/system-install.sh).
var SharedDocuments = "/srv/shared-documents"

func readSystem(template string) (*system, error) {
	path := filepath.Join(template, systemFile)
	if !files.IsFile(path) {
		return nil, nil
	}
	s := &system{}
	if err := readJSON(path, s); err != nil {
		return nil, err
	}
	home, err := os.UserHomeDir()
	if err != nil {
		return nil, err
	}
	s.login, s.home = winerun.LoginName(), home
	return s, nil
}

// moves are the template's folders and files that have its user's name.
func (s *system) moves(template string) []Move {
	const pictures = "drive_c/ProgramData/Microsoft/User Account Pictures/"
	moves := []Move{{"drive_c/users/" + s.User, "drive_c/users/" + s.login}}
	if files.IsFile(filepath.Join(template, pictures+s.User+".bmp")) { // Windows 2000 has none
		moves = append(moves, Move{pictures + s.User + ".bmp", pictures + s.login + ".bmp"})
	}
	return moves
}

// sources gives MOVES, from layout of a registry that has the login name
// already, the folder's name in the template.
func (s *system) sources(moves []Move) {
	const profiles = "drive_c/Documents and Settings/"
	for i := range moves {
		moves[i].From = rename(moves[i].From, []Move{{profiles + s.login, profiles + s.User}})
	}
}

// registry is the template's registry file TEXT for the user who logs on.
func (s *system) registry(text []byte) []byte {
	name := regexp.QuoteMeta(s.User)
	folder := regexp.MustCompile(`(?i)(\\\\(?:users|documents and settings)\\\\)` + name + `(\\\\|")`)
	value := regexp.MustCompile(`="` + name + `"$`)
	user, login := bytes.ToLower([]byte(s.User)), dollar(s.login)
	// My Documents was the whole home folder.
	home, documents := []byte(`"Personal"="H:\\"`), []byte(`"Personal"="C:\\users\\`+s.login+`\\Documents"`)
	lines := bytes.Split(text, []byte("\n"))
	for i, line := range lines { // some 100,000, of which a few have the name
		if bytes.Equal(line, home) {
			lines[i] = documents
		} else if bytes.Contains(bytes.ToLower(line), user) {
			line = folder.ReplaceAll(line, []byte("${1}"+login+"${2}"))
			lines[i] = value.ReplaceAll(line, []byte(`="`+login+`"`))
		}
	}
	return bytes.Join(lines, []byte("\n"))
}

func dollar(s string) string { return strings.ReplaceAll(s, "$", "$$") }

// links is whether the user's prefix has a link to the file REL.
func (s *system) links(rel string, size int64) bool {
	low := strings.ToLower(rel)
	if size <= linkFrom || filepath.Ext(low) == ".ini" {
		return false
	}
	for _, folder := range []string{"windows", "xp", "w7", "win2k", "ros", "reactos", "program files", "program files (x86)"} {
		if strings.HasPrefix(low, "drive_c/"+folder+"/") {
			return true
		}
	}
	return false
}

// folders are the user's Linux folders by their names in the Windows profile:
// what ~/.config/user-dirs.dirs says, or the usual names.
func (s *system) folders() map[string]string {
	keys := map[string]string{"DESKTOP": "Desktop", "DOCUMENTS": "Documents", "PICTURES": "Pictures",
		"MUSIC": "Music", "VIDEOS": "Videos", "DOWNLOAD": "Downloads"}
	found := map[string]string{}
	for _, name := range keys {
		found[name] = filepath.Join(s.home, name)
	}
	config := os.Getenv("XDG_CONFIG_HOME")
	if config == "" {
		config = filepath.Join(s.home, ".config")
	}
	f, err := os.Open(filepath.Join(config, "user-dirs.dirs"))
	if err != nil {
		return found
	}
	defer f.Close()
	line := regexp.MustCompile(`^\s*XDG_([A-Z]+)_DIR="(.*)"\s*$`)
	for lines := bufio.NewScanner(f); lines.Scan(); {
		m := line.FindStringSubmatch(lines.Text())
		if m == nil || keys[m[1]] == "" {
			continue
		}
		dir := m[2]
		if rest, ok := strings.CutPrefix(dir, "$HOME"); ok {
			dir = s.home + rest
		}
		// The home folder itself means that there is none.
		if dir = filepath.Clean(dir); filepath.IsAbs(dir) && dir != filepath.Clean(s.home) {
			found[keys[m[1]]] = dir
		}
	}
	return found
}

// personal puts the links to the user's folders into the manifest M; KNOWN is
// the last one.
func (s *system) personal(template string, known, m Manifest) error {
	add := func(path, target string) {
		m[strings.ToLower(path)] = Entry{Path: path, ID: "link:" + target}
	}
	for name, dir := range s.folders() {
		if err := os.MkdirAll(dir, 0o755); err != nil {
			return err
		}
		path := "drive_c/users/" + s.login + "/" + name
		if had := known[strings.ToLower(path)]; had.ID != "link:"+dir {
			s.dress(filepath.Join(template, "drive_c/users", s.User, name), dir)
		}
		add(path, dir)
	}
	if info, err := os.Stat(SharedDocuments); err == nil && info.IsDir() {
		add("drive_c/users/Public/Documents", SharedDocuments)
	}
	return nil
}

// dress gives the user's Linux folder TARGET the look of the shell's folder
// SOURCE, once: XP shows "My Pictures" with its icon by the hidden desktop.ini
// in it, which names the owner, and the folder's attributes. Failing only
// leaves a plain folder.
func (s *system) dress(source, target string) {
	ini := filepath.Join(target, "desktop.ini")
	text, err := os.ReadFile(filepath.Join(source, "desktop.ini"))
	if err != nil {
		return
	}
	if _, err := os.Lstat(ini); err == nil {
		return
	}
	owner := regexp.MustCompile(`(?m)^Owner=` + regexp.QuoteMeta(s.User) + `(\r?)$`)
	if os.WriteFile(ini, owner.ReplaceAll(text, []byte("Owner="+dollar(s.login)+"${1}")), 0o644) == nil {
		copyAttributes(filepath.Join(source, "desktop.ini"), ini)
		copyAttributes(source, target)
	}
}

// moveOut moves what the user has in the prefix DIR's own Desktop, My Pictures
// and so on to the Linux folders that take their place. WAS is the manifest of
// the shell whose part is in DIR.
func (s *system) moveOut(dir string, was Manifest) error {
	places := map[string]string{}
	for name, target := range s.folders() {
		places["drive_c/users/"+s.login+"/"+name] = target
	}
	if info, err := os.Stat(SharedDocuments); err == nil && info.IsDir() {
		places["drive_c/users/Public/Documents"] = SharedDocuments
	}
	for rel, target := range places {
		source := find(dir, rel)
		if info, err := os.Lstat(source); err != nil || !info.IsDir() {
			continue
		}
		if err := merge(dir, source, target, was); err != nil {
			return err
		}
		// WAS can have the link already, where an earlier version left the
		// folder in its place: the plan then sees nothing to do.
		if link, ok := strings.CutPrefix(was[strings.ToLower(rel)].ID, "link:"); ok && os.Remove(source) == nil {
			if err := os.Symlink(link, source); err != nil {
				return err
			}
		}
	}
	return nil
}

func merge(root, source, target string, was Manifest) error {
	entries, err := os.ReadDir(source)
	if err != nil {
		return err
	}
	for _, e := range entries {
		from := filepath.Join(source, e.Name())
		rel, _ := filepath.Rel(root, from)
		if e.IsDir() {
			if err := merge(root, from, filepath.Join(target, e.Name()), was); err != nil {
				return err
			}
			// Gone now, or kept for what could not be moved.
			if _, shell := was[strings.ToLower(rel)]; !shell {
				_ = os.MkdirAll(filepath.Join(target, e.Name()), 0o755)
			}
			_ = os.Remove(from)
			continue
		}
		if strings.EqualFold(e.Name(), "desktop.ini") {
			if err := os.Remove(from); err != nil {
				return err
			}
			continue
		}
		if had, ok := was[strings.ToLower(rel)]; ok {
			if id, err := identify(from); err != nil {
				return err
			} else if id == had.ID {
				continue // the shell's own, which goes with the folder
			}
		}
		if err := os.MkdirAll(target, 0o755); err != nil {
			return err
		}
		if err := moveFile(from, free(target, e.Name())); err != nil {
			return err
		}
	}
	return nil
}

// free is a path for NAME in DIR where there is nothing yet.
func free(dir, name string) string {
	path, ext := filepath.Join(dir, name), filepath.Ext(name)
	for n := 2; ; n++ {
		if _, err := os.Lstat(path); os.IsNotExist(err) {
			return path
		}
		path = filepath.Join(dir, fmt.Sprintf("%s (%d)%s", strings.TrimSuffix(name, ext), n, ext))
	}
}

// moveFile is a rename that also goes to another disk.
func moveFile(from, to string) error {
	if os.Rename(from, to) == nil {
		return nil
	}
	if out, err := exec.Command("mv", "-n", "--", from, to).CombinedOutput(); err != nil {
		return fmt.Errorf("%s: %s", from, strings.TrimSpace(string(out)))
	}
	return nil
}

// home gives the prefix DIR the user's home as drive H:.
func (s *system) homeDrive(dir string) error {
	link := filepath.Join(dir, "dosdevices/h:")
	if had, err := os.Readlink(link); err == nil && had == s.home {
		return nil
	}
	if err := os.Remove(link); err != nil && !os.IsNotExist(err) {
		return err
	}
	return os.Symlink(s.home, link)
}

// Personal makes or updates the session configuration CONFIG of the user who
// logs on from DEFAULTS, the one that scripts/system-install.sh wrote. A user
// whose prefix was in a checkout goes on with a copy of it: the old one stays.
func Personal(defaults, config string) error {
	wanted, err := jsonfile.Load[jsonfile.Object](defaults)
	if err != nil {
		return fmt.Errorf("%s: %v", defaults, err)
	}
	home, err := os.UserHomeDir()
	if err != nil {
		return err
	}
	data := os.Getenv("XDG_DATA_HOME")
	if !filepath.IsAbs(data) {
		data = filepath.Join(home, ".local/share")
	}
	prefix := filepath.Join(data, "win4wine/prefix")
	if _, err := os.Lstat(config); os.IsNotExist(err) {
		settings := jsonfile.Object{"wine": wanted["wine"], "prefix": prefix,
			"locale": wanted["locale"], "template": wanted["template"]}
		if shell := jsonfile.StringOr(wanted, "shell", ""); shell != "" {
			settings["shell"] = shell
			if shell != "xp" {
				settings["cursor_theme"] = "win4wine-" + shell // as w4w session-config
			}
		}
		if strings.HasPrefix(jsonfile.StringOr(wanted, "locale", ""), "ja") {
			settings["input_method"] = "fcitx5"
		}
		return writeSettings(config, settings)
	}
	settings, err := jsonfile.Load[jsonfile.Object](config)
	if err != nil {
		return fmt.Errorf("%s: %v", config, err)
	}
	old := jsonfile.StringOr(settings, "prefix", "")
	if jsonfile.StringOr(settings, "template", "") == "" {
		return nil // a prefix of the user's choice
	}
	if old == prefix && jsonfile.StringOr(settings, "wine", "") == jsonfile.StringOr(wanted, "wine", "") &&
		jsonfile.StringOr(settings, "template", "") == jsonfile.StringOr(wanted, "template", "") {
		return nil
	}
	if old != prefix && files.IsFile(filepath.Join(old, "system.reg")) {
		if !files.IsFile(filepath.Join(prefix, "system.reg")) {
			if err := copyPrefix(old, prefix); err != nil {
				return err
			}
			// Another shell's settings may still name OLD: all of it is here.
			if err := (Prefix{prefix}).taken(old); err != nil {
				return err
			}
			fmt.Printf("Copied %s to %s; the old one is not used any more\n", old, prefix)
		} else if err := takeLater(old, prefix, jsonfile.StringOr(wanted, "template", "")); err != nil {
			return err
		}
	}
	if kept := config + ".before-system"; !files.IsFile(kept) {
		text, err := os.ReadFile(config)
		if err != nil {
			return err
		}
		if err := os.WriteFile(kept, text, 0o644); err != nil {
			return err
		}
	}
	settings["wine"] = jsonfile.StringOr(wanted, "wine", "")
	settings["template"] = jsonfile.StringOr(wanted, "template", "")
	settings["prefix"] = prefix
	return writeSettings(config, settings)
}

// takeLater notes that the programs and files in OLD, which the shells of a
// checkout share, are to be taken into PREFIX, which another shell for all users
// has made already. TEMPLATE is a shell's for all users, beside the others'.
func takeLater(old, prefix, template string) error {
	active, err := Prefix{old}.Active()
	if err != nil || active == "" {
		return err
	}
	beside := filepath.Join(filepath.Dir(template), active)
	if !files.IsFile(filepath.Join(beside, "system.reg")) {
		return nil
	}
	return Prefix{prefix}.Later(active, beside, old)
}

func writeSettings(path string, settings jsonfile.Object) error {
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	if err := writeSynced(path+".new", []byte(jsonfile.Text(settings))); err != nil {
		return err
	}
	return os.Rename(path+".new", path)
}

func copyPrefix(old, prefix string) error {
	for end := time.Now().Add(patience); wineinstall.PrefixInUse(old); time.Sleep(200 * time.Millisecond) {
		if time.Now().After(end) {
			return fmt.Errorf("%s is in use", old)
		}
	}
	var size int64
	_ = filepath.WalkDir(old, func(_ string, d fs.DirEntry, err error) error {
		if err == nil && d.Type().IsRegular() {
			if info, err := d.Info(); err == nil {
				size += (info.Size() + 4095) &^ 4095
			}
		}
		return nil
	})
	if err := os.MkdirAll(filepath.Dir(prefix), 0o700); err != nil {
		return err
	}
	if left, ok := available(filepath.Dir(prefix)); ok && left < size+64<<20 {
		return fmt.Errorf("the disk has %d MB free, and the copy of %s needs %d MB", left>>20, old, size>>20+64)
	}
	part := prefix + ".part"
	if err := os.RemoveAll(part); err != nil {
		return err
	}
	if out, err := exec.Command("cp", "-a", "--reflink=auto", "--", old, part).CombinedOutput(); err != nil {
		os.RemoveAll(part)
		return fmt.Errorf("%s", strings.TrimSpace(string(out)))
	}
	if err := os.Remove(prefix); err != nil && !os.IsNotExist(err) { // an empty folder at most
		os.RemoveAll(part)
		return err
	}
	return os.Rename(part, prefix)
}
