// Package wineinstall is `w4w wine-install`: replacing .local/wine-install
// without pulling it away from a running session.
//
// A new Wine that arrives while programs run from the old one waits beside
// it, as DIR.next; the next login (session/supervisor.c) or the next
// scripts/setup.sh takes it once the old one is free. Meanwhile setup.sh
// prepares the shells' templates with it, from there.
//
//	w4w wine-install --in-use DIR           status 0 while a wineserver runs from DIR
//	w4w wine-install --prefix-in-use PREFIX status 0 while a Wine runs in PREFIX
//	w4w wine-install --take DIR             put DIR.next in DIR's place, unless
//	                                        either is in use; status 1 when it stays
package wineinstall

import (
	"bufio"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/exit"
)

const usage = "usage: w4w wine-install --in-use DIR | --prefix-in-use PREFIX | --take DIR"

// proc and serverRoot are variables for the tests.
var (
	proc       = "/proc"
	patience   = 6 * time.Second
	serverRoot = fmt.Sprintf("/tmp/.wine-%d", os.Getuid())
)

// InUse says whether a wineserver of DIR runs, under Box64 too, among the
// processes that this user may look at. Programs alone do not count: one can
// outlive its wineserver, and does nothing any more.
func InUse(dir string) bool {
	real, err := filepath.EvalSymlinks(dir)
	if err != nil {
		return false
	}
	server := filepath.Join(real, "bin", "wineserver")
	maps, _ := filepath.Glob(filepath.Join(proc, "[0-9]*", "maps"))
	for _, name := range maps {
		if mapped(name, server) {
			return true
		}
	}
	return false
}

func mapped(name, file string) bool {
	f, err := os.Open(name)
	if err != nil {
		return false // it ended, or is another user's
	}
	defer f.Close()
	lines := bufio.NewScanner(f)
	lines.Buffer(nil, 1<<20)
	for lines.Scan() {
		// address perms offset device inode path
		if at := strings.IndexByte(lines.Text(), '/'); at >= 0 && strings.TrimSuffix(lines.Text()[at:], " (deleted)") == file {
			return true
		}
	}
	return false
}

// PrefixInUse says whether a wineserver runs for PREFIX: it holds a lock on
// a file in a directory named after the prefix's device and inode.
func PrefixInUse(prefix string) bool {
	var info syscall.Stat_t
	if syscall.Stat(prefix, &info) != nil {
		return false
	}
	f, err := os.OpenFile(filepath.Join(serverRoot, fmt.Sprintf("server-%x-%x", info.Dev, info.Ino), "lock"), os.O_RDWR, 0)
	if err != nil {
		return false
	}
	defer f.Close()
	lock := syscall.Flock_t{Type: syscall.F_WRLCK, Whence: 0, Start: 0, Len: 1}
	return syscall.FcntlFlock(f.Fd(), syscall.F_GETLK, &lock) == nil && lock.Type != syscall.F_UNLCK
}

// Take puts DIR.next in DIR's place, and says whether DIR is the newest
// there is: true too when no DIR.next waits.
func Take(dir string) (bool, error) {
	next, old := dir+".next", dir+".old"
	if _, err := os.Stat(filepath.Join(next, "bin", "wine")); err != nil {
		return true, nil
	}
	// The wineserver of a session that just ended stays for a few seconds.
	// And setup.sh may be preparing a template with the new one: its programs
	// would lose their files in the middle of it.
	for end := time.Now().Add(patience); InUse(dir) || InUse(next); time.Sleep(200 * time.Millisecond) {
		if time.Now().After(end) {
			return false, nil
		}
	}
	if err := os.RemoveAll(old); err != nil {
		return false, err
	}
	if err := os.Rename(dir, old); err != nil && !os.IsNotExist(err) {
		return false, err
	}
	if err := os.Rename(next, dir); err != nil {
		os.Rename(old, dir)
		return false, err
	}
	return true, os.RemoveAll(old)
}

// Main runs `w4w wine-install`.
func Main(args []string) int {
	if len(args) != 2 {
		panic(&exit.Error{Code: 2, Msg: usage})
	}
	path, err := filepath.Abs(args[1])
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	var yes bool
	switch args[0] {
	case "--in-use":
		yes = InUse(path)
	case "--prefix-in-use":
		yes = PrefixInUse(path)
	case "--take":
		if yes, err = Take(path); err != nil {
			panic(exit.Fail("%v", err))
		}
	default:
		panic(&exit.Error{Code: 2, Msg: usage})
	}
	if yes {
		return 0
	}
	return 1
}
