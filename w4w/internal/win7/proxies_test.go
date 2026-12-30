package win7

import (
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"

	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/testkit"
	"win4wine/w4w/internal/textenc"
)

// proxies(): Windows 7's interface proxies and the in-process servers of
// its DLLs' classes registered again after a Wine update. A stand-in wine
// records the .reg files.

const proxyRegistry = "Windows Registry Editor Version 5.00\r\n\r\n" +
	"[HKEY_CLASSES_ROOT\\Interface\\{000214E2-0000-0000-C000-000000000046}\\]\r\n@=\"IShellBrowser\"\r\n\r\n" +
	"[HKEY_CLASSES_ROOT\\Interface\\{000214E2-0000-0000-C000-000000000046}\\ProxyStubClsid32\\]\r\n" +
	"@=\"" + proxyClsid + "\"\r\n\r\n" +
	"[HKEY_CLASSES_ROOT\\Interface\\{000214E3-0000-0000-C000-000000000046}\\ProxyStubClsid32]\r\n" +
	"@=\"" + proxyClsid + "\"\r\n\r\n" +
	// Another proxy DLL's interface stays as it is.
	"[HKEY_CLASSES_ROOT\\Interface\\{00000001-0000-0000-C000-000000000046}\\ProxyStubClsid32\\]\r\n" +
	"@=\"{00000320-0000-0000-C000-000000000046}\"\r\n\r\n"

// shell32Value is %SystemRoot%\system32\shell32.dll as hex(2).
func shell32Value() string {
	var parts []string
	for _, b := range textenc.UTF16LEBytes("%SystemRoot%\\system32\\shell32.dll\x00") {
		parts = append(parts, fmt.Sprintf("%02x", b))
	}
	return "hex(2):" + strings.Join(parts, ",")
}

func classes() string {
	return "[HKEY_CLASSES_ROOT\\CLSID\\{9ac9fbe1-e0a2-4ad6-b4ee-e212013ea917}\\InProcServer32]\r\n" +
		"@=" + shell32Value() + "\r\n\"ThreadingModel\"=\"Both\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\CLSID\\{2227A280-3AEA-1069-A2DE-08002B30309D}\\InProcServer32\\]\r\n" +
		"@=\"C:\\\\Windows\\\\system32\\\\prnfldr.dll\"\r\n\"ThreadingModel\"=\"Apartment\"\r\n\r\n" +
		// A DLL that is not extracted keeps Wine's registration.
		"[HKEY_CLASSES_ROOT\\CLSID\\{807C1E6C-1D00-453f-B920-B61BB7CDD997}\\InProcServer32]\r\n" +
		"@=\"%SystemRoot%\\\\system32\\\\ieframe.dll\"\r\n\"ThreadingModel\"=\"Apartment\"\r\n\r\n" +
		// Nor the proxies' class, which the prefix renames.
		"[HKEY_CLASSES_ROOT\\CLSID\\" + proxyClsid + "\\InProcServer32]\r\n" +
		"@=\"C:\\\\Windows\\\\system32\\\\actxprxy.dll\"\r\n\"ThreadingModel\"=\"Both\"\r\n\r\n"
}

func recorder(t *testing.T) (*prefix, *testkit.Wine, string) {
	t.Helper()
	wine := testkit.Install(t, t.TempDir())
	p := &prefix{Prefix: shellprefix.Prefix{Path: t.TempDir(), Wine: wine.Path, Lang: "en",
		Env: wine.Env("PATH=" + os.Getenv("PATH"))}, live: true}
	return p, wine, t.TempDir()
}

func writeFile(t *testing.T, path string, data []byte) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0o777); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, data, 0o666); err != nil {
		t.Fatal(err)
	}
}

// registered are the programs run and the .reg files they were given.
func registered(t *testing.T, wine *testkit.Wine) (programs, texts []string) {
	t.Helper()
	for _, call := range wine.Calls(t) {
		programs = append(programs, call.Args[0])
		texts = append(texts, textenc.UTF16Replace(call.File))
	}
	return programs, texts
}

func TestProxiesBothViews(t *testing.T) {
	p, wine, assets := recorder(t)
	writeFile(t, filepath.Join(assets, "registry.reg"), textenc.UTF16Bytes(proxyRegistry))
	writeFile(t, filepath.Join(assets, "registry-wow64.reg"),
		textenc.UTF16Bytes(strings.ReplaceAll(proxyRegistry, "000214E3", "000214E5")))
	p.proxies(assets)
	programs, texts := registered(t, wine)
	if !reflect.DeepEqual(programs, []string{"regedit", `C:\windows\syswow64\regedit.exe`}) {
		t.Fatalf("programs %q", programs)
	}
	for i, other := range []string{"000214E3", "000214E5"} {
		text := texts[i]
		if !strings.HasPrefix(text, "Windows Registry Editor Version 5.00") {
			t.Errorf("starts %q", text)
		}
		for _, iid := range []string{"000214E2", other} {
			want := "[HKEY_CLASSES_ROOT\\Interface\\{" + iid + "-0000-0000-C000-000000000046}\\ProxyStubClsid32]" +
				"\r\n@=\"" + proxyClsid + "\""
			if !strings.Contains(text, want) {
				t.Errorf("%d: no %s", i, iid)
			}
		}
		if strings.Contains(text, "00000001-0000") {
			t.Errorf("%d: another DLL's interface", i)
		}
	}
	if strings.Contains(texts[0], "000214E5") {
		t.Error("the 32-bit view's interface in the 64-bit one")
	}
}

