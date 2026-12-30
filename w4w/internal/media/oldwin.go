package media

import (
	"bytes"
	"encoding/binary"
	"fmt"
)

// The formats of Windows 1 and 2: a system packed in two files (Unpack), icons,
// pointers and bitmaps before RT_GROUP_ICON (OldPicture), and version 1 fonts
// (Font2), as the ones that came after them.

var le = binary.LittleEndian

// Unpack reads what Setup makes of the system's modules: WIN100.BIN, or
// WIN200.BIN, has the headers and what is loaded at the start, and the .OVL
// everything that can be thrown out of memory and read again. It gives the
// modules, as 16-bit programs and libraries of their own, by their names.
func Unpack(bin, ovl []byte) (modules map[string][]byte, err error) {
	modules = map[string][]byte{}
	defer func() {
		if recover() != nil {
			modules, err = nil, fmt.Errorf("damaged Windows 1 or 2 system")
		}
	}()
	for ne := 0; ; ne += 2 {
		next := bytes.Index(bin[ne:], []byte("NE"))
		if next < 0 {
			break
		}
		ne += next
		if ne&15 != 0 || ne+64 > len(bin) || bin[ne+2] != 4 && bin[ne+2] != 5 || bin[ne+3] > 60 {
			continue
		}
		u16 := func(at int) int { return int(le.Uint16(bin[ne+at:])) }
		names := u16(0x26)
		name := string(bin[ne+names+1 : ne+names+1+int(bin[ne+names])])
		if name == "" || name[0] < 'A' || name[0] > 'Z' {
			continue
		}
		shift := u16(0x32)
		// the header ends with the entry table; the names that are not resident
		// are in the .OVL
		size := u16(4) + u16(6)
		const start = 0x80
		file := make([]byte, start+size)
		copy(file, "MZ")
		le.PutUint32(file[60:], start)
		copy(file[start:], bin[ne:ne+size])
		head := func(at int) []byte { return file[start+at:] }
		pad := func() {
			for len(file)&(1<<shift-1) != 0 {
				file = append(file, 0)
			}
		}
		add := func(at, length int, preloaded bool) int {
			from := ovl
			if preloaded {
				from = bin
			}
			pad()
			place := len(file) >> shift
			file = append(file, from[at:min(at+length, len(from))]...)
			return place
		}
		if at, length := int(le.Uint32(bin[ne+0x2c:])), u16(0x20); length > 0 {
			place := add(at<<shift, length, false)
			le.PutUint32(file[start+0x2c:], uint32(place<<shift))
		}
		for i, table := 0, u16(0x22); i < u16(0x1c); i++ {
			entry := table + 8*i
			at, length, flags := u16(entry), u16(entry+2), u16(entry+4)
			if at == 0 {
				continue
			}
			full := length
			if flags&0x100 != 0 { // its relocations
				from := ovl
				if flags&0x40 != 0 {
					from = bin
				}
				full += 2 + 8*int(le.Uint16(from[at<<shift+length:]))
			}
			place := add(at<<shift, full, flags&0x40 != 0)
			le.PutUint16(head(entry), uint16(place))
			if flags&0x40 != 0 && flags&0x1000 != 0 { // it was the place in the .OVL
				le.PutUint16(head(entry+6), uint16(length))
			}
		}
		if table := u16(0x24); table < names {
			units := u16(table)
			for at := table + 2; u16(at) != 0; {
				count := u16(at + 2)
				for at += 8; count > 0; count, at = count-1, at+12 {
					if units < shift {
						return nil, fmt.Errorf("unexpected resources in %s", name)
					}
					place := add(u16(at)<<units, u16(at+2)<<units, u16(at+4)&0x40 != 0)
					for (place<<shift)&(1<<units-1) != 0 {
						return nil, fmt.Errorf("unexpected resources in %s", name)
					}
					le.PutUint16(head(at), uint16(place<<shift>>units))
					le.PutUint32(head(at+8), 0) // the place in the .OVL, in the loader's fields
				}
			}
		}
		pad()
		modules[name] = file
	}
	if len(modules) == 0 {
		return nil, fmt.Errorf("not a Windows 1 or 2 system")
	}
	return modules, nil
}

