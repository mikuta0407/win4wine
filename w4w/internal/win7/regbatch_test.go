package win7

import (
	"strings"
	"testing"
)

func TestRegistryLines(t *testing.T) {
	for _, c := range []struct{ args, want string }{
		{`reg|add|HKCU\A\B|/v|x|/t|REG_SZ|/d|C:\"q"|/f`, `[HKEY_CURRENT_USER\A\B]|"x"="C:\\\"q\""`},
		{`reg|add|HKLM\A|/v|x|/t|REG_DWORD|/d|3288365271|/f`, `[HKEY_LOCAL_MACHINE\A]|"x"=dword:c40078d7`},
		{`reg|add|HKCR\A|/ve|/t|REG_EXPAND_SZ|/d|%a|/f`, `[HKEY_CLASSES_ROOT\A]|@=hex(2):25,00,61,00,00,00`},
		{`reg|add|HKCR\A|/ve|/d|b|/f|/reg:64`, `[HKEY_CLASSES_ROOT\A]|@="b"`},
		{`reg|delete|HKCU\A|/v|x|/f`, `[HKEY_CURRENT_USER\A]|"x"=-`},
		{`reg|delete|HKCU\A|/f`, `[-HKEY_CURRENT_USER\A]`},
		// these run
		{`reg|add|HKCR\A|/ve|/d|b|/f|/reg:32`, ``},
		{`reg|add|HKCU\A|/v|x|/t|REG_MULTI_SZ|/d|a\0b|/f`, ``},
		{`reg|delete|HKCU|/f`, ``},
		{`regedit|/s|x`, ``},
	} {
		lines, ok := registryLines(strings.Split(c.args, "|"))
		if got := strings.Join(lines, "|"); got != c.want || ok != (c.want != "") {
			t.Errorf("%s: %q, %v", c.args, got, ok)
		}
	}
}
