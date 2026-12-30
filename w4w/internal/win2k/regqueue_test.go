package win2k

import (
	"strings"
	"testing"
)

func TestRegQueue(t *testing.T) {
	var q regQueue
	add := func(want bool, args ...string) {
		t.Helper()
		if got := q.add(append([]string{"reg"}, args...)); got != want {
			t.Errorf("%q: %v", args, got)
		}
	}
	add(true, "add", `HKCU\A`, "/v", `C:\x "y"`, "/t", "REG_SZ", "/d", `C:\z`, "/f")
	add(true, "add", `HKLM\Software\B`, "/ve", "/t", "REG_DWORD", "/d", "0x10", "/f", "/reg:32")
	add(true, "add", `HKLM\Software\B`, "/v", "n", "/t", "REG_DWORD", "/d", "10", "/f", "/reg:64")
	add(true, "add", `HKCR\.c`, "/ve", "/t", "REG_EXPAND_SZ", "/d", "%a", "/f", "/reg:32")
	if len(q.batches) != 1 {
		t.Fatalf("%d batches", len(q.batches))
	}
	want64 := "[HKEY_CURRENT_USER\\A]\r\n\"C:\\\\x \\\"y\\\"\"=\"C:\\\\z\"\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\B]\r\n\"n\"=dword:0000000a\r\n\r\n"
	if got := q.batches[0].text64.String(); got != want64 {
		t.Errorf("%q", got)
	}
	if got := q.batches[0].text32.String(); !strings.Contains(got, "@=dword:00000010") || !strings.Contains(got, "@=hex(2):25,00,61,00,00,00") {
		t.Errorf("%q", got)
	}
	// A key that both views share keeps the order.
	add(true, "add", `HKCR\.c\d`, "/ve", "/d", "x", "/f")
	if len(q.batches) != 2 {
		t.Errorf("%d batches", len(q.batches))
	}
	add(true, "add", `HKCU\E`, "/f")
	if got := q.batches[1].text64.String(); !strings.HasSuffix(got, "[HKEY_CURRENT_USER\\E]\r\n@=\"\"\r\n\r\n") {
		t.Errorf("%q", got)
	}
	// Deleting a value makes no key.
	add(false, "delete", `HKCU\None`, "/v", "x", "/f")
	add(true, "delete", `HKCU\A`, "/v", "x", "/f")
	add(true, "delete", `HKCU\A`, "/f")
	add(false, "delete", `HKCU\A`, "/v", "x", "/f")
	add(false, "query", `HKCU\A`)
	add(false, "add", `HKCU\A`, "/v", "x", "/t", "REG_QWORD", "/d", "1", "/f")
}
