// Package shared is `w4w shared`: one prefix for the Windows programs, the
// desktop, the Start menu and the settings of all shells.
//
// Each shell keeps a prefix that its own tools make and update (w4w create,
// w4w win7, ...). No session runs in it: it is the shell's template. The
// shared prefix is one of these templates plus everything that the user and
// their programs added. To change the shell, only what the two templates
// have differently is exchanged (Merge for the registry, plan for files).
package shared

import (
	"encoding/json"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/wineinstall"
	"win4wine/w4w/internal/xattr"
)

const patience = 10 * time.Second

const stateDir = ".win4wine"

// updateRecord is where Wine notes the wine.inf a prefix was updated from.
const updateRecord = ".update-timestamp"

var hives = []string{"system.reg", "user.reg", "userdef.reg"}

type state struct {
	Active string `json:"active"`
	// Whether what earlier versions left of a shell's older files is out (stale).
	Clean bool `json:"clean,omitempty"`
}

// pending is a prefix that sessions ran in so far, to be imported once.
type pending struct {
	Shell    string `json:"shell"`
	Template string `json:"template"`
	Old      string `json:"old"`
	Done     bool   `json:"done"`
	Looks    bool   `json:"looks,omitempty"` // with its visual styles and wallpapers
}

// Later notes that OLD, the prefix that SHELL had for itself, is to be
// imported by the next Prepare that can.
func (p Prefix) Later(shell, template, old string) error {
	var list []pending
	if err := readJSON(p.in("import.json"), &list); err != nil {
		return err
	}
	for _, e := range list {
		if e.Old == old {
			return nil
		}
	}
	return writeJSON(p.in("import.json"), append(list, pending{Shell: shell, Template: template, Old: old}))
}

// Prepare imports what Later noted and makes SHELL the active one. A prefix
// that cannot be imported now (it is in use, or the disk is full) stays noted:
// the session starts without its programs.
func (p Prefix) Prepare(shell, template string) error {
	if err := p.fresh(); err != nil {
		return err
	}
	var list []pending
	if err := readJSON(p.in("import.json"), &list); err != nil {
		return err
	}
	for i, e := range list {
		if e.Done && e.Looks || wineinstall.PrefixInUse(e.Old) || wineinstall.PrefixInUse(p.Dir) {
			continue
		}
		if !files.IsFile(filepath.Join(e.Old, "system.reg")) {
			continue
		}
		take, what := p.Import, "programs"
		if e.Done {
			take, what = p.importLooks, "visual styles and wallpapers"
		}
		got, err := take(e.Shell, e.Template, e.Old)
		if err != nil {
			fmt.Fprintf(os.Stderr, "The %s in %s are not taken over: %v\n", what, e.Old, err)
			continue
		}
		if !e.Done || got.Files > 0 {
			got.print(e.Old)
		}
		list[i].Done, list[i].Looks = true, true
		if err := writeJSON(p.in("import.json"), list); err != nil {
			return err
		}
	}
	return p.Use(shell, template)
}

func (got *Imported) print(old string) {
	fmt.Printf("%d files (%d MB) and %d settings from %s\n", got.Files, got.Bytes>>20, got.Values, old)
	for _, name := range got.Programs {
		fmt.Println("  " + name)
	}
}

// step is what a switch does to one path. Each can be done again.
type step struct {
	Path  string  `json:"path"`           // in the shared prefix
	Out   string  `json:"out,omitempty"`  // where the active shell's file goes
	Drop  bool    `json:"drop,omitempty"` // it is not needed again: the template has it
	In    string  `json:"in,omitempty"`   // where the next shell's comes from by renaming
	From  string  `json:"from,omitempty"` // or by copying, from its template
	Entry *Entry  `json:"entry,omitempty"`
	Stale string  `json:"stale,omitempty"` // the next shell's as it was before its template's update
	Attr  *string `json:"attr,omitempty"`  // the DOS attributes of a folder that stays
}

type plan struct {
	To      string   `json:"to"`
	From    string   `json:"from"`
	Steps   []step   `json:"steps"`
	Deleted []string `json:"deleted"`         // of the shell that is left: its files that the user deleted
	Clean   bool     `json:"clean,omitempty"` // state's
}

func (e Entry) time() time.Time { return time.Unix(0, e.Mtime) }

