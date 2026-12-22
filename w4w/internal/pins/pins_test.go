package pins

import (
	"os"
	"path/filepath"
	"testing"
)

// A used program with a Japanese name: reg query's output is Shift_JIS.
func TestUsedInShiftJIS(t *testing.T) {
	for _, c := range []struct {
		name, output string
		want         bool
	}{
		{"used", `    HRZR_EHACVQY:%pfvqy2%\\\203\201\203\202.yax    REG_BINARY    00\n`, true},
		{"not used", `    HRZR_PGYFRFFVBA    REG_BINARY    00\n`, false},
	} {
		wine := filepath.Join(t.TempDir(), "wine")
		if err := os.WriteFile(wine, []byte("#!/bin/sh\nprintf '"+escape(c.output)+"'\n"), 0o755); err != nil {
			t.Fatal(err)
		}
		if got := used(os.Environ(), wine); got != c.want {
			t.Errorf("%s: used = %v", c.name, got)
		}
	}
}

// A prefix without the key: regedit, which would wait for an answer, is not run.
func TestRecentPinsWithoutKey(t *testing.T) {
	dir := t.TempDir()
	wine, ran := filepath.Join(dir, "wine"), filepath.Join(dir, "regedit-ran")
	script := "#!/bin/sh\n[ \"$1\" = reg ] && exit 1\ntouch '" + ran + "'\n"
	if err := os.WriteFile(wine, []byte(script), 0o755); err != nil {
		t.Fatal(err)
	}
	if pins, stood := recentPins(os.Environ(), wine); pins != nil || stood {
		t.Errorf("recentPins = %q, %v", pins, stood)
	}
	if _, err := os.Stat(ran); err == nil {
		t.Error("regedit ran")
	}
}

// escape doubles the percent signs for printf(1).
func escape(s string) string {
	var out []byte
	for i := 0; i < len(s); i++ {
		if s[i] == '%' {
			out = append(out, '%')
		}
		out = append(out, s[i])
	}
	return string(out)
}
