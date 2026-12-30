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
