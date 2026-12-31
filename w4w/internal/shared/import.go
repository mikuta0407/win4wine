package shared

import (
	"bytes"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strings"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/wineinstall"
)

// Imported is what Import took over.
type Imported struct {
	Files    int
	Bytes    int64
	Values   int
	Programs []string // the names that the programs' uninstall entries give
}

// Import takes the programs, files and settings of the user from OLD, the
// prefix that sessions of SHELL ran in before all shells shared one, into
// the shared prefix. OLD is only read. What is there already (from another
// shell's old prefix) stays. SHELL is the active shell afterwards.
func (p Prefix) Import(shell, template, old string) (*Imported, error) {
	return p.take(shell, template, old, []string{"drive_c"})
}

// looks are the folders of visual styles and wallpapers, which the first
// version of Import left out.
var looks = []string{"drive_c/windows/resources", "drive_c/windows/web"}

// importLooks takes the user's visual styles and wallpapers from OLD, a prefix
// that was imported without them. Nothing changes when OLD has none.
func (p Prefix) importLooks(shell, template, old string) (*Imported, error) {
	var manifest Manifest
	if err := readJSON(p.layer(shell, "files.json"), &manifest); err != nil {
		return nil, err
	}
	if !added(old, manifest) {
		return &Imported{}, nil
	}
	return p.take(shell, template, old, looks)
}

// added tells whether OLD has a file in looks that MANIFEST, its shell's, has
// not.
func added(old string, manifest Manifest) (yes bool) {
	for _, root := range looks {
		for _, dir := range spellings(old, root) {
			_ = filepath.WalkDir(dir, func(path string, d fs.DirEntry, err error) error {
				if err != nil || yes {
					return filepath.SkipAll
				}
				rel, _ := filepath.Rel(dir, path)
				if _, had := manifest[strings.ToLower(filepath.Join(root, rel))]; !had && !d.IsDir() {
					yes = true
				}
				return nil
			})
		}
	}
	return yes
}

// spellings are all folders that REL can mean below DIR, in upper and lower
// case: prefixes of earlier versions have both Wine's windows/resources and
// XP's windows/Resources. The one that Wine uses comes last, and so wins.
func spellings(dir, rel string) []string {
	paths := []string{dir}
	for _, part := range strings.Split(rel, "/") {
		var next []string
		for _, path := range paths {
			entries, _ := os.ReadDir(path)
			for _, e := range entries {
				if e.IsDir() && strings.EqualFold(e.Name(), part) {
					next = append(next, filepath.Join(path, e.Name()))
				}
			}
		}
		paths = next
	}
	if used := find(dir, rel); len(paths) > 1 {
		sort.SliceStable(paths, func(i, j int) bool { return paths[i] != used && paths[j] == used })
	}
	return paths
}

// take imports what is below ROOTS of OLD, with the settings when that is all
// of drive C.
func (p Prefix) take(shell, template, old string, roots []string) (*Imported, error) {
	if wineinstall.PrefixInUse(old) {
		return nil, exit.Fail("%s is in use", old)
	}
	if h, err := p.home(); err != nil {
		return nil, err
	} else if h != nil {
		return nil, exit.Fail("%s has the Linux home as its profile: importing into it is not done yet", p.Dir)
	}
	if err := p.Use(shell, template); err != nil {
		return nil, err
	}
	var manifest Manifest
	if err := readJSON(p.layer(shell, "files.json"), &manifest); err != nil {
		return nil, err
	}
	system, err := ReadRegistry(filepath.Join(old, "system.reg"))
	if err != nil {
		return nil, err
	}
	user, err := ReadRegistry(filepath.Join(old, "user.reg"))
	if err != nil {
		return nil, err
	}
	result := &Imported{Programs: programs(system, user)}
	if err := p.importFiles(old, roots, manifest, system, user, result); err != nil {
		return nil, err
	}
	if roots[0] != "drive_c" {
		return result, nil
	}
	for name, from := range map[string]*Registry{"system.reg": system, "user.reg": user} {
		current, err := ReadRegistry(filepath.Join(p.Dir, name))
		if err != nil {
			return nil, err
		}
		base, err := ReadRegistry(p.layer(shell, name))
		if err != nil {
			return nil, err
		}
		result.Values += importValues(name, from, base, current)
		path := filepath.Join(p.Dir, name)
		if err := writeSynced(path+".import", current.Bytes()); err != nil {
			return nil, err
		}
		if err := os.Rename(path+".import", path); err != nil {
			return nil, err
		}
	}
	return result, nil
}