// copyAttributes copies the user.* attributes (Wine's DOS attributes and
// access lists).
func copyAttributes(source, target string) {
	names, err := xattr.List(source, false)
	if err != nil {
		return
	}
	for _, name := range names {
		if strings.HasPrefix(name, "user.") {
			if value, err := xattr.Get(source, name, false); err == nil {
				_ = xattr.Set(target, name, value, false)
			}
		}
	}
}

func readJSON(path string, v any) error {
	data, err := os.ReadFile(path)
	if os.IsNotExist(err) {
		return nil
	}
	if err != nil {
		return err
	}
	return json.Unmarshal(data, v)
}

func writeJSON(path string, v any) error {
	data, err := json.Marshal(v)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	if err := writeSynced(path+".new", data); err != nil {
		return err
	}
	return os.Rename(path+".new", path)
}

// Prefix is the shared prefix DIR.
type Prefix struct{ Dir string }

func (p Prefix) in(parts ...string) string {
	return filepath.Join(append([]string{p.Dir, stateDir}, parts...)...)
}
func (p Prefix) layer(shell string, parts ...string) string {
	return p.in(append([]string{"layers", shell}, parts...)...)
}
func (p Prefix) stash(shell, rel string) string { return p.in("stash", shell, rel) }

// Active is the shell whose part is in the prefix, "" for a new one.
func (p Prefix) Active() (string, error) {
	var s state
	err := readJSON(p.in("state.json"), &s)
	return s.Active, err
}

// Use puts the part of SHELL, whose template is TEMPLATE, into the prefix.
func (p Prefix) Use(shell, template string) error {
	if err := os.MkdirAll(p.in(), 0o755); err != nil {
		return err
	}
	// The wineserver of a session that just ended stays for a few seconds.
	for end := time.Now().Add(patience); wineinstall.PrefixInUse(p.Dir) && time.Now().Before(end); {
		time.Sleep(200 * time.Millisecond)
	}
	if wineinstall.PrefixInUse(p.Dir) {
		return exit.Fail("%s is in use", p.Dir)
	}
	if wineinstall.PrefixInUse(template) {
		return exit.Fail("%s is in use", template)
	}
	if err := p.finish(); err != nil {
		return err
	}
	active, err := p.Active()
	if err != nil {
		return err
	}
	sys, err := readSystem(template)
	if err != nil {
		return err
	}
	h, err := p.home()
	if err != nil {
		return err
	}
	if err := drives(template, p.Dir, h == nil); err != nil {
		return err
	}
	if err := p.convert(active); err != nil {
		return err
	}
	h, err = p.home()
	if err != nil {
		return err
	}
	if sys != nil {
		sys.profile = h != nil
		if h == nil {
			if err := sys.homeDrive(p.Dir); err != nil {
				return err
			}
		}
	}
	var last Manifest
	if err := readJSON(p.layer(shell, "files.json"), &last); err != nil {
		return err
	}
	registries := map[string]*Registry{}
	for _, name := range hives {
		if sys == nil {
			registries[name], err = ReadRegistry(filepath.Join(template, name))
		} else if text, e := os.ReadFile(filepath.Join(template, name)); e == nil {
			registries[name] = ParseRegistry(sys.registry(text))
		} else {
			err = e
		}
		if err != nil {
			return err
		}
	}
	moves, links := layout(registries["system.reg"], registries["user.reg"])
	if sys != nil {
		moves = append(sys.moves(), moves...)
		if active != "" && h == nil {
			// Another shell's part can be there: the prefix comes from an
			// installation for one user, which the shells share.
			var there Manifest
			if err := readJSON(p.layer(active, "files.json"), &there); err != nil {
				return err
			}
			if err := sys.moveOut(p.Dir, there); err != nil {
				return err
			}
		}
	}
	if h != nil {
		if err := h.link(p.Dir); err != nil {
			return err
		}
		moves = h.moves(moves)
		for i := range links {
			links[i].Path = h.stored(links[i].Path)
		}
	}
	manifest, err := scan(template, last, moves, linuxApps(template, registries["system.reg"]), sys)
	if err != nil {
		return err
	}
	for _, l := range links {
		manifest[strings.ToLower(l.Path)] = l
	}
	for _, m := range moves {
		if k := strings.ToLower(m.To); manifest[k].ID == "" {
			manifest[k] = Entry{Path: m.To, ID: "dir", Mtime: sticky} // a link leads there
		}
	}
	var looks map[string]Entry
	if h != nil {
		looks = h.looks(template, manifest)
		h.files(manifest)
		h.registry(registries["user.reg"])
		h.registry(registries["system.reg"])
	}
	programVersion(registries["user.reg"], manifest)
	if err := p.change(active, shell, template, registries, last, manifest); err != nil {
		return err
	}
	if err := p.spell(manifest); err != nil {
		return err
	}
	if h != nil {
		if err := h.dress(p, shell, template, looks); err != nil {
			return err
		}
	}
	return p.record(template)
}

