package win7

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// Windows 8's and 8.1's own Start screen and charms: their immersive shell, which
// runs in Explorer. 10, and files that an older w4w extracted, have
// win4wine's Start screen instead (xp-explorer/helpers/startscreen.c).

const (
	immersiveRegistry = "registry-immersive.reg"
	// immersiveMarker tells the session (session/supervisor.c) too.
	immersiveMarker = ".w7-immersive"
	// immersiveVersion: bump when the settings below change.
	immersiveVersion = "10"
	serviceProvider  = "windows.immersiveshell.serviceprovider"
	// appsRegistry: Windows 8's own part of its apps: PC settings, the apps'
	// interface and their file dialogs.
	appsRegistry = "registry-apps8.reg"
	// appStarter starts them (xp-explorer/helpers/w8apps.c)
	appStarter = "w8apps.dll"
	// settingIndex finds the settings for 8.1's Search (xp-explorer/helpers/w8settings.c)
	settingIndex = "w8settings.dll"
)

// settingsApp: PC settings' program, whose folder is Windows' own.
const (
	settingsApp  = "SystemSettings.exe"
	settingsLink = "Immersive Control Panel.lnk"
	// settingsFamily is its package.
	settingsFamily = "windows.immersivecontrolpanel_cw5n1h2txyewy"
	// projectProgram is Win+P's panel.
	projectProgram = "DisplaySwitch.exe"
	// filePicker shows the apps' full-screen file dialogs, for all of them.
	filePicker = "PickerHost.exe"
)

// appPackage matches the key of an app package in appsRegistry.
var appPackage = regexp.MustCompile(`(?m)^\[(HKEY_LOCAL_MACHINE\\Software\\Classes\\ActivatableClasses\\Package\\[^\\\]]+)\]`)

// appOnly: Windows' DLLs that only the apps get, storeOnly those that only the
// apps with a XAML interface do.
var (
	appOnly   = []string{"windows.ui", "mrmcorer"}
	storeOnly = []string{"windows.ui.xaml", "windows.ui.input.inking", "windows.graphics", "windows.graphics.printing",
		"windows.storage.applicationdata", "cryptowinrt", "vaultcli"}
)

// immersiveOnly: those that Wine has no DLL of, and those that all programs
// but the shell keep Wine's of.
var (
	immersiveOnly   = []string{"wpncore", "iuilp", "alttab"}
	immersiveInWine = []string{"msftedit", "ninput", "uianimation", "windows.globalization"}
)

// immersive81: those of 8.1's shell and PC settings over 8's. Its shell shows
// the search pane with the apps' XAML interface, and so loads storeOnly too.
var immersive81 = []string{"twinui.appcore", "windows.globalization.fontgroups", "windows.ui.search", "globcollationhost", "wincorlib",
	"elscore", "fhcfg", "systemsettingsdatabase", "settingshandlers", "systemsettings.handlers"}

// storeOnly81: those that 8.1's store apps load too, and storeRuntime the C++
// runtime for such apps, whose package is copied next to them.
var (
	storeOnly81 = []string{"windows.applicationmodel", "wpnapps", "msxml6", "msxml6r", "windows.web", "biwinrt", "searchfolder",
		"windows.applicationmodel.background.systemeventsbroker", "windows.applicationmodel.background.timebroker"}
	// mediaOnly is 8.1's Media Foundation, for mediaApp only: all others keep
	// Wine's, which that has its part of too (mediaInWine).
	mediaOnly = []string{"windows.media", "mf", "mfcore", "mfplat", "mfreadwrite", "mfcaptureengine", "mftranscode", "mfaacenc", "mfmp4srcsnk",
		"rtworkq", "windows.system.display", "windows.media.devices", "mfmediaengine", "mfsrcsnk", "mfnetcore", "mfsvr", "resampledmo", "mfps"}
	mediaInWine  = []string{"windows.media.mediacontrol", "msauddecmft"}
	storeRuntime = []string{"msvcr120_app", "msvcp120_app", "vccorlib120_app", "vcamp120_app", "vcomp120_app"}
)

// mediaApp is Sound Recorder's program.
const mediaApp = "SoundRec.exe"

// mediaFiles is mediaOnly if ASSETS has them.
func mediaFiles(assets string) []string {
	if hasImmersive81(assets) && shellprefix.IsFile(pypath.Join(assets, "system32", "mfcaptureengine.dll")) {
		return mediaOnly
	}
	return nil
}