// importValues puts the values of OLD that are the user's or a program's into
// CURRENT. BASE is the shell's template: OLD may be from an earlier version of
// it, so a value of the system that both have is taken from the template.
func importValues(hive string, old, base, current *Registry) (count int) {
	for path, key := range old.Keys {
		if !wanted(hive, path) {
			continue
		}
		for name, v := range key.Values {
			b, bOK := base.get(path, name)
			if bOK && (b.Data == v.Data || hive == "system.reg" && !association(path)) {
				continue
			}
			if c, cOK := current.get(path, name); !same(c, cOK, b, bOK) {
				continue // from a prefix that was imported before
			}
			current.set(path, name, v, key)
			count++
		}
		if len(key.Values) == 0 && current.Keys[path] == nil {
			current.set(path, exists, Value{exists, key.Meta}, key)
		}
	}
	return count
}

// association tells whether the key is a file name extension's, where a
// program's installer writes over the shell's value.
func association(path string) bool {
	rest, ok := strings.CutPrefix(path, `software\\classes\\`)
	return ok && strings.HasPrefix(rest, ".")
}

// wanted leaves out what Wine, the shells and the machine's devices keep.
func wanted(hive, path string) bool {
	if hive == "user.reg" {
		return !below(path, []string{
			`volatile environment`, `environment`, `software\\wine\\fonts`, `software\\wine\\drivers`,
			`software\\wine\\temporary system parameters`,
			`software\\microsoft\\windows\\currentversion\\explorer\\shell folders`,
			`software\\microsoft\\windows\\currentversion\\explorer\\user shell folders`,
			`software\\microsoft\\windows\\currentversion\\explorer\\mountpoints2`,
			`software\\microsoft\\windows nt\\currentversion\\devices`,
			`software\\microsoft\\windows nt\\currentversion\\printerports`,
		})
	}
	if below(path, []string{`system`}) {
		return below(path, []string{`system\\controlset001\\services`, `system\\currentcontrolset\\services`})
	}
	return !below(path, []string{
		`hardware`, `software\\wine`, `software\\microsoft\\windows\\currentversion\\explorer\\shell folders`,
		`software\\microsoft\\windows\\currentversion\\explorer\\user shell folders`,
		`software\\wow6432node\\microsoft\\windows\\currentversion\\explorer\\shell folders`,
		`software\\wow6432node\\microsoft\\windows\\currentversion\\explorer\\user shell folders`,
		`software\\microsoft\\windows nt\\currentversion\\profilelist`,
		`software\\wow6432node\\microsoft\\windows nt\\currentversion\\profilelist`,
		`software\\microsoft\\windows nt\\currentversion\\perflib`,
	})
}

func programs(registries ...*Registry) (names []string) {
	seen := map[string]bool{}
	for _, r := range registries {
		for path, key := range r.Keys {
			if !strings.Contains(path, `\\currentversion\\uninstall\\`) {
				continue
			}
			if _, hidden := key.Values[`"systemcomponent"`]; hidden {
				continue
			}
			if name := text(key.Values[`"displayname"`].Data); name != "" && !seen[name] {
				seen[name] = true
				names = append(names, name)
			}
		}
	}
	sort.Strings(names)
	return names
}

type found struct {
	from, to string
	info     fs.FileInfo
}