// record gives the prefix the template's record of Wine's update.
//
// Wine's part of this prefix is the template's: its files and registrations
// come from there, with the shell's own registrations that the shell's stage
// puts over Wine's after each update. Wine must not update this prefix by
// itself: it would write its registrations over the shell's, and the values
// it changed would then count as the user's and stay. So the record is not a
// file of the shell's that the user can change (a manifest entry, kept for a
// shell's return), but always what the template says, also where another
// Wine or an earlier session left a different one. Only "disable" stays, the
// user's own in the prefix or in the template.
func (p Prefix) record(template string) error {
	own := func(text []byte) bool {
		s := strings.TrimSpace(string(text))
		return strings.HasPrefix(s, "disable") && s != shellprefix.Updating
	}
	want, err := os.ReadFile(filepath.Join(template, updateRecord))
	if err != nil || own(want) {
		return nil
	}
	file := filepath.Join(p.Dir, updateRecord)
	had, err := os.ReadFile(file)
	if err == nil && (own(had) || string(had) == string(want)) {
		return nil
	}
	if err := writeSynced(file+".win4wine", want); err != nil {
		return err
	}
	return os.Rename(file+".win4wine", file)
}

// spell gives the shell's files and folders the upper and lower case of its
// template, where they came with another shell's: w4w's own tools name them so.
func (p Prefix) spell(manifest Manifest) error {
	order := make([]string, 0, len(manifest))
	for k := range manifest {
		order = append(order, k)
	}
	sort.Strings(order) // a folder before what is in it
	for _, k := range order {
		e := manifest[k]
		path := filepath.Join(p.Dir, e.Path)
		if _, err := os.Lstat(path); e.Mtime == sticky || err == nil {
			continue
		}
		had := find(p.Dir, e.Path)
		if _, err := os.Lstat(had); err != nil || filepath.Dir(had) != filepath.Dir(path) {
			continue
		}
		if err := os.Rename(had, path); err != nil {
			return err
		}
	}
	return nil
}

// drives gives a new prefix the drives of TEMPLATE. Its H: is the home folder of
// whoever made the template: only with HOMEDRIVE, for homeDrive to correct it.
func drives(template, dir string, homeDrive bool) error {
	target := filepath.Join(dir, "dosdevices")
	if err := os.Mkdir(target, 0o755); err != nil {
		if os.IsExist(err) {
			return nil
		}
		return err
	}
	entries, err := os.ReadDir(filepath.Join(template, "dosdevices"))
	if err != nil {
		return err
	}
	for _, e := range entries {
		if e.Name() == "h:" && !homeDrive {
			continue
		}
		if link, err := os.Readlink(filepath.Join(template, "dosdevices", e.Name())); err == nil {
			if err := os.Symlink(link, filepath.Join(target, e.Name())); err != nil {
				return err
			}
		}
	}
	return nil
}

