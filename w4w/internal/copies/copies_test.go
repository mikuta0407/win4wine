// Package copies checks the parts of this checkout that are written in more
// than one place, such as in C and in Go.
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
// is compared: its groups, in any order and any number of times. BLOCK, when
// there is one, is the part of each file to look in.
// Run it with -count=1: Go does not see that files outside w4w/ have changed.
var copies = []struct {
	name, block, item string
	files             []string
}{
	{
		name:  "a session's libraries on Debian",
		block: `(?s)libx11-6 .*?librsvg2-common\s`,
		item:  `(lib\S*?[0-9]|gstreamer1\.0-[a-z-]+)(?:t64)?\s`,
		files: []string{"scripts/setup.sh", "Dockerfile"},
	},
	{
		name:  "wlroots and libsfdo, built into labwc",
		item:  `fallback(?:-for)?=(wlroots[^"\s]*)`,
		files: []string{"wayland/build.sh", "nix/labwc.nix"},
	},
	{
		name:  "the version of Go",
		item:  `(?m)^(?:go |\s+go-version: ')([0-9.]+)`,
		files: []string{"w4w/go.mod", ".github/workflows/go.yml"},
	},
	{
		name:  "the accounts that Windows shows",
		item:  `#define (FIRST_UID|LAST_UID|SHARING_SHELL) (\S+)`,
		files: []string{"session/account-root.c", "xp-explorer/helpers/linuxaccounts.c"},
	},
	{
		name:  "the errors of account changes",
		item:  `\b(MEMBER_NOT_IN_ALIAS|MEMBER_IN_ALIAS|BAD_USERNAME|PASSWORD_TOO_SHORT) = (\d+)`,
		files: []string{"session/account-root.c", "session/account.c"},
	},
	{
		name:  "the root helper for accounts",
		item:  `"/?(usr/local/libexec/win4wine-account)"`,
		files: []string{"session/account-root.c", "session/account.c", "session/account-setup.c"},
	},
	{
		name:  "the root helper for the network",
		item:  `"/?(usr/local/libexec/win4wine-network)"`,
		files: []string{"session/network-root.c", "session/settings.c", "session/account-setup.c"},
	},
	{
		name:  "the root helper for win4wine Settings",
		item:  `"/?(usr/local/libexec/win4wine-setup-root)"`,
		files: []string{"w4w/internal/setuptool/setuptool.go", "session/account-setup.c"},
	},
	{
		name:  "the shells' sessions",
		item:  `"(\w+-shell)"`,
		files: []string{"session/setup-root.c", "w4w/internal/setuptool/setuptool.go", "nix/module.nix"},
	},
	{
		name:  "the shells' settings files",
		item:  `["=]((?:\w+-)?session\.json)\b`,
		files: []string{"session/shells.c", "w4w/internal/setuptool/setuptool.go", "nix/module.nix", "scripts/setup.sh"},
	},
	{
		name:  "the login screen's session",
		item:  `[" ](/etc/win4wine/login-session)\b`,
		files: []string{"session/setup-root.c", "greeter/ldm.c", "greeter/install.sh", "w4w/internal/setuptool/setuptool.go"},
	},
	{
		name:  "the login screen's LightDM settings",
		item:  `["=](/etc/lightdm/lightdm\.conf\.d/[\w.-]+)`,
		files: []string{"session/setup-root.c", "greeter/install.sh", "w4w/internal/setuptool/setuptool.go"},
	},
	{
		name:  "the folder of the Linux applications in a prefix",
		item:  `(?:STATE|linuxAppsDir +=) "(drive_c/[^"]+)"`,
		files: []string{"session/linux-apps.c", "session/shell-verbs.c", "w4w/internal/shared/layout.go"},
	},
	{
		name:  "the same folder as Windows sees it",
		item:  `"(C:\\\\xp\\\\linux-\w+)`,
		files: []string{"session/linux-apps.c", "session/shell-verbs.c", "bridge-wm/proxy.c", "xp-explorer/helpers/linuxrun.c"},
	},
	{
		name:  "the classes of linuxcols.dll, linuxrun.dll and linuxscroll.dll",
		item:  `(?i)\bLINUX_?(?:TERMINAL|RUN|SCROLL) (?:= )?"(\{[^"]+)"`,
		files: []string{"session/shell-verbs.c", "w4w/internal/extras/extras.go"},
	},
	{
		name:  "the folder of Samba's user shares",
		item:  `"(?:Z:)?[/\\]+var[/\\]+lib[/\\]+samba[/\\]+([^"]+)"`,
		files: []string{"session/smb-share.c", "w4w/internal/sharerights/sharerights.go", "xp-explorer/helpers/linuxshare.c"},
	},
	{
		name:  "the attribute of Wine's access lists",
		item:  `(?:DACL XATTR_USER_PREFIX "|"user\.)([^"]*dacl)"`,
		files: []string{"session/smb-share.c", "w4w/internal/winedacl/winedacl.go", "w4w/internal/daclbackup/daclbackup.go", "wine/patches/win7-shell/server-external-stored-dacl.patch"},
	},
}

func TestCopies(t *testing.T) {
	root := filepath.Join("..", "..", "..")
	if _, err := os.Stat(filepath.Join(root, "scripts", "setup.sh")); err != nil {
		t.Skip("no checkout around this source")
	}
	for _, c := range copies {
		t.Run(c.name, func(t *testing.T) {
			var first []string
			for i, file := range c.files {
				data, err := os.ReadFile(filepath.Join(root, file))
				if err != nil {
					t.Fatal(err)
				}
				text := regexp.MustCompile(c.block).FindString(string(data))
				if c.block == "" {
					text = string(data)
				}
				var items []string
				for _, match := range regexp.MustCompile(c.item).FindAllStringSubmatch(text, -1) {
					items = append(items, strings.Join(match[1:], " "))
				}
				if items == nil {
					t.Fatalf("not found in %s", file)
				}
				if i == 0 {
					first = items
				}
				lacks(t, c.files[0], first, file, items)
				lacks(t, file, items, c.files[0], first)
			}
		})
	}
}

// lacks reports the items of file A that are not in file B.
func lacks(t *testing.T, a string, has []string, b string, other []string) {
	for _, item := range has {
		if !slices.Contains(other, item) {
			t.Errorf("%s has %q, %s does not", a, item, b)
		}
	}
}