func TestProxiesUTF8AndMissing(t *testing.T) {
	p, wine, assets := recorder(t)
	writeFile(t, filepath.Join(assets, "registry.reg"), []byte(proxyRegistry))
	p.proxies(assets)
	_, texts := registered(t, wine)
	if len(texts) != 1 || !strings.Contains(texts[0], "000214E3") {
		t.Errorf("%q", texts)
	}
}

func TestProxiesClassServers(t *testing.T) {
	p, wine, assets := recorder(t)
	for _, name := range []string{"system32/shell32.dll", "system32/actxprxy.dll", "devices/prnfldr.dll"} {
		writeFile(t, filepath.Join(assets, name), []byte("MZ"))
	}
	writeFile(t, filepath.Join(assets, "registry.reg"), textenc.UTF16Bytes(proxyRegistry))
	writeFile(t, filepath.Join(assets, "registry-devices.reg"),
		textenc.UTF16Bytes("Windows Registry Editor Version 5.00\r\n\r\n"+classes()))
	p.proxies(assets)
	_, texts := registered(t, wine)
	if len(texts) != 1 {
		t.Fatalf("%d .reg files", len(texts))
	}
	text := texts[0]
	for _, want := range []string{"000214E3",
		"[HKEY_CLASSES_ROOT\\CLSID\\{9ac9fbe1-e0a2-4ad6-b4ee-e212013ea917}\\InProcServer32]\r\n" +
			"@=" + shell32Value() + "\r\n\"ThreadingModel\"=\"Both\"",
		"{2227A280-3AEA-1069-A2DE-08002B30309D}\\InProcServer32]\r\n@=\"C:\\\\Windows\\\\system32\\\\prnfldr.dll\""} {
		if !strings.Contains(text, want) {
			t.Errorf("no %q", want)
		}
	}
	for _, unwanted := range []string{"807C1E6C", "CLSID\\" + proxyClsid} {
		if strings.Contains(text, unwanted) {
			t.Errorf("has %q", unwanted)
		}
	}
}

func TestProxiesNothingToRegister(t *testing.T) {
	p, wine, assets := recorder(t)
	writeFile(t, filepath.Join(assets, "registry.reg"), textenc.UTF16Bytes("Windows Registry Editor Version 5.00\r\n"))
	p.proxies(assets)
	if calls := wine.Calls(t); len(calls) != 0 {
		t.Errorf("%q", calls)
	}
}

func TestRegStringShell32(t *testing.T) {
	if got := regString(shell32Value()); got != `%SystemRoot%\system32\shell32.dll` {
		t.Errorf("%q", got)
	}
	if got := regString(`"C:\\a\\b.dll"`); got != `C:\a\b.dll` {
		t.Errorf("%q", got)
	}
}

// What Wine's shell32 and wine.inf write over comes back, but not the class servers.
func TestRestoreClasses(t *testing.T) {
	p, wine, assets := recorder(t)
	const bin = `[HKEY_CLASSES_ROOT\CLSID\{645FF040-5081-101B-9F08-00AA002F954E}`
	writeFile(t, filepath.Join(assets, "registry.reg"), textenc.UTF16Bytes(strings.Join([]string{
		"Windows Registry Editor Version 5.00", "", bin + "]", `@="Recycle Bin"`, "", bin + `\InProcServer32]`, `@="shell32.dll"`, "",
		bin + `\ShellFolder]`, `"Attributes"=hex:40,01,00,20`, "", `[HKEY_CLASSES_ROOT\Folder\ShellNew\Config]`, `"IsFolder"=""`, "",
		`[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Explorer\FolderDescriptions\{82A74AEB-AEB4-465C-A014-D097EE346D63}]`,
		`"ParsingName"="::{21EC2020-3AEA-1069-A2DD-08002B30309D}"`, "",
		`[HKEY_CLASSES_ROOT\Folder\shell]`, `@="open"`, ""}, "\r\n")))
	p.restoreClasses(assets)
	_, texts := registered(t, wine)
	if len(texts) != 1 {
		t.Fatalf("%q", texts)
	}
	for _, want := range []string{`@="Recycle Bin"`, "hex:40,01,00,20", `"IsFolder"`, `"ParsingName"="::{21EC2020`} {
		if !strings.Contains(texts[0], want) {
			t.Errorf("no %s in %q", want, texts[0])
		}
	}
	for _, other := range []string{"InProcServer32", `"open"`} {
		if strings.Contains(texts[0], other) {
			t.Errorf("%s in %q", other, texts[0])
		}
	}
}
