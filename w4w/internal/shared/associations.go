package shared

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

// dataHome is XDG_DATA_HOME.
func dataHome() string {
	if dir := os.Getenv("XDG_DATA_HOME"); filepath.IsAbs(dir) {
		return dir
	}
	return filepath.Join(os.Getenv("HOME"), ".local/share")
}

// forgetAssociations removes what Wine's winemenubuilder wrote to DATA, the
// user's Linux desktop, for the prefixes below ROOT: programs for file types
// and protocols, which started another shell's prefix. win4wine no longer runs
// it (winerun.Run). Those of other prefixes (~/.wine) stay.
func forgetAssociations(data, root string) {
	applications, mime := filepath.Join(data, "applications"), filepath.Join(data, "mime")
	found, _ := filepath.Glob(filepath.Join(applications, "wine-*.desktop"))
	removed, types := false, false
	for _, path := range found {
		extension, ofType := strings.CutPrefix(filepath.Base(path), "wine-extension-")
		if !ofType && !strings.HasPrefix(filepath.Base(path), "wine-protocol-") {
			continue
		}
		text, err := os.ReadFile(path)
		if err != nil || !strings.Contains(string(text), `"WINEPREFIX=`+root+"/") || os.Remove(path) != nil {
			continue
		}
		removed = true
		if ofType {
			// The type, where Linux had none for the extension
			extension = strings.TrimSuffix(extension, ".desktop")
			types = os.Remove(filepath.Join(mime, "packages/x-wine-extension-"+extension+".xml")) == nil || types
		}
	}
	// Their caches; without these programs there are none.
	if removed {
		exec.Command("update-desktop-database", applications).Run()
	}
	if types {
		exec.Command("update-mime-database", mime).Run()
	}
}
