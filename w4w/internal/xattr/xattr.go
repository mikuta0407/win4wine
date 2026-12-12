// Package xattr reads and writes extended attributes as Python's os
// functions do, with and without following symbolic links.
//
// It uses only the syscall package's portable wrappers (no unsafe). Those
// follow symbolic links; without following, a symbolic link itself is
// answered as Linux answers the l* calls for the attributes win4wine uses
// (user.* and system.posix_acl_*), which a link cannot carry: reading gives
// ENODATA, writing and removing EPERM, and the list is empty.
package xattr

import (
	"bytes"
	"os"
	"syscall"
)

// link reports whether PATH, not followed, is a symbolic link.
func link(path string, follow bool) bool {
	if follow {
		return false
	}
	info, err := os.Lstat(path)
	return err == nil && info.Mode()&os.ModeSymlink != 0
}

// Get is os.getxattr(path, name, follow_symlinks=follow).
func Get(path, name string, follow bool) ([]byte, error) {
	if link(path, follow) {
		return nil, syscall.ENODATA
	}
	for {
		size, err := syscall.Getxattr(path, name, nil)
		if err != nil {
			return nil, err
		}
		buf := make([]byte, size)
		n, err := syscall.Getxattr(path, name, buf)
		if err == syscall.ERANGE {
			continue
		}
		if err != nil {
			return nil, err
		}
		return buf[:n], nil
	}
}

// List is os.listxattr(path, follow_symlinks=follow).
func List(path string, follow bool) ([]string, error) {
	if link(path, follow) {
		return nil, nil
	}
	for {
		size, err := syscall.Listxattr(path, nil)
		if err != nil {
			return nil, err
		}
		buf := make([]byte, size)
		n, err := syscall.Listxattr(path, buf)
		if err == syscall.ERANGE {
			continue
		}
		if err != nil {
			return nil, err
		}
		var names []string
		for _, b := range bytes.Split(buf[:n], []byte{0}) {
			if len(b) > 0 {
				names = append(names, string(b))
			}
		}
		return names, nil
	}
}

// Set is os.setxattr(path, name, value, follow_symlinks=follow).
func Set(path, name string, value []byte, follow bool) error {
	if link(path, follow) {
		return syscall.EPERM
	}
	return syscall.Setxattr(path, name, value, 0)
}

// Remove is os.removexattr(path, name, follow_symlinks=follow).
func Remove(path, name string, follow bool) error {
	if link(path, follow) {
		return syscall.EPERM
	}
	return syscall.Removexattr(path, name)
}
