package win2k

import (
	"strings"
	"testing"
)

const testHive = `[AddReg]
HKCR,".txt","",0x00000002,"txtfile"
HKCR,".txt\ShellNew","NullFile",0x00000002,""
HKCR,"txtfile","",0x00000000,"%TEXT_DOCUMENT%"
HKCR,"txtfile\shell\open\command","",0x00020002,"%SystemRoot%\system32\NOTEPAD.EXE %1"
HKCR,".ini","",0x00000000,"inifile"
HKCR,"inifile\DefaultIcon","",0x00020002,"%SystemRoot%\System32\shell32.dll,-151"
HKCR,"inifile\shell\open\command","",0x00020002,"%SystemRoot%\System32\NOTEPAD.EXE %1"
HKCR,".log","",0x00000002,"txtfile"
HKCR,".ttf","",0x00000002,"ttffile"
HKCR,"ttffile\shell\open\command","",0x00020002,"%SystemRoot%\System32\fontview.exe %1"
HKCR,"Unknown\shell\openas\command","",0x00020002,"%SystemRoot%\system32\rundll32.exe %SystemRoot%\system32\shell32.dll,OpenAs_RunDLL %1"
HKCR,".wav","",0x00000002,"SoundRec"
HKCR,"SoundRec\shell\record\command","",0x00000002,"sndrec32.exe ""%L"""
[Strings]
TEXT_DOCUMENT="テキスト ドキュメント"
`

const testHTML = `[RegPNG]
AddReg=PNG.Inst
[PNG.Inst]
HKCR,".png",,,"pngfile"
HKCR,"pngfile",,,"%PNG_IMAGE%"
HKCR,"pngfile\shell\open\command",,,"""%IEXPLORE%"" -nohome"
HKCR,"pngfile\shell\open\ddeexec",,,"""file:%%1"",,-1,,,,,"
HKCR,"pngfile\DefaultIcon",,,"%IEXPLORE%,9"
[Strings]
PNG_IMAGE="PNG Image"
`

const testPresent = `REGEDIT4

[HKEY_CLASSES_ROOT\.ini]
@="inifile"

[HKEY_CLASSES_ROOT\inifile\shell\open\command]
@="mine"

[HKEY_CLASSES_ROOT\txtfile]
@="Text Document"

[HKEY_CLASSES_ROOT\inifile]
@="My settings"

[HKEY_CLASSES_ROOT\.log]
@="Other.Log"

[HKEY_CLASSES_ROOT\.mp3]
@="Other.Player"
`

func TestTypesText(t *testing.T) {
	text := typesText(testHive, testHTML, testPresent, "ja")
	for _, want := range []string{
		"[HKEY_CLASSES_ROOT\\.txt]\r\n@=\"txtfile\"", `[HKEY_CLASSES_ROOT\.txt\ShellNew]`, `@="テキスト ドキュメント"`,
		`[HKEY_CLASSES_ROOT\inifile\DefaultIcon]`, `[HKEY_CLASSES_ROOT\.ttf]`,
		`@="C:\\win2k\\res\\iexplore-win2k.exe,9"`,
		"[HKEY_CLASSES_ROOT\\pngfile\\shell\\open\\command]\r\n" + `@="\"C:\\windows\\system32\\winebrowser.exe\" \"%1\""`,
		`[HKEY_CLASSES_ROOT\SoundRec\shell\record\command]`, `mplayer2.exe\" /Play \"%L\""`, "ビットマップ イメージ",
		`[HKEY_CLASSES_ROOT\Unknown\shell\openas\command]`,
	} {
		if !strings.Contains(text, want) {
			t.Errorf("no %q", want)
		}
	}
	// What the prefix has stays, and nothing starts a program that is not there.
	for _, no := range []string{`\.log]`, `\.mp3]`, `inifile\shell`, `ttffile\shell`, "ddeexec", "-nohome"} {
		if strings.Contains(text, no) {
			t.Errorf("%q in %s", no, text)
		}
	}
	// A second time adds nothing.
	if again := typesText(testHive, testHTML, testPresent+strings.TrimPrefix(text, regHeader), "ja"); again != regHeader {
		t.Errorf("again: %q", again)
	}
}
