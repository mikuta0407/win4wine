package shared

import (
	"os"
	"path"
	"sort"
	"strconv"
	"strings"

	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

// Move is a folder of a template that the shared prefix has elsewhere.
type Move struct{ From, To string }

// sticky marks (as the time of) a link that stays when its shell is left: a
// program installed there may have written its path into its settings.
const sticky = 1

func rename(rel string, moves []Move) string {
	for _, m := range moves {
		if rel == m.From {
			return m.To
		}
		if rest, ok := strings.CutPrefix(rel, m.From+"/"); ok {
			return m.To + "/" + rest
		}
	}
	return rel
}

// owner tells which keys of a registry file belong to the shell as a whole,
// also where no template has them: what the shells keep of their own windows,
// taskbar and look, which means nothing or something else to another shell.
func owner(hive string) func(string) bool {
	if hive == "system.reg" {
		return nil
	}
	const explorer = `software\\microsoft\\windows\\currentversion\\explorer`
	own := []string{
		explorer, `software\\microsoft\\windows\\shell`, `software\\microsoft\\windows\\shellnoroam`,
		`software\\microsoft\\windows\\currentversion\\themes`, `software\\microsoft\\windows\\currentversion\\thememanager`,
		`software\\classes\\local settings\\software\\microsoft\\windows\\shell`,
		`control panel\\appearance`, `control panel\\colors`, `control panel\\cursors`, `control panel\\desktop`,
	}
	// What a program sets for every shell.
	common := []string{explorer + `\\fileexts`, explorer + `\\user shell folders`, explorer + `\\shell folders`,
		explorer + `\\recentdocs`, explorer + `\\runmru`, `software\\microsoft\\windows\\shell\\associations`}
	return func(key string) bool {
		return below(key, own) && !below(key, common)
	}
}

func below(key string, roots []string) bool {
	for _, root := range roots {
		if rest, ok := strings.CutPrefix(key, root); ok && (rest == "" || strings.HasPrefix(rest, `\\`)) {
			return true
		}
	}
	return false
}

// text is a string of a registry file as text.
func text(data string) string {
	data = strings.TrimPrefix(data, "str(2):")
	data = strings.TrimSuffix(strings.TrimPrefix(data, `"`), `"`)
	var out strings.Builder
	for i := 0; i < len(data); i++ {
		if data[i] != '\\' || i+1 == len(data) {
			out.WriteByte(data[i])
			continue
		}
		i++
		if data[i] == 'x' {
			end := i + 1
			for end < len(data) && end < i+5 && strings.IndexByte("0123456789abcdefABCDEF", data[end]) >= 0 {
				end++
			}
			if n, err := strconv.ParseUint(data[i+1:end], 16, 32); err == nil {
				out.WriteRune(rune(n))
				i = end - 1
				continue
			}
		}
		out.WriteByte(data[i])
	}
	return out.String()
}

// drive is the shell folder NAME that a template's registry R names, below
// the template, "" when it is not on C:.
func drive(r *Registry, name string) string {
	v, ok := r.get(`software\\microsoft\\windows\\currentversion\\explorer\\shell folders`, `"`+name+`"`)
	if !ok {
		return ""
	}
	p := strings.ReplaceAll(text(v.Data), `\`, "/")
	if len(p) < 3 || !strings.EqualFold(p[:3], "c:/") {
		return ""
	}
	return "drive_c/" + p[3:]
}

const (
	themes       = "drive_c/windows/resources/themes"
	linuxAppsDir = "drive_c/xp/linux-apps"
	menu         = "/Microsoft/Windows/Start Menu/Programs"
)

// linuxState is linux-apps' record of what it made.
type linuxState struct {
	Links map[string]struct {
		Link string `json:"link"`
	} `json:"links"`
	Folders []string `json:"folders"`
}

// linuxLinks are the shortcuts that it made in the shared prefix DIR.
func linuxLinks(dir string) (links []string) {
	var made linuxState
	if readJSON(path.Join(dir, linuxAppsDir, "state.json"), &made) != nil {
		return nil
	}
	for _, l := range made.Links {
		links = append(links, "drive_c/ProgramData"+menu+"/"+strings.ReplaceAll(l.Link, `\`, "/"))
	}
	return links
}

// linuxApps are the paths that session/linux-apps.c made in a template, in
// lower case: its folder, and the shortcuts and folders in the Start menu
// that its state.json names.
func linuxApps(template string, system *Registry) map[string]bool {
	paths := map[string]bool{linuxAppsDir: true}
	var made linuxState
	if readJSON(path.Join(template, linuxAppsDir, "state.json"), &made) != nil {
		return paths
	}
	programs := drive(system, "common programs")
	add := func(name string) {
		paths[strings.ToLower(programs+"/"+strings.ReplaceAll(name, `\`, "/"))] = true
	}
	for _, l := range made.Links {
		add(l.Link)
	}
	for _, f := range made.Folders {
		if entries, err := os.ReadDir(path.Join(template, programs, strings.ReplaceAll(f, `\`, "/"))); err != nil || len(entries) == 0 {
			add(f)
		}
	}
	return paths
}

// layout is where the folders of a template's profiles are in the shared
// prefix, and the links there that lead from the template's own names to
// them. All templates but Windows 2000's have Wine's folders already; its
// profiles are in Documents and Settings, some with names in its language.
func layout(system, user *Registry) (moves []Move, links []Entry) {
	const profiles = "drive_c/Documents and Settings"
	data := drive(user, "appdata")
	if !strings.HasPrefix(data, profiles+"/") {
		return nil, nil
	}
	home := path.Dir(data)
	name := path.Base(home)
	all := path.Dir(drive(system, "common appdata"))
	newHome, public := "drive_c/users/"+name, "drive_c/users/Public"
	add := func(from, to string) {
		if from == "" || !strings.HasPrefix(from, profiles+"/") {
			return
		}
		moves = append(moves, Move{from, to})
	}
	add(data, newHome+"/AppData/Roaming")
	add(drive(user, "local appdata"), newHome+"/AppData/Local")
	add(drive(user, "desktop"), newHome+"/Desktop")
	add(drive(user, "programs"), newHome+"/AppData/Roaming"+menu)
	add(drive(system, "common appdata"), "drive_c/ProgramData")
	add(drive(system, "common desktop"), public+"/Desktop")
	add(drive(system, "common programs"), "drive_c/ProgramData"+menu)
	own := []Move{{home, newHome}, {all, public}, {profiles, "drive_c/users"}}
	link := func(at, to string) {
		at = rename(at, own)
		if strings.EqualFold(at, to) {
			return
		}
		links = append(links, Entry{Path: at, ID: "link:" + relative(path.Dir(at), to), Mtime: sticky})
	}
	for _, m := range moves {
		link(m.From, m.To)
	}
	links = append(links, Entry{Path: profiles, ID: "link:users", Mtime: sticky},
		Entry{Path: "drive_c/users/" + path.Base(all), ID: "link:Public", Mtime: sticky})
	moves = append(moves, own...)
	sort.SliceStable(moves, func(i, j int) bool { return len(moves[i].From) > len(moves[j].From) })
	return moves, links
}

func relative(from, to string) string {
	a, b := strings.Split(from, "/"), strings.Split(to, "/")
	for len(a) > 0 && len(b) > 0 && a[0] == b[0] {
		a, b = a[1:], b[1:]
	}
	return strings.Repeat("../", len(a)) + strings.Join(b, "/")
}

// programVersion lets the user's programs find the same Windows in every
// shell, Wine's default, while the shell's own programs keep theirs (Wine
// patch ntdll-program-windows-version): the folders of all programs in the template are the shell's.
func programVersion(user *Registry, manifest Manifest) {
	folders := map[string]string{}
	for low, e := range manifest {
		rel, ok := strings.CutPrefix(low, "drive_c/")
		if !ok || !strings.HasSuffix(low, ".exe") || strings.HasPrefix(rel, "users/") {
			continue
		}
		parts, depth := strings.Split(rel, "/"), 1
		if strings.HasPrefix(parts[0], "program files") {
			if depth = 2; len(parts) > 2 && parts[1] == "common files" {
				depth = 3
			}
		}
		if len(parts) <= depth {
			continue
		}
		path := strings.Join(strings.Split(e.Path, "/")[1:depth+1], `\\`)
		folders[strings.ToLower(path)] = `C:\\` + path
	}
	list := make([]string, 0, len(folders)+2)
	for _, path := range folders {
		list = append(list, path)
	}
	sort.Strings(list)
	// The bridge's programs, as the session starts them.
	bridge := path.Join(winerun.Root(), ".local/bridge")
	list = append(list, "Z:"+strings.ReplaceAll(bridge, "/", `\\`))
	if rel, ok := strings.CutPrefix(bridge, shellprefix.Home()+"/"); ok {
		list = append(list, `H:\\`+strings.ReplaceAll(rel, "/", `\\`))
	}
	const key = `software\\wine`
	like := &Key{Path: `Software\\Wine`, Stamp: "0"}
	user.set(key, `"programversion"`, Value{`"ProgramVersion"`, `"win10"`}, like)
	user.set(key, `"shellpaths"`, Value{`"ShellPaths"`, `"` + strings.Join(list, ";") + `;"`}, like)
}

// own are the folders of each user of the prefix DIR that belong to the active
// shell with all that is in them: Windows 7's taskbar keeps its pinned items in
// the Quick Launch folder, where XP's and 2000's taskbars would show them.
func own(dir string) (folders []string) {
	users, _ := os.ReadDir(path.Join(dir, "drive_c/users"))
	for _, u := range users {
		if u.IsDir() {
			folders = append(folders, "drive_c/users/"+u.Name()+
				"/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch/User Pinned")
		}
	}
	return folders
}
