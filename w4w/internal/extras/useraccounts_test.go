package extras

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// XP's applet goes into the prefix as it is; what does not apply to Linux is
// hidden by a style sheet beside it.
func TestCopyUserAccounts(t *testing.T) {
	assets, prefix := t.TempDir(), t.TempDir()
	applet := []byte("MZ\x00<DIV id=idLaunchKeyring>one</DIV>")
	for path, data := range map[string][]byte{"useraccounts/nusrmgr.cpl": applet, "ie/mshta.exe": nil, "ie/mshtml.dll": nil} {
		must(os.MkdirAll(filepath.Dir(filepath.Join(assets, path)), 0o777))
		must(os.WriteFile(filepath.Join(assets, path), data, 0o666))
	}
	must(os.MkdirAll(filepath.Join(prefix, "drive_c/xp/native"), 0o777))
	copyUserAccounts(assets, prefix)
	got, err := os.ReadFile(filepath.Join(prefix, "drive_c/xp/native/nusrmgr.cpl"))
	must(err)
	if !bytes.Equal(got, applet) {
		t.Errorf("the applet was changed: %q", got)
	}
	style, err := os.ReadFile(filepath.Join(prefix, "drive_c/xp/useraccounts.css"))
	must(err)
	for _, id := range hiddenParts {
		if !strings.Contains(string(style), "#"+id) {
			t.Errorf("%s is not hidden: %q", id, style)
		}
	}
}