// storeFiles is storeOnly for the Windows in ASSETS.
func storeFiles(assets string) []string {
	if hasImmersive81(assets) {
		return append(append([]string{}, storeOnly...), storeOnly81...)
	}
	return storeOnly
}

// hasImmersive81: the immersive shell in ASSETS is 8.1's.
func hasImmersive81(assets string) bool {
	return hasImmersive(assets) && shellprefix.IsFile(pypath.Join(assets, "system32", immersive81[0]+".dll"))
}

// hasImmersive: the prefix is Windows 8's, and ASSETS has its immersive shell.
func hasImmersive(assets string) bool {
	return windowsVersion != "win10" && shellVersion == "8" && assets != "" && shellprefix.IsFile(pypath.Join(assets, immersiveRegistry))
}

// hasApps: ASSETS has Windows 8's own apps too, and the bridge what starts them.
func hasApps(assets string) bool {
	return hasImmersive(assets) && shellprefix.IsFile(pypath.Join(assets, appsRegistry)) &&
		shellprefix.IsFile(pypath.Join(winerun.Root(), ".local/bridge", appStarter))
}

// appFiles places the apps' files and win4wine's starter.
func appFiles(p *prefix, assets string) {
	ui := uiLanguage(assets)
	for _, name := range append(append(append([]string{}, appOnly...), storeFiles(assets)...), mediaFiles(assets)...) {
		if !shellprefix.IsFile(pypath.Join(assets, "system32", name+".dll")) {
			continue
		}
		p.place(pypath.Join(assets, "system32", name+".dll"), filepath.Join(p.system(), name+".dll"))
		if mui := pypath.Join(assets, "system32", ui, name+".dll.mui"); shellprefix.IsFile(mui) {
			p.place(mui, filepath.Join(p.system(), ui, name+".dll.mui"))
		}
	}
	placeTree(p, pypath.Join(assets, "apps8/ImmersiveControlPanel"), filepath.Join(p.Path, "drive_c/windows/ImmersiveControlPanel"))
	// 8.1 only
	if source := pypath.Join(assets, "apps8/SystemResources"); shellprefix.IsDir(source) {
		placeTree(p, source, filepath.Join(p.Path, "drive_c/windows/SystemResources"))
	}
	// The interfaces that Windows' wintypes.dll marshals, under a name of its own: Wine's stays
	for _, name := range []string{filePicker, "w8typesps.dll", "ThumbnailExtractionHost.exe", "@TileEmpty1x1Image.png"} {
		if source := pypath.Join(assets, "system32", name); shellprefix.IsFile(source) {
			p.place(source, filepath.Join(p.system(), name))
		}
	}
	for _, source := range shellprefix.Glob(pypath.Join(assets, "system32"), "connectedsearch-*") {
		p.place(source, filepath.Join(p.system(), filepath.Base(source)))
	}
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	own := []string{appStarter, "w8-app.exe"}
	if hasImmersive81(assets) {
		own = append(own, settingIndex)
	}
	for _, name := range own {
		p.place(pypath.Join(bridge, name), filepath.Join(p.Path, "drive_c/w7", name))
	}
}

