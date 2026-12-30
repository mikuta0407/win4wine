package media

import (
	"encoding/binary"
	"fmt"
	"os"
	"sort"
	"strings"
)

// NEResource is one resource of a 16-bit module. Type and ID are numbers, or
// 0 with a name.
type NEResource struct {
	Type, ID         uint16
	TypeName, IDName string
	Data             []byte
}

// NEResources reads the resource table of a 16-bit Windows module.
func NEResources(path string) (list []NEResource, err error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	defer func() {
		if recover() != nil {
			list, err = nil, fmt.Errorf("damaged resource table: %s", path)
		}
	}()
	u16 := func(at int) int { return int(binary.LittleEndian.Uint16(data[at:])) }
	ne := int(binary.LittleEndian.Uint32(data[60:]))
	if string(data[ne:ne+2]) != "NE" {
		return nil, fmt.Errorf("not a 16-bit module: %s", path)
	}
	table := ne + u16(ne+0x24)
	name := func(id int) (uint16, string) {
		if id&0x8000 != 0 {
			return uint16(id & 0x7fff), ""
		}
		at := table + id
		return 0, string(data[at+1 : at+1+int(data[at])])
	}
	shift := u16(table)
	for at := table + 2; u16(at) != 0; {
		rtype, typeName := name(u16(at))
		count := u16(at + 2)
		for at += 8; count > 0; count, at = count-1, at+12 {
			r := NEResource{Type: rtype, TypeName: typeName}
			r.ID, r.IDName = name(u16(at + 6))
			start := u16(at) << shift
			end := min(start+u16(at+2)<<shift, len(data))
			r.Data = data[start:end]
			list = append(list, r)
		}
	}
	return list, nil
}

// ResourceDLL is a 32-bit DLL with nothing but these resources (language
// neutral): the form in which Wine can load a 16-bit module's icons, cursors
// and bitmaps, whose own formats are the same in both.
func ResourceDLL(list []NEResource) []byte {
	type entry struct {
		id   uint16
		name string
		data []byte
		sub  []*entry
	}
	root := &entry{}
	child := func(parent *entry, id uint16, name string) *entry {
		name = strings.ToUpper(name)
		for _, e := range parent.sub {
			if e.id == id && e.name == name {
				return e
			}
		}
		e := &entry{id: id, name: name}
		parent.sub = append(parent.sub, e)
		return e
	}
	for _, r := range list {
		child(child(child(root, r.Type, r.TypeName), r.ID, r.IDName), 0, "").data = r.Data
	}
	const base = 0x1000 // the section's address

	// Directories, breadth first; then the names, the data entries, the data.
	dirs, leaves := []*entry{root}, []*entry{}
	size, place := 0, map[*entry]int{}
	for i := 0; i < len(dirs); i++ {
		d := dirs[i]
		sort.SliceStable(d.sub, func(a, b int) bool { // names first, both in order
			x, y := d.sub[a], d.sub[b]
			if (x.name != "") != (y.name != "") {
				return x.name != ""
			}
			return x.name < y.name || x.name == y.name && x.id < y.id
		})
		place[d] = size
		size += 16 + 8*len(d.sub)
		for _, e := range d.sub {
			if e.data != nil {
				leaves = append(leaves, e)
			} else {
				dirs = append(dirs, e)
			}
		}
	}
	names := map[*entry]int{}
	for _, d := range dirs {
		if d.name != "" {
			names[d] = size
			size += 2 + 2*len(d.name)
		}
	}
	size = (size + 3) &^ 3
	for _, e := range leaves {
		place[e] = size
		size += 16
	}
	starts := map[*entry]int{}
	for _, e := range leaves {
		size = (size + 7) &^ 7
		starts[e] = size
		size += len(e.data)
	}
	section := make([]byte, (size+0x1ff)&^0x1ff)
	for _, d := range dirs {
		at, named := place[d], 0
		for i, e := range d.sub {
			item := section[at+16+8*i:]
			if e.name != "" {
				named++
				le.PutUint32(item, 0x80000000|uint32(names[e]))
			} else {
				le.PutUint32(item, uint32(e.id))
			}
			if e.data != nil {
				le.PutUint32(item[4:], uint32(place[e]))
			} else {
				le.PutUint32(item[4:], 0x80000000|uint32(place[e]))
			}
		}
		le.PutUint16(section[at+12:], uint16(named))
		le.PutUint16(section[at+14:], uint16(len(d.sub)-named))
		if d.name != "" {
			le.PutUint16(section[names[d]:], uint16(len(d.name)))
			for i := 0; i < len(d.name); i++ {
				section[names[d]+2+2*i] = d.name[i]
			}
		}
	}
	for _, e := range leaves {
		le.PutUint32(section[place[e]:], uint32(base+starts[e]))
		le.PutUint32(section[place[e]+4:], uint32(len(e.data)))
		copy(section[starts[e]:], e.data)
	}

	header := make([]byte, 0x200)
	copy(header, "MZ")
	le.PutUint32(header[60:], 64)
	copy(header[64:], "PE\x00\x00")
	coff := header[68:]
	le.PutUint16(coff, 0x14c)       // i386
	le.PutUint16(coff[2:], 1)       // one section
	le.PutUint16(coff[16:], 0xe0)   // optional header
	le.PutUint16(coff[18:], 0x2102) // a 32-bit DLL without code
	opt := header[88:]
	image := uint32(base + (size+0xfff)&^0xfff)
	le.PutUint16(opt, 0x10b)
	le.PutUint32(opt[8:], uint32(len(section)))
	le.PutUint32(opt[20:], base)
	le.PutUint32(opt[24:], base)
	le.PutUint32(opt[28:], 0x10000000)
	le.PutUint32(opt[32:], 0x1000)
	le.PutUint32(opt[36:], 0x200)
	le.PutUint16(opt[40:], 4)
	le.PutUint16(opt[48:], 4)
	le.PutUint32(opt[56:], image)
	le.PutUint32(opt[60:], uint32(len(header)))
	le.PutUint16(opt[68:], 2)
	le.PutUint32(opt[72:], 0x100000)
	le.PutUint32(opt[76:], 0x1000)
	le.PutUint32(opt[80:], 0x100000)
	le.PutUint32(opt[84:], 0x1000)
	le.PutUint32(opt[92:], 16)
	le.PutUint32(opt[96+2*8:], base)
	le.PutUint32(opt[96+2*8+4:], uint32(size))
	sect := header[88+0xe0:]
	copy(sect, ".rsrc")
	le.PutUint32(sect[8:], uint32(size))
	le.PutUint32(sect[12:], base)
	le.PutUint32(sect[16:], uint32(len(section)))
	le.PutUint32(sect[20:], uint32(len(header)))
	le.PutUint32(sect[36:], 0x40000040)
	return append(header, section...)
}
