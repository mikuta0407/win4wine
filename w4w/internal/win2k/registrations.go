package win2k

import (
	"fmt"
	"math/big"
	"os"
	"path/filepath"
	"strings"
	"time"

	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xpnetwork"
)

var bigU32 = big.NewInt(0xffffffff)

const regsvr32 = `C:\windows\syswow64\regsvr32.exe`

// labelValue is LABELS.get(KEY): the value and whether it is there.
func labelValue(labels *pyjson.Object, key string) (string, bool) {
	v, ok := labels.Get(key)
	if !ok || v == nil {
		return "", false
	}
	return pyStr(v), true
}

// currentValue is registrations()'s current_value: a REG_SZ value as
// Wine's reg tool shows it, or ok false (None).
func (p *prefix) currentValue(key, name string, view int) (string, bool) {
	p.flush()
	out, status, err := winerun.Output(winerun.Opts{Env: p.env, Timeout: 60 * time.Second, Stderr: winerun.Discard},
		p.wine, "reg", "query", key, "/v", name, fmt.Sprintf("/reg:%d", view))
	must(err)
	if status != 0 {
		return "", false
	}
	for _, line := range pystr.SplitLines(textenc.UTF8Replace(out)) {
		parts := pystr.SplitN(line, "REG_SZ", 1)
		if len(parts) == 2 && pystr.Strip(parts[0]) == name {
			return pystr.Strip(parts[1]), true
		}
	}
	return "", false
}