func (p Prefix) change(active, shell, template string, next map[string]*Registry, last, manifest Manifest) error {
	var old Manifest
	update := active == shell
	if active != "" {
		if err := readJSON(p.layer(active, "files.json"), &old); err != nil {
			return err
		}
	}
	var deleted []string
	if !update {
		if err := readJSON(p.layer(shell, "deleted.json"), &deleted); err != nil {
			return err
		}
	}
	var had state
	if err := readJSON(p.in("state.json"), &had); err != nil {
		return err
	}
	if !had.Clean {
		if err := p.clean(active, old); err != nil {
			return err
		}
	}
	files, err := p.plan(active, shell, template, old, last, manifest, deleted, !had.Clean)
	if err != nil {
		return err
	}
	if h, err := p.home(); err != nil {
		return err
	} else if h != nil {
		if err := h.outsideHome(files); err != nil {
			return err
		}
	}
	// The registry: everything new is written beside the old before the plan
	// is, which is what makes the change happen.
	changed := len(files.Steps) > 0 || !update || !had.Clean
	for _, name := range hives {
		current, err := ReadRegistry(filepath.Join(p.Dir, name))
		if err != nil {
			return err
		}
		m := &Merge{Current: current, New: next[name], Same: update, Owned: owner(name)}
		if active == "" {
			m.Old, m.Same = current, false
			m.Current.Head = next[name].Head
		} else if m.Old, err = ReadRegistry(p.layer(active, name)); err != nil {
			return err
		}
		if !update {
			if m.Saved, err = ReadRegistry(p.layer(shell, "saved", name)); err != nil {
				return err
			}
		}
		result, saved := m.Run()
		if err := writeSynced(filepath.Join(p.Dir, name+".win4wine"), result.Bytes()); err != nil {
			return err
		}
		if saved != nil && active != "" {
			if err := os.MkdirAll(p.layer(active, "saved"), 0o755); err != nil {
				return err
			}
			if err := writeSynced(p.layer(active, "saved", name+".win4wine"), saved.Bytes()); err != nil {
				return err
			}
		}
		text := next[name].Bytes()
		had, _ := os.ReadFile(p.layer(shell, name))
		changed = changed || m.repaired || string(had) != string(text)
		if err := os.MkdirAll(p.layer(shell), 0o755); err != nil {
			return err
		}
		if err := writeSynced(p.layer(shell, name+".win4wine"), text); err != nil {
			return err
		}
	}
	if !changed {
		return p.sweep(shell)
	}
	if err := writeJSON(p.layer(shell, "files.json.win4wine"), manifest); err != nil {
		return err
	}
	// With the plan the change has begun, and nothing works before its end.
	if err := p.room(files); err != nil {
		return err
	}
	if err := writeJSON(p.in("plan.json"), files); err != nil {
		return err
	}
	return p.finish()
}

// room says whether the disk has the space for what PLAN copies.
func (p Prefix) room(files *plan) error {
	need := int64(64 << 20) // folders, and what a session writes first
	for _, s := range files.Steps {
		if s.Entry != nil && s.In == "" {
			need += (s.Entry.Size + 4095) &^ 4095
		}
	}
	if free, ok := available(p.Dir); ok && free < need {
		return exit.Fail("The disk has %d MB free, and the %s shell needs %d MB", free>>20, files.To, need>>20)
	}
	return nil
}

// available is the free space of the disk that DIR is on; the test's too.
var available = func(dir string) (int64, bool) {
	var disk syscall.Statfs_t
	err := syscall.Statfs(dir, &disk)
	return int64(disk.Bavail) * int64(disk.Bsize), err == nil // Bsize is 32 bits wide on 386
}

// syncDisk writes what is not on the disk yet: a file that was copied just
// before the power went would be empty, and taken for the user's own.
func syncDisk(dir string) error {
	f, err := os.Open(dir)
	if err != nil {
		return err
	}
	defer f.Close()
	number, ok := map[string]uintptr{"amd64": 306, "arm64": 267, "386": 344}[runtime.GOARCH] // syncfs
	if !ok {
		syscall.Sync()
		return nil
	}
	if _, _, no := syscall.Syscall(number, f.Fd(), 0, 0); no != 0 {
		return no
	}
	return nil
}

// sweep removes the new files of a change that is not needed.
func (p Prefix) sweep(shell string) error {
	for _, name := range hives {
		os.Remove(filepath.Join(p.Dir, name+".win4wine"))
		os.Remove(p.layer(shell, name+".win4wine"))
	}
	return nil
}

