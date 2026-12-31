// Package sharerights is `w4w share-rights`: lets visitors read what was
// shared before the folders above a share were opened to visitors: lists,
// and with --fix gives it the rights.
package sharerights

import (
	"bufio"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"syscall"

	"win4wine/w4w/internal/cli"
	"win4wine/w4w/internal/files"
)

const description = `Lets visitors read what was shared before the folders above a share were opened to visitors: lists, and with --fix gives it the rights.

  w4w share-rights [--fix] [FOLDER...]

Before visitors acted as an account of their own, every visitor acted as the user, so a share could hold files that others could not read. Now visitors
act as win4wine-net and need r on files and r-x on folders. With no FOLDER, the shares are the paths in
/var/lib/samba/usershares. For each share this lists the files and folders below it that others cannot read, except
names that start with a dot, symbolic links, files of other file systems and of other users. With --fix it asks once per
share, "Let visitors read N files and folders in SHARE? [y/N]", and then gives group and others r on files and r-x on
folders, printing each change. Nothing is changed without --fix and an answer of y: a 0600 file may be meant to stay
closed.`

// Usershares is where "net usershare" keeps the shares.
const Usershares = "/var/lib/samba/usershares"

const (
	fileBits   = 0o040 | 0o004
	folderBits = 0o040 | 0o010 | 0o004 | 0o001
)

// Shares are the paths of the shares in DIRECTORY (usershare files, as "net usershare" writes them).
func Shares(directory string) []string {
	var paths []string
	entries, _ := os.ReadDir(directory)
	for _, e := range entries {
		if strings.HasPrefix(e.Name(), ":") || strings.HasPrefix(e.Name(), ".") {
			continue
		}
		path := filepath.Join(directory, e.Name())
		if !files.IsFile(path) {
			continue
		}
		data, err := os.ReadFile(path)
		if err != nil {
			panic(err)
		}
		for _, line := range strings.Split(string(data), "\n") {
			if strings.HasPrefix(line, "path=") {
				paths = append(paths, line[5:])
			}
		}
	}
	return paths
}

func lstat(path string) *syscall.Stat_t {
	var st syscall.Stat_t
	if err := syscall.Lstat(path, &st); err != nil {
		panic(&os.PathError{Op: "lstat", Path: path, Err: err})
	}
	return &st
}

// eligible is the path's status when this tool looks at it: not a dot
// name, not a link, on the share's file system, the user's own.
func eligible(path string, device uint64, uid uint32) *syscall.Stat_t {
	if strings.HasPrefix(filepath.Base(path), ".") {
		return nil
	}
	st := lstat(path)
	if st.Mode&syscall.S_IFMT == syscall.S_IFLNK || uint64(st.Dev) != device || st.Uid != uid {
		return nil
	}
	return st
}

// Found is a path below a share and its mode bits.
type Found struct {
	Path string
	Mode uint32
}

// Unreadable are the files and folders below SHARE that others cannot read as they must.
func Unreadable(share string, uid uint32) []Found {
	top := share + "/" // also enters a SHARE that is a link
	device := uint64(lstat(top).Dev)
	var found []Found
	err := filepath.WalkDir(top, func(path string, d fs.DirEntry, err error) error {
		if err != nil || path == top {
			return nil // a folder that cannot be read
		}
		st := eligible(path, device, uid)
		if st == nil {
			// Folders that are left out are not walked into either.
			if d.IsDir() {
				return fs.SkipDir
			}
			return nil
		}
		need := uint32(0o004)
		if d.IsDir() {
			need = folderBits
		}
		if st.Mode&need != need {
			found = append(found, Found{path, st.Mode & 0o7777})
		}
		return nil
	})
	if err != nil {
		panic(err)
	}
	return found
}

// Fix gives the rights and prints each change.
func Fix(found []Found) {
	for _, f := range found {
		bits := uint32(fileBits)
		if lstat(f.Path).Mode&syscall.S_IFMT == syscall.S_IFDIR {
			bits = folderBits
		}
		mode := f.Mode | bits
		if err := os.Chmod(f.Path, os.FileMode(mode&0o777)|goMode(mode)); err != nil {
			panic(err)
		}
		fmt.Printf("chmod %04o %s  (was %04o)\n", mode, f.Path, f.Mode)
	}
}

// goMode is the setuid, setgid and sticky bits of MODE as os.FileMode.
func goMode(mode uint32) os.FileMode {
	var m os.FileMode
	if mode&0o4000 != 0 {
		m |= os.ModeSetuid
	}
	if mode&0o2000 != 0 {
		m |= os.ModeSetgid
	}
	if mode&0o1000 != 0 {
		m |= os.ModeSticky
	}
	return m
}

var stdin = bufio.NewReader(os.Stdin)

func ask(share string, count int) bool {
	fmt.Printf("Let visitors read %d files and folders in %s? [y/N] ", count, share)
	answer, err := stdin.ReadString('\n')
	if err == io.EOF && answer == "" {
		return false
	}
	answer = strings.TrimSuffix(answer, "\n")
	a := strings.ToLower(strings.TrimSpace(answer))
	return a == "y" || a == "yes"
}

// Main runs `w4w share-rights [--fix] [FOLDER...]`.
func Main(args []string) int {
	flags := cli.New("w4w share-rights", "[FOLDER...]", description)
	fix := flags.Bool("fix", false, "give the rights, after asking for each share")
	var shares []string
	for _, folder := range cli.Parse(flags, args, 0, -1) {
		shares = append(shares, files.Resolve(folder))
	}
	if len(shares) == 0 {
		shares = Shares(Usershares)
	}
	status := 0
	for _, share := range shares {
		if !files.IsDir(share) {
			fmt.Fprintf(os.Stderr, "%s: not a folder\n", share)
			status = 1
			continue
		}
		found := Unreadable(share, uint32(os.Getuid()))
		fmt.Printf("%s: %d files and folders that visitors cannot read\n", share, len(found))
		for _, f := range found {
			fmt.Printf("  %04o %s\n", f.Mode, f.Path)
		}
		if *fix && len(found) > 0 && ask(share, len(found)) {
			Fix(found)
		}
	}
	return status
}
