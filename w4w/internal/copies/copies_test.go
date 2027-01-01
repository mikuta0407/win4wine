// Package copies checks the parts of this checkout that are written twice.
package copies

import (
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// The copies that have to stay equal. To add one, add it here. ITEM finds what
// is compared, in the part of each file that BLOCK matches: its groups, in any order.
// Run it with -count=1: Go does not see that files outside w4w/ have changed.
var copies = []struct{ name, a, b, block, item string }{
	{
		"the libraries of a session on Debian", "scripts/setup.sh", "Dockerfile",
		`(?s)libx11-6 .*?gstreamer1\.0-libav\s`,
		`(lib\S*?[0-9]|gstreamer1\.0-[a-z-]+)(?:t64)?\s`,
	},
	{
		"the accounts that Windows shows", "session/account-root.c", "xp-explorer/helpers/linuxaccounts.c",
		`(?s).*`,
		`#define (FIRST_UID|LAST_UID|SHARING_SHELL) (\S+)`,
	},
}

func TestCopies(t *testing.T) {
	root := filepath.Join("..", "..", "..")
	if _, err := os.Stat(filepath.Join(root, "scripts", "setup.sh")); err != nil {
		t.Skip("no checkout around this source")
	}
	for _, c := range copies {
		items := func(file string) (found []string) {
			text, err := os.ReadFile(filepath.Join(root, file))
			if err != nil {
				t.Fatal(err)
			}
			block := regexp.MustCompile(c.block).FindString(string(text))
			for _, match := range regexp.MustCompile(c.item).FindAllStringSubmatch(block, -1) {
				found = append(found, strings.Join(match[1:], " "))
			}
			if found == nil {
				t.Fatalf("%s: not found in %s", c.name, file)
			}
			return found
		}
		a, b := items(c.a), items(c.b)
		for _, side := range []struct {
			has, lacks   string
			items, other []string
		}{{c.a, c.b, a, b}, {c.b, c.a, b, a}} {
			for _, item := range side.items {
				if !slices.Contains(side.other, item) {
					t.Errorf("%s: %s has %q, %s does not", c.name, side.has, item, side.lacks)
				}
			}
		}
	}
}
