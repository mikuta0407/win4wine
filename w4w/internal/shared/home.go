package shared

import (
	"bufio"
	"bytes"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"unicode/utf16"

	"win4wine/w4w/internal/shellprefix"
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

// homeFile in the state folder turns it on.
const homeFile = "home"

const users = "drive_c/users/"

func (p Prefix) home() (*home, error) {
	if _, err := os.Stat(p.in(homeFile)); os.IsNotExist(err) {
		return nil, nil
	} else if err != nil {
		return nil, err
	}
	h := &home{user: winerun.LoginName(), dir: filepath.Clean(shellprefix.Home())}
	h.folders = linuxFolders(h.dir)
	return h, nil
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
		if filepath.IsAbs(path) { // the home folder itself means that there is none
			found[keys[m[1]]] = filepath.Clean(path)
		}
	}
	return found
}

// link makes the profile, and the Linux folders that are missing.
func (h *home) link(prefix string) error {
	for _, dir := range h.folders {
		if err := os.MkdirAll(dir, 0o755); err != nil {
			return err
		}
	}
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
	profile := users + h.user
	if path == profile || strings.HasPrefix(path, profile+"/") {
		return users + h.store() + path[len(profile):]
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
// their names, and the attributes of the folders; M is before files.
func (h *home) looks(m Manifest) map[string]Entry {
	found := map[string]Entry{}
	for name := range h.folders {
		low := strings.ToLower(users + h.store() + "/" + name)
		if ini, ok := m[low+"/desktop.ini"]; ok && len(ini.ID) == 64 {
			ini.Attr = m[low].Attr
			found[name] = ini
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
	file := p.in("folders", "map")
	if err := writeSynced(file+".new", []byte(list.String())); err != nil {
		return err
	}
	return os.Rename(file+".new", file)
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
