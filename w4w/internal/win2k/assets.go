package win2k

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"unicode/utf8"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/xputil"
)

func isMediaName(part string) bool {
	return len(part) == 5 && strings.EqualFold(part, "media") && utf8.ValidString(part)
}

// requiredMediaPaths is required_media_paths: the sound and desktop assets
// from the extract's manifest. The extractor records every file it produced
// in manifest.json, a list of {"name", "source", "sha256"} objects whose
// name is the asset-relative path. The media group is flat, just as
// stage_components() places it. Membership is not derived from directory
// contents: that would hide partial loss. An inventory without a nonempty,
// usable media subset is not evidence of a complete extract.
func requiredMediaPaths(assets string) []string {
	inventory := filepath.Join(assets, "manifest.json")
	paths, err := mediaInventory(assets, inventory)
	if err != nil {
		panic(exit.Fail("Required media inventory cannot be read or is invalid: %s\n  %s\nThe extract and prefix cannot be declared complete.",
			inventory, err))
	}
	return paths
}

func mediaInventory(assets, inventory string) ([]string, error) {
	list, err := jsonfile.Load[[]struct{ Name string }](inventory)
	if err != nil {
		return nil, err
	}
	var media, desktop []string
	for _, entry := range list {
		name := entry.Name
		// Check the inventory's path syntax before selecting its media
		// entries, so malformed paths cannot silently hide a media member.
		parts := strings.Split(name, "/")
		bad := name == "" || strings.ContainsAny(name, "\\:\x00")
		for _, part := range parts {
			if part == "" || part == "." || part == ".." {
				bad = true
			}
		}
		if bad {
			return nil, fmt.Errorf("invalid asset-relative inventory path: %q", name)
		}
		if isMediaName(parts[0]) {
			if parts[0] != "media" || len(parts) != 2 {
				return nil, fmt.Errorf("expected media/<filename>: %q", name)
			}
			media = append(media, assets+"/"+name)
		} else if parts[0] == "desktop" {
			if !(len(parts) == 2 && parts[1] == "patterns.json") &&
				(len(parts) != 3 || (parts[1] != "bitmaps" && parts[1] != "wallpaper")) {
				return nil, fmt.Errorf("invalid desktop asset path: %q", name)
			}
			desktop = append(desktop, assets+"/"+name)
		}
	}
	if len(media) == 0 {
		return nil, errors.New("manifest contains no media/<filename> entries")
	}
	return unique(append(media, desktop...)), nil
}

// unique is list(dict.fromkeys(items)).
func unique(items []string) []string {
	seen := map[string]bool{}
	var out []string
	for _, item := range items {
		if !seen[item] {
			seen[item] = true
			out = append(out, item)
		}
	}
	return out
}

var appInfs = []string{"mplayer2.inf", "intl.inf", "layout.inf", "font.inf"}

