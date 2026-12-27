// Package winedacl is the part of tests/lib/wine_dacl.py the tools use:
// Wine's stored access list, the extended attribute user.wine.dacl (patch
// server-external-stored-dacl): 4 bytes of control flags (little-endian), then the ACL as Windows
// has it.
package winedacl

import (
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"strings"
	"syscall"

	"win4wine/w4w/internal/xattr"
)

// Attribute is the extended attribute's name.
const Attribute = "user.wine.dacl"

// Entry types.
const (
	Allow = 0
	Deny  = 1
)

// Malformed is an attribute that is not a list Parse can read.
type Malformed struct{ Msg string }

func (e *Malformed) Error() string { return e.Msg }

// Entry is (type, flags, mask, SID).
type Entry struct {
	Type  int
	Flags int
	Mask  uint32
	SID   string
}

func parseSID(data []byte) (string, error) {
	if len(data) < 8 || data[0] != 1 {
		return "", &Malformed{"a SID needs revision 1 and its header"}
	}
	count := int(data[1])
	if len(data) < 8+4*count {
		return "", &Malformed{"a SID is longer than its entry"}
	}
	var authority uint64
	for _, b := range data[2:8] {
		authority = authority<<8 | uint64(b)
	}
	var b strings.Builder
	fmt.Fprintf(&b, "S-1-%d", authority)
	for i := 0; i < count; i++ {
		fmt.Fprintf(&b, "-%d", binary.LittleEndian.Uint32(data[8+4*i:]))
	}
	return b.String(), nil
}

// Parse is (control, entries). The data must be the ACL exactly (4 +
// AclSize bytes); the entries must fit in AclSize, and unused space after
// them is allowed.
func Parse(data []byte) (uint32, []Entry, error) {
	if len(data) < 4+8 {
		return 0, nil, &Malformed{"shorter than a header"}
	}
	control := binary.LittleEndian.Uint32(data)
	size := int(binary.LittleEndian.Uint16(data[6:]))
	count := int(binary.LittleEndian.Uint16(data[8:]))
	end := 4 + size
	if end != len(data) {
		return 0, nil, &Malformed{fmt.Sprintf("AclSize %d does not fit %d bytes", size, len(data))}
	}
	var entries []Entry
	pos := 12
	for i := 0; i < count; i++ {
		if pos+8 > end {
			return 0, nil, &Malformed{"AceCount is larger than the entries"}
		}
		aceType, flags := int(data[pos]), int(data[pos+1])
		aceSize := int(binary.LittleEndian.Uint16(data[pos+2:]))
		mask := binary.LittleEndian.Uint32(data[pos+4:])
		if aceSize < 8+8 || pos+aceSize > end {
			return 0, nil, &Malformed{fmt.Sprintf("AceSize %d does not fit", aceSize)}
		}
		sid, err := parseSID(data[pos+8 : pos+aceSize])
		if err != nil {
			return 0, nil, err
		}
		entries = append(entries, Entry{aceType, flags, mask, sid})
		pos += aceSize
	}
	// Bytes after the last entry but inside AclSize are unused space, which
	// Windows allows.
	return control, entries, nil
}

// Read is Parse of the attribute; ok false when there is none.
func Read(path string) (uint32, []Entry, bool, error) {
	data, err := xattr.Get(path, Attribute, true)
	if err != nil {
		if errors.Is(err, syscall.ENODATA) {
			return 0, nil, false, nil
		}
		return 0, nil, false, &os.PathError{Op: "getxattr", Path: path, Err: err}
	}
	control, entries, err := Parse(data)
	return control, entries, true, err
}
