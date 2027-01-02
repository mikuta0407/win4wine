package shared

import (
	"encoding/binary"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
)

// menus are the folders of shortcuts that all shells show, below a profile.
var menus = []string{"AppData/Roaming/Microsoft/Windows/Start Menu",
	"AppData/Roaming/Microsoft/Internet Explorer/Quick Launch"}

// shortcuts makes the shortcuts of programs readable to every shell (common):
// a shell writes a shortcut anew when it follows it, in its own way. Those in
// MANIFEST are a shell's own, which no other shell sees. One that cannot be
// read or written stays as it is: it must not keep the session from starting.
func (p Prefix) shortcuts(manifest Manifest) {
	folders := []string{find(p.Dir, "drive_c/ProgramData/Microsoft/Windows/Start Menu")}
	profiles, _ := os.ReadDir(filepath.Join(p.Dir, "drive_c/users"))
	for _, e := range profiles {
		if !e.IsDir() {
			continue // a link: to another profile or the Linux home folder
		}
		for _, menu := range menus {
			folders = append(folders, find(p.Dir, "drive_c/users/"+e.Name()+"/"+menu))
		}
		// The desktop can be a link to the Linux one. Only what is right on it.
		desktop := find(p.Dir, "drive_c/users/"+e.Name()+"/Desktop")
		items, _ := os.ReadDir(desktop)
		for _, item := range items {
			p.shortcut(filepath.Join(desktop, item.Name()), item, manifest)
		}
	}
	for _, folder := range folders {
		_ = filepath.WalkDir(folder, func(path string, e fs.DirEntry, err error) error {
			if err == nil {
				p.shortcut(path, e, manifest)
			}
			return nil
		})
	}
}

func (p Prefix) shortcut(path string, e fs.DirEntry, manifest Manifest) {
	if !e.Type().IsRegular() || !strings.EqualFold(filepath.Ext(path), ".lnk") {
		return
	}
	if rel, err := filepath.Rel(p.Dir, path); err != nil {
		return
	} else if _, own := manifest[strings.ToLower(rel)]; own {
		return
	}
	info, err := e.Info()
	if err != nil || info.Size() > 1<<20 {
		return
	}
	had, err := os.ReadFile(path)
	if err != nil {
		return
	}
	link := common(had)
	if link == nil {
		return
	}
	temporary := path + ".win4wine"
	if os.WriteFile(temporary, link, info.Mode().Perm()) == nil {
		_ = os.Chmod(temporary, info.Mode().Perm()) // whatever the umask is
		copyAttributes(path, temporary)
		_ = os.Chtimes(temporary, info.ModTime(), info.ModTime())
		if os.Rename(temporary, path) == nil {
			return
		}
	}
	os.Remove(temporary)
}

// The parts of a shortcut's file ([MS-SHLLINK]).
const (
	linkHeader   = 0x4c
	hasIDList    = 0x01
	hasLinkInfo  = 0x02
	hasRelative  = 0x08
	isUnicode    = 0x80
	lastString   = 0x40
	folderBlock  = 0xa0000005 // a CSIDL, and where the item list goes on below it
	knownBlock   = 0xa000000b // the same with a KNOWNFOLDERID
	longName     = 0xbeef0004 // the part of an item with its long name
	longNameSize = 20         // before the name, in XP's version of it
)

