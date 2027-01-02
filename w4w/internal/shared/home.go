package shared

import (
	"bufio"
	"bytes"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"unicode/utf16"

	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/stage"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xattr"
)

// home makes the user's Windows profile (%USERPROFILE%, C:\users\NAME) the
// Linux home folder. The profile is a link to it, and nothing here ever goes
// through that link: what the shells and Windows programs keep in a profile
// (AppData, Favorites and so on) is in the folder NAME.WIN4WINE beside it, to
// which the registry's shell folders lead. Desktop, My Documents and so on are
// the folders of the Linux desktop.
type home struct {
	user    string
	dir     string            // the Linux home folder
	folders map[string]string // the Linux folders by their names in a Windows profile
}

// homeFile in the state folder turns it on: fresh makes it for a new prefix,
// convert for one from before. wishFile asks for the conversion, which waits for
// the end of the sessions.
const (
	homeFile = "home"
	wishFile = "home.wanted"
)

const users = "drive_c/users/"

func (p Prefix) home() (*home, error) {
	if _, err := os.Lstat(p.in(homeFile)); os.IsNotExist(err) {
		return nil, nil
	} else if err != nil {
		return nil, err
	}
	return newHome(), nil
}

func newHome() *home {
	h := &home{user: winerun.LoginName(), dir: filepath.Clean(shellprefix.Home())}
	h.folders = linuxFolders(h.dir)
	return h
}

// fresh gives a prefix that nothing is in yet the Linux home as its profile.
// One that takes over the programs of an earlier version stays as that was.
func (p Prefix) fresh() error {
	for _, name := range []string{filepath.Join(p.Dir, "system.reg"), p.in("state.json"), p.in("plan.json"), p.in("import.json")} {
		if _, err := os.Lstat(name); err == nil {
			return nil
		} else if !os.IsNotExist(err) {
			return err
		}
	}
	return writeState(p.in(homeFile), "")
}

func writeState(path, text string) error {
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	if err := writeSynced(path+".new", []byte(text)); err != nil {
		return err
	}
	return os.Rename(path+".new", path)
}

// WantHome asks for the Linux home as the profile of a prefix from before: the
// next Use converts it.
func (p Prefix) WantHome() error {
	if h, err := p.home(); err != nil || h != nil {
		return err
	}
	return writeState(p.in(wishFile), "")
}

// convert makes the Linux home the profile of a prefix that has its own one.
// Each step can be done again, so a conversion that was interrupted goes on.
// No file is written over: what has the name of one in the home folder stays
// in the store.
func (p Prefix) convert(active string) error {
	if _, err := os.Lstat(p.in(wishFile)); os.IsNotExist(err) {
		return nil
	} else if err != nil {
		return err
	}
	if h, err := p.home(); err != nil {
		return err
	} else if h != nil {
		return os.Remove(p.in(wishFile))
	}
	h := newHome()
	// Files of the old profile would have nowhere to go: a later login does it.
	if len(unreachable(h.folders)) > 0 {
		fmt.Println("The Linux home does not become the Windows user folder yet")
		return nil
	}
	profile, store := filepath.Join(p.Dir, users+h.user), filepath.Join(p.Dir, users+h.store())
	id, err := identify(profile)
	if err != nil {
		return err
	}
	if id != "" && id != "dir" {
		return fmt.Errorf("%s is not a folder", profile)
	}
	if had, err := identify(store); err != nil {
		return err
	} else if id == "dir" && had != "" {
		return fmt.Errorf("%s is there already", store)
	}
	// What w4w knows of the profile's files, and what it put aside of them.
	layers, err := os.ReadDir(p.in("layers"))
	if err != nil && !os.IsNotExist(err) {
		return err
	}
	shells := map[string]bool{} // the names in the profile that come with a shell
	var there Manifest
	for _, l := range layers {
		var was Manifest
		if err := readJSON(p.layer(l.Name(), "files.json"), &was); err != nil {
			return err
		}
		now := make(Manifest, len(was))
		for _, e := range was {
			if path := h.stored(e.Path); path != e.Path {
				e.From, e.Path = e.source(), path
			}
			low := strings.ToLower(e.Path)
			now[low] = e
			if rest, ok := strings.CutPrefix(low, strings.ToLower(users+h.store())+"/"); ok {
				shells[strings.SplitN(rest, "/", 2)[0]] = true
			}
		}
		if err := writeJSON(p.layer(l.Name(), "files.json"), now); err != nil {
			return err
		}
		if l.Name() == active {
			there = now
		}
		var deleted []string
		if err := readJSON(p.layer(l.Name(), "deleted.json"), &deleted); err != nil {
			return err
		}
		for i := range deleted {
			deleted[i] = strings.ToLower(h.stored(deleted[i]))
		}
		if deleted != nil {
			if err := writeJSON(p.layer(l.Name(), "deleted.json"), deleted); err != nil {
				return err
			}
		}
		if err := os.Rename(p.stash(l.Name(), users+h.user), p.stash(l.Name(), users+h.store())); err != nil && !os.IsNotExist(err) {
			return err
		}
	}
	if id == "dir" {
		if err := os.Rename(profile, store); err != nil {
			return err
		}
	}
	places := map[string]string{}
	for name, target := range h.folders {
		places[users+h.store()+"/"+name] = target
	}
	if err := moveFolders(p.Dir, places, there); err != nil {
		return err
	}
	if err := h.loose(store, shells); err != nil {
		return err
	}
	if err := writeState(p.in(homeFile), ""); err != nil {
		return err
	}
	return os.Remove(p.in(wishFile))
}

