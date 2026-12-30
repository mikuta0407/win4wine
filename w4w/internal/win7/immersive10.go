package win7

import (
	"encoding/binary"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

// Windows 10's own Start menu and Settings. Explorer runs Microsoft's immersive shell
// and sihost.exe what goes with it; the Start menu is an app, ShellExperienceHost.exe,
// and so is Settings; the packages' database and the tiles are in two services. The
// files are Windows' own as they are (extractwin7/immersive10.go). Assets that an older
// w4w extracted have none of them: win4wine's Start menu (xp-explorer/helpers/startmenu10.c)
// stays then.

const (
	immersive10Folder   = "immersive10"
	immersive10Registry = "registry-immersive10.reg"
	// immersive10Version: bump when the settings below change.
	immersive10Version = "11"
	// shellHost starts sihost.exe and makes the packages' database (xp-explorer/helpers/w10-host.c)
	shellHost = "w10-host.exe"
	// deploymentServer: its texts have the statements for that database.
	deploymentServer = "appxdeploymentserver.dll"
)

var (
	// shell10: the DLLs that Explorer, sihost.exe and the apps get from Windows.
	shell10 = []string{"activationclient", "applicationframe", "authbroker", "authbrokerui", "biwinrt", "cloudexperiencehostbroker", "coremessaging",
		"coreuicomponents", "cryptowinrt", "dataexchange", "elscore", "globcollationhost", "iertutil", "lockappbroker", "mrmcorer",
		"msftedit", "msxml6", "msxml6r", "ninput", "notificationcontroller", "notificationcontrollerps", "notificationobjfactory",
		"quickactionsdatamodel", "systemsettings.handlers", "systemsettingsthresholdadminflowui", "twinui.appcore", "uianimation",
		"vaultcli", "wincorlib", "windows.applicationmodel", "windows.applicationmodel.background.systemeventsbroker",
		"windows.applicationmodel.background.timebroker", "windows.globalization", "windows.globalization.fontgroups",
		"windows.graphics", "windows.graphics.printing", "windows.internal.shell.broker", "windows.shell.search.urihandler",
		"windows.shell.servicehostbuilder", "windows.staterepository", "windows.staterepositorybroker",
		"windows.storage.applicationdata", "windows.system.diagnostics", "windows.ui", "windows.ui.cred", "windows.ui.input.inking",
		"windows.ui.search", "windows.ui.shell", "windows.ui.xaml", "windows.ui.xaml.maps", "windows.ui.xaml.phone",
		"windows.ui.xaml.resources", "windows.web", "wpnapps", "wpncore", "wpninprc"}
	// apps10: those of the apps besides
	apps10 = []string{"execmodelclient"}
	// host10: those of sihost.exe besides
	host10 = []string{"activationmanager", "appcontracts", "apprepapi", "clipboardserver", "cscapi", "davhlpr", "desktopshellext",
		"dsclient", "efsadu", "efswrt", "firewallapi", "fwbase", "fwpolicyiomgr", "modernexecserver", "msiltcfg",
		"notificationplatformcomponent", "ondemandbrokerclient", "pcacli", "sharehost", "srpapi", "wpportinglibrary"}
	// services10: those of the services, which svchost.exe runs
	services10 = []string{"coremessaging", "esent", "profapi", "staterepository.core", "tileobjserver", "windows.staterepository"}
	// inWine10: Wine has DLLs of these names too, which all other programs keep.
	inWine10 = []string{"coremessaging", "cryptowinrt", "dataexchange", "esent", "iertutil", "msftedit", "msxml6", "ninput",
		"uianimation", "van", "vaultcli", "windows.applicationmodel", "windows.globalization", "windows.storage.applicationdata",
		"windows.ui", "windows.ui.xaml", "windows.web"}
)

// registration10 has the services, whose settings are in Windows' other hive, and
// what sihost.exe and the immersive shell read of the session, and the links to
// Settings' pages (ms-settings:display), which Windows registers with its package.
const registration10 = `Windows Registry Editor Version 5.00

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\CoreMessagingRegistrar]
"DisplayName"="CoreMessaging"
"ErrorControl"=dword:00000001
"ImagePath"="C:\\windows\\system32\\svchost.exe -k LocalServiceNoNetwork"
"ObjectName"="LocalSystem"
"Start"=dword:00000002
"Type"=dword:00000020

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\CoreMessagingRegistrar\Parameters]
"ServiceDll"="C:\\windows\\system32\\coremessaging.dll"

[HKEY_LOCAL_MACHINE\Software\Classes\ms-settings]
@="URL:ms-settings"
"URL Protocol"=""

[HKEY_LOCAL_MACHINE\Software\Classes\ms-settings\Application]
"AppUserModelId"="` + settingsFamily + `!microsoft.windows.immersivecontrolpanel"

[HKEY_LOCAL_MACHINE\Software\Classes\ms-settings\Shell\Open]
"ActivatableClassId"="microsoft.windows.immersivecontrolpanel"
"ContractId"="Windows.Protocol"
"DesiredInitialViewState"=dword:00000000
"PackageId"="windows.immersivecontrolpanel_6.2.0.0_neutral_neutral_cw5n1h2txyewy"

[HKEY_LOCAL_MACHINE\Software\Classes\ms-settings\Shell\Open\Command]
"DelegateExecute"="{4ed3a719-cea8-4bd9-910d-e252f997afc2}"

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\CoreUI\Navigation\ActivationPolicy]
"ShellActivationPolicy"=dword:00000001

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\CoreUI\Navigation\Timeouts]
"BeginHide"=dword:000927c0
"BeginShow"=dword:000927c0
"EndHide"=dword:000927c0
"EndShow"=dword:000927c0
"FirstPartyAnimation"=dword:000927c0
"FirstPartyQuickSwitching"=dword:000927c0
"FirstPartySystemKeyPressed"=dword:000927c0
"FirstPartyTargetState"=dword:000927c0
"Validation"=dword:000927c0

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\StateRepository]
"DependOnService"=hex(7):72,00,70,00,63,00,73,00,73,00,00,00,00,00
"DisplayName"="State Repository Service"
"ErrorControl"=dword:00000001
"ImagePath"="C:\\windows\\system32\\svchost.exe -k appmodel"
"ObjectName"="LocalSystem"
"Start"=dword:00000003
"Type"=dword:00000020

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\StateRepository\Parameters]
"ServiceDll"="C:\\windows\\system32\\windows.staterepository.dll"
"ServiceDllUnloadOnStop"=dword:00000001

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\tiledatamodelsvc]
"DependOnService"=hex(7):72,00,70,00,63,00,73,00,73,00,00,00,00,00
"DisplayName"="Tile Data model server"
"ErrorControl"=dword:00000001
"ImagePath"="C:\\windows\\system32\\svchost.exe -k appmodel"
"ObjectName"="LocalSystem"
"Start"=dword:00000002
"Type"=dword:00000020

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\tiledatamodelsvc\Parameters]
"ServiceDll"="C:\\windows\\system32\\tileobjserver.dll"
"ServiceDllUnloadOnStop"=dword:00000001

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\SvcHost\appmodel]
"AuthenticationCapabilities"=dword:00000000
"AuthenticationLevel"=dword:00000003
"CoInitializeSecurityAllowLowBox"=dword:00000001
"CoInitializeSecurityParam"=dword:00000001

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\SvcHost\LocalServiceNoNetwork]
"CoInitializeSecurityParam"=dword:00000001

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Winlogon]
"Shell"="explorer.exe"
"UserMgrLaunchShell"=dword:00000000

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Server]
"ClientExperienceEnabled"=dword:00000001

; The network icon opens VAN.dll's panel, Wine's: that of ShellExperienceHost.exe
; lists only what Windows' own Wi-Fi service knows
[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Control Panel\Settings\Network]
"ReplaceVan"=dword:00000002

; What prefix.go sets for the panels that stand in for the shell's own
[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\ImmersiveShell]
"UseWin32TrayClockExperience"=-

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\MTCUVC]
"EnableMTCUVC"=-

[HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced]
"ShowTaskViewButton"=-

[HKEY_CURRENT_USER\Software\Policies\Microsoft\Windows\Explorer]
"DisableNotificationCenter"=-

[-HKEY_LOCAL_MACHINE\Software\Classes\CLSID\{C2F03A33-21F5-47FA-B4BB-156362A2F239}\InprocServer32]

[HKEY_LOCAL_MACHINE\Software\Classes\CLSID\{A323554A-0FE1-4E49-AEE1-6722465D799F}\InprocServer32]
@="C:\\windows\\system32\\timedate.cpl"
"ThreadingModel"="Apartment"
`

// immersive10: Windows 10's own immersive shell runs in Explorer, and not win4wine's
// Start menu and flyouts (xp-explorer/helpers/startmenu10.c, flyouts10.c).
var immersive10 bool

func hasImmersive10(assets string) bool {
	return windowsVersion == "win10" && shellprefix.IsFile(pypath.Join(assets, immersive10Registry))
}

// useImmersive10 keeps the immersive shell's provider in Explorer.
func useImmersive10() {
	immersive10 = true
	shellOnly = append(shellOnly, serviceProvider)
	shellDisabled = without(shellDisabled, serviceProvider)
}

// installImmersive10 places the files, registers the shell and turns it on.
func installImmersive10(p *prefix, assets string) {
	files := pypath.Join(assets, immersive10Folder)
	ui := uiLanguage(assets)
	for _, source := range shellprefix.Glob(pypath.Join(files, "system32"), "*") {
		if !shellprefix.IsDir(source) {
			p.place(source, filepath.Join(p.system(), filepath.Base(source)))
		}
	}
	placeTree(p, pypath.Join(files, "system32", ui), filepath.Join(p.system(), ui))
	for _, folder := range []string{"System32/WinMetadata", "SystemResources"} {
		placeTree(p, pypath.Join(files, folder), filepath.Join(p.driveC(), "windows", folder))
	}
	if places := pypath.Join(files, "Start Menu Places"); shellprefix.IsDir(places) {
		placeTree(p, places, filepath.Join(p.driveC(), "ProgramData/Microsoft/Windows/Start Menu Places"))
	}
	// Each DLL finds its texts in a file beside it; the shell's own have theirs only in C:\w7
	for _, source := range shellprefix.Glob(filepath.Join(p.driveC(), "w7/native"), "*/*.mui") {
		p.place(source, filepath.Join(p.system(), filepath.Base(filepath.Dir(source)), filepath.Base(source)))
	}
	host := pypath.Join(winerun.Root(), ".local/bridge", shellHost)
	p.place(host, filepath.Join(p.driveC(), "w7", shellHost))

	registry := pypath.Join(assets, immersive10Registry)
	digest := immersive10Version + " " + sha256Hex(readFile(registry)) + "\n"
	marker := filepath.Join(p.Path, immersiveMarker)
	if shellprefix.IsFile(marker) && shellprefix.ReadText(marker) == digest {
		return
	}
	fmt.Println("Registering Windows 10's Start menu and Settings")
	func() {
		defer p.stop()
		// The registry's own entries of Settings are fuller than those from its manifest: last
		installPackages(p, assets)
		p.timed(600, "regedit", "/s", windowsPath(registry))
		p.registryText(registration10)
		group := `HKLM\Software\Microsoft\Windows NT\CurrentVersion\SvcHost`
		p.regKind(group, "appmodel", `StateRepository\0TileDataModelSvc`, "REG_MULTI_SZ")
		p.regKind(group, "LocalServiceNoNetwork", "CoreMessagingRegistrar", "REG_MULTI_SZ")
		p.Run("reg", "add", `HKLM\Software\Microsoft\Windows\CurrentVersion\ImmersiveShell\Launcher`, "/f")
		p.overrides10(assets)
		p.markSystem(`C:\ProgramData\Microsoft\Windows\Start Menu Places`) // its desktop.ini has the names
		// The service manager learns of the new services when it starts
		p.wait()
		p.stop()
		p.packageDatabase(assets)
		p.tiles(assets)
		p.wait()
	}()
	shellprefix.WriteText(marker, digest)
}

// overrides10 gives the shell, its hosts and the apps Windows' DLLs, and all others Wine's.
func (p *prefix) overrides10(assets string) {
	r := &regFile{}
	r.WriteString("Windows Registry Editor Version 5.00\n")
	const wine = `HKEY_CURRENT_USER\Software\Wine\`
	r.key(wine + `DllOverrides`)
	for _, name := range inWine10 {
		r.text(name, "builtin")
	}
	program := func(name string, lists ...[]string) {
		r.key(wine + `AppDefaults\` + name + `\DllOverrides`)
		for _, list := range lists {
			for _, dll := range list {
				r.text(dll, "native")
			}
		}
	}
	program("w7-explorer.exe", shell10)
	for _, name := range []string{"ApplicationFrameHost.exe", "ShellExperienceHost.exe", settingsApp, "RuntimeBroker.exe"} {
		program(name, native, shellOnly, shell10, apps10)
	}
	for _, name := range storeAppPrograms(assets) {
		if name != "ShellExperienceHost.exe" && name != settingsApp { // above
			program(name, native, shellOnly, shell10, apps10)
		}
	}
	// Voice Recorder: all other programs keep Wine's Media Foundation, as with 8.1's
	if shellprefix.IsFile(pypath.Join(assets, immersive10Folder, "system32", "mfcaptureengine.dll")) {
		r.key(wine + `AppDefaults\` + mediaApp + `\DllOverrides`)
		for _, name := range mediaOnly {
			r.text(name, "native")
		}
		for _, name := range mediaInWine {
			r.text(name, "builtin")
		}
		r.key(wine + `DllOverrides`)
		for _, name := range mediaOnly {
			// Wine has no mfps.dll
			if name != "mfps" {
				r.text(name, "builtin")
			}
		}
	}
	program(projectProgram, []string{"uianimation"})
	program("sihost.exe", native, shellOnly, shell10, apps10, host10)
	program(shellHost, native, shellOnly, shell10, apps10, host10)
	program("svchost.exe", services10)
	p.registryText(r.String())
}

// registryText imports the text of a .reg file.
func (p *prefix) registryText(text string) {
	file := filepath.Join(p.driveC(), "w7", "package.reg")
	shellprefix.Must(os.WriteFile(file, append([]byte{0xff, 0xfe}, utf16Bytes(strings.ReplaceAll(text, "\n", "\r\n"))...), 0o666))
	p.timed(600, "regedit", "/s", windowsPath(file))
	shellprefix.Must(os.Remove(file))
}

// packageDatabase makes the database of the installed packages, which Windows' service
// for installing them makes: that service does not run here. The tables are made by its
// own statements, the rows are written from the packages' manifests.
func (p *prefix) packageDatabase(assets string) {
	program := string(readFile(pypath.Join(assets, immersive10Folder, deploymentServer)))
	folder := filepath.Join(p.driveC(), "ProgramData/Microsoft/Windows/AppRepository")
	shellprefix.Must(os.MkdirAll(filepath.Join(folder, "Packages"), 0o777))
	for _, database := range []struct{ name, table, rows string }{
		{"StateRepository-Machine.srd", "ActivityContext", packageRows(storePackages(assets), time.Now())},
		{"StateRepository-Deployment.srd", "AppxManifest", ""},
	} {
		start := strings.Index(program, "DROP TABLE IF EXISTS "+database.table+";")
		if start < 0 {
			fmt.Fprintf(os.Stderr, "Not made, %s has not the statements for it: %s\n", deploymentServer, database.name)
			return
		}
		statements, _, _ := strings.Cut(program[start:], "\x00")
		file := filepath.Join(folder, database.name)
		script := filepath.Join(p.driveC(), "w7", "packages.sql")
		shellprefix.WriteText(script, "PRAGMA encoding = \"UTF-8\"; PRAGMA page_size = 1024;\nBEGIN;\n"+statements+"\n"+database.rows+
			"PRAGMA user_version = 768;\nCOMMIT;\n")
		p.timed(120, `C:\w7\`+shellHost, "/database", windowsPath(file+".new"), windowsPath(script))
		shellprefix.Must(os.Remove(script))
		for _, rest := range []string{"-wal", "-shm", "-journal"} {
			if err := os.Remove(file + rest); err != nil && !os.IsNotExist(err) {
				panic(err)
			}
		}
		shellprefix.Must(os.Rename(file+".new", file))
	}
}

// tiles enters the apps into the store of Start's tiles, which also keeps the list
// "All apps": as the database, what Windows' service for installing packages does.
func (p *prefix) tiles(assets string) {
	var lines strings.Builder
	for _, pkg := range storePackages(assets) {
		for _, app := range pkg.manifest.Applications.Application {
			if app.VisualElements.AppListEntry != "none" {
				lines.WriteString(pkg.tile(app))
			}
		}
	}
	file := filepath.Join(p.driveC(), "w7", "tiles.txt")
	shellprefix.Must(os.WriteFile(file, utf16Bytes(lines.String()), 0o666))
	p.timed(120, `C:\w7\`+shellHost, "/tiles", windowsPath(file))
	shellprefix.Must(os.Remove(file))
}

// tile is the line of an app for the helper: its ID, that in its package, and the
// properties by their numbers.
func (p storePackage) tile(app manifestApp) string {
	look := app.VisualElements
	if strings.HasSuffix(p.root, `\ImmersiveControlPanel`) {
		// Its manifest is still that of Windows 8; the shell has these (shell32.dll)
		look.DisplayName = "ms-resource:TileDisplayName"
		look.BackgroundColor, look.ForegroundText = "transparent", "light"
		look.Square44, look.Square150 = `images\logo.png`, `images\TileSmall.png`
		app.VisualElements = look
	}
	small := first(look.Square44, look.Square30, look.SmallLogo)
	line := p.family + "!" + app.ID + "\t" + app.ID
	add := func(key uint32, text string) {
		if text != "" {
			line += fmt.Sprintf("\t%x=%s", key, text)
		}
	}
	name := func(flag uint32) string { return strconv.FormatBool(app.nameFlags()&flag != 0) }
	add(0xf00bb, p.text(p.full, look.DisplayName))
	add(0xf003a, first(look.BackgroundColor, "transparent"))
	add(0xf0056, first(look.ForegroundText, "light"))
	add(0x10f0001, p.scaled(small))
	add(0x20f0001, p.scaled(first(look.Square150, look.Logo)))
	add(0x20f0057, strconv.FormatBool(p.system || app.nameFlags()&1 != 0))
	add(0x30f0001, p.scaled(first(look.DefaultTile.Wide310, look.DefaultTile.WideLogo)))
	add(0x30f0057, name(0x20))
	add(0x40f0001, p.scaled(small))
	add(0x80f0001, p.scaled(look.DefaultTile.Square310))
	add(0x80f0057, name(0x80))
	return line + "\n"
}

// scaled is the file of a picture of the package at the usual size: the manifest's
// "Logo.png" stands for "Logo.scale-100.png" and others for larger sizes.
func (p storePackage) scaled(path string) string {
	if path == "" {
		return ""
	}
	base, end, _ := cutLast(path, ".")
	for _, scale := range []string{".scale-100", "", ".scale-125", ".scale-150", ".scale-200", ".scale-140", ".scale-180", ".scale-400"} {
		if file := findFold(p.folder, base+scale+"."+end); file != "" {
			return p.root + `\` + base + scale + "." + end
		}
	}
	return ""
}

// cutLast is strings.Cut at the last SEPARATOR.
func cutLast(text, separator string) (string, string, bool) {
	if i := strings.LastIndex(text, separator); i >= 0 {
		return text[:i], text[i+len(separator):], true
	}
	return text, "", false
}

// version64 is a version ("10.0.10240.16384") as one number.
func version64(text string) uint64 { return binary.LittleEndian.Uint64(osVersion(text)) }

// argb is a manifest's colour ("#464646", "transparent") as the database has it.
func argb(text string) int32 {
	n, err := strconv.ParseUint(strings.TrimPrefix(text, "#"), 16, 32)
	if err != nil {
		return 0
	}
	if len(text) <= 7 {
		n |= 0xff000000
	}
	return int32(uint32(n))
}

// packageRows are the statements that enter PACKAGES, installed at NOW, for the user:
// the helper puts the user's security ID in place of @USER@.
func packageRows(packages []storePackage, now time.Time) string {
	var sql strings.Builder
	insert := func(table string, values ...any) {
		names, texts := []string{"_Revision", "_WorkId"}, []string{"1", "0"}
		if table == "PackageLocation" || table == "PackageUser" {
			names, texts = append(names, "_ShadowId", "_IsMarkedForDeletion"), append(texts, "0", "0")
		}
		for i := 0; i < len(values); i += 2 {
			names = append(names, `"`+values[i].(string)+`"`)
			switch value := values[i+1].(type) {
			case string:
				texts = append(texts, "'"+strings.ReplaceAll(value, "'", "''")+"'")
			case []byte:
				texts = append(texts, fmt.Sprintf("X'%x'", value))
			case nil:
				texts = append(texts, "NULL")
			default:
				texts = append(texts, fmt.Sprint(value))
			}
		}
		fmt.Fprintf(&sql, "INSERT INTO %s (%s) VALUES (%s);\n", table, strings.Join(names, ", "), strings.Join(texts, ", "))
	}
	null := func(text string) any {
		if text == "" {
			return nil
		}
		return text
	}
	sql.WriteString("INSERT INTO User (_UserID, _Revision, _WorkId, UserSid) VALUES (1, 1, 0, X'@USER@');\n")
	installed := now.Unix()*10_000_000 + 116_444_736_000_000_000 // in Windows' time
	application := 0
	for i, p := range packages {
		id, properties, identity := i+1, p.manifest.Properties, p.manifest.Identity
		family, least, tested := 1, first(p.manifest.Prerequisites.OSMinVersion, "10.0"), first(p.manifest.Prerequisites.OSMaxVersionTested, "10.0")
		if targets := p.manifest.Dependencies.TargetDeviceFamily; len(targets) > 0 {
			least, tested = targets[0].MinVersion, targets[0].MaxVersionTested
			if targets[0].Name == "Windows.Universal" {
				family = 0
			}
		}
		insert("PackageFamily", "_PackageFamilyID", id, "Name", identity.Name, "Publisher", identity.Publisher,
			"PublisherId", publisherID(identity.Publisher), "PackageFamilyName", p.family,
			"PackageSID", sidBytes(p.sid()...))
		insert("Package", "_PackageID", id, "PackageFamily", id, "ResourceId", null(identity.ResourceID),
			"Architecture", architecture(identity.Architecture), "Version", version64(identity.Version), "PackageFullName", p.full,
			"IsDevelopmentMode", 0, "IsInbox", 1, "PackageType", 1, "DisplayName", properties.DisplayName,
			"PublisherDisplayName", properties.PublisherDisplayName, "Description", null(properties.Description), "Logo", properties.Logo,
			"OSMinVersion", version64(least), "OSMaxVersionTested", version64(tested), "TargetDeviceFamily", id,
			"Capabilities", 0, "SupportedUsers", 0, "SignatureOrigin", 3, "PackageOrigin", 2, "Enterprise", 0, "SourceBundle", 0)
		insert("TargetDeviceFamily", "_TargetDeviceFamilyID", id, "Package", id, "Index", 0, "Name", family,
			"MinVersion", version64(least), "MaxVersion", version64(tested))
		index := 0
		for _, resource := range p.manifest.Resources.Resource {
			if resource.Language != "" {
				insert("Resource", "Package", id, "Index", index, "Language", resource.Language)
				index++
			}
		}
		insert("MrtPackage", "Package", id, "DisplayNameReference", p.text(p.full, properties.DisplayName),
			"PublisherDisplayNameReference", p.text(p.full, properties.PublisherDisplayName),
			"DescriptionReference", p.text(p.full, properties.Description), "LogoReference", p.picture(properties.Logo))
		insert("PackageLocation", "Package", id, "Volume", 1, "InstalledLocation", p.root)
		insert("PackageUser", "Package", id, "User", 1, "InstallTime", installed, "WhenRestored", 0, "IsExplicitlyInstalled", 1,
			"DeploymentState", 2, "PackageStatus", 0, "AppDataVolume", 1)
		for n, app := range p.manifest.Applications.Application {
			application++
			look := app.VisualElements
			hidden := 0
			if look.AppListEntry == "none" {
				hidden = 1
			}
			insert("Application", "_ApplicationID", application, "Package", id, "Index", n, "ApplicationType", 1,
				"PackageRelativeApplicationId", app.ID, "ApplicationUserModelId", p.family+"!"+app.ID, "DisplayName", look.DisplayName,
				"Description", look.Description, "Square150x150Logo", first(look.Square150, look.Logo),
				"Square44x44Logo", first(look.Square44, look.Square30, look.SmallLogo), "ForegroundText", first(look.ForegroundText, "light"),
				"BackgroundColor", argb(look.BackgroundColor), "Executable", app.Executable, "Entrypoint", app.EntryPoint,
				"LockScreenNotification", 0, "SplashScreenImage", null(look.SplashScreen.Image),
				"SplashScreenBackgroundColor", argb(first(look.SplashScreen.BackgroundColor, look.BackgroundColor)),
				"InitialRotationPreference", 0, "ApplicationViewMinWidth", 0, "AppListEntry", hidden)
			insert("MrtApplication", "Application", application, "DisplayNameReference", p.text(p.full, look.DisplayName),
				"DescriptionReference", p.text(p.full, look.Description),
				"Square150x150LogoReference", p.picture(first(look.Square150, look.Logo)),
				"Square44x44LogoReference", p.picture(first(look.Square44, look.Square30, look.SmallLogo)),
				"Wide310x150LogoReference", p.picture(first(look.DefaultTile.Wide310, look.DefaultTile.WideLogo)),
				"Square310x310LogoReference", p.picture(look.DefaultTile.Square310),
				"Square71x71LogoReference", p.picture(first(look.DefaultTile.Square71, look.DefaultTile.Square70)),
				"StartPageReference", "", "SplashScreenImageReference", p.picture(look.SplashScreen.Image))
		}
	}
	return sql.String()
}

// picture is what the database has for one of the package's pictures: the file, or the
// resource's name for one that is there in several sizes only.
func (p storePackage) picture(path string) string {
	if path == "" {
		return ""
	}
	if exact := findFold(p.folder, path); exact != "" {
		return `file://` + p.root + `\` + path
	}
	return p.file(p.full, path)
}

// findFold is the file PATH, a Windows path, below FOLDER, in whatever case it is there.
func findFold(folder, path string) string {
	for _, part := range strings.Split(strings.ReplaceAll(path, `\`, "/"), "/") {
		entries, _ := os.ReadDir(folder)
		found := ""
		for _, entry := range entries {
			if strings.EqualFold(entry.Name(), part) {
				found = filepath.Join(folder, entry.Name())
			}
		}
		if found == "" {
			return ""
		}
		folder = found
	}
	return folder
}

// architecture is a manifest's processor as the database has it.
func architecture(name string) int {
	switch pystr.Lower(name) {
	case "x86":
		return 0
	case "arm":
		return 5
	case "x64":
		return 9
	}
	return 11 // neutral
}