// plan is what to do with the files. OLD is the active shell's manifest as it
// was applied, LAST the next shell's, NEXT the same now. With REPAIR also the
// tools (tool) that an earlier version took for changed by the user.
func (p Prefix) plan(active, shell, template string, old, last, next Manifest, deleted []string, repair bool) (*plan, error) {
	result := &plan{To: shell, From: active, Deleted: []string{}, Clean: true}
	gone := map[string]bool{}
	for _, rel := range deleted {
		gone[rel] = true
	}
	keys := map[string]bool{}
	for k := range old {
		keys[k] = true
	}
	for k := range next {
		keys[k] = true
	}
	order := make([]string, 0, len(keys))
	for k := range keys {
		order = append(order, k)
	}
	sort.Strings(order)
	for _, k := range order {
		if k == updateRecord {
			continue // in the manifests of earlier versions; record's now
		}
		o, oOK := old[k]
		n, nOK := next[k]
		if nOK && n.ID == "dir" && n.Mtime != sticky && !(oOK && o.ID == "dir" && o.Attr == n.Attr) {
			// A folder with desktop.ini has its name from there only with them.
			target := find(p.Dir, n.Path)
			if id, err := identify(target); err != nil {
				return nil, err
			} else if attr := n.Attr; id == "dir" && attributes(target) != attr {
				rel, _ := filepath.Rel(p.Dir, target)
				result.Steps = append(result.Steps, step{Path: rel, Attr: &attr})
			}
		}
		if oOK && nOK && o.ID == n.ID && !(repair && active == shell && len(n.ID) == 64) || oOK && !nOK && o.Mtime == sticky {
			continue
		}
		path := n.Path
		if !nOK {
			path = o.Path
		}
		target := find(p.Dir, path)
		rel, _ := filepath.Rel(p.Dir, target)
		c, err := p.current(target, o)
		if err != nil {
			return nil, err
		}
		s := step{Path: rel}
		if active == shell {
			// The template was updated: what the user changed stays.
			if oOK && c != o.ID && !(c != "" && tool(k, target)) || !oOK && c != "" && c != "dir" || nOK && c == n.ID {
				continue
			}
			s.Drop = c != "" && (c != "dir" || n.ID != "dir")
		} else {
			switch {
			case c == "dir" || c == "" && !oOK:
				s.Drop = c == "dir" && n.ID != "dir"
			case c == "":
				if o.ID != "dir" {
					result.Deleted = append(result.Deleted, k)
				}
			case oOK && c == o.ID && strings.HasPrefix(c, "link:"):
				s.Drop = true
			default:
				s.Out = p.stash(active, rel)
				// What is there already is older: an earlier version left it.
				if id, err := identify(s.Out); err != nil {
					return nil, err
				} else if id != "" && id != "dir" {
					if err := os.Remove(s.Out); err != nil {
						return nil, err
					}
				}
			}
		}
		if nOK && !gone[k] {
			e := n
			s.Entry = &e
			s.From = filepath.Join(template, n.source())
			if kept := find(p.stash(shell, ""), rel); active != shell {
				if id, err := p.current(kept, last[k]); err != nil {
					return nil, err
				} else if id == n.ID && id != "dir" || id != "" && id != "dir" && id != last[k].ID && !tool(k, kept) {
					s.In = kept
				} else if id != "" && id != "dir" {
					s.Stale = kept
				}
			}
		}
		if !nOK && active != shell {
			// A file of the user's that gave way to another shell's.
			kept := find(p.stash(shell, ""), rel)
			id, err := identify(kept)
			if err != nil {
				return nil, err
			}
			if id != "" && id != "dir" {
				if id == last[k].ID || tool(k, kept) {
					s.Stale = kept // the shell's, until its template's update
				} else {
					s.In, s.From, s.Entry = kept, kept, &Entry{Path: rel, ID: id}
				}
			}
		}
		if s.Out != "" || s.Drop || s.Entry != nil || s.Stale != "" {
			result.Steps = append(result.Steps, s)
		}
	}
	// What stays aside of the next shell's as it was: both shells have the same
	// file there now, or the update took it out.
	if active != shell {
		used := map[string]bool{}
		for _, s := range result.Steps {
			used[s.In], used[s.Stale] = true, true
		}
		err := p.stashed(shell, func(low, rel, kept string) error {
			was, ok := last[low]
			if !ok || used[kept] {
				return nil
			}
			if id, err := p.current(kept, was); err != nil {
				return err
			} else if id == was.ID || tool(low, kept) {
				result.Steps = append(result.Steps, step{Path: rel, Stale: kept})
			}
			return nil
		})
		if err != nil {
			return nil, err
		}
	}
	// A Linux application's shortcut in a folder that goes: the next session
	// makes it anew where its shell has such things.
	for _, link := range linuxLinks(p.Dir) {
		folder := strings.ToLower(filepath.Dir(link))
		if o, ok := old[folder]; ok && active != shell && o.ID == "dir" && next[folder].ID == "" {
			result.Steps = append(result.Steps, step{Path: link, Drop: true})
		}
	}
	// Folders of the user's that only the shell that made them knows.
	if active != "" && active != shell {
		for _, rel := range own(p.Dir) {
			s := step{Path: rel}
			if id, err := identify(filepath.Join(p.Dir, rel)); err != nil {
				return nil, err
			} else if id == "dir" {
				s.Out = p.stash(active, rel)
			}
			kept := p.stash(shell, rel)
			if id, err := identify(kept); err != nil {
				return nil, err
			} else if id == "dir" {
				s.In, s.From, s.Entry = kept, kept, &Entry{Path: rel, ID: id}
			}
			if s.Out != "" || s.Entry != nil {
				result.Steps = append(result.Steps, s)
			}
		}
	}
	// Visual styles that the user added: another shell would list them as its own.
	if active != "" && active != shell {
		spelled := themes
		if next[themes].ID == "dir" {
			spelled = next[themes].Path // as the shell's own files come, where it is new
		}
		dir, _ := filepath.Rel(p.Dir, find(p.Dir, spelled))
		added := map[string]*step{}
		at := func(name string) *step {
			k := strings.ToLower(name)
			if _, o := old[themes+"/"+k]; o {
				return nil
			} else if _, n := next[themes+"/"+k]; n {
				return nil
			}
			if added[k] == nil {
				added[k] = &step{Path: filepath.Join(dir, name)}
			}
			return added[k]
		}
		entries, _ := os.ReadDir(filepath.Join(p.Dir, dir))
		for _, e := range entries {
			if s := at(e.Name()); s != nil {
				s.Out = p.stash(active, s.Path)
			}
		}
		kept := find(p.stash(shell, ""), themes)
		entries, _ = os.ReadDir(kept)
		for _, e := range entries {
			from := filepath.Join(kept, e.Name())
			id, err := identify(from)
			if err != nil {
				return nil, err
			}
			if s := at(e.Name()); s != nil {
				s.In, s.From, s.Entry = from, from, &Entry{Path: s.Path, ID: id}
			}
		}
		for _, s := range added {
			result.Steps = append(result.Steps, *s)
		}
	}
	sort.SliceStable(result.Steps, func(i, j int) bool {
		return strings.ToLower(result.Steps[i].Path) < strings.ToLower(result.Steps[j].Path)
	})
	return result, nil
}

