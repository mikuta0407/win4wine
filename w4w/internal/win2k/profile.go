package win2k

import (
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"unicode/utf8"

	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// iniPair is one key=value line of an INI section.
type iniPair struct{ key, value string }

type iniSection struct {
	name   string
	values []iniPair
}

// iniBytes is ini_bytes: shell settings in the INI format Explorer expects.
func iniBytes(sections []iniSection) []byte {
	var lines []string
	for _, s := range sections {
		lines = append(lines, "["+s.name+"]")
		for _, v := range s.values {
			lines = append(lines, v.key+"="+v.value)
		}
	}
	return []byte(strings.Join(lines, "\r\n") + "\r\n")
}

// picturesINI is pictures_ini(web_view=...).
func picturesINI(webView bool) []byte {
	thumbnails := "{8BEBB290-52D0-11D0-B7F4-00C04FD706EC}"
	web := "{5984FFE0-28D4-11CF-AE66-08002B2E1262}"
	views := iniSection{"ExtShellFolderViews", []iniPair{{"Default", thumbnails}, {thumbnails, thumbnails}}}
	var sections []iniSection
	if webView {
		views.values = append(views.values, iniPair{web, web})
		sections = []iniSection{views, {web, []iniPair{{"WebViewTemplate.NT5", `%WebDir%\ImgView.htt`}}}}
	} else {
		sections = []iniSection{views}
	}
	sections = append(sections, iniSection{".ShellClassInfo", []iniPair{
		{"IconFile", `%SystemRoot%\system32\mydocs.dll`}, {"IconIndex", "-101"}, {"ConfirmFileOp", "0"}}})
	return iniBytes(sections)
}

// shellClassInfo is shell_class_info(**values).
func shellClassInfo(values ...iniPair) []byte {
	return iniBytes([]iniSection{{".ShellClassInfo", values}})
}

var (
	profileINIHistory = shellClassInfo(iniPair{"UICLSID", ieFolderUi}, iniPair{"CLSID", "{FF393560-C2A7-11CF-BFF4-444553540000}"})
	profileINITIF     = shellClassInfo(iniPair{"UICLSID", ieFolderUi})
	profileINIFav     = shellClassInfo(iniPair{"CLSID2", "{1A9BA3A0-143A-11CF-8350-444553540000}"}, iniPair{"ConfirmFileOp", "0"})
	profileINIRecent  = shellClassInfo(iniPair{"IconFile", `%SystemRoot%\system32\shdocvw.dll`},
		iniPair{"IconIndex", "-20785"}, iniPair{"ConfirmFileOp", "0"})
)

type skelEntry struct {
	path   string
	attrib int
}

const (
	hidden = 0x02
	system = 0x04
)

// profileLayout is profile_layout: lay the profiles out the way a Windows
// 2000 install does. Wine's prefix creation gives the user a Vista-era
// profile (C:\users\<name> with AppData\Roaming and AppData\Local,
// C:\users\Public and C:\ProgramData for the common folders). A genuine
// install keeps every profile under Documents and Settings, with
// Application Data and Local Settings inside each profile and the common
// folders under All Users. This plants the shell folder values measured on
// the reference install, creates the genuine skeleton (the folder set of
// the reference's Default User, with its desktop.ini files and DOS
// attributes) and folds the Vista trees into it.
//
// The Programs folder's name is part of this: a Japanese install's is
// プログラム, and unless the Programs values name it, the shell lists the
// folder as a cascading item of its own in the Start menu's top section.
// Personal (create() points it at the user's home) and My Pictures stay.
func (p *prefix) profileLayout() {
	user := winerun.LoginName()
	names := profileFolderNames[p.lang]
	folder := func(english string) string {
		if v, ok := names[english]; ok {
			return v
		}
		return english
	}
	drive := filepath.Join(p.path, "drive_c")
	profiles := filepath.Join(drive, "Documents and Settings")
	userRoot := filepath.Join(profiles, user)
	allUsers := filepath.Join(profiles, "All Users")
	defaultUser := filepath.Join(profiles, "Default User")
	desktop := folder("Desktop")
	startMenu := folder("Start Menu")
	programs := folder("Programs")
	progRoot := startMenu + `\` + programs

	plantINI := func(path string, body []byte) {
		mkdirs(filepath.Dir(path))
		installDefaultINI(path, body)
		if files.IsFile(path) && !files.IsSymlink(path) {
			setDOSAttrib(path, hidden|system)
		}
	}
	accessories := startMenu + "/" + programs + "/" + folder("Accessories")
	makeSkeleton := func(root string, own bool) {
		// (relative path, DOS attributes) pairs, parents first.
		entries := []skelEntry{
			{"Application Data", hidden},
			{"Application Data/Microsoft", 0},
			{"Application Data/Microsoft/IME", 0},
			{"Application Data/Microsoft/Internet Explorer", 0},
			{"Cookies", system},
			{"Favorites", 0},
			{"Local Settings", hidden},
			{"Local Settings/Application Data", hidden},
			{"Local Settings/History", system},
			{"Local Settings/Temp", 0},
			{"Local Settings/Temporary Internet Files", system},
			{"Local Settings/Temporary Internet Files/Content.IE5", 0},
			{"My Documents", 0},
			{"My Documents/My Pictures", 0},
			{"NetHood", hidden},
			{"PrintHood", hidden},
			{"Recent", hidden},
			{"SendTo", hidden},
			{"Templates", hidden},
			{startMenu, 0},
			{startMenu + "/" + programs, 0},
			{accessories, 0},
			{accessories + "/" + folder("Entertainment"), 0},
			{accessories + "/" + folder("System Tools"), 0},
			{accessories + "/" + folder("Accessibility"), 0},
			{startMenu + "/" + programs + "/" + folder("Startup"), 0},
			{desktop, 0},
		}
		if p.lang == "ja" {
			entries = append(entries, skelEntry{"Application Data/Microsoft/IME/IMEJP", 0},
				skelEntry{"Favorites/" + folder("Media"), 0})
		}
		for _, e := range entries {
			target := filepath.Join(root, e.path)
			mkdirs(target)
			if e.attrib != 0 {
				setDOSAttrib(target, e.attrib)
			}
		}
		plantINI(filepath.Join(root, "My Documents/My Pictures/desktop.ini"), picturesINI(true))
		plantINI(filepath.Join(root, "Local Settings/History/desktop.ini"), profileINIHistory)
		plantINI(filepath.Join(root, "Local Settings/Temporary Internet Files/desktop.ini"), profileINITIF)
		if own {
			// What a profile gains at first logon, beyond the Default User
			// template it starts as.
			for _, relative := range []string{"Application Data/Microsoft/Internet Explorer/Quick Launch",
				"Local Settings/Application Data/Microsoft",
				"Local Settings/Application Data/Microsoft/Windows"} {
				mkdirs(filepath.Join(root, relative))
			}
			plantINI(filepath.Join(root, "Favorites/desktop.ini"), profileINIFav)
			plantINI(filepath.Join(root, "Recent/desktop.ini"), profileINIRecent)
		}
	}
	makeSkeleton(defaultUser, false)
	makeSkeleton(userRoot, true)
	// The All Users skeleton (its Start Menu carries the full group set,
	// including the folders only the common profile has: Games,
	// Communications, Administrative Tools).
	for _, e := range []skelEntry{
		{"Application Data", hidden},
		{"Application Data/Microsoft", 0},
		{"Documents", 0},
		{"Documents/DrWatson", 0},
		{"Documents/My Faxes", hidden | system},
		{"Documents/My Faxes/Common Coverpages", 0},
		{"Documents/My Faxes/Received Faxes", 0},
		{"Documents/My Faxes/Sent Faxes", 0},
		{"Favorites", 0},
		{"Templates", hidden},
		{startMenu, 0},
		{startMenu + "/" + programs, 0},
		{accessories, 0},
		{accessories + "/" + folder("Entertainment"), 0},
		{accessories + "/" + folder("Games"), 0},
		{accessories + "/" + folder("System Tools"), 0},
		{accessories + "/" + folder("Accessibility"), 0},
		{accessories + "/" + folder("Communications"), 0},
		{startMenu + "/" + programs + "/" + folder("Startup"), 0},
		{startMenu + "/" + programs + "/" + folder("Administrative Tools"), 0},
		{desktop, 0},
	} {
		target := filepath.Join(allUsers, e.path)
		mkdirs(target)
		if e.attrib != 0 {
			setDOSAttrib(target, e.attrib)
		}
	}

	// The Vista trees Wine's prefix creation made: fold each tree into its
	// genuine counterpart. A file only the Vista tree holds moves across, a
	// file both trees hold with the same content stays as the genuine copy,
	// and directories go once they are empty. A file both trees hold with
	// different content is preserved beside the genuine copy under a
	// .pre-win2k name, never deleted (H57).
	retireTree(filepath.Join(drive, "users"), profiles, allUsers)
	retire(filepath.Join(drive, "ProgramData"), filepath.Join(allUsers, "Application Data"))
	dropVistaFolders(profiles, user)

	explorer := `\Software\Microsoft\Windows\CurrentVersion\Explorer`
	profileList := `HKLM\Software\Microsoft\Windows NT\CurrentVersion\ProfileList`
	// Both views: the 32-bit shell reads the machine keys through the
	// redirected ones, whose Wine defaults otherwise survive.
	for _, view := range []int{32, 64} {
		p.regView(profileList, "ProfilesDirectory", `%SystemDrive%\Documents and Settings`, "REG_EXPAND_SZ", view)
		p.regView(profileList, "AllUsersProfile", "All Users", "REG_SZ", view)
		p.regView(profileList, "DefaultUserProfile", "Default User", "REG_SZ", view)
		for _, stale := range []string{"Public", "ProgramData"} {
			p.runUnchecked("reg", "delete", profileList, "/v", stale, "/f", fmt.Sprintf("/reg:%d", view))
		}
	}
	// The user's shell folders, in the reference's own form: User Shell
	// Folders holds %USERPROFILE%-relative REG_EXPAND_SZ values, Shell
	// Folders the expanded absolutes.
	userValues := [][2]string{
		{"AppData", `Application Data`},
		{"Desktop", desktop},
		{"Favorites", "Favorites"},
		{"NetHood", "NetHood"},
		{"PrintHood", "PrintHood"},
		{"Programs", progRoot},
		{"Recent", "Recent"},
		{"SendTo", "SendTo"},
		{"Start Menu", startMenu},
		{"Startup", progRoot + `\` + folder("Startup")},
		{"Templates", "Templates"},
		{"Local Settings", "Local Settings"},
		{"Local AppData", `Local Settings\Application Data`},
		{"Cache", `Local Settings\Temporary Internet Files`},
		{"Cookies", "Cookies"},
		{"History", `Local Settings\History`},
	}
	userBase := `C:\Documents and Settings\` + user
	for _, view := range []int{32, 64} {
		for _, v := range userValues {
			p.regView("HKCU"+explorer+`\User Shell Folders`, v[0], `%USERPROFILE%\`+v[1], "REG_EXPAND_SZ", view)
			p.regView("HKCU"+explorer+`\Shell Folders`, v[0], userBase+`\`+v[1], "REG_SZ", view)
		}
		p.regView("HKCU"+explorer+`\Shell Folders`, "Administrative Tools",
			userBase+`\`+progRoot+`\`+folder("Administrative Tools"), "REG_SZ", view)
		p.regView("HKCU"+explorer+`\Shell Folders`, "Fonts", `C:\windows\Fonts`, "REG_SZ", view)
	}
	// The common folders likewise, under All Users.
	commonValues := [][2]string{
		{"Common Desktop", desktop},
		{"Common Start Menu", startMenu},
		{"Common Programs", progRoot},
		{"Common Startup", progRoot + `\` + folder("Startup")},
		{"Common AppData", "Application Data"},
		{"Common Templates", "Templates"},
		{"Common Favorites", "Favorites"},
		{"Common Documents", "Documents"},
	}
	commonBase := `C:\Documents and Settings\All Users`
	for _, view := range []int{32, 64} {
		for _, v := range commonValues {
			p.regView("HKLM"+explorer+`\User Shell Folders`, v[0], `%ALLUSERSPROFILE%\`+v[1], "REG_EXPAND_SZ", view)
			p.regView("HKLM"+explorer+`\Shell Folders`, v[0], commonBase+`\`+v[1], "REG_SZ", view)
		}
		p.regView("HKLM"+explorer+`\Shell Folders`, "Common Administrative Tools",
			commonBase+`\`+progRoot+`\`+folder("Administrative Tools"), "REG_SZ", view)
	}
	// The user's TEMP/TMP, in the genuine form: Wine's prefix creation
	// plants absolute AppData paths in HKCU\Environment, which the
	// relocation deletes.
	for _, name := range []string{"TEMP", "TMP"} {
		p.reg(`HKCU\Environment`, name, `%USERPROFILE%\Local Settings\Temp`, "REG_EXPAND_SZ")
	}
	// The session environment, in its persisted form: write the values the
	// boot itself computes once this layout is in place, so the persisted
	// state is already the genuine one.
	volatile := `HKCU\Volatile Environment`
	userProfile := `C:\Documents and Settings\` + user
	p.sz(volatile, "USERPROFILE", userProfile)
	p.sz(volatile, "APPDATA", userProfile+`\Application Data`)
	p.sz(volatile, "ALLUSERSPROFILE", `C:\Documents and Settings\All Users`)
	p.sz(volatile, "HOMEDRIVE", "C:")
	p.sz(volatile, "HOMEPATH", `\`)
	p.runUnchecked("reg", "delete", volatile, "/v", "LOCALAPPDATA", "/f")
	// Wine's Vista-era values in these keys name folders a genuine install
	// does not have; remove them.
	vistaUser := []string{"My Music", "My Videos",
		"{374DE290-123F-4565-9164-39C4925E467B}",
		"{4C5C32FF-BB9D-43B0-B5B4-2D72E54EAAA4}",
		"{56784854-C6CB-462B-8169-88E350ACB882}",
		"{7D1D3A04-DEBB-4115-95CF-2F29DA2920DA}",
		"{A520A1A4-1780-4FF6-BD18-167343C5AF16}",
		"{BFB9D5E0-C6A9-404C-B2B2-AE6DB6AF4968}"}
	vistaCommon := []string{"CommonMusic", "CommonPictures", "CommonVideo"}
	// The Administrative Tools values live only in Shell Folders on a
	// genuine install; Wine plants them in User Shell Folders too, with
	// Vista paths, and a User Shell Folders hit wins over Shell Folders.
	// Delete the User Shell Folders copies.
	for _, view := range []int{32, 64} {
		reg := fmt.Sprintf("/reg:%d", view)
		for _, suffix := range []string{`\User Shell Folders`, `\Shell Folders`} {
			for _, name := range vistaUser {
				p.runUnchecked("reg", "delete", "HKCU"+explorer+suffix, "/v", name, "/f", reg)
			}
			for _, name := range vistaCommon {
				p.runUnchecked("reg", "delete", "HKLM"+explorer+suffix, "/v", name, "/f", reg)
			}
		}
		p.runUnchecked("reg", "delete", "HKCU"+explorer+`\User Shell Folders`, "/v", "Administrative Tools", "/f", reg)
		p.runUnchecked("reg", "delete", "HKLM"+explorer+`\User Shell Folders`, "/v", "Common Administrative Tools", "/f", reg)
	}
}

// The folders that a prefix update of Wine makes in the genuine profiles:
// those whose shell folder values profileLayout deletes (shell32 finds no
// value, so it writes its default and creates the folder), and the ones
// shell32 creates below its default paths whatever is registered
// (%ProgramData%\Microsoft, which is All Users here, and AppData). Parents
// come after what is in them.
var (
	vistaCommonFolders = []string{"Music", "Pictures", "Videos",
		// Wine's ProgramData\Microsoft\Windows\Start Menu, a tree of empty folders
		"Microsoft/Windows/Start Menu/Programs/Administrative Tools", "Microsoft/Windows/Start Menu/Programs",
		"Microsoft/Windows/Start Menu", "Microsoft/Windows", "Microsoft"}
	vistaUserFolders = []string{"Contacts", "Downloads", "Links", "Saved Games", "Searches", "Music", "Videos",
		"AppData/LocalLow", "AppData/Local/Temp", "AppData/Local",
		"AppData/Roaming/Microsoft/Windows/Themes", "AppData/Roaming/Microsoft/Windows",
		"AppData/Roaming/Microsoft", "AppData/Roaming", "AppData"}
)

// dropVistaFolders removes those folders from All Users and from USER's
// profile in PROFILES (Documents and Settings). Only an empty folder goes: one
// that holds anything is the user's and stays, as does a link, whose target
// is theirs. Profiles reached through a link are not this prefix's own (the
// shared prefix has Windows 2000's as links into C:\users, where the other
// shells keep these very folders), so nothing is removed there.
func dropVistaFolders(profiles, user string) {
	if files.IsSymlink(profiles) {
		return
	}
	drop := func(root string, folders []string) {
		if files.IsSymlink(root) || !files.IsDir(root) {
			return
		}
		for _, name := range folders {
			folder := filepath.Join(root, name)
			if files.IsDir(folder) && !files.IsSymlink(folder) && len(files.List(folder)) == 0 {
				os.Remove(folder) // a folder that cannot go stays
			}
		}
	}
	drop(filepath.Join(profiles, "All Users"), vistaCommonFolders)
	drop(filepath.Join(profiles, user), vistaUserFolders)
	// Wine's own "Desktop" beside the Japanese Windows 2000's.
	if files.IsDir(filepath.Join(filepath.Join(profiles, user), "デスクトップ")) {
		drop(filepath.Join(profiles, user), []string{"Desktop"})
	}
}

// retireTree folds C:\users into Documents and Settings: Public into All
// Users, each other profile into the profile of its name.
func retireTree(usersTree, profiles, allUsers string) {
	if !files.IsDir(usersTree) {
		return
	}
	for _, path := range files.List(usersTree) {
		name := filepath.Base(path)
		dest := filepath.Join(profiles, name)
		if name == "Public" {
			dest = allUsers
		}
		retire(filepath.Join(usersTree, name), dest)
	}
	if len(files.List(usersTree)) == 0 {
		must(os.Remove(usersTree))
	}
}

// moveAside preserves ENTRY in DEST under a .pre-win2k name.
func moveAside(entry, dest string) {
	name := filepath.Base(entry)
	aside := filepath.Join(dest, name+".pre-win2k")
	for number := 2; files.Exists(aside) || files.IsSymlink(aside); number++ {
		aside = filepath.Join(dest, fmt.Sprintf("%s.pre-win2k-%d", name, number))
	}
	mkdirs(filepath.Dir(aside))
	must(os.Rename(entry, aside))
}

// retire folds the Vista tree SOURCE into DEST.
func retire(source, dest string) {
	if !files.IsDir(source) {
		return
	}
	for _, path := range files.List(source) {
		name := filepath.Base(path)
		entry := filepath.Join(source, name)
		target := filepath.Join(dest, name)
		// A file that cannot be read is not the same, and is kept.
		same, err := samefile.Check(entry, target)
		switch {
		case files.IsDir(entry) && !files.IsSymlink(entry):
			if files.IsSymlink(target) || (files.Exists(target) && !files.IsDir(target)) {
				// The genuine side holds a link or a file under the
				// directory's name: fold nothing into it, preserve the whole
				// directory beside it.
				moveAside(entry, dest)
			} else {
				retire(entry, target)
			}
		case !files.Exists(target) && !files.IsSymlink(target):
			mkdirs(filepath.Dir(target))
			must(os.Rename(entry, target))
		case err == nil && same && !files.IsSymlink(entry) && !files.IsSymlink(target):
			must(os.Remove(entry))
		default:
			moveAside(entry, dest)
		}
	}
	if len(files.List(source)) == 0 {
		must(os.Remove(source))
	}
}

// quickLaunch is quick_launch: the Quick Launch folder, as Windows 2000's
// user profiles have it. Without it the taskbar's Toolbars menu cannot
// create the Quick Launch toolbar ("Cannot create toolbar").
func quickLaunch(dest string) {
	folder := filepath.Join(dest, "drive_c/Documents and Settings/"+winerun.LoginName()+
		"/Application Data/Microsoft/Internet Explorer/Quick Launch")
	if !files.Exists(folder) && !files.IsSymlink(folder) {
		must(os.MkdirAll(folder, 0o777))
	}
}

// shortcuts plants the setup shortcuts (SHORTCUT_DEFS). A shortcut is
// planted when the product first seeds it and when a later product version
// adds a new one. What has been seeded is recorded in the prefix
// (.w2k-seeded-shortcuts), so a shortcut the user deleted is not planted
// again (H58).
func (p *prefix) shortcuts(assets string) {
	user := winerun.LoginName()
	descriptions, _ := jsonfile.Read(filepath.Join(assets, "media.json"))["shortcut_descriptions"].(jsonfile.Object)
	names := profileFolderNames[p.lang]
	name := func(english string) string {
		if v, ok := names[english]; ok {
			return v
		}
		return english
	}
	profiles := filepath.Join(p.path, "drive_c/Documents and Settings")
	commonMenu := filepath.Join(profiles, "All Users", name("Start Menu"))
	folders := map[string]string{
		"true":  commonMenu,
		"false": filepath.Join(profiles, user, name("Desktop")),
		"ql":    filepath.Join(profiles, user, "Application Data/Microsoft/Internet Explorer/Quick Launch"),
		"smc":   commonMenu,
		"smu":   filepath.Join(profiles, user, name("Start Menu")),
	}
	type job struct {
		dest     string
		content  []byte
		replaces string
	}
	var jobs []job
	for _, spec := range shortcutDefs {
		entry, ok := spec.Names[p.lang]
		if !ok {
			continue
		}
		dest := folders[spec.Common]
		if sub := spec.Sub[p.lang]; sub != "" {
			dest = filepath.Join(dest, strings.ReplaceAll(sub, `\`, "/"))
		}
		description, hasDescription := "", false
		if entry[1] != "" {
			description, hasDescription = descriptions[entry[1]].(string)
		}
		jobs = append(jobs, job{filepath.Join(dest, entry[0]), shortcutBytes(spec, description, hasDescription), spec.Replaces})
	}
	if scf, ok := showDesktopNames[p.lang]; ok {
		jobs = append(jobs, job{filepath.Join(folders["ql"], scf), showDesktopSCF, showDesktopSCFBefore})
	}
	record := filepath.Join(p.path, ".w2k-seeded-shortcuts")
	seeded := map[string]bool{}
	if files.IsFile(record) {
		data, err := os.ReadFile(record)
		if err != nil || !utf8.Valid(data) {
			// A record that exists but cannot be read is not the same as no
			// record: treating it as empty would plant again the shortcuts
			// the user deleted. Skip this pass and keep the record as it is.
			fmt.Println("WARNING: the seeded-shortcuts record cannot be read; shortcuts are left as they are")
			return
		}
		for _, line := range textenc.Lines(textenc.Universal(string(data))) {
			seeded[line] = true
		}
	}
	drive := filepath.Join(p.path, "drive_c")
	for _, j := range jobs {
		key := strings.TrimPrefix(j.dest, drive+"/")
		if files.IsFile(j.dest) {
			// A link an earlier version planted with a target since changed
			// is planted again; any other is the user's.
			if j.replaces != "" {
				data, err := os.ReadFile(j.dest)
				must(err)
				if strings.Contains(string(data), string(textenc.UTF16LEBytes(j.replaces))) ||
					strings.Contains(string(data), string(ansi(j.replaces))) {
					writeFile(j.dest, j.content)
				}
			}
			seeded[key] = true
			continue
		}
		if seeded[key] {
			continue
		}
		mkdirs(filepath.Dir(j.dest))
		writeFile(j.dest, j.content)
		seeded[key] = true
	}
	var keys []string
	for k := range seeded {
		keys = append(keys, k)
	}
	var b strings.Builder
	for _, k := range slices.Sorted(slices.Values(keys)) {
		b.WriteString(k + "\n")
	}
	replaceText(record, b.String())
}

// desktopPatterns plants the desktop patterns and the wallpaper folder
// once each (.w2k-desktop-defaults records them).
func (p *prefix) desktopPatterns(assets string) {
	record := filepath.Join(p.path, ".w2k-desktop-defaults")
	installed := map[string]bool{}
	if files.IsFile(record) {
		for _, name := range strings.Fields(shellprefix.ReadText(record)) {
			installed[name] = true
		}
	}
	updated := map[string]bool{}
	for k := range installed {
		updated[k] = true
	}
	defaults := filepath.Join(assets, "desktop/patterns.json")
	if !installed["patterns"] && files.IsFile(defaults) {
		key := `HKCU\Control Panel\Patterns`
		patterns := jsonfile.Read(defaults)
		for name, value := range patterns {
			if !p.regValuePresent(key, name, 0) {
				p.sz(key, name, jsonfile.Show(value))
			}
		}
		updated["patterns"] = true
	}
	if !installed["wallpaper"] && files.IsDir(filepath.Join(assets, "desktop/wallpaper")) {
		key := `HKLM\Software\Microsoft\Windows\CurrentVersion`
		if !p.regValuePresent(key, "WallPaperDir", 32) {
			p.regView(key, "WallPaperDir", `%SystemRoot%\Web\Wallpaper`, "REG_EXPAND_SZ", 32)
		}
		updated["wallpaper"] = true
	}
	if len(updated) != len(installed) {
		var keys []string
		for k := range updated {
			keys = append(keys, k)
		}
		var b strings.Builder
		for _, k := range slices.Sorted(slices.Values(keys)) {
			b.WriteString(k + "\n")
		}
		replaceText(record, b.String())
	}
}

// registryValues is registry_values: the values of KEY (as a .reg section
// names it) in a prefix's registry file.
func registryValues(path, key string) map[string]string {
	return shellprefix.RegistryValues(path, key)
}