// requiredAssetPaths is required_asset_paths: every asset the product names
// as its own (H59): the shell and applet modules, the component lists the
// stage places, the fonts, the Program Files set and the media set.
// Optional content is never named in these lists. With DEST (not ""),
// the corresponding installed locations instead; extract metadata has no
// installed counterpart.
func requiredAssetPaths(assets, dest string) []string {
	assets = filepath.Clean(assets)
	paths := []string{assets + "/media.json", assets + "/windows/explorer.exe",
		assets + "/resources/user32.dll", assets + "/windows/welcome.exe",
		assets + "/system32-com/comexp.msc"}
	media, _ := jsonfile.Load[jsonfile.Object](assets + "/media.json")
	language := media["lang"]
	if version, _ := media["extract_version"].(float64); version >= 31 {
		paths = append(paths, assets+"/resources/setupapi.dll")
	}
	for _, name := range fontFiles {
		if lang, ok := language.(string); ok && lang == "en" && slices.Contains(japaneseFonts, name) {
			continue
		}
		paths = append(paths, assets+"/fonts/"+name)
	}
	for _, stem := range cpls {
		paths = append(paths, assets+"/cpl/"+stem+".cpl")
	}
	paths = append(paths, assets+"/cpl/logon.scr")
	for _, group := range [][]string{shellDlls, extraDlls, cplDlls, panelDlls, printerDlls, classDlls} {
		for _, name := range group {
			paths = append(paths, assets+"/system32/"+name+".dll")
		}
	}
	for _, group := range [][]string{appFiles, wmpFiles, companionFiles, cplFiles, menuResourceDlls, appInfs} {
		for _, name := range group {
			paths = append(paths, assets+"/system32/"+name)
		}
	}
	for _, g := range pfFiles {
		for _, name := range g.Names {
			paths = append(paths, assets+"/program-files/"+g.Sub+"/"+name)
		}
	}
	paths = append(paths, requiredMediaPaths(assets)...)
	if dest == "" {
		return paths
	}
	root := filepath.Join(dest, "drive_c")
	var installed []string
	for _, path := range paths {
		relative := strings.TrimPrefix(path, assets+"/")
		parts := strings.Split(relative, "/")
		group, rest := parts[0], parts[1:]
		if group == "media.json" || relative == "desktop/patterns.json" {
			continue
		}
		var target string
		switch {
		case relative == "windows/explorer.exe":
			target = root + "/win2k/w2k-explorer.exe"
		case relative == "resources/user32.dll":
			target = root + "/win2k/res/user32-win2k.dll"
		case relative == "resources/setupapi.dll":
			target = root + "/win2k/res/setupapi-win2k.dll"
		case relative == "cpl/sysdm.cpl":
			target = root + "/win2k/native/sysdm.cpl"
		case group == "desktop":
			target = root + "/windows"
			if rest[0] == "wallpaper" {
				target += "/Web/Wallpaper"
			}
			target += "/" + rest[1]
		case group == "system32" && slices.Contains(appInfs, rest[0]):
			target = root + "/windows/inf/" + rest[0]
		default:
			directory, ok := map[string]string{
				"windows":       "windows",
				"fonts":         "windows/Fonts",
				"cpl":           "windows/syswow64",
				"system32":      "windows/syswow64",
				"system32-com":  "windows/syswow64/Com",
				"media":         "windows/Media",
				"program-files": "Program Files",
			}[group]
			if !ok {
				panic(fmt.Errorf("unknown: %q", group))
			}
			target = root + "/" + directory + "/" + strings.Join(rest, "/")
		}
		installed = append(installed, target)
	}
	return installed
}

// checkAssets is check_assets: refuse to treat a prefix as complete when a
// required asset is absent (H59). With DEST (not ""), the required files
// must be present as files at their installed locations inside the prefix.
func checkAssets(assets, dest string) {
	paths := requiredAssetPaths(assets, dest)
	var missing []string
	destRoot := ""
	if dest != "" {
		destRoot = files.Resolve(dest)
	}
	for _, path := range paths {
		present := files.IsFile(path)
		if dest != "" {
			// A link out of the prefix is not an installed asset.
			r := files.Resolve(path)
			if !(r == destRoot || destRoot == "/" || strings.HasPrefix(r, destRoot+"/")) {
				present = false
			}
		}
		if !present {
			missing = append(missing, path)
		}
	}
	if len(missing) > 0 {
		reason := "Required assets are missing from the asset set; the extract is incomplete and the prefix is not complete:"
		if dest != "" {
			reason = "Required assets are missing from their prefix destinations; the prefix is not complete:"
		}
		var lines []string
		for _, path := range unique(missing) {
			lines = append(lines, "  "+path)
		}
		panic(exit.Fail("%s", reason+"\n"+strings.Join(lines, "\n")))
	}
}