// regsvr is registrations()'s regsvr: a component whose file is staged in
// the prefix is registered (its failure fails the pass); a file that is
// not staged belongs to a component this prefix does not carry.
func (p *prefix) regsvr(path string) {
	parts := strings.Split(strings.ReplaceAll(path[3:], `\`, "/"), "/")
	// A 32-bit regsvr32 resolves C:\windows\system32 to the syswow64
	// copies, so that is the file whose presence adopts the component.
	if len(parts) >= 2 && pystr.Lower(parts[0]) == "windows" && pystr.Lower(parts[1]) == "system32" {
		parts[1] = "syswow64"
	}
	// The media's file names are not always in the case the lists use
	// (IEINFO5.OCX), and the host file system is case-sensitive where Wine
	// is not, so resolve each component case-insensitively.
	local := filepath.Join(p.path, "drive_c")
	for _, part := range parts {
		if !isDir(local) {
			break
		}
		entries := map[string]string{}
		for _, name := range listDir(local) {
			entries[pystr.Lower(name)] = name
		}
		name, ok := entries[pystr.Lower(part)]
		if !ok {
			name = part
		}
		local = pypath.Join(local, name)
	}
	if isFile(local) {
		p.run(regsvr32, "/s", path)
	}
}

// consoleFont drops, once, the font that Wine's console chose and saved by
// itself before it offered the bitmap fonts of Windows 2000 (Wine 0441):
// without a font it starts with those. Another font is the user's.
func (p *prefix) consoleFont() {
	const marker = "Win4WineRasterFonts"
	values := registryValues(filepath.Join(p.path, "user.reg"), "Console")
	if _, done := values[marker]; done {
		return
	}
	if values["FaceName"] == `"Courier New"` && values["FontSize"] == "dword:00100008" {
		for _, name := range []string{"FaceName", "FontSize", "FontFamily"} {
			p.run("reg", "delete", `HKCU\Console`, "/v", name, "/f")
		}
	}
	p.sz(`HKCU\Console`, marker, "1")
}

// registrations is what a Wine update of the prefix rewrites or a locale
// change resets.
func (p *prefix) registrations(assets string) {
	p.deactivateTheme(false)
	p.windowMetrics(false)
	p.consoleFont()
	p.visualEffects(false)
	p.installDefaults(assets)
	p.schemeFonts()
	p.screenSaver()
	p.classKeys()
	for _, name := range shellDlls {
		p.sz(`HKCU\Software\Wine\DllOverrides`, name, "builtin")
		for _, executable := range []string{"w2k-explorer.exe", "win2k-rundll32.exe", "osk.exe", "magnify.exe", "accwiz.exe"} {
			p.sz(`HKCU\Software\Wine\AppDefaults\`+executable+`\DllOverrides`, name, "native")
		}
	}
	// Disk Cleanup runs against the genuine shell DLLs too: it CoCreates
	// three of its cleanup handlers (the Recycle Bin, Internet Cache and
	// Offline Pages cleaners) out of shell32.dll and shdocvw.dll, whose Wine
	// builtins do not serve those classes.
	for _, name := range shellDlls {
		p.sz(`HKCU\Software\Wine\AppDefaults\cleanmgr.exe\DllOverrides`, name, "native")
	}
	// The control panel applets, prefix-wide: their hosts vary (control.exe,
	// rundll32, the shell), and Wine's loader prefers its same-named
	// builtins over the staged genuine files. The override's value name
	// keeps the extension -- for a .cpl the loader looks the full file name
	// up, and a bare 'desk' entry is ignored.
	for _, stem := range cpls {
		value := "native"
		for _, w := range wineCpls {
			if w == stem {
				value = "builtin"
			}
		}
		p.sz(`HKCU\Software\Wine\DllOverrides`, stem+".cpl", value)
		// An earlier form of this registration used the bare stem, which
		// the loader ignores for a .cpl; drop those entries.
		p.runUnchecked("reg", "delete", `HKCU\Software\Wine\DllOverrides`, "/v", stem, "/f")
	}
	// The ODBC driver manager is loaded by name by its applet and must be
	// the genuine file, not Wine's builtin; native,builtin because the
	// genuine file is 32-bit only (the 64-bit msi.dll imports odbccp32).
	p.sz(`HKCU\Software\Wine\DllOverrides`, "odbccp32", "native,builtin")
	// The card library is loaded by name by Solitaire and FreeCell. Wine's
	// builtin draws its own deck, so the staged genuine file must win
	// prefix-wide (native,builtin: the genuine file is 32-bit only).
	p.sz(`HKCU\Software\Wine\DllOverrides`, "cards", "native,builtin")
	// Outlook Express's mail engine is loaded through its registration
	// (below) by msoe.dll; Wine's builtin inetcomm otherwise shadows the
	// staged genuine file the same way. The identity manager is the same
	// case (Wine's is a stub).
	p.sz(`HKCU\Software\Wine\DllOverrides`, "inetcomm", "native")
	p.sz(`HKCU\Software\Wine\DllOverrides`, "msident", "native")
	// The control panel's namespace servers, likewise by name.
	for _, name := range panelDlls {
		p.sz(`HKCU\Software\Wine\DllOverrides`, name, "native")
	}
	// The Printers folder's support DLLs, likewise by name.
	for _, name := range printerDlls {
		p.sz(`HKCU\Software\Wine\DllOverrides`, name, "native")
	}
	// Wine's wine.inf plants a SharedDir value under the Setup key, holding
	// the Windows directory. A genuine Windows 2000 has no such value, and
	// the genuine shell32's applet launcher reads it: it runs the rundll32
	// it finds in that directory and reports the file missing when there is
	// none. wineboot re-plants the value on a prefix update, so delete it on
	// every registration pass, in both views.
	for _, view := range []string{"32", "64"} {
		p.runUnchecked("reg", "delete", `HKLM\Software\Microsoft\Windows\CurrentVersion\Setup`,
			"/v", "SharedDir", "/f", "/reg:"+view)
	}
	// Windows 2000's explorer becomes the shell only when Winlogon names it.
	for _, view := range []int{32, 64} {
		p.regView(`HKLM\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`, "Shell", "w2k-explorer.exe", "REG_SZ", view)
	}
	// Prefer the local account when no registered owner is set.
	cvKey := `HKLM\Software\Microsoft\Windows NT\CurrentVersion`
	owner := winerun.LoginName()
	for _, view := range []int{32, 64} {
		if value, ok := p.currentValue(cvKey, "RegisteredOwner", view); !ok || value == "" {
			p.regView(cvKey, "RegisteredOwner", owner, "REG_SZ", view)
		}
	}

	// Windows 2000's own registrations (class objects, icons, folders),
	// written by its DLLs into the 32-bit view.
	key := `HKCU\Software\Wine\AppDefaults\regsvr32.exe\DllOverrides`
	for _, name := range shellDlls {
		if name != "comctl32" {
			p.sz(key, name, "native")
		}
	}
	func() {
		defer p.runUnchecked("reg", "delete", `HKCU\Software\Wine\AppDefaults\regsvr32.exe`, "/f")
		for _, name := range []string{"shell32", "browseui", "shdocvw", "mydocs"} {
			p.run(regsvr32, "/s", `C:\windows\system32\`+name+".dll")
		}
	}()
	// The remaining components' self-registrations: a component whose file
	// is staged is adopted, and its registration failing fails this pass,
	// so the stage is not recorded as applied and the next stage retries it.
	// Windows Media Player 6.4's, as its component setup performs it.
	for _, name := range wmpRegister {
		p.regsvr(`C:\windows\system32\` + name)
	}
	// The management console's node manager and snap-ins (MMC_REGISTER).
	for _, name := range mmcRegister {
		p.regsvr(`C:\windows\system32\` + name)
	}
	p.consoleDocuments()
	p.search(assets)
	p.fileTypes(assets)
	// Outlook Express's servers (OE_REGISTER).
	for _, path := range oeRegister {
		p.regsvr(path)
	}
	// The system information snap-in (MSINFO_REGISTER).
	for _, path := range msinfoRegister {
		p.regsvr(path)
	}
	// Disk Cleanup's handlers (CLEANMGR_REGISTER).
	for _, name := range cleanmgrRegister {
		p.regsvr(`C:\windows\system32\` + name)
	}
	// The tray's service objects (TRAY_REGISTER).
	for _, name := range trayRegister {
		p.regsvr(`C:\windows\system32\` + name)
	}
	p.applicationRegistrations(assets)
}

// applicationRegistrations is the rest of registrations(): the staged
// applications' setup registrations, measured from a genuine install
// (registry exports of the reference system, 2026-11-16), and what follows
// them.
func (p *prefix) applicationRegistrations(assets string) {
	// The files alone do not start these programs: msoe.dll loads and then
	// unloads itself when its registration is absent, the connection
	// wizard's settings library is system32's icfgnt5.dll, and the system
	// information launcher finds its console through its Path value.
	oe := `HKLM\SOFTWARE\Microsoft\Outlook Express`
	p.sz32(oe, "MediaVer", "5,50,4807,1700")
	p.sz32(oe, "Media", "NT")
	p.regView(oe, "InstallRoot", `%ProgramFiles%\Outlook Express`, "REG_EXPAND_SZ", 32)
	p.regView(oe, "HTTP Mail Enabled", dec(0x00000001), "REG_DWORD", 32)
	p.regView(oe+`\Inetcomm`, "DllPath", `%SystemRoot%\system32\inetcomm.dll`, "REG_EXPAND_SZ", 32)
	p.sz32(oe+`\Inetcomm`, "Version", "5,50,4927,1200")
	reader := oe + `\Outlook NewsReader`
	p.sz32(reader, ve, "Microsoft Outlook")
	for _, pr := range [][2]string{{"news", "URL : News プロトコル"}, {"nntp", "URL : NNTP プロトコル"}, {"snews", "URL : Snews プロトコル"}} {
		pkey := reader + `\Protocols\` + pr[0]
		p.sz32(pkey, ve, pr[1])
		p.regView(pkey, "EditFlags", "02000000", "REG_BINARY", 32)
		p.sz32(pkey, "URL Protocol", "")
		p.regView(pkey+`\DefaultIcon`, ve, `%ProgramFiles%\Outlook Express\msimn.exe,-3`, "REG_EXPAND_SZ", 32)
		p.regView(pkey+`\shell\open\command`, ve, `"%ProgramFiles%\Outlook Express\msimn.exe" /outnews /newsurl:%1`, "REG_EXPAND_SZ", 32)
	}
	p.regView(reader+`\shell\open\command`, ve, `"%ProgramFiles%\Outlook Express\msimn.exe" /outnews`, "REG_EXPAND_SZ", 32)
	p.sz32(oe+`\Version Info`, "Previous", "0,00,0000,0")
	p.sz32(oe+`\Version Info`, "Current", "5,50,4807,1700")
	// The address book's registration, measured the same way: the account
	// manager finds wab32.dll through the DLLPath value, and the
	// import/export providers through their entries (their DLL is the one
	// in the Outlook Express folder, wabimp.dll).
	wab := `HKLM\SOFTWARE\Microsoft\WAB`
	p.sz32(wab+`\DLLPath`, ve, `C:\Program Files\Common Files\System\wab32.dll`)
	// Interface names are enough to display the import/export choices.
	for _, w := range [][3]string{
		{"Export", "CSV", "CSVExport"}, {"Export", "PAB", "PABExport"},
		{"Import", "Athena16", "Athena16Import"}, {"Import", "CSV", "CSVImport"},
		{"Import", "Eudora", "EudoraImport"}, {"Import", "LDIF", "LDIFImport"},
		{"Import", "Netscape", "NetscapeImport"}, {"Import", "PAB", "PABImport"},
		{"Import", "NAB", "MessengerImport"},
	} {
		pkey := wab + `\` + w[0] + `\` + w[1]
		p.sz32(pkey, ve, "")
		p.sz32(pkey, "DLL", `C:\Program Files\Outlook Express\wabimp.dll`)
		p.sz32(pkey, "Entry", w[2])
		p.sz32(pkey, "Description", w[1])
	}
	wab4 := "{0D45D530-764B-11d0-A1CA-00AA00C16E65}"
	p.sz32(wab+`\WAB4\ExtContext`, wab4, "")
	p.sz32(wab+`\WAB4\ExtDisplay\DistList`, wab4, "")
	p.sz32(wab+`\WAB4\ExtDisplay\MailUser`, wab4, "")
	p.sz32(wab+`\WAB4\ExtDisplay\MailUser`, ve, "")
	p.sz32(wab+`\WAB4\ExtDisplay\MailUser`, "{233A9694-667E-11d1-9DFB-006097D50408}", "1")
	icw := `HKLM\SOFTWARE\Microsoft\Internet Connection Wizard`
	p.sz32(icw, "Version", "5.00")
	p.regView(icw, "InstallationDirectory", `"%ProgramFiles%\Internet Explorer\Connection Wizard"`, "REG_EXPAND_SZ", 32)
	p.sz32(icw, "CanInstallISPKit5", "yes")
	p.sz32(icw, "Release Product", "NT")
	p.sz32(icw, "Release Product Version", "5.0")
	p.sz32(icw, "Default Product Code", "NT5")
	msinfo := `HKLM\SOFTWARE\Microsoft\Shared Tools\MSInfo`
	msinfoDir := `C:\Program Files\Common Files\Microsoft Shared\MSInfo`
	p.sz32(msinfo, "Path", msinfoDir+`\MSInfo32.exe`)
	p.sz32(msinfo+`\Templates\ieinfo5`, ve, msinfoDir+`\ieinfo5.ocx`)
	toolsets := msinfo + `\ToolSets\MSInfo`
	p.sz32(toolsets, ve, "Windows (&W)")
	for _, t := range [][4]string{
		{"cleanmgr", "ディスク クリーンアップ", `C:\windows\system32\cleanmgr.exe`, ""},
		{"drwtsn32", "ワトソン博士", `C:\windows\system32\drwtsn32.exe`, ""},
		{"dxdiag", "DirectX 診断ツール", `C:\windows\system32\dxdiag.exe`, ""},
		{"hdwwiz", "ハードウェア ウィザード", `C:\windows\system32\rundll32.exe`, `shell32,Control_RunDLL C:\windows\system32\hdwwiz.cpl`},
		{"ncpa", "ネットワーク接続", `C:\windows\system32\rundll32.exe`, `shell32,Control_RunDLL C:\windows\system32\ncpa.cpl`},
		{"netmon", "ネットワーク モニタ", `C:\windows\system32\netmon\netmon.exe`, ""},
		{"ntbackup", "バックアップ", `C:\windows\system32\ntbackup.exe`, ""},
		{"scandisk", "スキャン ディスク", `C:\windows\system32\scandisk.exe`, ""},
		{"sigverif", "ファイルの署名の確認ユーティリティ", `C:\windows\system32\sigverif.exe`, ""},
		{"sysmon", "システム モニタ", `C:\windows\system32\mmc.exe`, `C:\windows\system32\sysmon.msc`},
		{"upwizun", "更新ファイルのアンインストール", `C:\windows\upwizun.exe`, ""},
		{"wbemperm", "WBEM アクセス許可エディタ", `C:\windows\system32\wbem\wbemperm.exe`, ""},
		{"winrep", "Windows 障害報告ツール", `C:\windows\winrep.exe`, ""},
	} {
		tkey := toolsets + `\` + t[0]
		p.sz32(tkey, ve, t[1])
		p.sz32(tkey, "command", t[2])
		p.sz32(tkey, "param", t[3])
	}
	// Disk Cleanup's handlers use the strings from their own registration resources.
	labels := getObject(object(loadJSON(pypath.Join(assets, "media.json")), "media"), "shell_labels")
	// The security zones' names and descriptions as urlmon.dll's
	// registration writes them (Wine's are English): folder windows show the
	// zone in the status bar, Internet Options lists them.
	zones := `Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones`
	for zone, name := range []string{"local", "intranet", "trusted", "internet", "untrusted"} {
		for _, rv := range []struct {
			root string
			view int
		}{{"HKCU", 0}, {"HKLM", 32}, {"HKLM", 64}} {
			for _, vl := range [][2]string{{"DisplayName", "name_" + name}, {"Description", "desc_" + name}} {
				label, _ := labels.Get(vl[1])
				if truthy(label) {
					p.regView(fmt.Sprintf(`%s\%s\%d`, rv.root, zones, zone), vl[0], pyStr(label), "REG_SZ", rv.view)
				}
			}
		}
	}
	vc := `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\VolumeCaches`
	type plant struct {
		name, data string
		present    bool
		kind       string
	}
	fixed := func(name, data, kind string) plant { return plant{name, data, true, kind} }
	label := func(name, key string) plant {
		v, ok := labelValue(labels, key)
		return plant{name, v, ok, "REG_SZ"}
	}
	for _, sub := range []struct {
		key    string
		values []plant
	}{
		{"Active Setup Temp Folders", []plant{
			fixed(ve, "{C0E13E61-0CC6-11d1-BBB6-0060978B2AE6}", "REG_SZ"),
			label("Display", "dc_display"),
			label("Description", "dc_description"),
			fixed("LastAccess", "02000000", "REG_BINARY"),
			fixed("Folder", `C:\windows\msdownld.tmp|?:\msdownld.tmp`, "REG_SZ"),
			fixed("FileList", "*.tmp", "REG_SZ"),
			fixed("Priority", "64000000", "REG_BINARY"),
			fixed("Flags", "7c000000", "REG_BINARY")}},
		{"Downloaded Program Files", []plant{
			fixed(ve, "{8369AB20-56C9-11D0-94E8-00AA0059CE02}", "REG_SZ"),
			label("Display", "str_evc_display"),
			label("Description", "str_evc_description"),
			fixed("Priority", "64000000", "REG_BINARY"),
			label("AdvancedButtonText", "str_evc_viewfiles")}},
		{"Internet Cache Files", []plant{
			fixed(ve, "{9B0EFD60-F7B0-11D0-BAEF-00C04FC308C9}", "REG_SZ"),
			label("Display", "desc_cachefiles"),
			label("Description", "desc_removecachefiles"),
			label("AdvancedButtonText", "desc_advbuttontext"),
			fixed("Priority", dec(0x00000064), "REG_DWORD")}},
		{"Offline Files", []plant{
			fixed(ve, "{effc2928-37b1-11d2-a3c1-00c04fb1782a}", "REG_SZ"),
			fixed("Priority", dec(0x000000ca), "REG_DWORD")}},
		{"Offline Pages Files", []plant{
			fixed(ve, "{8E6E6079-0CB7-11d2-8F10-0000F87ABD16}", "REG_SZ"),
			label("Display", "desc_ocachefiles"),
			label("Description", "desc_oremovecachefiles"),
			label("AdvancedButtonText", "desc_oadvbuttontext"),
			fixed("Priority", dec(0x00000064), "REG_DWORD")}},
		{"Recycle Bin", []plant{
			fixed(ve, "{5ef4af3a-f726-11d0-b8a2-00c04fc309a4}", "REG_SZ")}},
		{"Temporary Offline Files", []plant{
			fixed(ve, "{750fdf0f-2a26-11d1-a3ea-080036587f03}", "REG_SZ"),
			fixed("Priority", dec(0x000000c9), "REG_DWORD")}},
	} {
		for _, v := range sub.values {
			if v.present {
				p.regView(vc+`\`+sub.key, v.name, v.data, v.kind, 32)
			}
		}
	}
	// The handler classes no staged DLL's self-registration writes, in the
	// reference system's CLSID exports' form (2026-11-17): the Recycle Bin
	// cleaner is shell32's, the Temporary Internet Files and Offline Pages
	// cleaners are shdocvw's (their server key's spelling is the export's).
	for _, c := range [][5]string{
		{"{5ef4af3a-f726-11d0-b8a2-00c04fc309a4}", "Recycle Bin Cleaner",
			`%SystemRoot%\system32\SHELL32.dll,-33`, "InProcServer32", `%SystemRoot%\system32\SHELL32.dll`},
		{"{9B0EFD60-F7B0-11D0-BAEF-00C04FC308C9}", "Temporary Internet Files Cleaner",
			`%SystemRoot%\system32\inetcpl.cpl,15`, "InprocServer32", `%SystemRoot%\system32\shdocvw.dll`},
		{"{8E6E6079-0CB7-11d2-8F10-0000F87ABD16}", "Offline Pages Cleaner",
			`%SystemRoot%\system32\webcheck.dll,0`, "InprocServer32", `%SystemRoot%\system32\shdocvw.dll`},
	} {
		key := `HKCR\CLSID\` + c[0]
		p.sz32(key, ve, c[1])
		p.regView(key+`\DefaultIcon`, ve, c[2], "REG_EXPAND_SZ", 32)
		p.regView(key+`\`+c[3], ve, c[4], "REG_EXPAND_SZ", 32)
		p.sz32(key+`\`+c[3], "ThreadingModel", "Apartment")
	}
	// The ActiveX cache registration occache.dll's handler opens in its
	// Initialize: a single value naming the Downloaded Program Files folder,
	// which stage_components() creates with its desktop.ini (planted with
	// the port's C:\windows, as the other install paths are).
	p.sz32(`HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Internet Settings\ActiveX Cache`, "0",
		`C:\windows\Downloaded Program Files`)
	// The Indexing Service's catalog registration, as the reference system's
	// ContentIndex export has it (the Scopes paths planted verbatim, as data
	// of the catalog registration).
	ci := `HKLM\SYSTEM\CurrentControlSet\Control\ContentIndex\Catalogs\System`
	p.sz(ci, "Location", `C:\System Volume Information`)
	p.reg(ci, "IsIndexingW3Svc", "0", "REG_DWORD")
	p.reg(ci, "IsIndexingNNTPSvc", "0", "REG_DWORD")
	for _, s := range [][2]string{
		{`C:\Documents and Settings`, ",,5"},
		{`C:\`, ",,5"},
		{`C:\Documents and Settings\Default User\Application Data\*`, ",,4"},
		{`C:\Documents and Settings\Default User\Local Settings\Temporary Internet Files\*`, ",,4"},
		{`C:\Documents and Settings\Default User\Local Settings\*`, ",,4"},
	} {
		p.sz(ci+`\Scopes`, s[0], s[1])
	}
	// The classes of CLASS_SERVERS, in the 32-bit view, as Windows 2000's
	// setup registers them: a bare DLL name and Apartment.
	for _, c := range classServers {
		key := `HKCR\CLSID\` + c[0] + `\InprocServer32`
		p.sz32(key, ve, c[1])
		p.sz32(key, "ThreadingModel", "Apartment")
	}
	// The handlers of shortcuts, as shell32 registers them (the XP prefix's in
	// xpprefix.XPRegistrations, where XP's Start menu needs them). Windows
	// 2000's fourth, its thumbnail extractor, is not registered here.
	for _, iid := range []string{"{000214EE-0000-0000-C000-000000000046}", "{000214F9-0000-0000-C000-000000000046}",
		"{00021500-0000-0000-C000-000000000046}"} {
		p.sz32(`HKCR\.lnk\ShellEx\`+iid, ve, "{00021401-0000-0000-C000-000000000046}")
	}
	// Shell command files, as shell32 registers them (the XP prefix's entries
	// in w4w/internal/registry): Quick Launch's Show Desktop. Its icon comes
	// from its IconFile through the icon handler (CmdFileIcon, a
	// CLASS_SERVERS class); without the entries it is an unknown file's
	// icon. The running shell's DDE server runs the command.
	cmd := `HKCR\SHCmdFile`
	p.sz32(`HKCR\.scf`, ve, "SHCmdFile")
	p.sz32(cmd, ve, "Windows Explorer Command")
	p.sz32(cmd, "NeverShowExt", "")
	p.sz32(cmd+`\CLSID`, ve, "{57651662-CE3E-11D0-8D77-00C04FC99D61}")
	p.sz32(cmd+`\shellex\IconHandler`, ve, "{57651662-CE3E-11D0-8D77-00C04FC99D61}")
	p.sz32(cmd+`\shell\open\command`, ve, `C:\win2k\w2k-explorer.exe`)
	p.sz32(cmd+`\shell\open\ddeexec`, ve, `[ShellFile("%1","%1",%S)]`)
	p.sz32(cmd+`\shell\open\ddeexec`, "NoActivateHandler", "")
	p.sz32(cmd+`\shell\open\ddeexec\Application`, ve, "Folders")
	p.sz32(cmd+`\shell\open\ddeexec\Topic`, ve, "AppProperties")
	for _, d := range displayPages {
		p.sz32(`HKLM\Software\Microsoft\Windows\CurrentVersion\Controls Folder`+`\`+d[0]+
			`\shellex\PropertySheetHandlers`+`\`+d[1], ve, d[2])
		p.sz32(`HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved`, d[2], d[1])
	}
	for _, n := range namespaceNames {
		p.sz32(`HKCR\CLSID\`+n.CLSID, ve, n.Names.get(p.lang))
	}
	// The folder-view control the Web view templates host (CDefViewOC), in
	// the full form shell32's registration script writes it (REGINST,
	// [RegShellObjects]). Wine's processing of that script stops short of
	// this class, and without the entry the template's file list object
	// cannot be created.
	key := `HKCR\CLSID\{1820FED0-473E-11D0-A96C-00C04FD705A2}`
	p.sz32(key, ve, "Shell DefView")
	p.regView(key+`\InprocServer32`, ve, `%SystemRoot%\system32\shell32.dll`, "REG_EXPAND_SZ", 32)
	p.sz32(key+`\InprocServer32`, "ThreadingModel", "Apartment")
	p.sz32(key+`\TypeLib`, ve, "{50A7E9B0-70EF-11D1-B75A-00A0C90564FE}")
	for _, category := range []string{"{7DD95801-9882-11CF-9FA9-00AA006C42C4}", "{7DD95802-9882-11CF-9FA9-00AA006C42C4}"} {
		p.sz32(key+`\Implemented Categories\`+category, ve, "")
	}
	p.panelRegistrations()
	// The namespace names (NAMESPACE_STRINGS), in the 32-bit view the shell
	// reads. The path names the file the stage placed, so the reference
	// resolves against the genuine shell32.
	for _, s := range namespaceStrings {
		p.regView(`HKCR\CLSID\`+s.CLSID, "LocalizedString", fmt.Sprintf(`@C:\windows\syswow64\shell32.dll,%d`, s.ID), "REG_EXPAND_SZ", 32)
	}
	// The namespace icons (NAMESPACE_ICONS), in the same view.
	for _, n := range namespaceIcons {
		p.regView(`HKCR\CLSID\`+n[0]+`\DefaultIcon`, ve, n[1], n[2], 32)
	}
	binKey := `HKCR\CLSID\{645FF040-5081-101B-9F08-00AA002F954E}\DefaultIcon`
	p.regView(binKey, "Empty", namespaceIcons[len(namespaceIcons)-1][1], "REG_EXPAND_SZ", 32)
	p.regView(binKey, "Full", recycleBinFullIcon, "REG_EXPAND_SZ", 32)
	// The Recycle Bin's place in the desktop's sorted order: a genuine
	// install registers 0x60 for the bin, which sorts it between My Network
	// (0x58) and Internet Explorer (0x68).
	p.regView(`HKCR\CLSID\{645FF040-5081-101B-9F08-00AA002F954E}`, "SortOrderIndex", dec(0x00000060), "REG_DWORD", 32)
	// The Recycle Bin's global settings, in the form a genuine install's
	// setup leaves them; without them the shell's file operation treats the
	// bin as not configured and deletes permanently even with FOF_ALLOWUNDO.
	bitbucket := `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\BitBucket`
	p.regView(bitbucket, "UseGlobalSettings", dec(0x00000001), "REG_DWORD", 32)
	p.regView(bitbucket, "Percent", dec(0x0000000a), "REG_DWORD", 32)
	p.regView(bitbucket, "NukeOnDelete", dec(0x00000000), "REG_DWORD", 32)
	// Configure the desktop item's icon using the shell's DefaultIcon
	// registration and a data-only module extracted from the local media.
	ieKey := `HKCR\CLSID\{871C5380-42A0-1069-A2EA-08002B30309D}`
	p.runUnchecked("reg", "delete", ieKey, "/ve", "/f", "/reg:32")
	if isFile(filepath.Join(p.path, "drive_c/win2k/res/mshtml-win2k.dll")) {
		p.sz32(ieKey+`\DefaultIcon`, ve, `C:\win2k\res\mshtml-win2k.dll,0`)
	}
	p.runUnchecked("reg", "delete", ieKey+`\ShellFolder`, "/ve", "/f", "/reg:32")
	p.regView(ieKey+`\InprocServer32`, ve, `%SystemRoot%\system32\shdocvw.dll`, "REG_EXPAND_SZ", 32)
	p.sz32(ieKey+`\InprocServer32`, "ThreadingModel", "Apartment")
	p.regView(ieKey+`\ShellFolder`, "Attributes", dec(0x00000024), "REG_DWORD", 32)
	p.sz32(ieKey+`\ShellFolder`, "HideAsDeletePerUser", "")
	p.sz32(ieKey+`\ShellFolder`, "HideFolderVerbs", "")
	if v, ok := labels.Get("theinternet_it"); ok {
		p.sz32(ieKey, "InfoTip", pyStr(v))
	}
	if v, ok := labels.Get("menu_openhomepage"); ok {
		p.sz32(ieKey+`\shell\OpenHomePage`, ve, pyStr(v))
	}
	p.regView(ieKey+`\shell\OpenHomePage\Command`, ve, `"C:\Program Files\Internet Explorer\iexplore.exe"`, "REG_EXPAND_SZ", 32)
	// Folders open in Windows 2000's explorer; a new process hands the
	// window to the running shell. The commands are this prefix's own: the
	// shell binary is C:\win2k\w2k-explorer.exe here.
	p.sz(`HKCR\Folder\shell\open\command`, ve, `C:\win2k\w2k-explorer.exe "%1"`)
	p.sz(`HKCR\Folder\shell\explore\command`, ve, `C:\win2k\w2k-explorer.exe /e,"%1"`)
	// The verbs' ddeexec, in the form an installed Windows 2000 registers
	// it. The genuine shell executes a Folder-class item (the Control Panel
	// and Printers items of My Computer, and so the Start menu's Settings
	// entries) through that conversation.
	for _, v := range [][2]string{{"open", `[ViewFolder("%l", %I, %S)]`}, {"explore", `[ExploreFolder("%l", %I, %S)]`}} {
		key := `HKCR\Folder\shell\` + v[0] + `\ddeexec`
		p.sz(key, ve, v[1])
		p.sz(key, "NoActivateHandler", "")
		p.sz(key+`\application`, ve, "Folders")
		p.sz(key+`\ifexec`, ve, "[]")
		p.sz(key+`\topic`, ve, "AppProperties")
	}
	// Wine's ShellExecute runs executables itself; Windows 2000's shell
	// needs their association, or a shortcut to a program opens its first
	// menu item.
	for _, extension := range []string{".exe", ".com"} {
		p.sz(`HKCR\`+extension, ve, "exefile")
	}
	// Wine puts its Unix root folder in the desktop namespace; a real
	// Windows 2000 has no such item at all: take it out of the namespace
	// the shell enumerates. The class itself stays registered.
	p.runUnchecked("reg", "delete",
		`HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\Desktop\NameSpace\{9D20AAE8-0625-44B0-9CA7-71889C2254D9}`,
		"/f", "/reg:32")
	// The EUDC (user-defined character) registration a genuine install
	// carries: the code ranges under Nls\Codepage and the per-codepage
	// default EUDC font under HKCU\EUDC. Without the EUDCCodeRange key
	// eudcedit.exe exits silently at startup. The 932 font path names this
	// prefix's own windows directory.
	eudcRange := `HKLM\SYSTEM\CurrentControlSet\Control\Nls\Codepage\EUDCCodeRange`
	p.sz(eudcRange, "932", "F040-F9FC")
	p.sz(eudcRange, "936", "AAA1-AFFE,F8A1-FEFE,A140-A7A0")
	p.sz(eudcRange, "949", "C9A1-C9FE,FEA1-FEFE")
	p.sz(eudcRange, "950", "FA40-FEFE,8E40-A0FE,8140-8DFE,C6A1-C8FE")
	p.sz(eudcRange, "Unicode", "E000-F8FF")
	p.sz(`HKCU\EUDC\932`, "SystemDefaultEUDCFont", `C:\windows\fonts\EUDC.TTE`)
	for _, cp := range []string{"936", "949", "950"} {
		p.sz(`HKCU\EUDC\`+cp, "SystemDefaultEUDCFont", "EUDC.TTE")
	}
	// Set the applet's default language groups to match the media selected
	// for this prefix. The applet's checkboxes write this key, so a group
	// the user enabled or disabled stays that way across stages: plant only
	// what is missing (H42).
	langGroups := `HKLM\SYSTEM\CurrentControlSet\Control\Nls\Language Groups`
	for _, gid := range []string{"1", "2", "3", "4", "5", "6", "7", "8", "9", "a", "b", "c", "d", "e", "f", "10", "11"} {
		if !p.regValuePresent(langGroups, gid, 0) {
			value := ""
			if gid == "1" || (gid == "7" && p.lang == "ja") {
				value = "1"
			}
			p.sz(langGroups, gid, value)
		}
	}
	// The defragmenter's own key, as a genuine install's setup writes it:
	// dfrgsnap reads ResourceDllName from here to find DfrgRes.dll; with the
	// key absent the snap-in's constructor copies from a null pointer,
	// killing mmc.exe while dfrg.msc loads.
	dfrg := `HKLM\SOFTWARE\Microsoft\Dfrg`
	p.sz32(dfrg, "FreeSpaceErrorLevel", "15")
	p.regView(dfrg, "PathName", `%systemroot%\system32`, "REG_EXPAND_SZ", 32)
	p.regView(dfrg, "ResourceDllName", `%systemroot%\system32\DfrgRes.dll`, "REG_EXPAND_SZ", 32)
	// The first Preload entry is the user's default input locale,
	// changeable in the Keyboard applet: plant it only when absent, never
	// restore it over a change (H42).
	if !p.regValuePresent(`HKCU\Keyboard Layout\Preload`, "1", 0) {
		layout := "00000409"
		if p.lang == "ja" {
			layout = "00000411"
		}
		p.sz(`HKCU\Keyboard Layout\Preload`, "1", layout)
	}
	p.runUnchecked("reg", "add", `HKCU\Keyboard Layout\Substitutes`, "/f")
	p.sz(`HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, "Internat.exe", "Internat.exe")
	ssodl := `HKLM\Software\Microsoft\Windows\CurrentVersion\ShellServiceObjectDelayLoad`
	p.sz32(ssodl, "SysTray", "{35CEC8A3-2BE6-11D2-8773-92E220524153}")
	p.sz32(ssodl, "WebCheck", "{E6FB5E20-DE35-11CF-9C87-00AA005127ED}")
	p.networkConnections(assets)
	p.inputDevices(assets)
	for _, view := range []int{32, 64} {
		p.regView(`HKLM\Software\win4wine`, "AccountProvider", accountProvider, "REG_SZ", view)
	}
	// Network drives: Wine's mpr.dll loads the providers of this list. The
	// name is the one Windows 2000's own provider has, which the shell shows.
	service := `HKLM\System\CurrentControlSet\Services\` + networkProvider
	p.sz(service+`\NetworkProvider`, "Name", "Microsoft Windows Network")
	p.sz(service+`\NetworkProvider`, "ProviderPath", `C:\win2k\bin\linuxnp.dll`)
	p.sz(`HKLM\System\CurrentControlSet\Control\NetworkProvider\Order`, "ProviderOrder", networkProvider)
	// The Sharing tab of folders and drives (ntshrui.dll, native in Explorer
	// only: Wine has a builtin of the name), which shares through Samba
	// (session/smb-share.c).
	if isFile(filepath.Join(p.system(), "ntshrui.dll")) {
		p.sz(`HKCU\Software\Wine\DllOverrides`, "ntshrui", "builtin")
		p.sz(`HKCU\Software\Wine\AppDefaults\w2k-explorer.exe\DllOverrides`, "ntshrui", "native")
		approved := `HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved`
		for _, clsid := range []string{sharingPage, sharingCopyHook} {
			key := `HKCR\CLSID\` + clsid
			p.sz32(key, ve, "Shell extensions for sharing")
			p.sz32(key+`\InprocServer32`, ve, "ntshrui.dll")
			p.sz32(key+`\InprocServer32`, "ThreadingModel", "Apartment")
			p.sz32(approved, clsid, "Shell extensions for sharing")
		}
		for _, item := range []string{"Directory", "Drive"} {
			for _, handlers := range []string{"ContextMenuHandlers", "PropertySheetHandlers"} {
				p.sz32(`HKCR\`+item+`\shellex\`+handlers+`\Sharing`, ve, sharingPage)
			}
		}
		p.sz32(`HKCR\Directory\shellex\CopyHookHandlers\Sharing`, ve, sharingCopyHook)
		// The shell asks it whether a folder is shared.
		p.sz32(`HKCR\Network\SharingHandler`, ve, "ntshrui.dll")
		for _, view := range []int{32, 64} {
			p.regView(`HKLM\Software\win4wine`, "ShareProvider", `C:\win2k\bin\linuxshare.dll`, "REG_SZ", view)
		}
	}
	p.profileLayout()
	p.windowsSkeleton()
	p.fontKeys()
}

// get is pick(by_lang): the language's text, else "*"'s, else English.
func (b byLang) get(lang string) string {
	if v, ok := b[lang]; ok {
		return v
	}
	if v, ok := b["*"]; ok {
		return v
	}
	if v, ok := b["en"]; ok {
		return v
	}
	panic(fmt.Errorf("no text for %s", lang))
}

// panelRegistrations is panel_registrations: the control panel's namespace
// items, in the form a genuine Windows 2000's registry holds (paths name
// this prefix's system root, C:\windows). None of the five is an applet,
// and none of their classes is covered by the DLLs' own registration under
// Wine.
func (p *prefix) panelRegistrations() {
	for _, c := range panelClassNames {
		p.sz32(`HKCR\CLSID\`+c.CLSID, ve, c.Names.get(p.lang))
		if tip := c.Tips[p.lang]; tip != "" {
			p.sz32(`HKCR\CLSID\`+c.CLSID, "InfoTip", tip)
		}
	}
	// The folder shortcut class the Fonts and Administrative Tools items
	// are instances of; its server is shell32 itself.
	key := `HKCR\CLSID\{0AFACED1-E828-11D1-9187-B532F1E9575D}`
	p.regView(key+`\InprocServer32`, ve, `%SystemRoot%\system32\SHELL32.dll`, "REG_EXPAND_SZ", 32)
	p.sz32(key+`\InprocServer32`, "ThreadingModel", "Apartment")
	for _, sub := range []string{`shellex\IconHandler`,
		`shellex\{000214EE-0000-0000-C000-000000000046}`,
		`shellex\{000214F9-0000-0000-C000-000000000046}`,
		`shellex\{00021500-0000-0000-C000-000000000046}`} {
		p.sz32(key+`\`+sub, ve, "{0AFACED1-E828-11D1-9187-B532F1E9575D}")
	}
	p.regView(key+`\ShellFolder`, "Attributes", dec(0x60410137), "REG_DWORD", 32)
	p.regView(key+`\ShellFolder`, "CallForAttributes", dec(0xf0000000), "REG_DWORD", 32)
	// Scheduled Tasks: mstask.dll's folder class.
	key = `HKCR\CLSID\{D6277990-4C6A-11CF-8D87-00AA0060F5BF}`
	p.sz32(key+`\DefaultIcon`, ve, `C:\windows\system32\mstask.dll,-100`)
	p.sz32(key+`\InprocServer32`, ve, `C:\windows\system32\mstask.dll`)
	p.sz32(key+`\InprocServer32`, "ThreadingModel", "Both")
	p.sz32(key+`\shellex\ExtShellFolderViews\{5984FFE0-28D4-11CF-AE66-08002B2E1262}`,
		"PersistMoniker", `file://%webdir%\schedule.htt`)
	p.regView(key+`\ShellFolder`, "Attributes", "00000021", "REG_BINARY", 32)
	// The Fonts folder itself; the panel's Fonts item below is a shortcut
	// instance that targets it.
	key = `HKCR\CLSID\{BD84B380-8CA2-1069-AB1D-08000948F534}`
	p.regView(key+`\DefaultIcon`, ve, `%SystemRoot%\System32\fontext.dll,-101`, "REG_EXPAND_SZ", 32)
	p.sz32(key+`\Hierarchical`, ve, "0")
	p.sz32(key+`\InprocServer32`, ve, "fontext.dll")
	p.sz32(key+`\InprocServer32`, "ThreadingModel", "Apartment")
	// The two folder-shortcut items; their icons are main.cpl's, as the
	// genuine registration has them.
	for _, f := range []struct {
		clsid          string
		icon           int
		folder, target string
	}{
		{"{D20EA4E1-3957-11d2-A40B-0C5020524152}", 9, "0x0024", "Fonts"},
		{"{D20EA4E1-3957-11d2-A40B-0C5020524153}", 10, "0x002f", ""},
	} {
		key := `HKCR\CLSID\` + f.clsid
		p.regView(key+`\DefaultIcon`, ve, fmt.Sprintf(`%%SystemRoot%%\system32\main.cpl,%d`, f.icon), "REG_EXPAND_SZ", 32)
		p.regView(key+`\InprocServer32`, ve, `%SystemRoot%\system32\shdocvw.dll`, "REG_EXPAND_SZ", 32)
		p.sz32(key+`\InprocServer32`, "ThreadingModel", "Apartment")
		p.sz32(key+`\Instance`, "CLSID", "{0AFACED1-E828-11D1-9187-B532F1E9575D}")
		bag := key + `\Instance\InitPropertyBag`
		p.sz32(bag, "TargetSpecialFolder", f.folder)
		if f.target != "" {
			p.sz32(bag, "Target", f.target)
		}
		attributes := int64(0x60000100)
		if f.target != "" {
			attributes = 0x60000000
		}
		p.regView(key+`\ShellFolder`, "Attributes", dec(attributes), "REG_DWORD", 32)
		p.sz32(key+`\ShellFolder`, "WantsFORPARSING", "")
	}
	// Users and Passwords is not a folder: its Open verb runs netplwiz.dll's
	// UsersRunDll through rundll32.
	key = `HKCR\CLSID\{7A9D77BD-5403-11d2-8785-2E0420524153}`
	p.regView(key+`\DefaultIcon`, ve, `%SystemRoot%\system32\netplwiz.dll,-102`, "REG_EXPAND_SZ", 32)
	p.regView(key+`\Shell\Open\Command`, ve, `C:\win2k\win2k-rundll32.exe %SystemRoot%\system32\netplwiz.dll,UsersRunDll`, "REG_EXPAND_SZ", 32)
	p.regView(key+`\ShellFolder`, "Attributes", "0", "REG_DWORD", 32)
	// The panel folder's own registration: the namespace items it shows,
	// and appwiz.cpl as the one in-process applet.
	base := `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\ControlPanel`
	p.sz32(base+`\InProcCPLs`, "appwiz.cpl", "")
	p.sz32(base+`\NameSpace\Printers`, ve, "{2227A280-3AEA-1069-A2DE-08002B30309D}")
	for _, n := range panelNamespace {
		p.sz32(base+`\NameSpace\`+n.CLSID, ve, n.Names.get(p.lang))
	}
	// Two of the staged applets a genuine panel never shows (the ODBC
	// administrator and the network applet), as the per-user "don't load"
	// list its default profile is seeded with says. The list is the user's
	// (an applet can be un-hidden): seed the two genuine values only where
	// absent (H42).
	key = `HKCU\Control Panel\don't load`
	for _, applet := range []string{"ncpa.cpl", "odbccp32.cpl"} {
		if !p.regValuePresent(key, applet, 0) {
			p.sz(key, applet, "No")
		}
	}
}

// inputDevices is input_devices: the Hardware tab's mice and keyboards
// (Wine 0366), as in XP.
func (p *prefix) inputDevices(assets string) {
	setup := pypath.Join(assets, "setup")
	for _, name := range inputInfs {
		if isFile(filepath.Join(setup, name)) {
			place(filepath.Join(setup, name), filepath.Join(p.path, "drive_c/windows/inf/win4wine", name))
		}
	}
	// The device classes' icons (their Icon, -id) are Windows 2000's
	// setupapi.dll's, which the stage puts beside the shell.
	p.sz(`HKLM\Software\Wine\Setupapi`, "ClassIcons", `C:\win2k\res\setupapi-win2k.dll`)
}

// networkConnections is network_connections: Windows 2000's Network and
// Dial-up Connections folder: the genuine netshell.dll's and netcfgx.dll's
// own registrations, Wine's netman.dll classes, and the default components
// from Windows 2000's INFs (`w4w xp-network`).
func (p *prefix) networkConnections(assets string) {
	env := winerun.Env(p.env, "WINEDLLOVERRIDES=netshell,netcfgx=n")
	for _, name := range []string{"netshell", "netcfgx"} {
		p.runWith(runOpts{env: env, noCheck: true}, regsvr32, "/s", `C:\windows\syswow64\`+name+".dll")
	}
	for _, clsid := range netmanClasses {
		for _, view := range []int{32, 64} {
			key := `HKCR\CLSID\` + clsid + `\InprocServer32`
			p.regView(key, ve, "netman.dll", "REG_SZ", view)
			p.regView(key, "ThreadingModel", "Both", "REG_SZ", view)
			p.regView(key, "LocalServerInProcess", "", "REG_SZ", view)
		}
	}
	// Windows 2000's own policies (its system.adm): connection sharing has
	// nothing under it here, nor have the dial-up, VPN and direct
	// connections the New Connection Wizard makes (Wine's rasapi32), so the
	// Sharing tab (NC_ShowSharedAccessUi, machine) and the wizard
	// (NC_NewConnectionWizard, user) are left out.
	policies := `Software\Policies\Microsoft\Windows\Network Connections`
	p.reg(`HKLM\`+policies, "NC_ShowSharedAccessUi", "0", "REG_DWORD")
	p.reg(`HKCU\`+policies, "NC_NewConnectionWizard", "0", "REG_DWORD")
	setup := pypath.Join(assets, "setup")
	for _, name := range networkInfs {
		if !isFile(filepath.Join(setup, name)) {
			return
		}
	}
	text, ok, err := xpnetwork.Registry(setup, xpnetwork.Win2kComponents)
	must(err)
	if !ok || text == "" {
		return
	}
	// (System\CurrentControlSet is the same in both registry views.)
	temp, err := os.MkdirTemp("", "tmp")
	must(err)
	defer os.RemoveAll(temp)
	reg := filepath.Join(temp, "network.reg")
	must(textenc.WriteUTF16(reg, text))
	p.run(`C:\windows\syswow64\regedit.exe`, "/S", winerun.WindowsPath(reg))
}

// consoleDocuments opens .msc files in the management console, as
// Windows 2000's HIVECLS.INF has it. MMC 1.2, on stock SP4 media, gets
// this from setup alone; the later MMC updates' node manager writes it
// when registered, so on their media this only rewrites the same keys.
func (p *prefix) consoleDocuments() {
	label, open := "Microsoft Common Console Document", "&Open"
	if p.lang == "ja" {
		label, open = "Microsoft Common Console ドキュメント", "開く(&O)"
	}
	mmc := `%SystemRoot%\system32\MMC.exe`
	p.sz32(`HKCR\.msc`, ve, "MSCFile")
	p.sz32(`HKCR\MSCFile`, ve, label)
	p.regView(`HKCR\MSCFile`, "EditFlags", dec(0x100000), "REG_DWORD", 32)
	p.regView(`HKCR\MSCFile\DefaultIcon`, ve, mmc+",1", "REG_EXPAND_SZ", 32)
	p.regView(`HKCR\MSCFile\Shell\Author\Command`, ve, mmc+` /a "%1" %*`, "REG_EXPAND_SZ", 32)
	p.sz32(`HKCR\MSCFile\Shell\Open`, ve, open)
	p.regView(`HKCR\MSCFile\Shell\Open\Command`, ve, mmc+` "%1" %*`, "REG_EXPAND_SZ", 32)
	p.regView(`HKCR\MSCFile\Shell\RunAs\Command`, ve, mmc+` "%1" %*`, "REG_EXPAND_SZ", 32)
}
