package media

import (
	"encoding/xml"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"strings"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pe"
)

// Controls is the version of the Common Controls 6 that only SP3 has. `w4w create`
// looks for exactly this one: XP's taskbar and toolbars need it.
const Controls = "6.0.2600.5512"

// sp3Build is the last part of SP3's file versions (6.0.2900.5512). SP3's updates count on
// from there; SP2 and its updates stay below (2180, 3xxx).
const sp3Build = 5512

// FileVersion is the file version in the version resource of the PE file PATH
// (VS_FIXEDFILEINFO), such as 6.0.2900.5512. No code is read or run.
func FileVersion(path string) (version [4]uint16, err error) {
	defer func() {
		if r := recover(); r != nil { // a read outside the file (package pe)
			err = fmt.Errorf("%s: damaged PE file", path)
		}
	}()
	langs, err := ResourceLanguages(path, RTVersion)
	if err != nil {
		return version, err
	}
	for _, lang := range langs {
		payloads, err := ResourcePayloads(path, RTVersion, lang)
		if err != nil {
			return version, err
		}
		for _, p := range payloads {
			for at := 0; at+16 <= len(p.Data); at += 4 {
				if pe.U32(p.Data, at) == 0xFEEF04BD {
					high, low := pe.U32(p.Data, at+8), pe.U32(p.Data, at+12)
					return [4]uint16{uint16(high >> 16), uint16(high), uint16(low >> 16), uint16(low)}, nil
				}
			}
		}
	}
	return version, fmt.Errorf("%s: no file version", path)
}

// windowsOf names the Windows that a file of XP's shell with this version is from,
// and whether that is XP with SP3.
func windowsOf(v [4]uint16) (string, bool) {
	switch {
	case v[0] == 6 && v[1] == 0 && v[2] == 2900 && v[3] >= sp3Build:
		return "Windows XP with Service Pack 3", true
	case v[0] == 6 && v[1] == 0 && v[2] == 2900:
		return "Windows XP with Service Pack 2", false
	case v[0] == 6 && v[1] == 0 && v[2] == 2800:
		return "Windows XP with Service Pack 1", false
	case v[0] == 6 && v[1] == 0 && v[2] == 2600:
		return "Windows XP without a service pack", false
	case v[0] == 6 && v[1] == 0 && v[2] == 3790:
		return "Windows Server 2003 or Windows XP x64 Edition", false
	}
	return "not Windows XP", false
}

// CheckShell fails unless both files are from XP with SP3. A file that is not there
// fails too; WHAT names the place that the files are from.
func CheckShell(what, explorer, shell32 string) error {
	for _, path := range []string{explorer, shell32} {
		if info, err := os.Stat(path); err != nil || !info.Mode().IsRegular() {
			return exit.Fail("No Windows XP in %s: %s is missing.\n"+
				"win4wine needs Windows XP Professional with Service Pack 3 (x86).", what, filepath.Base(path))
		}
		v, err := FileVersion(path)
		if err != nil {
			return err
		}
		if name, ok := windowsOf(v); !ok {
			return exit.Fail("Wrong Windows in %s: %s (%s has version %d.%d.%d.%d).\n"+
				"win4wine needs Windows XP Professional with Service Pack 3 (x86), version 6.0.2900.%d.",
				what, name, filepath.Base(path), v[0], v[1], v[2], v[3], sp3Build)
		}
	}
	return nil
}

// CheckControls fails unless the extraction ASSETS has SP3's Common Controls 6.
func CheckControls(assets string) error {
	found := false
	filepath.WalkDir(filepath.Join(assets, "sxs"), func(p string, d fs.DirEntry, err error) error {
		if err != nil || d.IsDir() || d.Name() != "controls.man" {
			return nil
		}
		data, err := os.ReadFile(p)
		if err != nil {
			return nil
		}
		var manifest struct {
			Identity struct {
				Name    string `xml:"name,attr"`
				Version string `xml:"version,attr"`
				Arch    string `xml:"processorArchitecture,attr"`
			} `xml:"assemblyIdentity"`
		}
		if xml.Unmarshal(data, &manifest) != nil {
			return nil
		}
		id := manifest.Identity
		if _, err := os.Stat(filepath.Join(filepath.Dir(p), "comctl32.dll")); err == nil && id.Version == Controls &&
			id.Arch == "x86" && strings.EqualFold(id.Name, "Microsoft.Windows.Common-Controls") {
			found = true
			return fs.SkipAll
		}
		return nil
	})
	if !found {
		return exit.Fail("The XP files in %s lack Service Pack 3's Common Controls (comctl32.dll %s).\n"+
			"win4wine needs an unchanged Windows XP Professional with Service Pack 3 (x86).", assets, Controls)
	}
	return nil
}

// Check fails unless PATH, w4w extract's output or an XP prefix made from one, is
// from XP with SP3.
func Check(path string) error {
	xp := filepath.Join(path, "drive_c/xp")
	if _, err := os.Stat(xp); err == nil {
		return CheckShell(path, filepath.Join(xp, "xp-explorer.exe"), filepath.Join(xp, "native/shell32.dll"))
	}
	if err := CheckShell(path, filepath.Join(path, "windows/explorer.exe"), filepath.Join(path, "system32/shell32.dll")); err != nil {
		return err
	}
	return CheckControls(path)
}
