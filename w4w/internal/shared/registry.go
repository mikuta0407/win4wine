package shared

import (
	"bytes"
	"os"
	"sort"
	"strings"
	"syscall"
)

// Value is a registry value as Wine writes it: NAME with its quotes (or @),
// DATA everything after the =, with the line breaks of long values.
type Value struct{ Name, Data string }

// Key is a key of a Wine registry file. Meta are its #class and #link lines,
// Stamp the time after the path and the #time line.
type Key struct {
	Path, Stamp string
	Meta        string
	Values      map[string]Value // by the name in lower case
}

// Registry is a Wine registry file (system.reg, user.reg, userdef.reg).
type Registry struct {
	Head string
	Keys map[string]*Key // by the path in lower case
}

// NewRegistry is an empty registry with a prefix's header.
func NewRegistry() *Registry {
	return &Registry{Head: "WINE REGISTRY Version 2\n\n#arch=win64\n", Keys: map[string]*Key{}}
}

// ParseRegistry reads a Wine registry file.
func ParseRegistry(data []byte) *Registry {
	r := NewRegistry()
	var head strings.Builder
	var key *Key
	for len(data) > 0 {
		var line []byte
		line, data = cutLine(data)
		switch {
		case len(line) == 0:
			if key == nil {
				head.WriteByte('\n')
			}
		case line[0] == '[':
			end := bytes.LastIndex(line, []byte("] "))
			if end < 0 {
				end = bytes.LastIndexByte(line, ']')
			}
			if end < 0 {
				continue
			}
			key = &Key{Path: string(line[1:end]), Stamp: strings.TrimPrefix(string(line[end+1:]), " "), Values: map[string]Value{}}
			r.Keys[strings.ToLower(key.Path)] = key
		case key == nil:
			head.Write(line)
			head.WriteByte('\n')
		case line[0] == '#':
			if bytes.HasPrefix(line, []byte("#time=")) {
				key.Stamp += "\n" + string(line)
			} else {
				key.Meta += string(line) + "\n"
			}
		case line[0] == '"' || line[0] == '@':
			at := nameEnd(line)
			if at < 0 {
				continue
			}
			name, value := string(line[:at]), string(line[at+1:])
			// Only the bytes of hex: values are broken over lines.
			for strings.HasPrefix(value, "hex") && strings.HasSuffix(value, "\\") && len(data) > 0 {
				line, data = cutLine(data)
				value += "\n" + string(line)
			}
			key.Values[strings.ToLower(name)] = Value{name, value}
		}
	}
	if head.Len() > 0 {
		r.Head = strings.TrimRight(head.String(), "\n") + "\n"
	}
	return r
}

func cutLine(data []byte) (line, rest []byte) {
	line, rest, _ = bytes.Cut(data, []byte("\n"))
	return bytes.TrimSuffix(line, []byte("\r")), rest
}

// nameEnd is the place of the = after a value's name.
func nameEnd(line []byte) int {
	at := 1
	if line[0] == '"' {
		for at < len(line) && line[at] != '"' {
			if line[at] == '\\' {
				at++
			}
			at++
		}
		at++
	}
	if at >= len(line) || line[at] != '=' {
		return -1
	}
	return at
}

// ReadRegistry reads the file PATH; a missing one is empty.
func ReadRegistry(path string) (*Registry, error) {
	data, err := os.ReadFile(path)
	if os.IsNotExist(err) {
		return NewRegistry(), nil
	}
	if err != nil {
		return nil, err
	}
	return ParseRegistry(data), nil
}

// Bytes is the file's text.
func (r *Registry) Bytes() []byte {
	var out bytes.Buffer
	out.WriteString(r.Head)
	paths := make([]string, 0, len(r.Keys))
	for path := range r.Keys {
		paths = append(paths, path)
	}
	sort.Strings(paths)
	for _, path := range paths {
		key := r.Keys[path]
		out.WriteString("\n[" + key.Path + "]")
		if key.Stamp != "" {
			out.WriteString(" " + key.Stamp)
		}
		out.WriteString("\n" + key.Meta)
		names := make([]string, 0, len(key.Values))
		for name := range key.Values {
			names = append(names, name)
		}
		sort.Strings(names)
		for _, name := range names {
			v := key.Values[name]
			out.WriteString(v.Name + "=" + v.Data + "\n")
		}
	}
	return out.Bytes()
}

