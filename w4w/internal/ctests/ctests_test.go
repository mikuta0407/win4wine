// Package ctests checks that the tests of this checkout run its programs in C.
package ctests

import (
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// The C files that no tests/*.py runs. When you write a test for one, remove it here.
var untested = []string{
	// Only a whole session runs it (tests/reactos_session.py)
	"session/supervisor.c",
	// Probes in tests/*.c call them, and are run by hand
	"xp-explorer/helpers/linuxaccounts.c", // accounts-provider.c
	"xp-explorer/helpers/linuxnp.c",       // netdrive.c, netbrowse.c
	"xp-explorer/helpers/linuxshare.c",    // netshare.c
	"xp-explorer/helpers/swsynth.c",       // midi-synth.c
	// A tool for investigations
	"prefix/class-probe.c",
	// No test of the whole program
	"greeter/xp-lock.c",
	"prefix/menu-settings.c",
	"prefix/theme-fonts.c",
	"prefix/theme-settings.c",
	"prefix/tz-names.c",
	"prefix/user-profile.c",
	"prefix/wallpaper-convert.c",
	"prefix/win2k-defaults.c",
	"session/linux-launch.c",
	"session/linux-links.c",
	"session/network-root.c",
	"session/playsound.c",
	"session/screenshot.c",
	"session/setup-window.c",
	"session/taskbar-pin.c",
	"xp-explorer/helpers/autoplay.c",
	"xp-explorer/helpers/iexplore.c",
	"xp-explorer/helpers/linuxrun.c",
	"xp-explorer/helpers/linuxscroll.c",
	"xp-explorer/helpers/linuxusers.c",
	"xp-explorer/helpers/netprops.c", // in xptray.c
	"xp-explorer/helpers/notimpl.c",
	"xp-explorer/helpers/roscomplete.c",
	"xp-explorer/helpers/startmenu.c",
	"xp-explorer/helpers/systray.c",
	"xp-explorer/helpers/xptray.c", // tests/volume-helper.sh checks a part
}

var (
	// A program of bridge-wm/build.sh, and the rest of its command
	program = regexp.MustCompile(`(?m)^\s*(?:\w+=\S+ )?(?:job native|job compile|helper|root_helper) ([\w.-]+) (.*)$`)
	source  = regexp.MustCompile(`[\w-]+\.c\b`)
	// What a test runs: '.local/bridge/NAME' or BRIDGE / 'NAME'; and what it builds itself: 'FILE.c'
	runs   = regexp.MustCompile(`(?:\.local/bridge/|\bBRIDGE / ')([\w.-]*\w)`)
	builds = regexp.MustCompile(`'(?:[\w-]+/)*([\w-]+\.c)'`)
)

// TestEveryCFileIsTested fails for a C file whose programs no tests/*.py
// names, unless it is in the list above. It reads the text only: it cannot tell
// how much of a file a test covers, or whether CI runs that test.
// Run it with -count=1: Go does not see that files outside w4w/ have changed.
func TestEveryCFileIsTested(t *testing.T) {
	root := filepath.Join("..", "..", "..")
	script, err := os.ReadFile(filepath.Join(root, "bridge-wm", "build.sh"))
	if err != nil {
		t.Skip("no bridge-wm beside this source")
	}
	sources := map[string][]string{} // program -> the names of its C files
	for _, m := range program.FindAllStringSubmatch(strings.ReplaceAll(string(script), "\\\n", " "), -1) {
		sources[m[1]] = append(sources[m[1]], source.FindAllString(m[2], -1)...)
	}

	tested := map[string]bool{} // the name of a C file; no two have the same
	tests, _ := filepath.Glob(filepath.Join(root, "tests", "*.py"))
	for _, test := range tests {
		text, err := os.ReadFile(test)
		if err != nil {
			t.Fatal(err)
		}
		for _, m := range runs.FindAllStringSubmatch(string(text), -1) {
			for _, name := range sources[m[1]] {
				tested[name] = true
			}
		}
		for _, m := range builds.FindAllStringSubmatch(string(text), -1) {
			tested[m[1]] = true
		}
	}

	found := map[string]bool{}
	err = filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		file, _ := filepath.Rel(root, path)
		if entry.IsDir() {
			if file != "." && strings.HasPrefix(file, ".") || slices.Contains([]string{"tests", "localres", "runtime", "build", "vendor"}, file) {
				return fs.SkipDir
			}
			return nil
		}
		if filepath.Ext(file) != ".c" {
			return nil
		}
		found[file] = true
		switch listed := slices.Contains(untested, file); {
		case !listed && !tested[entry.Name()]:
			t.Errorf("no tests/*.py runs %s: write a test, or add it to the list in w4w/internal/ctests", file)
		case listed && tested[entry.Name()]:
			t.Errorf("%s has a test now: remove it from the list in w4w/internal/ctests", file)
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	for _, file := range untested {
		if !found[file] {
			t.Errorf("%s is in the list in w4w/internal/ctests, but there is no such file", file)
		}
	}
}