// clean takes out what earlier versions left when the template of a shell was
// updated while another one was in the prefix: the shell's older files stayed
// in the stash and came back later as if the user had changed them, and its
// new ones stayed in the prefix, where the next shell took them for the
// user's. ACTIVE is the shell in the prefix, whose files are OLD.
func (p Prefix) clean(active string, old Manifest) error {
	layers, err := os.ReadDir(p.in("layers"))
	if err != nil && !os.IsNotExist(err) {
		return err
	}
	manifests := map[string]Manifest{}
	for _, l := range layers {
		var files Manifest
		if err := readJSON(p.layer(l.Name(), "files.json"), &files); err != nil {
			return err
		}
		manifests[l.Name()] = files
	}
	for shell, files := range manifests {
		err := p.stashed(shell, func(low, rel, kept string) error {
			e, own := files[low]
			if !own {
				for _, others := range manifests {
					if o, ok := others[low]; ok && len(o.ID) == 64 {
						if id, err := p.current(kept, o); err != nil {
							return err
						} else if id == o.ID {
							return os.Remove(kept) // another shell's, not the user's
						}
					}
				}
				return nil
			}
			if len(e.ID) != 64 {
				return nil
			}
			if shell == active {
				return os.Remove(kept) // the prefix has it
			}
			if id, err := p.current(kept, e); err != nil || id == e.ID {
				return err
			}
			left := false
			target := find(p.Dir, rel)
			if _, both := old[low]; !both {
				c, err := p.current(target, e)
				if err != nil {
					return err
				}
				left = c == e.ID
			}
			if left {
				if err := os.Remove(target); err != nil {
					return err
				}
			}
			if left || tool(low, kept) {
				return os.Remove(kept)
			}
			return nil
		})
		if err != nil {
			return err
		}
	}
	return nil
}

// stashed calls F with each file that is put aside for SHELL: its name in the
// prefix in lower case and as it is, and where it is.
func (p Prefix) stashed(shell string, f func(low, rel, path string) error) error {
	root := p.stash(shell, "")
	return filepath.WalkDir(root, func(path string, d fs.DirEntry, err error) error {
		if os.IsNotExist(err) && path == root {
			return filepath.SkipDir
		}
		if err != nil || !d.Type().IsRegular() {
			return err
		}
		rel, _ := filepath.Rel(root, path)
		return f(strings.ToLower(rel), rel, path)
	})
}