// stageComponents is stage_components: place the component files a
// genuine install has beyond the shell itself: the full font set, the
// programs the Start menu names in the system directory and in Program
// Files, the Getting Started program in the windows directory and the
// Component Services console in the system directory's Com folder. The
// program files are content-compared copies, so a prefix created before a
// file was added gains it on a later stage; the fonts follow the
// seeded-record discipline.
func stageComponents(dest, assets string) {
	assets = filepath.Clean(assets)
	root := filepath.Join(dest, "drive_c")
	// The pointer schemes' cursor files (the Accessibility component's copy
	// into the windows directory's Cursors folder); the Mouse dialog lists
	// the schemes from the registry (win2k_defaults).
	cursors := assets + "/cursors"
	if files.IsDir(cursors) {
		mkdirs(filepath.Join(root, "windows/Cursors"))
		for _, path := range files.List(cursors) {
			target := filepath.Join(root, "windows/Cursors", filepath.Base(path))
			if files.IsFile(path) && !(files.IsFile(target) && samefile.Same(path, target)) {
				files.Copy(path, target)
			}
		}
	}
	// Icons only: the programs of these names are Wine's.
	for source, target := range map[string]string{"mshtml.dll": "mshtml-win2k.dll", "iexplore.exe": "iexplore-win2k.exe",
		"quartz.dll": "quartz-win2k.dll"} {
		if source = assets + "/resources/" + source; files.IsFile(source) {
			place(source, filepath.Join(root, "win2k/res", target))
		}
	}
	// Older extracts can still start the shell. An updated extract restores
	// the genuine class icons without replacing Wine's SetupAPI module.
	if setupapi := assets + "/resources/setupapi.dll"; files.IsFile(setupapi) {
		target := filepath.Join(root, "win2k/res/setupapi-win2k.dll")
		if !files.IsFile(target) || !samefile.Same(setupapi, target) {
			mkdirs(filepath.Dir(target))
			files.Copy(setupapi, target)
		}
	}
	stageFonts(dest, assets, root)
	type job struct{ source, target string }
	var jobs []job
	for _, group := range [][]string{appFiles, optionalAppFiles, wmpFiles, companionFiles} {
		for _, name := range group {
			jobs = append(jobs, job{assets + "/system32/" + name, root + "/windows/syswow64/" + name})
		}
	}
	for _, name := range appInfs {
		jobs = append(jobs, job{assets + "/system32/" + name, root + "/windows/inf/" + name})
	}
	// The sound set of a genuine install lives in the windows directory's
	// Media folder; the extract's media group is the whole set, so it is
	// placed by directory rather than by name list.
	if mediaDir := assets + "/media"; files.IsDir(mediaDir) {
		for _, path := range files.List(mediaDir) {
			if files.IsFile(path) {
				jobs = append(jobs, job{path, root + "/windows/Media/" + filepath.Base(path)})
			}
		}
	}
	jobs = append(jobs, job{assets + "/windows/welcome.exe", root + "/windows/welcome.exe"})
	stageDesktopWallpaper(dest, assets)
	jobs = append(jobs, job{assets + "/system32-com/comexp.msc", root + "/windows/syswow64/Com/comexp.msc"})
	for _, g := range pfFiles {
		for _, name := range g.Names {
			jobs = append(jobs, job{assets + "/program-files/" + g.Sub + "/" + name, root + "/Program Files/" + g.Sub + "/" + name})
		}
	}
	for _, j := range jobs {
		if !files.IsFile(j.source) {
			continue
		}
		if files.IsFile(j.target) && samefile.Same(j.source, j.target) {
			continue
		}
		mkdirs(filepath.Dir(j.target))
		files.Copy(j.source, j.target)
	}
	must(xputil.StageHelp(assets+"/help", root))
	// Register the folder as the shell namespace implemented by occache.dll.
	dpf := filepath.Join(root, "windows/Downloaded Program Files")
	mkdirs(dpf)
	installDefaultINI(filepath.Join(dpf, "desktop.ini"), shellClassInfo(iniPair{"CLSID", activexCacheFolder}))
}

