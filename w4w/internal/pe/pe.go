// Package pe reads the resource directory of PE files the way the Python
// modules did with struct.unpack_from: the headers' fields, the sections,
// RVA to file offset, and resource directory entries. Out-of-range reads
// panic (as struct.error ended the scripts).
package pe

import "encoding/binary"

// Section is (VirtualSize, VirtualAddress, SizeOfRawData, PointerToRawData).
type Section struct {
	Size, Address, RawSize, Raw uint32
}

// File is a PE file's data and the fields the modules use.
type File struct {
	Data     []byte
	PE       int       // offset of the PE signature
	Magic    uint16    // optional header magic (0x10b: PE32)
	Sections []Section // the section table
	ResRVA   uint32    // the resource directory's RVA
}

// U16 is struct.unpack_from('<H', data, at)[0].
func U16(data []byte, at int) uint16 { return binary.LittleEndian.Uint16(data[at : at+2]) }

// U32 is struct.unpack_from('<I', data, at)[0].
func U32(data []byte, at int) uint32 { return binary.LittleEndian.Uint32(data[at : at+4]) }

// Parse reads the headers of DATA (without checking the PE signature).
func Parse(data []byte) *File {
	f := &File{Data: data}
	f.PE = int(U32(data, 0x3c))
	count := int(U16(data, f.PE+6))
	optional := int(U16(data, f.PE+20))
	f.Magic = U16(data, f.PE+24)
	directories := f.PE + 24 + 112
	if f.Magic == 0x10b {
		directories = f.PE + 24 + 96
	}
	f.ResRVA = U32(data, directories+16)
	table := f.PE + 24 + optional
	for i := 0; i < count; i++ {
		at := table + 40*i + 8
		f.Sections = append(f.Sections, Section{U32(data, at), U32(data, at+4), U32(data, at+8), U32(data, at+12)})
	}
	return f
}

// HasSignature is whether DATA[PE:PE+4] is "PE\0\0".
func (f *File) HasSignature() bool {
	return f.PE+4 <= len(f.Data) && string(f.Data[f.PE:f.PE+4]) == "PE\x00\x00"
}

// Offset is the file offset of RVA: the first section holding it, as the
// Python modules' loops found it.
func (f *File) Offset(rva uint32) (int, bool) {
	for _, s := range f.Sections {
		size := s.Size
		if s.RawSize > size {
			size = s.RawSize
		}
		if s.Address <= rva && uint64(rva) < uint64(s.Address)+uint64(size) {
			return int(rva-s.Address) + int(s.Raw), true
		}
	}
	return 0, false
}

// LastOffset is like Offset but takes the last section holding RVA, as a
// loop that does not stop at the first did.
func (f *File) LastOffset(rva uint32) (int, bool) {
	found, ok := 0, false
	for _, s := range f.Sections {
		size := s.Size
		if s.RawSize > size {
			size = s.RawSize
		}
		if s.Address <= rva && uint64(rva) < uint64(s.Address)+uint64(size) {
			found, ok = int(rva-s.Address)+int(s.Raw), true
		}
	}
	return found, ok
}

// Entry is a resource directory entry: a name or ID, and its target.
type Entry struct {
	Name, Target uint32
}

// Entries are the entries of the resource directory at AT: its named ones,
// then its numbered ones.
func (f *File) Entries(at int) []Entry {
	named := int(U16(f.Data, at+12))
	ids := int(U16(f.Data, at+14))
	out := make([]Entry, 0, named+ids)
	for i := 0; i < named+ids; i++ {
		out = append(out, Entry{U32(f.Data, at+16+8*i), U32(f.Data, at+20+8*i)})
	}
	return out
}

// Slice is data[start:end] with Python's clamping of a slice to the data.
// The Python modules never slice with negative bounds, so a negative int
// here is one that overflowed (int is 32 bits on 386) from a large value:
// it is taken as past the end.
func Slice(data []byte, start, end int) []byte {
	if start < 0 {
		return nil
	}
	if end < 0 || end > len(data) {
		end = len(data)
	}
	if start > end {
		return nil
	}
	return data[start:end]
}
