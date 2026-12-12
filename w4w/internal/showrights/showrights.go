// Package showrights is `w4w show-rights`, the port of tools/show-rights.py:
// shows what Linux and XP's access list say about paths, and changes nothing.
//
// For each path: a line with the mode (four octal digits), owner:group and
// the path. Then, each only where the path has that attribute: access: and
// default: (POSIX ACLs, as u::rwx u:NAME:--x g::--- m::--x o::---), and
// list: (Wine's stored access list, user.wine.dacl: its control flags in
// hex, then each entry's type, flags, mask and SID). A stored list that does
// not parse is shown as "list: broken:" with the reason. Reads only.
package showrights

import (
	"errors"
	"fmt"
	"os"
	"os/user"
	"strconv"
	"strings"
	"syscall"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/posixacl"
	"win4wine/w4w/internal/winedacl"
	"win4wine/w4w/internal/xattr"
)

var tagNames = map[int]string{posixacl.UserObj: "u", posixacl.User: "u", posixacl.GroupObj: "g",
	posixacl.Group: "g", posixacl.Mask: "m", posixacl.Other: "o"}

func permText(perm int) string {
	var b strings.Builder
	for _, p := range []struct {
		c   byte
		bit int
	}{{'r', 4}, {'w', 2}, {'x', 1}} {
		if perm&p.bit != 0 {
			b.WriteByte(p.c)
		} else {
			b.WriteByte('-')
		}
	}
	return b.String()
}

func userName(uid uint32) string {
	u, err := user.LookupId(strconv.FormatUint(uint64(uid), 10))
	if err != nil {
		panic(fmt.Errorf("KeyError: 'getpwuid(): uid not found: %d'", uid))
	}
	return u.Username
}

func groupName(gid uint32) string {
	g, err := user.LookupGroupId(strconv.FormatUint(uint64(gid), 10))
	if err != nil {
		panic(fmt.Errorf("KeyError: 'getgrgid(): gid not found: %d'", gid))
	}
	return g.Name
}

func entryText(e posixacl.Entry) string {
	switch e.Tag {
	case posixacl.User:
		return "u:" + userName(e.ID) + ":" + permText(e.Perm)
	case posixacl.Group:
		return "g:" + groupName(e.ID) + ":" + permText(e.Perm)
	}
	return tagNames[e.Tag] + "::" + permText(e.Perm)
}

func hasAttribute(path, name string) (bool, error) {
	names, err := xattr.List(path, false)
	if err != nil {
		return false, &os.PathError{Op: "listxattr", Path: path, Err: err}
	}
	for _, n := range names {
		if n == name {
			return true, nil
		}
	}
	return false, nil
}

func show(path string) error {
	var st syscall.Stat_t
	if err := syscall.Lstat(path, &st); err != nil {
		return &os.PathError{Op: "lstat", Path: path, Err: err}
	}
	fmt.Printf("%04o %s:%s %s\n", st.Mode&0o7777, userName(st.Uid), groupName(st.Gid), path)
	for _, a := range [][2]string{{"access:", posixacl.Access}, {"default:", posixacl.Default}} {
		has, err := hasAttribute(path, a[1])
		if err != nil {
			return err
		}
		if has {
			entries, err := posixacl.Read(path, a[1])
			if err != nil {
				var pe *os.PathError
				if errors.As(err, &pe) {
					return err
				}
				panic(err)
			}
			texts := make([]string, len(entries))
			for i, e := range entries {
				texts[i] = entryText(e)
			}
			fmt.Printf("  %s %s\n", a[0], strings.Join(texts, " "))
		}
	}
	has, err := hasAttribute(path, winedacl.Attribute)
	if err != nil {
		return err
	}
	if has {
		control, entries, _, err := winedacl.Read(path)
		if err != nil {
			var m *winedacl.Malformed
			if errors.As(err, &m) {
				fmt.Printf("  list: broken: %s\n", m.Msg)
				return nil
			}
			return err
		}
		fmt.Printf("  list: control 0x%08x\n", control)
		for _, e := range entries {
			kind := "deny"
			if e.Type == winedacl.Allow {
				kind = "allow"
			}
			fmt.Printf("    %s flags 0x%02x mask 0x%08x %s\n", kind, e.Flags, e.Mask, e.SID)
		}
	}
	return nil
}

// Main runs `w4w show-rights PATH...`.
func Main(paths []string) int {
	if len(paths) == 0 {
		fmt.Fprintln(os.Stderr, "usage: w4w show-rights PATH...")
		return 2
	}
	status := 0
	for _, path := range paths {
		if err := show(path); err != nil {
			fmt.Fprintf(os.Stderr, "%s: %s\n", path, exit.OSError(err))
			status = 1
		}
	}
	return status
}
