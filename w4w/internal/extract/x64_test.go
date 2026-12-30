package extract

import (
	"path/filepath"
	"testing"
)

func TestX64MediaLeavesOthersAlone(t *testing.T) {
	medium := t.TempDir()
	MkdirAll(filepath.Join(medium, "I386"))
	WriteText(filepath.Join(medium, "I386/EXPLORER.EX_"), "")
	if got := x64Media(t.TempDir(), medium); got != medium {
		t.Fatalf("32-bit media: %s", got)
	}
}

func TestMediumNames(t *testing.T) {
	for name, want := range map[string]string{"SHELL32.DL_": "shell32.dl", "Shell32.dll": "shell32.dl", "": ""} {
		if got := mediumKey(name); got != want {
			t.Errorf("mediumKey(%q) = %q, want %q", name, got, want)
		}
	}
	text := controlsVersion.ReplaceAllString(`<assemblyIdentity version="6.0.3790.1830" processorArchitecture="wow64"/>`,
		`version="6.0.2600.5512"${1}processorArchitecture="x86"`)
	if text != `<assemblyIdentity version="6.0.2600.5512" processorArchitecture="x86"/>` {
		t.Error(text)
	}
}