// OldPicture turns an icon, bitmap or pointer of Windows 1 and 2 (they begin
// with a 1, 2 and 3) into the resources of Windows 3: for the first and the last
// a picture and its group. SIZE is that of icons on the screen; many are twice as large, for
// displays that were not known yet, and a dot is black if one of the four was.
func OldPicture(r NEResource, size int) []NEResource {
	d := r.Data
	word := func(at int) int { return int(int16(le.Uint16(d[at:]))) }
	if len(d) < 16 || r.TypeName != "" {
		return nil
	}
	if r.Type == 2 && d[0] == 2 { // a BITMAP: type, width, height, width in bytes, planes, bits
		width, height, row := word(4), word(6), word(8)
		if d[10] != 1 || d[11] != 1 || len(d) < 16+height*row {
			return nil
		}
		// (white where a bit is set)
		return []NEResource{{Type: 2, ID: r.ID, IDName: r.IDName, Data: append(dibHeader(width, height),
			dibBits(d[16:], width, height, row)...)}}
	}
	icon := r.Type == 3 && d[0] == 1
	if !icon && (r.Type != 1 || d[0] != 3) {
		return nil
	}
	hotX, hotY, width, height, row := word(2), word(4), word(6), word(8), word(10)
	if width <= 0 || height <= 0 || len(d) < 14+2*height*row {
		return nil
	}
	and, xor := d[14:14+height*row], d[14+height*row:14+2*height*row]
	if width >= 2*size {
		and, xor = half(and, width, height, row), half(xor, width, height, row)
		width, height, row, hotX, hotY = width/2, height/2, (width/2+15)/16*2, hotX/2, hotY/2
	}
	image := append(dibHeader(width, 2*height), dibBits(xor, width, height, row)...)
	image = append(image, dibBits(and, width, height, row)...)
	group := make([]byte, 20)
	le.PutUint16(group[4:], 1)
	if icon {
		le.PutUint16(group[2:], 1)
		group[6], group[7], group[8] = byte(width), byte(height), 2
		le.PutUint16(group[10:], 1)
		le.PutUint16(group[12:], 1)
	} else {
		image = append([]byte{byte(hotX), byte(hotX >> 8), byte(hotY), byte(hotY >> 8)}, image...)
		le.PutUint16(group[2:], 2)
		le.PutUint16(group[6:], uint16(width))
		le.PutUint16(group[8:], uint16(2*height))
		le.PutUint16(group[10:], 1)
		le.PutUint16(group[12:], 1)
	}
	le.PutUint32(group[14:], uint32(len(image)))
	le.PutUint16(group[18:], r.ID)
	return []NEResource{{Type: r.Type, ID: r.ID, Data: image}, {Type: r.Type + 11, ID: r.ID, IDName: r.IDName, Data: group}}
}

func dibHeader(width, height int) []byte {
	h := make([]byte, 48)
	le.PutUint32(h, 40)
	le.PutUint32(h[4:], uint32(width))
	le.PutUint32(h[8:], uint32(height))
	le.PutUint16(h[12:], 1)
	le.PutUint16(h[14:], 1)
	copy(h[44:], "\xff\xff\xff\x00")
	return h
}

// dibBits: the last line first, each of a multiple of 32 bits.
func dibBits(d []byte, width, height, row int) []byte {
	var out []byte
	for y := height - 1; y >= 0; y-- {
		line := make([]byte, (width+31)/32*4)
		copy(line, d[y*row:y*row+min(row, len(line))])
		out = append(out, line...)
	}
	return out
}

func half(d []byte, width, height, row int) []byte {
	to := (width/2 + 15) / 16 * 2
	out := make([]byte, height/2*to)
	for y := 0; y < height/2; y++ {
		for x := 0; x < width/2; x++ {
			two := d[2*y*row+x/4] & d[(2*y+1)*row+x/4]
			if two>>(6-2*(x%4))&3 == 3 {
				out[y*to+x/8] |= 0x80 >> (x % 8)
			}
		}
	}
	return out
}

