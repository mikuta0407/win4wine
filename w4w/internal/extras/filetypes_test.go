package extras

import (
	"strings"
	"testing"
)

// A batch file runs: its class gets XP's commands, as far as the prefix has none.
func TestBatchFileCommands(t *testing.T) {
	const inf = "[Version]\r\nSignature=\"$Windows NT$\"\r\n[DefaultInstall]\r\nAddReg=a\r\n[a]\r\n" +
		"HKCR,\".bat\",\"\",0x00000002,\"batfile\"\r\n" +
		"HKCR,\"batfile\",\"\",0x00000002,\"MS-DOS Batch File\"\r\n" +
		"HKCR,\"batfile\\shell\\open\\command\",\"\",0x00000002,\"\"\"%1\"\" %*\"\r\n" +
		"HKCR,\"batfile\\shell\\edit\\command\",\"\",0x00000002,\"NOTEPAD.EXE %1\"\r\n" +
		"HKCR,\"batfile\\shell\\print\\command\",\"\",0x00000002,\"NOTEPAD.EXE /p %1\"\r\n"
	open := "[HKEY_CLASSES_ROOT\\batfile\\shell\\open\\command]\r\n@=\"\\\"%1\\\" %*\"\r\n"
	got := fileTypesText(inf, "", "Windows Registry Editor Version 5.00\r\n")
	if !strings.Contains(got, open) || !strings.Contains(got, `[HKEY_CLASSES_ROOT\batfile\shell\edit\command]`) {
		t.Errorf("no commands in\n%s", got)
	}
	if strings.Contains(got, `\print\`) {
		t.Errorf("print in\n%s", got)
	}
	// The user's own stays.
	got = fileTypesText(inf, "", "Windows Registry Editor Version 5.00\r\n\r\n[HKEY_CLASSES_ROOT\\batfile\\shell\\open\\command]\r\n@=\"mine\"\r\n")
	if strings.Contains(got, `\open\`) {
		t.Errorf("open is replaced in\n%s", got)
	}
}

// A class that Wine names in English gets XP's name; another name stays.
func TestTypeNames(t *testing.T) {
	const inf = "[AddReg]\r\nHKCR,\"exefile\",\"\",0x00000002,\"%A%\"\r\nHKCR,\"lnkfile\",\"\",0x00000002,\"%B%\"\r\n" +
		"[Strings]\r\nA=\"アプリケーション\"\r\nB=\"ショートカット\"\r\n"
	got := fileTypesText(inf, "", "Windows Registry Editor Version 5.00\r\n\r\n[HKEY_CLASSES_ROOT\\exefile]\r\n@=\"Application\"\r\n\r\n"+
		"[HKEY_CLASSES_ROOT\\lnkfile]\r\n@=\"mine\"\r\n")
	if !strings.Contains(got, "[HKEY_CLASSES_ROOT\\exefile]\r\n@=\"アプリケーション\"\r\n") || strings.Contains(got, "lnkfile") {
		t.Error(got)
	}
}

// Music opens with Windows Media Player, unless the user chose another program.
func TestMediaTypes(t *testing.T) {
	const head = "Windows Registry Editor Version 5.00\r\n\r\n"
	got := mediaTypesText(head + "[HKEY_CLASSES_ROOT\\.mp3]\r\n\"PerceivedType\"=\"audio\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\.wma]\r\n@=\"wma_auto_file\"\r\n")
	for _, want := range []string{"[HKEY_CLASSES_ROOT\\.mp3]\r\n@=\"mp3file\"", `[HKEY_CLASSES_ROOT\mp3file\shell\play\command]`,
		`wmplayer.exe\" /Play \"%L\""`} {
		if !strings.Contains(got, want) {
			t.Errorf("no %s in\n%s", want, got)
		}
	}
	if strings.Contains(got, `\.wma]`) {
		t.Errorf(".wma changed in\n%s", got)
	}
	// A second time adds nothing.
	if again := mediaTypesText(got); strings.Contains(again, "mp3") {
		t.Errorf("again: %s", again)
	}
}