// tool is whether the file PATH, with the name LOW in the prefix, is a program
// or a table of Wine's or win4wine's own, or a note of w4w's. Only an update changes
// these, never the user: one that is not the template's is an older one.
func tool(low, path string) bool {
	if !strings.Contains(low, "/") {
		return true
	}
	switch strings.Join(strings.SplitN(low, "/", 3)[:2], "/") {
	case "drive_c/xp", "drive_c/w7", "drive_c/win2k", "drive_c/ros", "drive_c/reactos":
		return true
	}
	switch low {
	case "drive_c/windows/syswow64/nusrmgr.cpl", "drive_c/windows/syswow64/systray.exe",
		"drive_c/windows/syswow64/hnetwiz.dll", "drive_c/windows/syswow64/wzcdlg.dll":
		return true
	}
	if strings.HasPrefix(low, "drive_c/windows/") {
		switch filepath.Ext(low) {
		case ".nls", ".winmd":
			return true
		}
	}
	return wineFile(path)
}

// current is what is in the file PATH, without reading it when it is still
// the file WAS.
func (p Prefix) current(path string, was Entry) (string, error) {
	if info, err := os.Lstat(path); err == nil && info.Mode().IsRegular() && was.Mtime != 0 &&
		info.Size() == was.Size && info.ModTime().UnixNano() == was.Mtime {
		return was.ID, nil
	}
	return identify(path)
}

// finish does what plan.json says, if there is one: a change that was
// decided, and maybe begun before the power went.
func (p Prefix) finish() error {
	data, err := os.ReadFile(p.in("plan.json"))
	if os.IsNotExist(err) {
		return nil
	}
	if err != nil {
		return err
	}
	var todo plan
	if err := json.Unmarshal(data, &todo); err != nil {
		return err
	}
	for _, s := range todo.Steps {
		if err := stop(); err != nil {
			return err
		}
		if s.Out != "" {
			if _, err := os.Lstat(s.Out); os.IsNotExist(err) {
				if err := os.MkdirAll(filepath.Dir(s.Out), 0o755); err != nil {
					return err
				}
				if err := os.Rename(filepath.Join(p.Dir, s.Path), s.Out); err != nil && !os.IsNotExist(err) {
					return err
				}
			}
		}
	}
	// Folders after what was in them.
	for i := len(todo.Steps) - 1; i >= 0; i-- {
		s := todo.Steps[i]
		if err := stop(); err != nil {
			return err
		}
		if s.Drop && (s.Entry == nil || s.Entry.ID == "dir" || strings.HasPrefix(s.Entry.ID, "link:")) {
			err := os.Remove(filepath.Join(p.Dir, s.Path))
			if err != nil && !os.IsNotExist(err) && !isErrno(err, syscall.ENOTEMPTY) {
				return err
			}
		}
	}
	for _, s := range todo.Steps {
		if err := stop(); err != nil {
			return err
		}
		target := filepath.Join(p.Dir, s.Path)
		if s.Attr != nil {
			// Only names and icons depend on it.
			if *s.Attr == "" {
				_ = xattr.Remove(target, dosAttributes, false)
			} else {
				_ = xattr.Set(target, dosAttributes, []byte(*s.Attr), false)
			}
		}
		if s.Entry == nil {
			continue
		}
		if s.In != "" {
			if err := os.MkdirAll(filepath.Dir(target), 0o755); err != nil {
				return err
			}
			err := os.Rename(s.In, target)
			if err == nil {
				continue
			}
			if !os.IsNotExist(err) {
				return err
			}
			if _, err := os.Lstat(target); err == nil {
				continue // renamed before
			}
		}
		if info, err := os.Lstat(target); err == nil && info.IsDir() && s.Entry.ID != "dir" {
			continue // a folder with the user's files is in its place
		}
		if err := install(s.From, target, *s.Entry); err != nil {
			return fmt.Errorf("%s: %w", s.Path, err)
		}
	}
	for _, s := range todo.Steps {
		if s.Stale == "" {
			continue
		}
		if err := stop(); err != nil {
			return err
		}
		if err := os.Remove(s.Stale); err != nil && !os.IsNotExist(err) {
			return err
		}
	}
	if err := syncDisk(p.Dir); err != nil {
		return err
	}
	if err := renameNew(p.layer(todo.To, "files.json")); err != nil {
		return err
	}
	for _, name := range hives {
		paths := []string{filepath.Join(p.Dir, name), p.layer(todo.To, name)}
		if todo.From != "" && todo.From != todo.To {
			paths = append(paths, p.layer(todo.From, "saved", name))
		}
		for _, path := range paths {
			if err := stop(); err != nil {
				return err
			}
			if err := renameNew(path); err != nil {
				return err
			}
		}
	}
	if todo.From != "" && todo.From != todo.To {
		if err := writeJSON(p.layer(todo.From, "deleted.json"), todo.Deleted); err != nil {
			return err
		}
		// What session/shell-verbs.c registered can be gone with the shell
		// that is left (XP's template has the same class): the next session
		// registers it again.
		if err := os.Remove(filepath.Join(p.Dir, linuxAppsDir, "shell-verbs.json")); err != nil && !os.IsNotExist(err) && !isNotDir(err) {
			return err
		}
	}
	if err := writeJSON(p.in("state.json"), state{todo.To, todo.Clean}); err != nil {
		return err
	}
	if err := stop(); err != nil {
		return err
	}
	return os.Remove(p.in("plan.json"))
}

