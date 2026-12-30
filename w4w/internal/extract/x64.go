package extract

import (
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pystr"
)

// XP Professional x64 media. Its AMD64 folder has the 64-bit files, and those
// for both; its I386 folder has the 32-bit modules, each with a W before its
// name (WSHELL32.DL_), for syswow64. The shell is the 32-bit one, so
// x64Media lays them out as 32-bit XP's I386 folder.

// moduleTypes are the extensions, as on the medium (without their last
// letter), of what programs load as code: a 64-bit one is left out.
var moduleTypes = map[string]bool{".dl": true, ".cp": true, ".sc": true, ".oc": true, ".ax": true, ".ts": true,
	".dr": true, ".ac": true}

// resourceModules are 64-bit modules on the medium of which only the resources are used.
var resourceModules = map[string]bool{"blue_ss.dl": true, "home_ss.dl": true, "metal_ss.dl": true}

// mediumKey is a name without its last letter, which is "_" in a compressed file's.
func mediumKey(name string) string {
	l := pystr.Lower(name)
	if l == "" {
		return ""
	}
	return l[:len(l)-1]
}

// child is the folder NAME of DIR in any case, or "".
func child(dir, name string) string {
	for _, p := range IterDir(dir) {
		if IsDir(p) && pystr.Lower(Name(p)) == name {
			return p
		}
	}
	return ""
}

// place links SOURCE as TARGET, or copies it from another file system.
func place(source, target string) {
	if os.Link(source, target) != nil {
		CopyFile(source, target)
	}
}

// x64Media is a folder in ROOT laid out as 32-bit XP's medium when MEDIUM is
// XP x64's, or MEDIUM itself.
func x64Media(root, medium string) string {
	amd64, i386 := child(medium, "amd64"), child(medium, "i386")
	if amd64 == "" || i386 == "" {
		return medium
	}
	wow := map[string]string{} // by mediumKey
	for _, p := range IterDir(i386) {
		if n := Name(p); IsFile(p) && pystr.Lower(n[:1]) == "w" && len(n) > 1 {
			wow[mediumKey(n[1:])] = p
		}
	}
	if wow["explorer.ex"] == "" {
		return medium
	}
	out := filepath.Join(root, "x64")
	folder := filepath.Join(out, "I386")
	MkdirAll(folder)
	taken := map[string]bool{} // by lower-case name
	for _, p := range wow {
		place(p, filepath.Join(folder, Name(p)[1:]))
	}
	var cabinets []string
	for _, dir := range []string{amd64, i386} {
		for _, p := range IterDir(dir) {
			name := Name(p)
			key := mediumKey(name)
			switch {
			case !IsFile(p) || wow[key] != "" || taken[pystr.Lower(name)] || dir == i386 && pystr.Lower(name[:1]) == "w":
			case strings.HasSuffix(pystr.Lower(name), ".cab"):
				if strings.HasPrefix(pystr.Lower(name), "asms") {
					cabinets = append(cabinets, p)
				}
			case moduleTypes[filepath.Ext(key)] && !resourceModules[key]:
			default:
				place(p, filepath.Join(folder, name))
				taken[pystr.Lower(name)] = true
			}
		}
	}
	x64Controls(root, folder, cabinets)
	return out
}

var (
	controlsManifest = regexp.MustCompile(`(?i)^wow64_microsoft\.windows\.common-controls_[0-9a-f]+_6\.0\..*\.manifest$`)
	controlsVersion  = regexp.MustCompile(`version="6\.0\.[0-9.]+"(\s+)processorArchitecture="wow64"`)
)

// x64Controls puts the 32-bit Common Controls 6 of the medium's assemblies
// where 32-bit XP's medium has them. Their manifest gets the version and
// architecture of XP SP3's, whose place in the prefix they take (`w4w create`).
func x64Controls(root, folder string, cabinets []string) {
	stage := filepath.Join(root, "asms")
	Must(os.Mkdir(stage, 0o777))
	for _, cabinet := range cabinets {
		Run("cabextract", "-q", "-d", stage, cabinet)
	}
	var manifests []string
	for _, p := range Files(stage) {
		if controlsManifest.MatchString(Name(p)) {
			manifests = append(manifests, p)
		}
	}
	sort.Strings(manifests)
	for i := len(manifests) - 1; i >= 0; i-- { // the newest first
		data, err := os.ReadFile(manifests[i])
		Must(err)
		text := controlsVersion.ReplaceAllString(string(data), `version="6.0.2600.5512"${1}processorArchitecture="x86"`)
		name := Name(manifests[i])
		assembly := child(stage, pystr.Lower(strings.TrimSuffix(name, filepath.Ext(name))))
		if text == string(data) || assembly == "" {
			continue
		}
		for _, p := range IterDir(assembly) {
			if pystr.Lower(Name(p)) == "comctl32.dll" {
				target := filepath.Join(folder, "ASMS/6000/MSFT/WINDOWS/COMMON/CONTROLS")
				MkdirAll(target)
				CopyFile(p, filepath.Join(target, "COMCTL32.DLL"))
				WriteText(filepath.Join(target, "CONTROLS.MAN"), text)
				return
			}
		}
	}
	panic(exit.Fail("No 32-bit Common Controls 6 on this XP x64 medium"))
}