// windowsOnly are the folders that Windows and Wine make in a profile.
var windowsOnly = []string{"3d objects", "appdata", "application data", "contacts", "cookies", "favorites", "links",
	"local settings", "my documents", "nethood", "printhood", "recent", "saved games", "searches", "sendto", "start menu",
	"temp", "templates"}

// loose moves what the user and the programs put right into the profile (a
// program's .settings, for example) from the STORE to the home folder, where
// they look for it from now on. SHELLS are the names that came with a shell.
func (h *home) loose(store string, shells map[string]bool) error {
	entries, err := os.ReadDir(store)
	if err != nil && !os.IsNotExist(err) {
		return err
	}
	for _, e := range entries {
		low := strings.ToLower(e.Name())
		_, personal := h.folders[e.Name()]
		if personal || shells[low] || slices.Contains(windowsOnly, low) || strings.HasPrefix(low, "ntuser.") ||
			low == "desktop.ini" || e.Type()&os.ModeSymlink != 0 {
			continue
		}
		target := filepath.Join(h.dir, e.Name())
		if _, err := os.Lstat(target); err == nil {
			fmt.Printf("%s stays: %s is there already\n", filepath.Join(store, e.Name()), target)
			continue
		} else if !os.IsNotExist(err) {
			return err
		}
		if err := moveFile(filepath.Join(store, e.Name()), target); err != nil {
			return err
		}
		fmt.Printf("%s is now %s\n", filepath.Join(store, e.Name()), target)
	}
	return nil
}

func (h *home) store() string { return h.user + ".WIN4WINE" }

// linuxFolders are what user-dirs.dirs says, or the usual names.
func linuxFolders(dir string) map[string]string {
	keys := map[string]string{"DESKTOP": "Desktop", "DOCUMENTS": "Documents", "PICTURES": "Pictures",
		"MUSIC": "Music", "VIDEOS": "Videos", "DOWNLOAD": "Downloads"}
	found := map[string]string{}
	for _, name := range keys {
		found[name] = filepath.Join(dir, name)
	}
	config := os.Getenv("XDG_CONFIG_HOME")
	if !filepath.IsAbs(config) {
		config = filepath.Join(dir, ".config")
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
		path := m[2]
		if rest, ok := strings.CutPrefix(path, "$HOME"); ok {
			path = dir + rest
		}
		// The home folder itself means that there is none.
		if path = filepath.Clean(path); filepath.IsAbs(path) && path != filepath.Clean(dir) {
			found[keys[m[1]]] = path
		}
	}
	return found
}

// unreachable are the Linux FOLDERS that are not there and cannot be made, such
// as a link to a disk that is not mounted. The shells go on without them: the
// links in the prefix stay, and lead there again when the disk is back.
func unreachable(folders map[string]string) map[string]bool {
	found := map[string]bool{}
	for name, dir := range folders {
		if err := os.MkdirAll(dir, 0o755); err != nil {
			fmt.Printf("%s cannot be used now: %v\n", dir, err)
			found[name] = true
		}
	}
	return found
}

