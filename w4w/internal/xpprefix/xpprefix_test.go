package xpprefix

import (
	"strings"
	"testing"
)

// The options of Customize Start Menu are found through SHELL.INF's install
// section, and name XP Explorer's icons.
func TestStartPanelOptions(t *testing.T) {
	inf := strings.Join([]string{
		`[DefaultInstall]`,
		`AddReg = Other, StartPanelOptions`,
		`[Other]`,
		`HKLM,"Software\Test","Value",,"no"`,
		`[StartPanelOptions]`,
		`HKLM,"%REG%\Group","Bitmap",,"%SystemRoot%\explorer.exe,1"`,
		`HKLM,"%REG%\Group\Policy\NoGroup"`,
		`[Strings]`,
		`REG = "Software\Microsoft\Windows\CurrentVersion\Explorer\StartMenu\StartPanel"`,
	}, "\r\n")
	got := startPanelOptions(inf)
	key := `[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Explorer\StartMenu\StartPanel\Group`
	for _, want := range []string{key + `]`, `"Bitmap"="C:\\xp\\xp-explorer.exe,1"`, key + `\Policy\NoGroup]`} {
		if !strings.Contains(got, want) {
			t.Errorf("no %s in\n%s", want, got)
		}
	}
	if strings.Contains(got, `Software\Test`) {
		t.Errorf("another key in\n%s", got)
	}
}