// common is the shortcut LINK in the form that every shell reads, nil when it
// has that already or is not understood:
//
//   - without the folder that its target is in. "Program Files" is another
//     folder to a 32-bit shell (XP) than to a 64-bit one (Windows 7), which then
//     looks for a 32-bit program in C:\Program Files. In the shared prefix a
//     program is at the same path for all shells, and the shortcut has that too.
//     The relative path goes with it, as the shell may have made it from that;
//   - with the long names of its items where XP has them. Windows 7 writes a
//     longer form with the name further back, and ReactOS reads that wrongly.
func common(link []byte) []byte {
	le := binary.LittleEndian
	if len(link) < linkHeader || le.Uint32(link) != linkHeader {
		return nil
	}
	flags := le.Uint32(link[20:])
	out := append([]byte(nil), link[:linkHeader]...)
	rest := link[linkHeader:]
	changed := false
	// take is the next part of the file, of N bytes.
	take := func(n int) []byte {
		if n < 0 || n > len(rest) {
			return nil
		}
		part := rest[:n]
		rest = rest[n:]
		return part
	}
	if flags&hasIDList != 0 {
		if len(rest) < 2 {
			return nil
		}
		list := take(2 + int(le.Uint16(rest)))
		if list == nil {
			return nil
		}
		var items []byte
		for at := list[2:]; ; {
			if len(at) < 2 {
				return nil
			}
			n := int(le.Uint16(at))
			if n == 0 {
				break
			}
			if n < 2 || n > len(at) {
				return nil
			}
			item, other := commonItem(at[:n])
			changed = changed || other
			items = append(items, item...)
			at = at[n:]
		}
		items = append(items, 0, 0)
		out = le.AppendUint16(out, uint16(len(items)))
		out = append(out, items...)
	}
	if flags&hasLinkInfo != 0 {
		if len(rest) < 4 {
			return nil
		}
		info := take(int(le.Uint32(rest)))
		if len(info) < 4 {
			return nil
		}
		out = append(out, info...)
	}
	var texts [][]byte
	relative := -1
	for bit := uint32(4); bit <= lastString; bit <<= 1 {
		if flags&bit == 0 {
			continue
		}
		if len(rest) < 2 {
			return nil
		}
		n := int(le.Uint16(rest))
		if flags&isUnicode != 0 {
			n *= 2
		}
		text := take(2 + n)
		if text == nil {
			return nil
		}
		if bit == hasRelative {
			relative = len(texts)
		}
		texts = append(texts, text)
	}
	var blocks []byte
	folder := false
	for len(rest) >= 8 && le.Uint32(rest) >= 8 {
		signature := le.Uint32(rest[4:])
		block := take(int(le.Uint32(rest)))
		if block == nil {
			return nil
		}
		// Without these the target is only in the two parts above.
		if (signature == folderBlock || signature == knownBlock) && flags&(hasIDList|hasLinkInfo) != 0 {
			folder = true
			continue
		}
		blocks = append(blocks, block...)
	}
	if !folder && !changed {
		return nil
	}
	for i, text := range texts {
		if folder && i == relative {
			le.PutUint32(out[20:], flags&^hasRelative)
			continue
		}
		out = append(out, text...)
	}
	return append(append(out, blocks...), 0, 0, 0, 0)
}

// commonItem is ITEM of an item list with XP's form of the long name, and
// whether it had another.
func commonItem(item []byte) ([]byte, bool) {
	le := binary.LittleEndian
	if len(item) < 4 {
		return item, false
	}
	// The last word is where the part begins.
	at := int(le.Uint16(item[len(item)-2:]))
	if at < 14 || at+longNameSize+2 > len(item) {
		return item, false
	}
	part := item[at:]
	if le.Uint32(part[4:]) != longName || le.Uint16(part[2:]) <= 3 {
		return item, false
	}
	start := int(le.Uint16(part[16:])) // of the name
	end := start
	for ; end+2 <= len(part) && le.Uint16(part[end:]) != 0; end += 2 {
	}
	if start < longNameSize || end == start || end+2 > len(part) {
		return item, false
	}
	size := longNameSize + end - start + 2 + 2
	out := append([]byte(nil), item[:at]...)
	out = le.AppendUint16(out, uint16(size))
	out = le.AppendUint16(out, 3)
	out = append(out, part[4:16]...) // the signature, and the times
	out = append(out, longNameSize, 0, 0, 0)
	out = append(out, part[start:end+2]...)
	out = le.AppendUint16(out, uint16(at))
	le.PutUint16(out, uint16(len(out)))
	return out, true
}
