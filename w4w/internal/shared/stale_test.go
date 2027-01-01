package shared

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// wineModule is a module as Wine builds them, with TEXT in it.
func wineModule(text string) string {
	return "MZ" + strings.Repeat("\x00", 0x3e) + "Wine builtin DLL" + strings.Repeat("\x00", 0x20) + text
}

// The template of a shell is updated while another one is in the prefix.
func TestUpdatedAway(t *testing.T) {
	p, a, b := templates(t)
	use(t, p, "a", a)
	put(t, p.Dir, map[string]string{"drive_c/a/gone.txt": "mine"})
	use(t, p, "b", b)
	put(t, a, map[string]string{"drive_c/windows/x.dll": "a, new", "drive_c/a/only.txt": "a, new"})
	edit(t, a, "\"onlya\"=dword:00000001\n", "\"onlya\"=dword:00000002\n")
	for round := 1; round <= 3; round++ {
		use(t, p, "a", a)
		check(t, p.Dir, "drive_c/windows/x.dll", "a, new")
		check(t, p.Dir, "drive_c/a/only.txt", "a, new")
		check(t, p.Dir, "drive_c/a/gone.txt", "mine")
		if v := value(t, p.Dir, "Look", `"onlya"`); v != "dword:00000002" {
			t.Errorf("onlya is %s", v)
		}
		use(t, p, "b", b)
		check(t, p.Dir, "drive_c/windows/x.dll", "b")
		check(t, p.Dir, "drive_c/a/only.txt", "(none)")
		if t.Failed() {
			t.Fatalf("round %d", round)
		}
	}
	// Both get the same file: a's older one does not wait for the next difference.
	put(t, a, map[string]string{"drive_c/windows/x.dll": "both"})
	put(t, b, map[string]string{"drive_c/windows/x.dll": "both"})
	use(t, p, "a", a)
	check(t, p.stash("a", ""), "drive_c/windows/x.dll", "(none)")
	use(t, p, "b", b)
	put(t, a, map[string]string{"drive_c/windows/x.dll": "a, newer"})
	use(t, p, "a", a)
	check(t, p.Dir, "drive_c/windows/x.dll", "a, newer")
	use(t, p, "b", b)
	// An update without one of the files.
	os.Remove(filepath.Join(a, "drive_c/a/only.txt"))
	put(t, b, map[string]string{"drive_c/a/only.txt": "b"})
	use(t, p, "a", a)
	check(t, p.Dir, "drive_c/a/only.txt", "(none)")
}

// What earlier versions left of it.
func TestClean(t *testing.T) {
	const shell, wine, native, left = "drive_c/xp/bin/tray.exe", "drive_c/windows/syswow64/w.dll",
		"drive_c/windows/syswow64/n.dll", "drive_c/windows/syswow64/only.cpl"
	for _, active := range []string{"a", "b"} {
		p, a, b := templates(t)
		// Files written in the same tick of the clock differ by their size only.
		old := map[string]string{shell: "before", wine: wineModule("before"), native: "before", left: "before"}
		put(t, a, old)
		put(t, b, map[string]string{wine: wineModule("b"), native: "b"})
		use(t, p, "a", a)
		put(t, a, map[string]string{shell: "new", wine: wineModule("new"), native: "new", left: "new"})
		use(t, p, "a", a)
		// The user put a program's own module in the place of Wine's.
		old[native] = "the user's"
		if active == "a" {
			put(t, p.Dir, old)
		} else {
			use(t, p, "b", b)
			put(t, p.stash("a", ""), old)
			put(t, p.Dir, map[string]string{left: "new"})
			// a's file, taken for the user's in b, and one of the user's.
			put(t, p.stash("b", ""), map[string]string{"drive_c/a/only.txt": "a", "drive_c/a/mine.txt": "mine"})
		}
		put(t, p.in(), map[string]string{"state.json": `{"active":"` + active + `"}`})
		if active == "b" {
			use(t, p, "b", b)
			check(t, p.Dir, left, "(none)")
			check(t, p.Dir, wine, wineModule("b"))
		}
		for round := 0; round < 2; round++ {
			use(t, p, "a", a)
			check(t, p.Dir, shell, "new")
			check(t, p.Dir, wine, wineModule("new"))
			check(t, p.Dir, native, "the user's")
			if active == "b" {
				check(t, p.Dir, left, "new")
			}
			use(t, p, "b", b)
			check(t, p.Dir, left, "(none)")
			check(t, p.Dir, "drive_c/a/only.txt", "(none)")
			check(t, p.Dir, native, "b")
		}
	}
}
