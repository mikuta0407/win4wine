package winerun

import (
	"os"
	"testing"
)

func TestLeaveSession(t *testing.T) {
	for name, value := range map[string]string{"WIN4WINE_SHELL": "win2k", "WIN4WINE_FOLDER_SHELL": "x",
		"WINEDLLOVERRIDES": "explorer=b", "WIN4WINE_PROGRESS": "1", "WIN4WINE_EXTERNAL_SHELL": "1"} {
		t.Setenv(name, value)
	}
	LeaveSession()
	for _, name := range []string{"WIN4WINE_SHELL", "WIN4WINE_FOLDER_SHELL", "WINEDLLOVERRIDES", "WIN4WINE_EXTERNAL_SHELL"} {
		if _, ok := os.LookupEnv(name); ok {
			t.Errorf("%s is still set", name)
		}
	}
	if os.Getenv("WIN4WINE_PROGRESS") != "1" {
		t.Error("WIN4WINE_PROGRESS is gone")
	}
	// Outside a session the user's own settings stay.
	t.Setenv("WINEDLLOVERRIDES", "mscoree=")
	LeaveSession()
	if os.Getenv("WINEDLLOVERRIDES") != "mscoree=" {
		t.Error("the user's WINEDLLOVERRIDES is gone")
	}
}
