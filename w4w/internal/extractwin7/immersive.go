package extractwin7

import (
	"regexp"
	"strings"

	"win4wine/w4w/internal/hive"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

// The immersive shell of Windows 8 and 8.1: the Start screen and the charms, which
// their own Explorer and twinui.dll draw. 10's is a XAML app and is not taken.

// immersiveFiles: what the immersive shell loads over win8OnlyFiles: the
// notification platform (wpncore.dll), the search box (msftedit.dll), touch and
// wheel (ninput.dll), the animations (uianimation.dll), the languages' groups of
// the list of all programs (windows.globalization.dll) and the first tiles
// (iuilp.dll), and Alt+Tab.
var immersiveFiles = []string{"wpncore.dll", "msftedit.dll", "ninput.dll", "uianimation.dll", "windows.globalization.dll", "iuilp.dll", "alttab.dll"}

// immersiveServers: the other DLLs whose classes the immersive shell needs.
var immersiveServers = []string{"twinui.dll", "twinapi.dll", "windows.ui.immersive.dll", "windows.immersiveshell.serviceprovider.dll",
	"explorerframe.dll", "authui.dll"}

// Windows 8's own app in the finished system, PC settings: a program of its
// own kind (DirectUI) that the Settings charm opens.
const (
	settingsPackage = "windows.immersivecontrolpanel"
	settingsFolder  = "windows/immersivecontrolpanel/"
	settingsLink    = "Immersive Control Panel.lnk"
	// uiProxies is the class of windows.ui.dll's interface proxies.
	uiProxies = "{144c71f2-7f10-4ab2-bb07-c38f5b9ae05e}"
	// typeProxies is wintypes.dll's, which is only taken for them: under a name
	// of its own (typeProxyFile), as Wine has a wintypes.dll that it keeps.
	typeProxies   = "{11659a23-5884-4d1b-9cf6-67d6f4f90b36}"
	typeProxyFile = "w8typesps.dll"
	// picker is the program that shows the apps' full-screen file dialogs, a
	// COM server with its class and its AppID.
	picker      = "PickerHost.exe"
	pickerClass = "{c58ca859-80bc-48df-8f06-ffa94a405bff}"
	pickerAppID = "{8DF61FB6-3223-4E2D-8A92-D937DDB0DF4C}"
)

// appFiles: what apps load over immersiveFiles: their windows (windows.ui.dll)
// and their resources (mrmcorer.dll); those with a XAML interface that, its ink,
// pictures and printing, and what they keep (applicationdata, vaultcli).
var appFiles = []string{"windows.ui.dll", "mrmcorer.dll", "windows.ui.xaml.dll", "windows.ui.input.inking.dll", "windows.graphics.dll",
	"windows.graphics.printing.dll", "windows.storage.applicationdata.dll", "cryptowinrt.dll", "vaultcli.dll"}

// immersiveOther: programs and pictures of 8.1's immersive shell: what draws a
// program's icon for its tile, and the empty picture that such a tile starts as.
var immersiveOther []string

// searchFiles are the places that 8.1's Search asks for results: programs,
// earlier searches, music, paths, protocols and contacts. The three that send
// what is typed to Bing (results, suggestions, zeroinput) are left out.
var searchFiles []string

// searchKeys: what opens such a file (.searchConnector-ms).
var searchKeys = []string{`Classes\.searchConnector-ms`, `Classes\SearchConnectorFolder`,
	`Classes\CLSID\{72b36e70-8700-42d6-a7f7-c9ab3323ee51}`, `Classes\CLSID\{7763B7C0-A5FD-4AA9-BD1B-58B17137236B}`}

// mediaFiles: 8.1's Media Foundation, with which its Sound Recorder records,
// converts and plays. Its AAC decoder (msauddecmft.dll) asks Windows' licensing
// service and is not taken: Wine's does that.
var mediaFiles []string

// mediaKeys: what Media Foundation and the shell look up besides classes: the
// AAC encoder, the preferred transforms and sources, plain AAC files, and what
// writes the title into a recording.
var mediaKeys = []string{
	`Classes\MediaFoundation\Transforms\` + aacEncoder,
	`Classes\MediaFoundation\Transforms\Categories\91c64bd0-f91e-4d8c-9276-db248279d975\` + aacEncoder,
	`Classes\MediaFoundation\Transforms\Preferred`,
	`Classes\MediaFoundation\Transforms\PreferredByOutputType`,
	`Classes\MediaFoundation\Transforms\DoNotUse`,
	`Classes\MediaFoundation\MediaSources\Preferred`,
	byteStreams + `.aac`, byteStreams + `.adt`, byteStreams + `.adts`,
	byteStreams + `audio/aac`, byteStreams + `audio/aacp`, byteStreams + `audio/vnd.dlna.adts`, byteStreams + `audio/x-aac`,
	`Microsoft\Windows\CurrentVersion\PropertySystem\PropertyHandlers\.m4a`,
}

const (
	aacEncoder  = "93af0c51-2275-45d2-a35b-f2ba21caed00"
	byteStreams = `Microsoft\Windows Media Foundation\ByteStreamHandlers\`
)

const (
	extractionHost      = "ThumbnailExtractionHost.exe"
	extractionHostClass = "{4545DEA0-2DFC-4906-A728-6D986BA399A9}"
	emptyTile           = "@TileEmpty1x1Image.png"
)

// appResources are the texts and pictures of 8.1's PC settings.
var appResources = regexp.MustCompile(`^windows/systemresources/windows\.(ui\.settings(app|handlers|adminflowui)|ui\.search|data\.timezones)/.`)

// storeApps: the apps that come with Windows 8 as packages and that run in
// win4wine. Those written in HTML (Mail, Weather, ...) need Internet
// Explorer's engine and are not taken.
var storeApps = regexp.MustCompile(`^program files/windowsapps/microsoft\.(reader)_[0-9.]+_x64__8wekyb3d8bbwe/.`)

// hasImmersive: the media are those of Windows 8 or 8.1.
func hasImmersive() bool { return win8 && !win10 }

// useImmersive81 adds what 8.1's immersive shell and apps load over 8's: the
// tiles' texts (windows.globalization.fontgroups.dll), and the search pane.
func useImmersive81() {
	immersiveFiles = append(immersiveFiles, "windows.globalization.fontgroups.dll", "windows.ui.search.dll", "twinui.appcore.dll",
		"globcollationhost.dll", "wincorlib.dll", "elscore.dll")
	immersiveServers = append(immersiveServers, "twinapi.appcore.dll", "shcore.dll")
	immersiveOther = []string{extractionHost, emptyTile}
	for _, name := range []string{"appcmd", "history", "music", "paths", "protocol", "contacts"} {
		searchFiles = append(searchFiles, "connectedsearch-"+name+".searchconnector-ms")
	}
	appFiles = append(appFiles, "fhcfg.dll", "systemsettingsdatabase.dll", "settingshandlers.dll", "systemsettings.handlers.dll",
		// notifications, background events, XML and files, for the store apps
		"windows.applicationmodel.dll", "wpnapps.dll", "msxml6.dll", "msxml6r.dll", "windows.web.dll", "biwinrt.dll", "searchfolder.dll",
		"windows.applicationmodel.background.systemeventsbroker.dll", "windows.applicationmodel.background.timebroker.dll")
	mediaFiles = []string{"windows.media.dll", "mf.dll", "mfcore.dll", "mfplat.dll", "mfreadwrite.dll", "mfcaptureengine.dll", "mftranscode.dll",
		"mfaacenc.dll", "mfmp4srcsnk.dll", "rtworkq.dll", "windows.system.display.dll", "windows.media.devices.dll", "mfmediaengine.dll",
		"mfsrcsnk.dll", "mfnetcore.dll", "mfsvr.dll", "resampledmo.dll", "mfps.dll"}
	storeApps = regexp.MustCompile(`^program files/windowsapps/microsoft\.(reader|windowscalculator|windowsalarms|windowssoundrecorder|vclibs\.120\.00)_[0-9.]+_x64__8wekyb3d8bbwe/.`)
}

// firstText is the first text among the values of KEY that NAME matches.
func firstText(h *hive.Hive, key *hive.Key, name string) string {
	if key == nil {
		return ""
	}
	for _, v := range h.Values(key) {
		if strings.EqualFold(v.Name, name) && (v.Kind == 1 || v.Kind == 2) {
			text, _, _ := strings.Cut(textenc.UTF16LEReplace(v.Data), "\x00")
			return text
		}
	}
	return ""
}

// immersiveRegistry is the .reg text of the immersive shell's COM and Windows
// Runtime classes, from the finished registry (the software hive at PATH): no
// component manifest that the other registrations come from has them all.
func immersiveRegistry(path string) string {
	return classRegistry(openHive(path), append(append([]string{}, immersiveFiles...), immersiveServers...))
}

// appRegistry is the .reg text of the apps: the package of PC settings, the
// classes of appFiles, the file dialogs' program and the interfaces that
// windows.ui.dll and wintypes.dll marshal. The other apps' packages are not in
// the image's registry: Windows adds them for each user from their manifests, as
// `w4w win7` does.
func appRegistry(path string) string {
	software := openHive(path)
	lines := []string{classRegistry(software, append(append([]string{}, appFiles...), mediaFiles...))}
	export := func(source string) {
		hive.Export(software, source, `HKEY_LOCAL_MACHINE\Software\`+source, &lines, nil, nil, true, nil)
	}
	each := func(key string, use func(name, key string)) {
		if root := software.Open(key); root != nil {
			for _, sub := range software.Subkeys(root) {
				use(pystr.Lower(sub.Name), key+`\`+sub.Name)
			}
		}
	}
	own := func(name, key string) {
		if strings.HasPrefix(name, settingsPackage+"_") {
			export(key)
		}
	}
	each(`Classes\ActivatableClasses\Package`, own)
	each(`Classes\ActivatableClasses\CLSID`, func(name, key string) {
		if strings.HasPrefix(pystr.Lower(firstText(software, software.Open(key), "PackageMoniker")), settingsPackage+"_") {
			export(key)
		}
	})
	each(`Classes\Extensions\ContractId`, func(name, key string) { each(key+`\PackageId`, own) })
	const model = `Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\`
	for _, key := range []string{`Repository\Families`, `Repository\Packages`, `SystemAppData`} {
		each(model+key, own)
	}
	// the interfaces whose proxies are in the DLLs that 8.1's shell and apps get
	proxyDLLs := map[string]bool{}
	if win81 {
		for _, names := range [][]string{immersiveFiles, immersiveServers, appFiles, mediaFiles} {
			for _, name := range names {
				proxyDLLs[name] = true
			}
		}
	}
	each(`Classes\Interface`, func(name, key string) {
		proxies := pystr.Lower(firstText(software, software.Open(key+`\ProxyStubClsid32`), ""))
		if proxies == uiProxies || proxies == typeProxies ||
			proxies != "" && proxyDLLs[serverFile(firstText(software, software.Open(`Classes\CLSID\`+proxies+`\InprocServer32`), ""))] {
			export(key)
		}
	})
	export(`Classes\CLSID\` + pickerClass)
	export(`Classes\AppID\` + pickerAppID)
	if win81 {
		export(`Classes\CLSID\` + extractionHostClass)
		export(`Classes\AppID\` + extractionHostClass)
	}
	lines = append(lines, `[HKEY_LOCAL_MACHINE\Software\Classes\CLSID\`+typeProxies+`\InProcServer32]`,
		`@="C:\\windows\\system32\\`+typeProxyFile+`"`, `"ThreadingModel"="Both"`, "")
	if win81 {
		// classes of wintypes.dll's that Wine's lacks, or has only the names of
		for _, class := range []string{"DataReader", "DataWriter"} {
			key := `Microsoft\WindowsRuntime\ActivatableClassId\Windows.Storage.Streams.` + class
			export(key)
			lines = append(lines, `[HKEY_LOCAL_MACHINE\Software\`+key+`]`, `"DllPath"="C:\\windows\\system32\\`+typeProxyFile+`"`, "")
		}
		for _, key := range append(append([]string{}, mediaKeys...), searchKeys...) {
			export(key)
		}
	}
	return strings.Join(lines, "\n") + "\n"
}

// serverFile is the name of the file in a class's server PATH.
func serverFile(path string) string {
	return pystr.Lower(pypath.Name(strings.ReplaceAll(strings.Trim(path, `"`), `\`, "/")))
}

// classRegistry is the .reg text of the COM and Windows Runtime classes whose
// DLLs are among NAMES.
func classRegistry(software *hive.Hive, names []string) string {
	servers := map[string]bool{}
	for _, name := range names {
		servers[name] = true
	}
	file := serverFile
	var lines []string
	export := func(source, target string) { hive.Export(software, source, target, &lines, nil, nil, true, nil) }
	const classes = `Classes\CLSID`
	if root := software.Open(classes); root != nil {
		for _, class := range software.Subkeys(root) {
			key := classes + `\` + class.Name
			local := firstText(software, software.Open(key+`\LocalServer32`), "")
			if servers[file(firstText(software, software.Open(key+`\InprocServer32`), ""))] ||
				(win81 || win10) && servers[file(firstText(software, software.Open(key+`\InprocHandler32`), ""))] ||
				win10 && strings.HasSuffix(pystr.Lower(local), ".exe") && servers[file(local)] ||
				servers[immersiveServers[0]] && strings.Contains(local, "SHCreateLocalServerRunDll") {
				export(key, `HKEY_LOCAL_MACHINE\Software\`+key)
			}
		}
	}
	const runtime = `Microsoft\WindowsRuntime\ActivatableClassId`
	if root := software.Open(runtime); root != nil {
		for _, class := range software.Subkeys(root) {
			if servers[file(firstText(software, class.Key, "DllPath"))] {
				export(runtime+`\`+class.Name, `HKEY_LOCAL_MACHINE\Software\`+runtime+`\`+class.Name)
			}
		}
	}
	return "Windows Registry Editor Version 5.00\n\n" + strings.Join(lines, "\n") + "\n"
}