// writeSynced writes DATA to PATH and to the disk.
func writeSynced(path string, data []byte) error {
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o644)
	if err != nil {
		return err
	}
	_, err = f.Write(data)
	if err == nil {
		err = syscall.Fdatasync(int(f.Fd()))
	}
	if e := f.Close(); err == nil {
		err = e
	}
	return err
}

// exists is the name under which a key's own existence is merged, as if it
// were a value whose data are the key's #class and #link lines.
const exists = "\x00"

// gone is the data of a saved value that the user or a program deleted.
const gone = "-"

// goneKey is the same for a key.
const goneKey = "#gone\n"

func (r *Registry) get(path, name string) (Value, bool) {
	key := r.Keys[path]
	if key == nil {
		return Value{}, false
	}
	if name == exists {
		return Value{exists, key.Meta}, true
	}
	v, ok := key.Values[name]
	return v, ok
}

func (r *Registry) set(path, name string, v Value, like *Key) {
	key := r.Keys[path]
	if key == nil {
		key = &Key{Path: like.Path, Stamp: like.Stamp, Meta: like.Meta, Values: map[string]Value{}}
		r.Keys[path] = key
	}
	if name == exists {
		key.Meta = v.Data
	} else {
		key.Values[name] = v
	}
}

func same(a Value, aOK bool, b Value, bOK bool) bool {
	return aOK == bOK && (!aOK || a.Data == b.Data)
}

// Merge is one registry file of a switch.
type Merge struct {
	Current  *Registry // the shared prefix's
	Old, New *Registry // the templates': the active shell's as it was applied, the next shell's
	Saved    *Registry // what differed from New when the next shell was last active
	Same     bool      // Old and New are the same shell's: an update of its template
	Owned    func(path string) bool

	repaired bool     // a value of Wine's gave way to the shell's
	carried  []string // the extensions whose program the user or an installer chose
}

// Run gives the prefix's new registry and what to save for the shell that is
// left (nil in an update).
//
// A value that both templates have alike belongs to everybody: the prefix's
// stays, whatever a program made of it, and so does a value that no template
// has. One that the templates have differently, and all below an Owned key,
// belongs to the shell: the next one's comes in, and what was changed in the
// shell that is left is saved for its return. The class of a file name
// extension that an installed program took over goes to every shell, for as
// long as the class is there.
func (m *Merge) Run() (result, saved *Registry) {
	result = &Registry{Head: m.Current.Head, Keys: map[string]*Key{}}
	if !m.Same {
		saved = NewRegistry()
	}
	paths := map[string]bool{}
	for _, r := range []*Registry{m.Current, m.Old, m.New, m.Saved} {
		if r != nil {
			for path := range r.Keys {
				paths[path] = true
			}
		}
	}
	for path := range paths {
		m.key(path, result, saved)
	}
	var classes map[string]bool
	if len(m.carried) > 0 {
		classes = map[string]bool{}
		for path := range result.Keys { // a key without values is there only by those below it
			if rest, ok := strings.CutPrefix(path, `software\\classes\\`); ok {
				class, _, _ := strings.Cut(rest, `\\`)
				classes[class] = true
			}
		}
	}
	for _, path := range m.carried {
		if classes[strings.ToLower(text(result.Keys[path].Values["@"].Data))] {
			continue
		}
		if n, ok := m.New.get(path, "@"); ok {
			result.Keys[path].Values["@"] = n
		} else {
			delete(result.Keys[path].Values, "@")
		}
	}
	return result, saved
}