func (p Prefix) importFiles(old string, roots []string, manifest Manifest, system, user *Registry, result *Imported) error {
	moves, _ := layout(system, user)
	skip := linuxApps(old, system)
	const installer = "drive_c/windows/installer/"
	var packages map[int64][]string
	var list []found
	walk := func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, _ := filepath.Rel(old, path)
		low := strings.ToLower(rel)
		if skipped(low) || skip[low] || private(low) {
			if d.IsDir() {
				return filepath.SkipDir
			}
			return nil
		}
		to := rename(rel, moves)
		info, err := d.Info()
		if err != nil {
			return err
		}
		if d.IsDir() {
			return nil
		}
		target := find(p.Dir, to)
		e, had := manifest[strings.ToLower(to)]
		if had && (!personal(strings.ToLower(to)) || !info.Mode().IsRegular() || info.Size() == e.Size && sameFile(path, e.ID)) {
			return nil
		}
		if _, err := os.Lstat(target); err == nil {
			// The shell's own file gives way to the user's, nothing else.
			if c, err := p.current(target, e); err != nil || !had || c != e.ID {
				return err
			}
		}
		if strings.HasPrefix(low, "drive_c/windows/") && wineFile(path) {
			return nil
		}
		// Windows Installer keeps each package under a random name: one that an
		// earlier import brought is not needed twice.
		if strings.HasPrefix(low, installer) && info.Mode().IsRegular() && info.Size() > 0 {
			if packages == nil {
				packages = sizes(find(p.Dir, installer))
			}
			for _, known := range packages[info.Size()] {
				if id, err := identify(known); err == nil && sameFile(path, id) {
					return nil
				}
			}
		}
		list = append(list, found{path, target, info})
		result.Bytes += info.Size()
		return nil
	}
	for _, root := range roots {
		for _, dir := range spellings(old, root) {
			if err := filepath.WalkDir(dir, walk); err != nil {
				return err
			}
		}
	}
	// Large files are shared with OLD, which can so be larger than what is free.
	var need int64
	var asked, shared bool
	for _, f := range list {
		if size := f.info.Size(); size >= large && f.info.Mode().IsRegular() {
			if !asked {
				asked, shared = true, shares(f.from, p.Dir)
			}
			if shared {
				continue
			}
		}
		need += (f.info.Size() + 4095) &^ 4095
	}
	if free, ok := available(p.Dir); ok && free < need+256<<20 {
		return exit.Fail("The programs and files in %s need %d MB, and %d MB are free", old, need>>20, free>>20)
	}
	for _, f := range list {
		e := Entry{Size: f.info.Size(), Mtime: f.info.ModTime().UnixNano(), Mode: uint32(f.info.Mode().Perm())}
		switch {
		case f.info.Mode()&fs.ModeSymlink != 0:
			link, err := os.Readlink(f.from)
			if err != nil {
				return err
			}
			e.ID = "link:" + link
		case !f.info.Mode().IsRegular():
			continue
		}
		if err := place(f.from, f.to, e, true); err != nil {
			return fmt.Errorf("%s: %w", f.from, err)
		}
		copyAttributes(filepath.Dir(f.from), filepath.Dir(f.to))
		result.Files++
	}
	return nil
}

// sizes are the files in DIR by their size.
func sizes(dir string) map[int64][]string {
	files := map[int64][]string{}
	entries, _ := os.ReadDir(dir)
	for _, e := range entries {
		if info, err := e.Info(); err == nil && info.Mode().IsRegular() {
			files[info.Size()] = append(files[info.Size()], filepath.Join(dir, e.Name()))
		}
	}
	return files
}

func sameFile(path, id string) bool {
	got, err := identify(path)
	return err == nil && got == id
}

// private are the folders of the shells themselves and of the recycle bin.
func private(low string) bool {
	switch low {
	case "drive_c/xp", "drive_c/w7", "drive_c/win2k", "drive_c/ros", "drive_c/reactos",
		"drive_c/$recycle.bin", "drive_c/recycler", "drive_c/recycled",
		"drive_c/windows/inf", "drive_c/windows/prefetch", "drive_c/windows/cursors", "drive_c/windows/media",
		"drive_c/windows/help":
		return true
	}
	return false
}

// personal tells whether a file that the template has too can be the user's.
func personal(low string) bool {
	return strings.HasPrefix(low, "drive_c/users/") && !strings.Contains(low, "/start menu/") &&
		filepath.Base(low) != "desktop.ini"
}

// wineFile tells whether PATH is one of Wine's own modules, which come with
// the template.
func wineFile(path string) bool {
	f, err := os.Open(path)
	if err != nil {
		return false
	}
	defer f.Close()
	head := make([]byte, 0x60)
	if _, err := io.ReadFull(f, head); err != nil {
		return false
	}
	return bytes.Contains(head[0x40:], []byte("Wine builtin DLL")) || bytes.Contains(head[0x40:], []byte("Wine placeholder DLL"))
}
