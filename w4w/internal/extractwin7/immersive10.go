package extractwin7

import (
	"regexp"
	"strings"

	"win4wine/w4w/internal/hive"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pystr"
)

// Windows 10's own Start menu, Settings and what they run on: the immersive shell
// in Explorer and in sihost.exe, the XAML app ShellExperienceHost.exe, the packages'
// database and the tiles' service. All of it goes to OUTPUT/immersive10, laid out as
// in C:\windows, and is used unmodified (w4w/internal/win7/immersive10.go).

const (
	immersive10Folder   = "immersive10"
	immersive10Registry = "registry-immersive10.reg"
	// deploymentServer has the statements that make the packages' database
	// (Windows' service for packages is not used): only its texts are read.
	deploymentServer = "appxdeploymentserver.dll"
)

// immersive10Files: the shell, its hosts and services, and the apps' interface.
var immersive10Files = []string{
	"abovelockapphost.dll", "activationclient.dll", "activationmanager.dll", "appcontracts.dll", "applicationframe.dll", "applicationframehost.exe",
	"apprepapi.dll", "authbroker.dll", "authbrokerui.dll", "biwinrt.dll", "clipboardserver.dll", "cloudexperiencehostbroker.dll",
	"coremessaging.dll", "coreuicomponents.dll", "cryptowinrt.dll", "cscapi.dll", "dataexchange.dll", "davhlpr.dll",
	"desktopshellext.dll", "dsclient.dll", "efsadu.dll", "efswrt.dll", "elscore.dll", "esent.dll", "execmodelclient.dll",
	"execmodelproxy.dll", "firewallapi.dll", "fwbase.dll", "fwpolicyiomgr.dll", "globcollationhost.dll", "idstore.dll",
	"iertutil.dll", "lockappbroker.dll", "modernexecserver.dll", "mrmcorer.dll", "msftedit.dll", "msiltcfg.dll", "msxml6.dll",
	"msxml6r.dll", "ninput.dll", "notificationcontroller.dll", "notificationcontrollerps.dll", "notificationobjfactory.dll",
	"notificationplatformcomponent.dll", "ondemandbrokerclient.dll", "pcacli.dll", "quickactionsdatamodel.dll", "rtmediaframe.dll",
	"runtimebroker.exe", "sharehost.dll", "shutdownux.dll", "sihost.exe", "srpapi.dll", "staterepository.core.dll",
	"tileobjserver.dll", "twinui.appcore.dll", "uianimation.dll", "usermgrproxy.dll", "vaultcli.dll", "wincorlib.dll",
	"windows.applicationmodel.background.systemeventsbroker.dll", "windows.applicationmodel.background.timebroker.dll",
	"windows.applicationmodel.dll", "windows.devices.picker.dll", "windows.globalization.dll",
	"windows.globalization.fontgroups.dll", "windows.graphics.dll", "windows.graphics.printing.dll",
	"windows.internal.shell.broker.dll", "windows.internal.ui.logon.proxystub.dll", "windows.networking.ux.proxystub.dll",
	"windows.shell.search.urihandler.dll", "windows.shell.servicehostbuilder.dll", "windows.staterepository.dll",
	"windows.staterepositorybroker.dll", "windows.staterepositoryclient.dll", "windows.storage.applicationdata.dll",
	"windows.system.diagnostics.dll", "windows.ui.cred.dll", "windows.ui.dll", "windows.ui.input.inking.dll",
	"windows.ui.search.dll", "windows.ui.shell.dll", "windows.ui.xaml.dll", "windows.ui.xaml.maps.dll", "windows.ui.xaml.phone.dll",
	"windows.ui.xaml.resources.dll", "windows.web.dll", "wlidprov.dll", "wpnapps.dll", "wpncore.dll", "wpninprc.dll",
	"wpportinglibrary.dll",
}

