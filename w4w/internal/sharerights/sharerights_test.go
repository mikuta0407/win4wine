package sharerights

import (
	"bufio"
	"io"
	"os"
	"path/filepath"
	"reflect"
	"sort"
	"strings"
	"testing"
)

// share-rights on a made-up share under a temporary folder. It changes
// modes only there.

type fixture struct {
	share, a, dot, sub, c, elsewhere string
}

func file(t *testing.T, path string, mode os.FileMode) string {
	t.Helper()
	if err := os.WriteFile(path, []byte("x"), 0o600); err != nil {
		t.Fatal(err)
	}
	if err := os.Chmod(path, mode); err != nil {
		t.Fatal(err)
	}
	return path
}

func setup(t *testing.T) *fixture {
	t.Helper()
	temporary, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	f := &fixture{share: filepath.Join(temporary, "Holiday Photos")}
	if err := os.Mkdir(f.share, 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.Chmod(f.share, 0o755); err != nil {
		t.Fatal(err)
	}
	f.a = file(t, filepath.Join(f.share, "a.txt"), 0o600)     // others cannot read it: listed
	file(t, filepath.Join(f.share, "b.txt"), 0o644)           // others can: not listed
	f.dot = file(t, filepath.Join(f.share, ".hidden"), 0o600) // a dot name: left out
	if err := os.Symlink(f.a, filepath.Join(f.share, "link")); err != nil {
		t.Fatal(err) // a symbolic link: left out
	}
	f.sub = filepath.Join(f.share, "sub")
	if err := os.Mkdir(f.sub, 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.Chmod(f.sub, 0o700); err != nil { // others cannot pass it: listed
		t.Fatal(err)
	}
	f.c = file(t, filepath.Join(f.sub, "c.txt"), 0o640) // others cannot read it: listed
	f.elsewhere = file(t, filepath.Join(temporary, "outside.txt"), 0o600)
	return f
}

func (f *fixture) found(uid uint32) []Found {
	found := Unreadable(f.share, uid)
	sort.Slice(found, func(i, j int) bool { return found[i].Path < found[j].Path })
	return found
}

func mode(t *testing.T, path string) os.FileMode {
	t.Helper()
	info, err := os.Lstat(path)
	if err != nil {
		t.Fatal(err)
	}
	return info.Mode().Perm()
}

// run is Main(ARGS) with INPUT as the answers: its status, its output and
// how many times it asked.
func run(t *testing.T, input string, args ...string) (int, string, string, int) {
	t.Helper()
	saved, out, errOut := stdin, os.Stdout, os.Stderr
	stdin = bufio.NewReader(strings.NewReader(input))
	outRead, outWrite, _ := os.Pipe()
	errRead, errWrite, _ := os.Pipe()
	os.Stdout, os.Stderr = outWrite, errWrite
	var stdout, stderr []byte
	done := make(chan bool)
	go func() { stdout, _ = io.ReadAll(outRead); done <- true }()
	go func() { stderr, _ = io.ReadAll(errRead); done <- true }()
	status := Main(args)
	outWrite.Close()
	errWrite.Close()
	<-done
	<-done
	stdin, os.Stdout, os.Stderr = saved, out, errOut
	return status, string(stdout), string(stderr), strings.Count(string(stdout), "? [y/N] ")
}

func TestList(t *testing.T) {
	f := setup(t)
	want := []Found{{f.a, 0o600}, {f.sub, 0o700}, {f.c, 0o640}}
	if got := f.found(uint32(os.Getuid())); !reflect.DeepEqual(got, want) {
		t.Errorf("%v, want %v", got, want)
	}
}

func TestOtherUsersAreLeftOut(t *testing.T) {
	f := setup(t)
	if got := f.found(uint32(os.Getuid()) + 1); len(got) != 0 {
		t.Errorf("%v", got)
	}
}

func TestNoFixChangesNothing(t *testing.T) {
	f := setup(t)
	status, out, _, asked := run(t, "y\n", f.share)
	if status != 0 || asked != 0 {
		t.Errorf("status %d, asked %d times", status, asked)
	}
	if !strings.Contains(out, "3 files and folders that visitors cannot read") {
		t.Errorf("%q", out)
	}
	if mode(t, f.a) != 0o600 {
		t.Error("changed")
	}
}

func TestFixAfterAnAnswer(t *testing.T) {
	f := setup(t)
	if _, _, _, asked := run(t, "y\n", "--fix", f.share); asked != 1 { // once per share
		t.Errorf("asked %d times", asked)
	}
	for path, want := range map[string]os.FileMode{f.a: 0o644, f.c: 0o644, f.sub: 0o755, f.dot: 0o600, f.elsewhere: 0o600} {
		if got := mode(t, path); got != want {
			t.Errorf("%s: %04o, want %04o", path, got, want)
		}
	}
	if got := f.found(uint32(os.Getuid())); len(got) != 0 {
		t.Errorf("still %v", got)
	}
}

func TestNoAnswerChangesNothing(t *testing.T) {
	f := setup(t)
	for _, answer := range []string{"n\n", "\n", "no\n", ""} { // "": end of input
		run(t, answer, "--fix", f.share)
		if mode(t, f.a) != 0o600 {
			t.Fatalf("%q: changed", answer)
		}
	}
}

func TestPrompt(t *testing.T) {
	f := setup(t)
	_, out, _, _ := run(t, "n\n", "--fix", f.share)
	if want := "Let visitors read 3 files and folders in " + f.share + "? [y/N] "; !strings.HasSuffix(out, want) {
		t.Errorf("%q", out)
	}
}

func TestSharesFromTheUsershareFolder(t *testing.T) {
	f := setup(t)
	directory := filepath.Join(filepath.Dir(f.share), "usershares")
	if err := os.Mkdir(directory, 0o777); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(directory, "photos"), []byte("path="+f.share+"\nusershare_acl=S-1-1-0:R\n"), 0o644); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(directory, ":tmpXYZ"), []byte("path=/nowhere\n"), 0o644); err != nil {
		t.Fatal(err)
	}
	if got := Shares(directory); !reflect.DeepEqual(got, []string{f.share}) {
		t.Errorf("%q", got)
	}
}

func TestNotAFolder(t *testing.T) {
	f := setup(t)
	status, _, stderr, _ := run(t, "", f.elsewhere)
	if status != 1 || !strings.Contains(stderr, "not a folder") {
		t.Errorf("status %d, %q", status, stderr)
	}
}
