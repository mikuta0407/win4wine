package patchstate

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Patch detection on overlapping revisions and retained local edits: 18
// patches that each change the first line of code.c.

func contents(number int) string {
	return fmt.Sprintf("revision=%d\n", number) + strings.Repeat("unchanged\n", 30) + "local=original\n"
}

// revisionPatch is the unified diff from revision NUMBER-1 to NUMBER.
func revisionPatch(number int) string {
	return fmt.Sprintf("--- a/code.c\n+++ b/code.c\n@@ -1,4 +1,4 @@\n-revision=%d\n+revision=%d\n", number-1, number) +
		strings.Repeat(" unchanged\n", 3)
}

// equal is whether A and B have the same names (nil and empty alike).
func equal(a, b []string) bool {
	return strings.Join(a, "\n") == strings.Join(b, "\n") && len(a) == len(b)
}

func write(t *testing.T, path, text string) {
	t.Helper()
	if err := os.WriteFile(path, []byte(text), 0o666); err != nil {
		t.Fatal(err)
	}
}

func read(t *testing.T, path string) string {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	return string(data)
}

func exercise(t *testing.T, applied int, custom, conflict bool) {
	t.Helper()
	if _, err := exec.LookPath("git"); err != nil {
		t.Skip("no git")
	}
	root := t.TempDir()
	source, patches := filepath.Join(root, "source"), filepath.Join(root, "patches")
	for _, dir := range []string{source, patches} {
		if err := os.Mkdir(dir, 0o777); err != nil {
			t.Fatal(err)
		}
	}
	var names []string
	for number := 1; number <= 18; number++ {
		name := fmt.Sprintf("%04d.patch", number)
		names = append(names, name)
		write(t, filepath.Join(patches, name), revisionPatch(number))
	}
	series := strings.Join(names, "\n") + "\n"
	original := contents(applied)
	if custom {
		original = strings.Replace(original, "local=original", "local=retained", 1)
	}
	target := filepath.Join(source, "code.c")
	conflictFile := filepath.Join(source, "late.c")
	if conflict {
		// Earlier missing patches are valid; a late, independent hunk
		// conflicts. Preflight must prevent applying those earlier ones.
		write(t, conflictFile, "local conflicting edit\n")
		write(t, filepath.Join(patches, "0019.patch"), "--- a/late.c\n+++ b/late.c\n@@ -1 +1 @@\n-original\n+patched\n")
		series += "0019.patch\n"
	}
	write(t, filepath.Join(patches, "series"), series)
	write(t, target, original)
	if conflict {
		if _, err := EnsureSeries(source, patches, true); err == nil {
			t.Fatal("no error")
		}
		if read(t, target) != original || read(t, conflictFile) != "local conflicting edit\n" {
			t.Error("the source was changed")
		}
		return
	}
	missing, err := EnsureSeries(source, patches, false)
	if err != nil {
		t.Fatal(err)
	}
	if want := names[applied:]; !equal(missing, want) {
		t.Errorf("missing %q, want %q", missing, want)
	}
	if read(t, target) != original {
		t.Error("changed without apply")
	}
	missing, err = EnsureSeries(source, patches, true)
	if err != nil {
		t.Fatal(err)
	}
	if want := names[applied:]; !equal(missing, want) {
		t.Errorf("applied %q, want %q", missing, want)
	}
	expected := contents(18)
	if custom {
		expected = strings.Replace(expected, "local=original", "local=retained", 1)
	}
	if got := read(t, target); got != expected {
		t.Errorf("after apply:\n%s", got)
	}
	if missing, err = EnsureSeries(source, patches, true); err != nil || len(missing) != 0 {
		t.Errorf("again: %q, %v", missing, err)
	}
}

func TestFresh(t *testing.T)                         { exercise(t, 0, false, false) }
func TestPartialEleven(t *testing.T)                 { exercise(t, 11, false, false) }
func TestCompleteEighteen(t *testing.T)              { exercise(t, 18, false, false) }
func TestIncrementalSeventeen(t *testing.T)          { exercise(t, 17, false, false) }
func TestRetainsLocalEdit(t *testing.T)              { exercise(t, 17, true, false) }
func TestConflictPreservesActualSource(t *testing.T) { exercise(t, 11, false, true) }