// settings10Files: the Settings app's pages.
var settings10Files = []string{
	"developeroptionssettingshandlers.dll", "deviceelementsource.dll", "fhsettingsprovider.dll", "flightsettings.dll",
	"networkdesktopsettings.dll", "networkmobilesettings.dll", "passwordonwakesettingflyout.exe", "presentationsettings.exe",
	"scansetting.dll", "settingmonitor.dll", "settingsextensibilityhandlers.dll", "settingshandlers_closedcaptioning.dll",
	"settingshandlers_flashlight.dll", "settingshandlers_geolocation.dll", "settingshandlers_maps.dll",
	"settingshandlers_notifications.dll", "settingshandlers_nt.dll", "settingshandlers_onecore_batterysaver.dll",
	"settingshandlers_privacy.dll", "settingshandlers_signinoptions.dll", "settingshandlers_siuf.dll",
	"settingshandlers_storagesense.dll", "settingshandlers_useraccount.dll", "smartscreensettings.exe",
	"systemsettings.datamodel.dll", "systemsettings.deviceencryptionhandlers.dll", "systemsettings.handlers.dll",
	"systemsettings.useraccountshandlers.dll", "systemsettingsadminflows.exe", "systemsettingsbroker.exe",
	"systemsettingsremovedevice.exe", "systemsettingsthresholdadminflowui.dll", "wifiprofilessettinghandler.dll",
	"windows.management.workplace.workplacesettings.dll",
}

// media10Files: Windows' Media Foundation, with which Voice Recorder records and plays,
// where that app is. As for 8.1 (mediaFiles), its AAC decoder is not taken.
var media10Files = []string{
	"mf.dll", "mfaacenc.dll", "mfcaptureengine.dll", "mfcore.dll", "mfmediaengine.dll", "mfmp4srcsnk.dll", "mfnetcore.dll", "mfplat.dll",
	"mfps.dll", "mfreadwrite.dll", "mfsrcsnk.dll", "mfsvr.dll", "mftranscode.dll", "resampledmo.dll", "rtworkq.dll", "windows.media.dll",
	"windows.media.devices.dll", "windows.energy.dll",
}

// recorder10 is Voice Recorder's program.
var recorder10 = regexp.MustCompile(`^program files/windowsapps/microsoft\.windowssoundrecorder_[^/]*_x64__8wekyb3d8bbwe/soundrec\.exe$`)

// useMedia10: recorder10 is in the image.
var useMedia10 bool

// immersive10Trees: the Start menu and Settings themselves, the resources that they and
// the shell load, and the Windows Runtime's descriptions.
var immersive10Trees = regexp.MustCompile(`^windows/(systemapps/shellexperiencehost_cw5n1h2txyewy|immersivecontrolpanel|systemresources|system32/winmetadata)/.`)

// places10: the shortcuts at the lower left of the Start menu (File Explorer, Documents, ...)
// and their names (desktop.ini).
const places10 = "programdata/microsoft/windows/start menu places/"

// packages10 are the packages that the image's registry has already.
var packages10 = []string{"windows.immersivecontrolpanel_", "windows.devicesflow_", "windows.miracastview_", "windows.printdialog_"}

// classes10: DLLs with classes of the shell's that `w4w win7` has in the prefix anyway.
var classes10 = []string{"policymanager.dll", "searchfolder.dll", "veeventdispatcher.dll", "windows.storage.search.dll"}

// repository10 is the service with the packages' database, whose classes name it.
const repository10 = "StateRepository"