// stageFonts is stage_components()'s fonts. They are user-managed content
// (the Fonts folder adds and removes them), so they follow the
// seeded-record discipline of shortcuts() (H58): a font the user deleted
// is not placed again, and one they replaced is left alone. The record
// (.w2k-seeded-fonts) holds each font's content hash as seeded, so a font
// whose content the product itself changes in a later extract is still
// updated -- but only into a copy that still holds the seeded content. A
// font file already present when the record began is marked found: and
// treated as the user's own from then on.
func stageFonts(dest, assets, root string) {
	record := filepath.Join(dest, ".w2k-seeded-fonts")
	seeded := map[string]string{}
	recordBroken := false
	if files.IsFile(record) {
		data, err := os.ReadFile(record)
		var lines []string
		if err != nil || !utf8.Valid(data) {
			// As with the shortcuts record: an unreadable record is not an
			// empty one. Skip the fonts this pass and keep the record
			// untouched, rather than resurrecting fonts the user deleted.
			recordBroken = true
			fmt.Println("WARNING: the seeded-fonts record cannot be read; fonts are left as they are")
		} else {
			lines = textenc.Lines(textenc.Universal(string(data)))
		}
		for _, line := range lines {
			name, value, _ := strings.Cut(line, " ")
			digest := value
			if strings.HasPrefix(value, "found:") {
				digest = value[6:]
			}
			if len(digest) == 32 && strings.Trim(digest, "0123456789abcdef") == "" {
				seeded[name] = value
			}
		}
	}
	fontsDir := filepath.Join(root, "windows/Fonts")
	if !recordBroken {
		for _, name := range fontFiles {
			source := assets + "/fonts/" + name
			if !files.IsFile(source) {
				continue
			}
			digest := md5File(source)
			target := filepath.Join(fontsDir, name)
			entry, ok := seeded[name]
			if ok && strings.HasPrefix(entry, "found:") {
				// A file that was already there when the record began is
				// treated as the user's own: never copied over, never
				// restored.
				continue
			}
			if ok {
				if !files.IsFile(target) {
					// Seeded before and now gone: the user's deletion stands.
					continue
				}
				if entry == digest {
					continue
				}
				if md5File(target) != entry {
					// The product changed the font, but the file in place is
					// not the seeded copy: the user's replacement, and it
					// stays.
					continue
				}
			} else if files.IsFile(target) {
				// Already there when the record began, whatever its content:
				// it is the user's own (found:), never a seeded copy the
				// product may later update over.
				seeded[name] = "found:" + md5File(target)
				continue
			}
			mkdirs(fontsDir)
			files.Copy(source, target)
			seeded[name] = digest
		}
		var names []string
		for name := range seeded {
			names = append(names, name)
		}
		var b strings.Builder
		for _, name := range slices.Sorted(slices.Values(names)) {
			b.WriteString(name + " " + seeded[name] + "\n")
		}
		replaceText(record, b.String())
	}
}

// healApplets is heal_applets: place applets and their support files on
// both create and stage. Prefixes created before the control panel applets
// were staged lack them in the system directory; and a wineboot update
// plants Wine's own copies of the applets Wine also ships, so heal by
// content, into the system directory and into the native stash
// place_files() restores from.
func healApplets(dest, assets string) {
	assets = filepath.Clean(assets)
	var applets []string
	for _, stem := range cpls {
		applets = append(applets, stem+".cpl")
	}
	applets = append(applets, "logon.scr")
	var modules []string
	for _, name := range moduleStems() {
		modules = append(modules, name+".dll")
	}
	for _, h := range []struct {
		names []string
		sub   string
	}{{applets, "cpl"}, {screenSavers, "screensavers"}, {modules, "system32"}} {
		for _, name := range h.names {
			source := assets + "/" + h.sub + "/" + name
			if !files.IsFile(source) {
				continue
			}
			for _, target := range []string{
				filepath.Join(dest, "drive_c/windows/syswow64", name),
				filepath.Join(dest, "drive_c/win2k/native", name),
			} {
				if !files.IsFile(target) || !samefile.Same(source, target) {
					mkdirs(filepath.Dir(target))
					files.Copy(source, target)
				}
			}
		}
	}
	// The applets' plain support files (CPL_FILES) belong only in the
	// system directory; they are not loaded as modules, so there is no
	// native stash copy for place_files() to restore.
	for _, name := range append(append([]string{}, cplFiles...), menuResourceDlls...) {
		source := assets + "/system32/" + name
		if !files.IsFile(source) {
			continue
		}
		target := filepath.Join(dest, "drive_c/windows/syswow64", name)
		if !files.IsFile(target) || !samefile.Same(source, target) {
			mkdirs(filepath.Dir(target))
			files.Copy(source, target)
		}
	}
}

// stageDesktopWallpaper is stage_desktop_wallpaper.
func stageDesktopWallpaper(dest, assets string) {
	windows := filepath.Join(dest, "drive_c/windows")
	for _, g := range [][2]string{{"bitmaps", windows}, {"wallpaper", filepath.Join(windows, "Web/Wallpaper")}} {
		for _, source := range files.Glob(filepath.Join(assets, "desktop", g[0]), "*") {
			target := filepath.Join(g[1], filepath.Base(source))
			if files.IsFile(source) && !files.Exists(target) {
				mkdirs(g[1])
				place(source, target)
			}
		}
	}
}
