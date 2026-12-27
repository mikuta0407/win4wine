// Package posixacl is the part of tests/lib/posix_acl.py the tools use:
// reading Linux's POSIX access and default ACLs (the format of
// session/smb-share.c and of Wine's server, patch server-external-unix-rights).
package posixacl

import (
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"sort"
	"syscall"

	"win4wine/w4w/internal/xattr"
)

// The attributes and tags.
const (
	Access  = "system.posix_acl_access"
	Default = "system.posix_acl_default"

	UserObj  = 0x01
	User     = 0x02
	GroupObj = 0x04
	Group    = 0x08
	Mask     = 0x10
	Other    = 0x20

	version = 2
)

// Entry is (tag, id, perm); HasID is false for the base entries (id None).
type Entry struct {
	Tag   int
	ID    uint32
	HasID bool
	Perm  int
}

func named(tag int) bool { return tag == User || tag == Group }

func validTag(tag int) bool {
	switch tag {
	case UserObj, User, GroupObj, Group, Mask, Other:
		return true
	}
	return false
}

func sortEntries(entries []Entry) {
	sort.SliceStable(entries, func(i, j int) bool {
		a, b := entries[i], entries[j]
		if a.Tag != b.Tag {
			return a.Tag < b.Tag
		}
		ai, bi := int64(-1), int64(-1)
		if a.HasID {
			ai = int64(a.ID)
		}
		if b.HasID {
			bi = int64(b.ID)
		}
		return ai < bi
	})
}

func modeEntries(path string) ([]Entry, error) {
	info, err := os.Stat(path)
	if err != nil {
		return nil, err
	}
	mode := info.Sys().(*syscall.Stat_t).Mode
	return []Entry{{Tag: UserObj, Perm: int(mode >> 6 & 7)}, {Tag: GroupObj, Perm: int(mode >> 3 & 7)}, {Tag: Other, Perm: int(mode & 7)}}, nil
}

// Parse reads the attribute's data; an error (ValueError) when it is not a POSIX ACL.
func Parse(data []byte) ([]Entry, error) {
	if len(data) < 4 || (len(data)-4)%8 != 0 || binary.LittleEndian.Uint32(data) != version {
		return nil, fmt.Errorf("not a POSIX ACL")
	}
	var entries []Entry
	for pos := 4; pos < len(data); pos += 8 {
		tag := int(binary.LittleEndian.Uint16(data[pos:]))
		perm := int(binary.LittleEndian.Uint16(data[pos+2:]))
		id := binary.LittleEndian.Uint32(data[pos+4:])
		if !validTag(tag) || perm > 7 {
			return nil, fmt.Errorf("bad POSIX ACL entry")
		}
		e := Entry{Tag: tag, Perm: perm}
		if named(tag) {
			e.ID, e.HasID = id, true
		}
		entries = append(entries, e)
	}
	sortEntries(entries)
	return entries, nil
}

// Read is the entries of the ACL NAME (Access or Default). Without the
// attribute: for Access the three entries the mode gives, for Default none.
func Read(path, name string) ([]Entry, error) {
	data, err := xattr.Get(path, name, true)
	if err != nil {
		if errors.Is(err, syscall.ENODATA) {
			if name == Access {
				return modeEntries(path)
			}
			return nil, nil
		}
		return nil, &os.PathError{Op: "getxattr", Path: path, Err: err}
	}
	return Parse(data)
}