// apps8 registers Windows 8's own apps. The shell starts an app through a class
// of twinui.dll's that needs Windows' licensing service, which Wine has not:
// w8apps.dll takes its place, starts the apps marked here (they are part of
// Windows) and leaves all others to Windows' class. 8.1's shell starts them itself.
func apps8(p *prefix, assets string) {
	p.timed(600, "regedit", "/s", windowsPath(pypath.Join(assets, appsRegistry)))
	starters := []string{"{6B0F7C52-2F0E-4C39-9D0A-573457617070}"}
	if !hasImmersive81(assets) {
		starters = append(starters, "{45BA127D-10A8-46EA-8AB7-56EA9078943C}")
	}
	for _, class := range starters {
		key := `HKLM\Software\Classes\CLSID\` + class + `\InprocServer32`
		p.regDefault(key, `C:\w7\`+appStarter, "REG_SZ")
		p.reg(key, "ThreadingModel", "Both")
	}
	text := textenc.UTF16(readFile(pypath.Join(assets, appsRegistry)))
	for _, m := range appPackage.FindAllStringSubmatch(text, -1) {
		p.regDword(m[1], "Win4WineApp", 1)
	}
	for _, name := range append(append([]string{}, appOnly...), storeFiles(assets)...) {
		p.reg(`HKCU\Software\Wine\DllOverrides`, name, "builtin")
	}
	if media := mediaFiles(assets); media != nil {
		overrides := `HKCU\Software\Wine\AppDefaults\` + mediaApp + `\DllOverrides`
		for _, name := range media {
			// Wine has no mfps.dll: whoever needs the interfaces' proxies gets this one
			if name != "mfps" {
				p.reg(`HKCU\Software\Wine\DllOverrides`, name, "builtin")
			}
			p.reg(overrides, name, "native")
		}
		for _, name := range mediaInWine {
			p.reg(overrides, name, "builtin")
		}
	}
	// Win+P's panel moves with Windows' own animations
	p.reg(`HKCU\Software\Wine\AppDefaults\`+projectProgram+`\DllOverrides`, "uianimation", "native")
	// The shell reads the apps' names and pictures
	p.reg(`HKCU\Software\Wine\AppDefaults\w7-explorer.exe\DllOverrides`, "mrmcorer", "native")
	stores := storeAppPrograms(assets)
	for _, program := range append([]string{settingsApp, filePicker}, stores...) {
		overrides := `HKCU\Software\Wine\AppDefaults\` + program + `\DllOverrides`
		for _, name := range append(append(append([]string{}, native...), shellOnly...), appOnly...) {
			p.reg(overrides, name, "native")
		}
		if contains(stores, program) || hasImmersive81(assets) {
			for _, name := range storeFiles(assets) {
				p.reg(overrides, name, "native")
			}
		}
		if contains(stores, program) && hasImmersive81(assets) {
			for _, name := range storeRuntime {
				p.reg(overrides, name, "native")
			}
		}
		// Wine's Common Controls, with which they were tried
		p.reg(overrides, "comctl32", "builtin")
	}
	if hasImmersive81(assets) {
		for _, name := range storeFiles(assets) {
			p.reg(`HKCU\Software\Wine\AppDefaults\w7-explorer.exe\DllOverrides`, name, "native")
		}
		p.reg(`HKCU\Software\Wine\AppDefaults\w7-explorer.exe\DllOverrides`, "windows.ui", "native")
		search81(p)
		// It starts the apps itself
		if firstTiles(p, assets) {
			// Buttons for running apps on the taskbar, as Windows' setup has it for a computer without a touch screen
			p.regDword(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`, "StoreAppsOnTaskbar", 1)
		}
	}
	// Alt+Tab's box
	p.reg(`HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\ShellServiceObjects\{A1607060-5D4C-467a-B711-2B59A6F25957}`,
		"AutoStart", "")
	installPackages(p, assets)
	programs := filepath.Join(p.Path, "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs")
	shellprefix.Must(os.MkdirAll(programs, 0o777))
	p.place(pypath.Join(assets, "startmenu", settingsLink), filepath.Join(programs, settingsLink))
}