// Font2 is a version 2 font of a version 1 one (their glyphs are side by side
// in one picture), or the font itself if it is something else. Vector fonts are
// left alone.
func Font2(d []byte) []byte {
	if len(d) < 0x76 || le.Uint16(d) != 0x100 || le.Uint16(d[0x42:])&1 != 0 {
		return d
	}
	u16 := func(at int) int { return int(le.Uint16(d[at:])) }
	height, width := u16(0x58), u16(0x56)
	first, last := int(d[0x5f]), int(d[0x60])
	row, bitsAt := u16(0x63), int(le.Uint32(d[0x71:]))
	count := last - first + 2 // with the one that ends the table
	at := func(i int) int {
		if width != 0 {
			return i * width
		}
		return u16(0x75 + 2*i)
	}
	out := make([]byte, 0x76+4*count)
	copy(out, d[:0x75])
	le.PutUint16(out, 0x200)
	total := 0
	for i := 0; i < count; i++ {
		from, w := at(min(i, count-1)), 8
		if i < count-1 {
			w = at(i+1) - from
		} else {
			from = -1 // (an empty one)
		}
		le.PutUint16(out[0x76+4*i:], uint16(w))
		le.PutUint16(out[0x78+4*i:], uint16(len(out)))
		for column := 0; column < (w+7)/8; column++ {
			for y := 0; y < height; y++ {
				var b byte
				for bit := 0; bit < 8 && from >= 0 && 8*column+bit < w; bit++ {
					x := from + 8*column + bit
					if d[bitsAt+y*row+x/8]&(0x80>>(x%8)) != 0 {
						b |= 0x80 >> bit
					}
				}
				out = append(out, b)
			}
			total++
		}
	}
	face := len(out)
	if name := int(le.Uint32(d[0x69:])); name > 0 && name < len(d) {
		end := bytes.IndexByte(d[name:], 0)
		out = append(out, d[name:name+max(end, 0)]...)
	}
	out = append(out, 0)
	le.PutUint32(out[2:], uint32(len(out)))
	le.PutUint16(out[0x63:], uint16((total+1)&^1))
	le.PutUint32(out[0x69:], uint32(face))
	le.PutUint32(out[0x71:], uint32(0x76+4*count))
	return out
}

// FontFile is a .FON file with these fonts.
func FontFile(module string, fonts [][]byte) []byte {
	const ne, shift = 0x80, 4
	var directory []byte
	directory = le.AppendUint16(directory, uint16(len(fonts)))
	for i, f := range fonts {
		directory = le.AppendUint16(directory, uint16(i+1))
		directory = append(directory, f[:0x71]...)
		directory = append(directory, 0) // no device's name
		face := f[min(int(le.Uint32(f[0x69:])), len(f)):]
		directory = append(directory, face[:max(bytes.IndexByte(face, 0), 0)]...)
		directory = append(directory, 0)
	}
	list := append([][]byte{directory}, fonts...)
	const resources = 0x40
	names := resources + 2 + 2*8 + 12*len(list) + 2 + 8
	header := make([]byte, names)
	copy(header, "NE\x05\x0a")
	put := func(at, value int) { le.PutUint16(header[at:], uint16(value)) }
	end := names + 1 + len(module) + 2 + 1
	header = append(header, byte(len(module)))
	header = append(header, module...)
	header = append(header, 0, 0, 0) // its ordinal, the end
	header = append(header, 0, 0)    // no entries
	put(0x04, end)
	put(0x06, 2)
	put(0x0c, 0x8000)
	put(0x22, resources)
	put(0x24, resources)
	put(0x26, names)
	put(0x28, end)
	put(0x2a, end)
	put(0x32, shift)
	header[0x36] = 2
	put(0x3e, 0x200)
	// (their names, FONTDIR's one, are at the table's end)
	copy(header[names-8:], "\x07FONTDIR")
	file := make([]byte, (ne+len(header)+15)&^15)
	copy(file, "MZ")
	le.PutUint32(file[60:], ne)
	at := resources + 2
	put(resources, shift)
	for i, d := range list {
		switch i {
		case 0:
			put(at, 0x8007)
			put(at+2, 1)
			at += 8
		case 1:
			put(at, 0x8008)
			put(at+2, len(fonts))
			at += 8
		}
		put(at, len(file)>>shift)
		put(at+2, (len(d)+15)>>shift)
		put(at+4, 0x1c30)
		if i == 0 {
			put(at+6, names-8-resources)
		} else {
			put(at+6, 0x8000|i)
		}
		at += 12
		file = append(file, d...)
		file = append(file, make([]byte, (16-len(d)&15)&15)...)
	}
	copy(file[ne:], header)
	return file
}