func renameNew(path string) error {
	if err := os.Rename(path+".win4wine", path); err != nil && !os.IsNotExist(err) {
		return err
	}
	return nil
}

// interrupt is the test's: it says to stop here, as if the power went.
var interrupt func() bool

func stop() error {
	if interrupt != nil && interrupt() {
		return fmt.Errorf("interrupted")
	}
	return nil
}

func isErrno(err error, want syscall.Errno) bool {
	e, ok := err.(*fs.PathError)
	return ok && e.Err == want
}

// ready is nil for an ERR that leaves SHELL's part whole in the prefix: only an
// update of it did not come, for example because the disk is full.
func (p Prefix) ready(shell string, err error) error {
	if err == nil {
		return nil
	}
	if active, e := p.Active(); e != nil || active != shell || files.IsFile(p.in("plan.json")) {
		return err
	}
	fmt.Fprintf(os.Stderr, "%s stays as it was: %v\n", p.Dir, err)
	return nil
}

const usage = `usage: w4w shared use PREFIX SHELL TEMPLATE       make SHELL the active one
       w4w shared prepare PREFIX SHELL TEMPLATE   the same, after the imports that wait
       w4w shared later PREFIX SHELL TEMPLATE OLD let the next "prepare" import OLD
       w4w shared home PREFIX                     let the next "use" make the Linux home its Windows profile
       w4w shared active PREFIX                   the active shell
       w4w shared personal DEFAULTS CONFIG        the user's session.json with an install for all users`

// Main runs `w4w shared`.
func Main(args []string) int {
	bad := func() { panic(&exit.Error{Code: 2, Msg: usage}) }
	check := func(err error) {
		if err != nil {
			panic(exit.Fail("%v", err))
		}
	}
	if len(args) < 2 {
		bad()
	}
	absolute := func(path string) string {
		path, err := filepath.Abs(path)
		check(err)
		return path
	}
	if args[0] == "personal" && len(args) == 3 {
		check(Personal(absolute(args[1]), absolute(args[2])))
		return 0
	}
	p := Prefix{absolute(args[1])}
	if args[0] == "active" && len(args) == 2 {
		active, err := p.Active()
		check(err)
		fmt.Println(active)
		return 0
	}
	if args[0] == "home" && len(args) == 2 {
		check(p.WantHome())
		return 0
	}
	if len(args) < 4 {
		bad()
	}
	shell, template := args[2], absolute(args[3])
	if !files.IsFile(filepath.Join(template, "system.reg")) {
		panic(exit.Fail("%s is not a prefix", template))
	}
	forgetAssociations(dataHome(), filepath.Dir(p.Dir))
	switch {
	case args[0] == "use" && len(args) == 4:
		check(p.fresh()) // the first login of an install for all users starts with this
		check(p.ready(shell, p.Use(shell, template)))
	case args[0] == "prepare" && len(args) == 4:
		check(p.ready(shell, p.Prepare(shell, template)))
	case args[0] == "later" && len(args) == 5:
		check(p.Later(shell, template, absolute(args[4])))
	default:
		bad()
	}
	return 0
}