// search81 sets up 8.1's Search.
func search81(p *prefix) {
	// Nothing that is typed goes to Bing, as with "Use Bing to search online" turned off
	p.regDword(`HKLM\Software\Microsoft\Windows\CurrentVersion\ConnectedSearch`, "ConnectedSearchUseWeb", 0)
	// It wants a number of the computer's: one that says nothing
	p.reg(`HKLM\Software\Microsoft\SQMClient`, "MachineId", "{00000000-0000-0000-0000-000000000000}")
	// Family Safety's settings are in a service: without the class nobody has any
	p.Try("reg", "delete", `HKLM\Software\Microsoft\WindowsRuntime\ActivatableClassId\Windows.FamilySafety.Internal.UserSettings`, "/f")
	// The settings, which Windows has in its search service's index (xp-explorer/helpers/w8settings.c)
	const handler = "{7C4F1AB2-55D0-4C0E-9D4B-2E617AD308C5}"
	key := `HKLM\Software\Classes\CLSID\` + handler
	p.regDefault(key, "win4wine: Windows 8.1's settings in its search", "REG_SZ")
	p.regDword(key, "DisableProcessIsolation", 1)
	p.regDword(key+`\OverrideFileSystemProperties`, "System.ItemNameDisplay", 1)
	p.regDefault(key+`\InprocServer32`, `C:\w7\`+settingIndex, "REG_SZ")
	p.reg(key+`\InprocServer32`, "ThreadingModel", "Both")
	p.reg(`HKLM\Software\Microsoft\Windows\CurrentVersion\PropertySystem\SystemPropertyHandlers`, ".settingcontent-ms", handler)
	overrides := "msxml6,mrmcorer,windows.ui=n"
	var env []string
	for _, entry := range p.Env {
		if value, ok := strings.CutPrefix(entry, "WINEDLLOVERRIDES="); !ok {
			env = append(env, entry)
		} else if value != "" {
			overrides = value + ";" + overrides
		}
	}
	env = append(env, "WINEDLLOVERRIDES="+overrides)
	// Without it Search makes the index itself when it is first used, slowly
	p.Call(shellprefix.Call{NoCheck: true, Timeout: 120 * time.Second, Env: env}, `C:\w7\w7-rundll32.exe`,
		`C:\w7\`+settingIndex+",IndexSettings", `C:\windows\ImmersiveControlPanel\Settings`)
}

// useImmersive adds the immersive shell's DLLs to the shell's.
func useImmersive(assets string) {
	if hasImmersive10(assets) && !immersive10 {
		useImmersive10()
	}
	if !hasImmersive(assets) || contains(shellOnly, immersiveOnly[0]) {
		return
	}
	if hasImmersive81(assets) {
		immersiveOnly = append(immersiveOnly, immersive81...)
	}
	shellOnly = append(append(append(shellOnly, serviceProvider), immersiveOnly...), immersiveInWine...)
	var disabled []string
	for _, name := range shellDisabled {
		if name != serviceProvider {
			disabled = append(disabled, name)
		}
	}
	shellDisabled = disabled
}

// immersive registers the immersive shell and turns it on.
func immersive(p *prefix, assets string) {
	if hasImmersive10(assets) {
		installImmersive10(p, assets)
	}
	if !hasImmersive(assets) {
		return
	}
	registry := pypath.Join(assets, immersiveRegistry)
	apps := hasApps(assets)
	if apps {
		appFiles(p, assets)
	}
	// Again after each update of Wine too (wineboot -u), which registers its own classes over these
	digest := immersiveVersion + " " + sha256Hex(readFile(registry))
	if apps {
		digest += " " + sha256Hex(readFile(pypath.Join(assets, appsRegistry)))
	}
	if timestamp := filepath.Join(p.Path, ".update-timestamp"); shellprefix.IsFile(timestamp) {
		digest += " " + pystr.Strip(shellprefix.ReadText(timestamp))
	}
	digest += "\n"
	marker := filepath.Join(p.Path, immersiveMarker)
	if shellprefix.IsFile(marker) && shellprefix.ReadText(marker) == digest {
		return
	}
	name := "Windows 8"
	if hasImmersive81(assets) {
		name = "Windows 8.1"
	}
	fmt.Println("Registering " + name + "'s Start screen, charms and apps")
	defer p.stop()
	p.timed(600, "regedit", "/s", windowsPath(registry))
	p.startButton()
	for _, name := range append(append([]string{serviceProvider}, immersiveOnly...), immersiveInWine...) {
		p.reg(`HKCU\Software\Wine\AppDefaults\w7-explorer.exe\DllOverrides`, name, "native")
	}
	for _, name := range immersiveInWine {
		p.reg(`HKCU\Software\Wine\DllOverrides`, name, "builtin")
	}
	// Wine's own, which a prefix gets with an update of Wine only
	for name, value := range map[string]string{"DllPath": `C:\windows\system32\combase.dll`} {
		p.reg(`HKLM\Software\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Foundation.ExtensionCatalog`, name, value)
	}
	// The Share and Devices charms: rundll32 only tells the shell to open them,
	// and Wine's own keeps Wine's shell32.
	for _, class := range []string{"{549E57E9-B362-49D1-B679-B64D510EFE4B}", "{2F93C02D-77F9-46B4-95FB-8CBB81EEB62C}"} {
		p.regDefault(`HKLM\Software\Classes\CLSID\`+class+`\LocalServer32`,
			`C:\w7\w7-rundll32.exe shell32.dll,SHCreateLocalServerRunDll `+class, "REG_SZ")
	}
	// The Start screen comes first at logon, as on a client edition
	p.regDword(`HKLM\Software\Microsoft\Windows NT\CurrentVersion\Server`, "ClientExperienceEnabled", 1)
	// Where the first tiles are looked for besides Windows' own
	p.Run("reg", "add", `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\SVDEn`, "/f")
	programs := filepath.Join(p.Path, "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs")
	if source := pypath.Join(assets, "startmenu/Desktop.lnk"); shellprefix.IsFile(source) {
		shellprefix.Must(os.MkdirAll(programs, 0o777))
		p.place(source, filepath.Join(programs, "Desktop.lnk"))
	}
	if apps {
		apps8(p, assets)
	}
	p.wait()
	shellprefix.WriteText(marker, digest)
}