// link makes the profile, and the Linux folders that are missing.
func (h *home) link(prefix string) error {
	unreachable(h.folders)
	// Without a drive of its own: the shells would keep a recycle bin in it.
	drive := filepath.Join(prefix, "dosdevices/h:")
	if to, err := os.Readlink(drive); err == nil && filepath.Clean(to) == h.dir {
		if err := os.Remove(drive); err != nil {
			return err
		}
	}
	profile := filepath.Join(prefix, users+h.user)
	id, err := identify(profile)
	if err != nil || id == "link:"+h.dir {
		return err
	}
	if id != "" {
		return fmt.Errorf("%s is there already", profile) // never put aside or merged
	}
	if err := os.MkdirAll(filepath.Dir(profile), 0o755); err != nil {
		return err
	}
	return os.Symlink(h.dir, profile)
}

// moves puts a template's profile into the store; MOVES are layout's.
func (h *home) moves(moves []Move) []Move {
	for i := range moves {
		moves[i].To = h.stored(moves[i].To)
	}
	return append(moves, Move{users + h.user, users + h.store()})
}

func (h *home) stored(path string) string {
	n := len(users + h.user)
	if len(path) >= n && strings.EqualFold(path[:n], users+h.user) && (len(path) == n || path[n] == '/') {
		return users + h.store() + path[n:]
	}
	return path
}

// files gives the manifest M the links to the Linux folders, in place of the
// template's own.
func (h *home) files(m Manifest) {
	for name, dir := range h.folders {
		path := users + h.store() + "/" + name
		low := strings.ToLower(path)
		m[low] = Entry{Path: path, ID: "link:" + dir}
		if name != "Desktop" { // whose items spare gives to all users
			for k := range m {
				if strings.HasPrefix(k, low+"/") {
					delete(m, k)
				}
			}
		}
	}
	m.spare()
}

// looks are the template's own desktop.ini files of the personal folders by
// their names, and the attributes of the folders; M is before files. Of a folder
// that is a link in the TEMPLATE, they are beside it (stage.FolderLooks).
func (h *home) looks(template string, m Manifest) map[string]Entry {
	found := map[string]Entry{}
	for name := range h.folders {
		low := strings.ToLower(users + h.store() + "/" + name)
		if ini, ok := m[low+"/desktop.ini"]; ok && len(ini.ID) == 64 {
			ini.Attr = m[low].Attr
			found[name] = ini
			continue
		}
		dir := filepath.Join(stage.FolderLooks, name)
		if _, err := os.Stat(filepath.Join(template, dir, "desktop.ini")); err == nil {
			found[name] = Entry{Path: filepath.Join(dir, "desktop.ini"), Attr: attributes(filepath.Join(template, dir))}
		}
	}
	return found
}

// dress gives SHELL its desktop.ini of each personal folder. They are in the
// state folder, where Wine finds them by the file "map" (patch
// ntdll-personal-folder-ini): nothing is written into the Linux folders but the
// DOS attribute with which a shell looks for the file. What the shell or the
// user made of a file stays.
func (h *home) dress(p Prefix, shell, template string, looks map[string]Entry) error {
	var list strings.Builder
	for name, dir := range h.folders {
		ini := p.in("folders", shell, name, "desktop.ini")
		if err := os.MkdirAll(filepath.Dir(ini), 0o755); err != nil {
			return err
		}
		fmt.Fprintf(&list, "%s\t%s\n", dir, ini)
		look, ok := looks[name]
		if !ok {
			continue
		}
		if _, err := os.Lstat(ini); os.IsNotExist(err) {
			source := filepath.Join(template, look.source())
			text, err := os.ReadFile(source)
			if err != nil {
				return err
			}
			if err := os.WriteFile(ini, personalized(text, filepath.Base(dir)), 0o644); err != nil {
				return err
			}
			copyAttributes(source, ini)
		}
		if attributes(dir) == "" && look.Attr != "" {
			_ = xattr.Set(dir, dosAttributes, []byte(look.Attr), false) // only the look depends on it
		}
	}
	// For Wine: the profile whose AppData is in the store (personal_folders).
	if err := writeState(p.in("folders", "profile"), h.user+"\n"); err != nil {
		return err
	}
	return writeState(p.in("folders", "map"), list.String())
}

