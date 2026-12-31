package xpprefix

import (
	"os"
	"path/filepath"
	"slices"
	"testing"
)

func TestCopySounds(t *testing.T) {
	source, target := t.TempDir(), t.TempDir()
	write := func(dir, name, text string) {
		t.Helper()
		if err := os.WriteFile(filepath.Join(dir, name), []byte(text), 0o666); err != nil {
			t.Fatal(err)
		}
	}
	names := func() []string {
		t.Helper()
		entries, err := os.ReadDir(target)
		if err != nil {
			t.Fatal(err)
		}
		var found []string
		for _, e := range entries {
			found = append(found, e.Name())
		}
		slices.Sort(found)
		return found
	}
	// The bytes of 电话.wav and 关机.wav in GBK, as Latin-1, and names that are right.
	const phone, off = "\u00b5\u00e7\u00bb\u00b0.wav", "\u00b9\u00d8\u00bb\u00fa.wav"
	for _, name := range []string{phone, off, "ding.wav", "注销.wav"} {
		write(source, name, "sound "+name)
	}
	write(target, phone, "sound "+phone)    // an earlier version's
	write(target, off, "the user's own")    // not the extracted file
	write(target, "mine.wav", "the user's") // nothing of XP's
	copySounds(source, target, true)
	want := []string{"ding.wav", "mine.wav", off, "关机.wav", "注销.wav", "电话.wav"}
	slices.Sort(want)
	if got := names(); !slices.Equal(got, want) {
		t.Errorf("sounds %q, want %q", got, want)
	}
	if data, _ := os.ReadFile(filepath.Join(target, "电话.wav")); string(data) != "sound "+phone {
		t.Errorf("电话.wav is %q", data)
	}
	// Any other XP keeps the names, also accented ones.
	source, target = t.TempDir(), t.TempDir()
	write(source, "Töne.wav", "a")
	copySounds(source, target, false)
	if got := names(); !slices.Equal(got, []string{"Töne.wav"}) {
		t.Errorf("sounds %q of another language", got)
	}
	copySounds(filepath.Join(source, "none"), target, true)
}
