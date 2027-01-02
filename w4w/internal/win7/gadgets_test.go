package win7

import (
	"strings"
	"testing"
)

func crlf(text string) string { return strings.ReplaceAll(text, "\n", "\r\n") }

// What the prefix has stays; what is added can be taken away again.
func TestGadgetAdditions(t *testing.T) {
	known := knownKeys{}
	known.read(`WINE REGISTRY Version 2

[Software\\Classes\\CLSID\\{HAD}\\InprocServer32] 1
@="wine.dll"

[Software\\Classes\\MIME\\Database\\Content Type\\image/png] 1
"Extension"=".png"

[Software\\Microsoft\\Windows] 1
"a\"b"="1"
`, "HKEY_LOCAL_MACHINE")
	sidebar := regSections(crlf(`Windows Registry Editor Version 5.00

[HKEY_CLASSES_ROOT\.gadget]
@="Windows.gadget"

[HKEY_CLASSES_ROOT\.gadget\shell\open]
@="x"

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows]
"A\"B"="2"
"new"=hex:01,\
  02

[HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\WDI]
"Level"=dword:00000004
`))
	engine := regSections(crlf(`[HKEY_CLASSES_ROOT\CLSID\{had}\InprocServer32]
@="ms.dll"

[HKEY_CLASSES_ROOT\CLSID\{had}\Other]
@="ms"

[HKEY_CLASSES_ROOT\CLSID\{NEW}]
@="new"

[HKEY_CLASSES_ROOT\CLSID\{NEW}\InprocServer32]
@="ms.dll"

[HKEY_CLASSES_ROOT\.htm]
@="htmlfile"

[HKEY_CLASSES_ROOT\htmlfile]
@="page"

[HKEY_CLASSES_ROOT\MIME\Database\Content Type\image/png]
"Extension"=".PNG"
"Image Filter CLSID"="{F}"

[HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Internet Explorer]
"Version"="8"

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Internet Settings\Lockdown_Zones\0\]
"1001"=dword:00000001
`))
	add, remove := additions(known, sidebar, engine)
	if want := crlf(`[HKEY_CLASSES_ROOT\.gadget]
@="Windows.gadget"

[HKEY_CLASSES_ROOT\.gadget\shell\open]
@="x"

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows]
"new"=hex:01,\
  02

[HKEY_CLASSES_ROOT\CLSID\{NEW}]
@="new"

[HKEY_CLASSES_ROOT\CLSID\{NEW}\InprocServer32]
@="ms.dll"

[HKEY_CLASSES_ROOT\MIME\Database\Content Type\image/png]
"Image Filter CLSID"="{F}"

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Internet Settings\Lockdown_Zones\0]
"1001"=dword:00000001

`); add != want {
		t.Errorf("add:\n%s", add)
	}
	if want := crlf(`[-HKEY_CLASSES_ROOT\.gadget]

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows]
"new"=-

[-HKEY_CLASSES_ROOT\CLSID\{NEW}]

[HKEY_CLASSES_ROOT\MIME\Database\Content Type\image/png]
"Image Filter CLSID"=-

[-HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion]

`); remove != want {
		t.Errorf("remove:\n%s", remove)
	}
}
