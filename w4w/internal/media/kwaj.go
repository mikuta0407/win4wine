package media

import (
	"encoding/binary"
	"errors"
	"strings"
)

// The compressed files of the Windows 3.x discs (COMPRESS.EXE's, "NAME.EX_"):
// "KWAJ" and the older "SZDD". Their formats are known from libmspack's
// documentation and code, which this follows.

var errKWAJ = errors.New("damaged compressed file")

// Expand returns the file inside a compressed one and the name that it has
// there, "" where that isn't kept. Any other DATA comes back as it is.
func Expand(data []byte) ([]byte, string, error) {
	switch {
	case len(data) >= 14 && string(data[:8]) == "SZDD\x88\xf0\x27\x33":
		size := int(binary.LittleEndian.Uint32(data[10:]))
		out := lzss(data[14:], 4096-16)
		if len(out) < size {
			return nil, "", errKWAJ
		}
		return out[:size], "", nil
	case len(data) >= 14 && string(data[:8]) == "KWAJ\x88\xf0\x27\xd1":
		return expandKWAJ(data)
	}
	return data, "", nil
}

func expandKWAJ(data []byte) ([]byte, string, error) {
	method := binary.LittleEndian.Uint16(data[8:])
	start := int(binary.LittleEndian.Uint16(data[10:]))
	flags := binary.LittleEndian.Uint16(data[12:])
	pos, size, name := 14, -1, ""
	if start > len(data) {
		return nil, "", errKWAJ
	}
	header := data[:start]
	text := func() string {
		if pos > len(header) {
			pos = len(header)
		}
		s, _, _ := strings.Cut(string(header[pos:]), "\x00")
		pos += len(s) + 1
		return s
	}
	word := func() int {
		if pos+2 > len(header) {
			pos = len(header)
			return 0
		}
		pos += 2
		return int(binary.LittleEndian.Uint16(header[pos-2:]))
	}
	if flags&1 != 0 {
		if pos+4 > len(header) {
			return nil, "", errKWAJ
		}
		size = int(binary.LittleEndian.Uint32(header[pos:]))
		pos += 4
	}
	if flags&2 != 0 {
		word()
	}
	if flags&4 != 0 {
		pos += word()
	}
	if flags&8 != 0 {
		name = text()
	}
	if flags&16 != 0 {
		name += "." + text()
	}
	var out []byte
	switch method {
	case 0:
		out = data[start:]
	case 1:
		out = append([]byte{}, data[start:]...)
		for i := range out {
			out[i] ^= 0xff
		}
	case 2:
		out = lzss(data[start:], 4096-18)
	case 3:
		var err error
		if out, err = lzh(data[start:], size); err != nil {
			return nil, "", err
		}
	default:
		return nil, "", errors.New("unknown compression")
	}
	if size >= 0 {
		if len(out) < size {
			return nil, "", errKWAJ
		}
		out = out[:size]
	}
	return out, name, nil
}

func lzss(in []byte, pos int) []byte {
	var out []byte
	window := make([]byte, 4096)
	for i := range window {
		window[i] = ' '
	}
	for i := 0; i < len(in); {
		control := in[i]
		i++
		for bit := 0; bit < 8 && i < len(in); bit++ {
			if control&(1<<bit) != 0 {
				window[pos] = in[i]
				out = append(out, in[i])
				pos = (pos + 1) & 4095
				i++
				continue
			}
			if i+1 >= len(in) {
				return out
			}
			from := int(in[i]) | int(in[i+1]&0xf0)<<4
			for n := int(in[i+1]&15) + 3; n > 0; n-- {
				window[pos] = window[from]
				out = append(out, window[pos])
				pos, from = (pos+1)&4095, (from+1)&4095
			}
			i += 2
		}
	}
	return out
}

type kwajBits struct {
	data []byte
	pos  int // in bits
}

func (b *kwajBits) read(n int) int {
	v := 0
	for ; n > 0; n-- {
		v <<= 1
		if i := b.pos >> 3; i < len(b.data) {
			v |= int(b.data[i]>>(7-b.pos&7)) & 1
		}
		b.pos++
	}
	return v
}

func (b *kwajBits) end() bool { return b.pos>>3 >= len(b.data) }

// kwajTree is a canonical Huffman code: the symbols by length and value.
type kwajTree struct {
	count   [17]int
	symbols []int
}

func (b *kwajBits) tree(kind, symbols int) (*kwajTree, error) {
	lengths := make([]int, symbols)
	switch kind {
	case 0:
		n := 0
		for 1<<n < symbols {
			n++
		}
		for i := range lengths {
			lengths[i] = n
		}
	case 1:
		c := b.read(4)
		for i := range lengths {
			if i > 0 && b.read(1) != 0 {
				if b.read(1) == 0 {
					c++
				} else {
					c = b.read(4)
				}
			}
			lengths[i] = c
		}
	case 2:
		c := b.read(4)
		for i := range lengths {
			if i > 0 {
				if n := b.read(2); n == 3 {
					c = b.read(4)
				} else {
					c += n - 1
				}
			}
			lengths[i] = c
		}
	case 3:
		for i := range lengths {
			lengths[i] = b.read(4)
		}
	default:
		return nil, errKWAJ
	}
	t := &kwajTree{}
	for n := 1; n <= 16; n++ {
		for symbol, length := range lengths {
			if length < 0 || length > 16 {
				return nil, errKWAJ
			}
			if length == n {
				t.count[n]++
				t.symbols = append(t.symbols, symbol)
			}
		}
	}
	return t, nil
}

func (b *kwajBits) symbol(t *kwajTree) int {
	code, first, index := 0, 0, 0
	for n := 1; n <= 16; n++ {
		code |= b.read(1)
		if code-first < t.count[n] {
			return t.symbols[index+code-first]
		}
		index += t.count[n]
		first = (first + t.count[n]) << 1
		code <<= 1
	}
	return -1
}

// lzh decompresses SIZE bytes, or up to the end of the data where it is < 0.
func lzh(in []byte, size int) ([]byte, error) {
	b := &kwajBits{data: in}
	var kinds [6]int
	for i := range kinds {
		kinds[i] = b.read(4)
	}
	var trees [5]*kwajTree // two for a match's length, a run's length, the offset, the bytes
	for i, symbols := range []int{16, 16, 32, 64, 256} {
		var err error
		if trees[i], err = b.tree(kinds[i], symbols); err != nil {
			return nil, err
		}
	}
	window := make([]byte, 4096)
	for i := range window {
		window[i] = ' '
	}
	var out []byte
	pos := 0
	put := func(c byte) {
		window[pos] = c
		out = append(out, c)
		pos = (pos + 1) & 4095
	}
	run := 0
	for !b.end() && (size < 0 || len(out) < size) {
		n := b.symbol(trees[run])
		if n < 0 {
			return nil, errKWAJ
		}
		if n > 0 {
			run = 0
			offset := b.symbol(trees[3])<<6 | b.read(6)
			if offset < 0 {
				return nil, errKWAJ
			}
			for n += 2; n > 0; n-- {
				put(window[(pos-offset)&4095])
			}
			continue
		}
		n = b.symbol(trees[2]) + 1
		run = 1
		if n == 32 {
			run = 0
		}
		for ; n > 0; n-- {
			c := b.symbol(trees[4])
			if c < 0 {
				return nil, errKWAJ
			}
			put(byte(c))
		}
	}
	return out, nil
}
