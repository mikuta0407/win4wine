package shellprefix

import (
	"os"
	"path/filepath"
	"testing"
)

// The values come from the file as it is now, also after Wine saved it.
func TestRegistryValues(t *testing.T) {
	path := filepath.Join(t.TempDir(), "system.reg")
	if len(RegistryValues(path, `Software\\A`)) != 0 {
		t.Fatal("FAIL values from a missing file")
	}
	save := func(value string) { // as wineserver does
		if err := os.WriteFile(path+".tmp", []byte("WINE REGISTRY Version 2\n\n[Software\\\\A] 1\n#time=1\n\"One\"=\""+value+"\"\n\n[Software\\\\AB] 1\n\"Two\"=dword:00000002\n"), 0o666); err != nil {
			t.Fatal(err)
		}
		if err := os.Rename(path+".tmp", path); err != nil {
			t.Fatal(err)
		}
	}
	for _, value := range []string{"x", "y", "z"} {
		save(value)
		for i := 0; i < 2; i++ {
			got := RegistryValues(path, `Software\\A`)
			if len(got) != 1 || got["One"] != `"`+value+`"` {
				t.Fatalf("FAIL %q: %v", value, got)
			}
			got["One"] = "changed by the caller"
		}
	}
	if got := RegistryValues(path, `Software\\AB`); len(got) != 1 || got["Two"] != "dword:00000002" {
		t.Fatalf("FAIL the other key: %v", got)
	}
	if err := os.Remove(path); err != nil {
		t.Fatal(err)
	}
	if len(RegistryValues(path, `Software\\A`)) != 0 {
		t.Fatal("FAIL values from a removed file")
	}
}

func TestOtherLocale(t *testing.T) {
	for _, c := range []struct {
		session string
		want    bool
	}{{"", false}, {"ja_JP.UTF-8", false}, {"ja_JP.utf8", false}, {"en_US.UTF-8", true}, {"C", true}} {
		t.Setenv("WIN4WINE_LOCALE", c.session)
		if got := OtherLocale("ja_JP.UTF-8"); got != c.want {
			t.Errorf("FAIL OtherLocale in %q: %v", c.session, got)
		}
	}
}