// personalized is XP's desktop.ini TEXT for the folder NAME: XP calls it "My
// Pictures" only while it has the name in PersonalizedName.
func personalized(text []byte, name string) []byte {
	line := regexp.MustCompile(`(?m)^PersonalizedName=.*?(\r?)$`)
	if !line.Match(text) || bytes.IndexByte(text, 0) >= 0 {
		return text
	}
	out := []byte{0xff, 0xfe}
	for _, c := range utf16.Encode([]rune(line.ReplaceAllString(string(text), "PersonalizedName="+strings.ReplaceAll(name, "$", "$$")+"${1}"))) {
		out = append(out, byte(c), byte(c>>8))
	}
	return out
}

var folderValues = map[string]string{`"desktop"`: "Desktop", `"personal"`: "Documents", `"my pictures"`: "Pictures",
	`"my music"`: "Music", `"my video"`: "Videos", `"my videos"`: "Videos",
	`"{374de290-123f-4565-9164-39c4925e467b}"`: "Downloads"}

// registry makes the paths into the profile in a template's registry R those
// of the store, and the personal folders the Linux ones.
func (h *home) registry(r *Registry) {
	own := regexp.MustCompile(`(?i)(c:\\\\(?:users|documents and settings)\\\\)` + regexp.QuoteMeta(h.user) + `\\\\`)
	expand := regexp.MustCompile(`(?i)%USERPROFILE%\\\\`)
	store := strings.ReplaceAll(h.store(), "$", "$$")
	for path, key := range r.Keys {
		for name, v := range key.Values {
			if data := expand.ReplaceAllString(own.ReplaceAllString(v.Data, "${1}"+store+`\\`), `C:\\users\\`+store+`\\`); data != v.Data {
				key.Values[name] = Value{v.Name, data}
			}
		}
		if !strings.HasSuffix(path, `explorer\\shell folders`) && !strings.HasSuffix(path, `explorer\\user shell folders`) ||
			!strings.HasPrefix(path, `software\\microsoft\\`) {
			continue
		}
		// XP makes this one below the profile where the registry has none.
		if _, ok := key.Values[`"personal"`]; ok {
			key.Values[`"cd burning"`] = Value{`"CD Burning"`, quote(`C:\users\` + h.store() + `\AppData\Local\Microsoft\CD Burning`)}
		}
		for name, folder := range folderValues {
			if v, ok := key.Values[name]; ok {
				key.Values[name] = Value{v.Name, quote(h.windows(h.folders[folder]))}
			}
		}
	}
}

// windows is the Linux folder DIR as a Windows path.
func (h *home) windows(dir string) string {
	if rest, ok := strings.CutPrefix(dir+"/", h.dir+"/"); ok {
		return strings.TrimSuffix(`C:\users\`+h.user+`\`+strings.ReplaceAll(rest, "/", `\`), `\`)
	}
	return `Z:` + strings.ReplaceAll(dir, "/", `\`)
}

// quote is TEXT as a string of a registry file.
func quote(text string) string {
	var out strings.Builder
	for _, r := range text {
		switch {
		case r == '\\' || r == '"':
			out.WriteString(`\` + string(r))
		case r < 0x80:
			out.WriteRune(r)
		case r < 0x10000:
			fmt.Fprintf(&out, `\x%04x`, r)
		default:
			r -= 0x10000
			fmt.Fprintf(&out, `\x%04x\x%04x`, 0xd800+r>>10, 0xdc00+r&0x3ff)
		}
	}
	return `"` + out.String() + `"`
}

// outsideHome refuses a plan with a step that would go through the profile's
// link into the user's home, whatever made it.
func (h *home) outsideHome(todo *plan) error {
	profile := strings.ToLower(users + h.user)
	for _, s := range todo.Steps {
		if low := strings.ToLower(filepath.Clean(s.Path)); low == profile || strings.HasPrefix(low, profile+"/") {
			return fmt.Errorf("%s is in the home folder: nothing was changed", s.Path)
		}
	}
	return nil
}
