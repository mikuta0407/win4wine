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