func (m *Merge) key(path string, result, saved *Registry) {
	var like *Key
	names := map[string]bool{exists: true}
	for _, r := range []*Registry{m.Current, m.New, m.Old, m.Saved} {
		if r == nil {
			continue
		}
		if key := r.Keys[path]; key != nil {
			if like == nil {
				like = key
			}
			for name := range key.Values {
				names[name] = true
			}
		}
	}
	owned := m.Owned != nil && m.Owned(path)
	found := false
	var keyValue Value
	for name := range names {
		c, cOK := m.Current.get(path, name)
		o, oOK := m.Old.get(path, name)
		n, nOK := m.New.get(path, name)
		if nOK && m.wines(m.Current, path, name) {
			c, cOK = o, oOK
			m.repaired = true
		}
		var v Value
		var ok bool
		switch {
		case m.Same:
			if v, ok = c, cOK; same(c, cOK, o, oOK) {
				v, ok = n, nOK
			} else if cOK && name == "@" && extension(path) {
				m.carried = append(m.carried, path)
			}
		case !owned && same(o, oOK, n, nOK):
			v, ok = c, cOK
		case name == "@" && extension(path):
			if v, ok = n, nOK; cOK && !same(c, cOK, o, oOK) {
				v, ok = c, true
				m.carried = append(m.carried, path)
			}
		default:
			if !same(c, cOK, o, oOK) {
				if !cOK {
					c = Value{o.Name, gone}
					if name == exists {
						c.Data = goneKey
					}
				}
				saved.set(path, name, c, like)
			}
			v, ok = n, nOK
			if m.Saved != nil {
				if s, sOK := m.Saved.get(path, name); sOK && (name != exists || !nOK || s.Data == goneKey) && !(nOK && m.wines(m.Saved, path, name)) {
					v, ok = s, s.Data != gone && s.Data != goneKey
				}
			}
		}
		if !ok {
			continue
		}
		if name == exists {
			found, keyValue = true, v
		} else {
			result.set(path, name, v, like)
		}
	}
	if n := len(m.carried); !found && n > 0 && m.carried[n-1] == path {
		found, keyValue = true, Value{exists, like.Meta}
	}
	if found {
		result.set(path, exists, keyValue, like)
	}
}

// wines tells whether R's value NAME is Wine's where the next shell has its own
// (see wineClass); a class's threading model goes with its file.
func (m *Merge) wines(r *Registry, path, name string) bool {
	if name == `"threadingmodel"` {
		name = "@"
	}
	v, _ := r.get(path, name)
	n, _ := m.New.get(path, name)
	return v.Data != n.Data && wineClass(path, v.Data)
}

// wineClass tells whether DATA, a value of the class or interface at PATH, is
// what Wine registers for its own shell DLLs: their full path, a text in them,
// or the proxy of its actxprxy.dll. Where a template has another value, that is
// the shell's, which its stage puts over Wine's after each update; Wine's is in
// the prefix when Wine updated that by itself, and is nobody's choice.
func wineClass(path, data string) bool {
	path, ok := strings.CutPrefix(path, `software\\classes\\`)
	if !ok {
		return false
	}
	path = strings.TrimPrefix(path, `wow6432node\\`)
	if strings.HasPrefix(path, `interface\\`) {
		return strings.EqualFold(text(data), "{B8DA6310-E19B-11D0-933C-00A0C90DCAA9}")
	}
	file, ok := strings.CutPrefix(strings.TrimPrefix(strings.ToLower(text(data)), "@"), `c:\windows\`)
	if !ok || !strings.HasPrefix(path, `clsid\\`) {
		return false
	}
	dir, name, _ := strings.Cut(file, `\`)
	name, _, _ = strings.Cut(name, ",")
	return (dir == "system32" || dir == "syswow64") && (name == "shell32.dll" || name == "browseui.dll" || name == "shdocvw.dll")
}

// extension tells whether PATH is the key of a file name extension's class.
func extension(path string) bool {
	rest, ok := strings.CutPrefix(path, `software\\classes\\.`)
	return ok && !strings.Contains(rest, `\\`)
}