// keys10: what the shell and Settings look up besides classes, and the tiles' service
// (its classes have only its AppID).
var keys10 = []string{
	`Classes\AppID\{65E2E13A-7110-4912-9F03-9A42E253D8F6}`,
	`Classes\AppID\{30D49246-D217-465F-B00B-AC9DDD652EB7}`,
	`Classes\AppID\{0B789C73-D8DA-416D-B665-C1603676CEB1}`, // notifications, in Explorer
	`Classes\CLSID\{31143611-AC65-4568-AE76-8A9DAD50EA88}`,
	`Classes\CLSID\{D18705BE-FC2F-44C8-AEFF-1CD49AEA8FC1}`,
	`Classes\CLSID\{4661626C-9F41-40A9-B3F5-5580E80CB347}`,
	`Classes\CLSID\{4B6C85F1-A6D9-433A-9789-89EA153626ED}`,
	`Classes\CLSID\{CBC04AF1-25C7-4A4D-BB78-28284403510F}`,
	`Microsoft\Windows\CurrentVersion\AppModel`,
	`Microsoft\Windows\CurrentVersion\Appx`,
	`Microsoft\WindowsRuntime\Server\` + repository10,
	`Microsoft\SystemSettings`,
	`Microsoft\IdentityStore\Providers`,
	`Classes\AppUserModelId`, // names and pictures of the system's own messages
	`Microsoft\Windows\CurrentVersion\ActionCenter`,
	`Microsoft\Windows\CurrentVersion\Notifications\Controller`,
	`Microsoft\Windows\CurrentVersion\PushNotifications`,
}

// storeApps10: the apps that the usual editions of Windows 10 bring as packages (the LTSB
// has none) and that run in win4wine, and the C++ library they share.
var storeApps10 = regexp.MustCompile(`^program files/windowsapps/microsoft\.(windowscalculator|windowsalarms|windowssoundrecorder|vclibs\.140\.00)_[0-9.]+_x64__8wekyb3d8bbwe/.`)

// immersive10 selects the files.
func immersive10(s *selection, paths *omap.Map[string, string], langDir string) {
	useMedia10 = false
	for path := range paths.All() {
		useMedia10 = useMedia10 || recorder10.MatchString(path)
	}
	names := append(append([]string{}, immersive10Files...), settings10Files...)
	if useMedia10 {
		names = append(names, media10Files...)
	}
	for _, name := range names {
		s.want("Windows/System32/"+name, immersive10Folder+"/system32/"+name, true)
		s.want("Windows/System32/"+langDir+"/"+name+".mui", immersive10Folder+"/system32/"+langDir+"/"+name+".mui", false)
	}
	s.want("Windows/System32/"+deploymentServer, immersive10Folder+"/"+deploymentServer, true)
	s.want("Windows/System32/wintypes.dll", immersive10Folder+"/system32/"+typeProxyFile, true)
	for path, real := range paths.All() {
		if immersive10Trees.MatchString(path) && !strings.HasSuffix(path, "/") {
			s.wanted.Set(real, immersive10Folder+"/"+dropRunes(real, len("windows/")))
		}
		if strings.HasPrefix(path, places10) && !strings.HasSuffix(path, "/") {
			s.wanted.Set(real, immersive10Folder+"/Start Menu Places/"+dropRunes(real, len(places10)))
		}
		if storeApps10.MatchString(path) && !strings.HasSuffix(path, "/") {
			s.wanted.Set(real, "apps8/WindowsApps/"+dropRunes(real, len("program files/windowsapps/")))
		}
	}
}

// registry10 is the .reg text of the classes, interfaces and packages, from the
// finished registry (the software hive at PATH).
func registry10(path string) string {
	software := openHive(path)
	names := append(append(append([]string{}, immersive10Files...), settings10Files...), immersiveServers...)
	names = append(names, classes10...)
	if useMedia10 {
		names = append(names, media10Files...)
	}
	lines := []string{classRegistry(software, names)}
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
	packaged := func(name string) bool {
		for _, prefix := range packages10 {
			if strings.HasPrefix(name, prefix) {
				return true
			}
		}
		return false
	}
	own := func(name, key string) {
		if packaged(name) {
			export(key)
		}
	}
	each(`Classes\ActivatableClasses\Package`, own)
	each(`Classes\ActivatableClasses\CLSID`, func(name, key string) {
		if packaged(pystr.Lower(firstText(software, software.Open(key), "PackageMoniker"))) {
			export(key)
		}
	})
	each(`Microsoft\WindowsRuntime\ActivatableClassId`, func(name, key string) {
		class := software.Open(key)
		if firstText(software, class, "Server") != repository10 {
			return
		}
		export(key)
		if id := firstText(software, class, "CLSID"); id != "" {
			export(`Microsoft\WindowsRuntime\CLSID\` + id)
		}
	})
	each(`Classes\Extensions\ContractId`, func(name, key string) { each(key+`\PackageId`, own) })
	servers := map[string]bool{}
	for _, name := range names {
		servers[name] = true
	}
	each(`Classes\Interface`, func(name, key string) {
		proxies := pystr.Lower(firstText(software, software.Open(key+`\ProxyStubClsid32`), ""))
		if proxies == typeProxies || proxies != "" &&
			servers[serverFile(firstText(software, software.Open(`Classes\CLSID\`+proxies+`\InprocServer32`), ""))] {
			export(key)
		}
	})
	for _, key := range keys10 {
		export(key)
	}
	if useMedia10 {
		for _, key := range mediaKeys {
			export(key)
		}
	}
	lines = append(lines, `[HKEY_LOCAL_MACHINE\Software\Classes\CLSID\`+typeProxies+`\InProcServer32]`,
		`@="C:\\windows\\system32\\`+typeProxyFile+`"`, `"ThreadingModel"="Both"`, "")
	return strings.Join(lines, "\n") + "\n"
}
