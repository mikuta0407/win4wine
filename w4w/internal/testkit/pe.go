package testkit

import "encoding/binary"

// VersionPE is a minimal PE32 file with one section, whose resource
// directory has one RT_VERSION resource (ID 1) in the language LANGID. It
// has no code and no resource data: enough for the readers of the
// resource directory, such as media.Language.
func VersionPE(langid uint32) []byte {
	data := make([]byte, 0x400)
	put16 := func(at int, v uint16) { binary.LittleEndian.PutUint16(data[at:], v) }
	put32 := func(at int, v uint32) { binary.LittleEndian.PutUint32(data[at:], v) }
	copy(data, "MZ")
	const pe = 0x40
	put32(0x3c, pe)
	copy(data[pe:], "PE\x00\x00")
	put16(pe+4, 0x14c) // i386
	put16(pe+6, 1)     // one section
	put16(pe+20, 224)  // the PE32 optional header with 16 data directories
	put16(pe+24, 0x10b)
	put32(pe+24+92, 16)        // NumberOfRvaAndSizes
	put32(pe+24+96+16, 0x1000) // the resource directory's RVA
	put32(pe+24+96+20, 0x60)   // and size
	section := pe + 24 + 224
	copy(data[section:], ".rsrc")
	put32(section+8, 0x200)   // VirtualSize
	put32(section+12, 0x1000) // VirtualAddress
	put32(section+16, 0x200)  // SizeOfRawData
	put32(section+20, 0x200)  // PointerToRawData
	// Type, name and language directories of one entry each.
	directory := func(at int, name, target uint32) {
		put16(0x200+at+14, 1)
		put32(0x200+at+16, name)
		put32(0x200+at+20, target)
	}
	directory(0x00, 16, 0x80000000|0x18) // RT_VERSION
	directory(0x18, 1, 0x80000000|0x30)
	directory(0x30, langid, 0x48) // a data entry
	return data
}

// FilePE is VersionPE with resource data: a VS_FIXEDFILEINFO with the file
// version VERSION, as media.FileVersion reads it.
func FilePE(langid uint32, version [4]uint16) []byte {
	data := VersionPE(langid)
	put32 := func(at int, v uint32) { binary.LittleEndian.PutUint32(data[at:], v) }
	put32(0x200+0x48, 0x1000+0x80) // the data's RVA
	put32(0x200+0x4c, 40+52)       // and size
	info := 0x200 + 0x80 + 40      // behind VS_VERSIONINFO's header and key
	put32(info, 0xFEEF04BD)
	put32(info+4, 0x10000)
	put32(info+8, uint32(version[0])<<16|uint32(version[1]))
	put32(info+12, uint32(version[2])<<16|uint32(version[3]))
	return data
}
