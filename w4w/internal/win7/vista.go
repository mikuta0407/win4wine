package win7

import (
	"fmt"
	"path/filepath"

	"win4wine/w4w/internal/shellprefix"
)

// `w4w vista`: the same prefix for Windows Vista's shell, which Windows 7's
// grew from. Its files have Windows 7's places (C:\\w7), so that the Wine
// changes for Windows 7's shell hold for it too; what differs is here.

const vistaDescription = `Create and stage a dedicated 64-bit (WoW64) prefix for Windows Vista's shell (experimental).

  w4w vista create ASSETS PREFIX [--home HOME] [--wine WINE] [--theme basic|classic]
  w4w vista theme PREFIX basic|classic [--wine WINE]
  w4w vista stage PREFIX [--wine WINE]
  w4w vista builtin PREFIX PROGRAM... [--undo] [--wine WINE]

ASSETS is w4w extract-vista's output. As w4w win7, with Vista's shell DLLs:
the folder windows' bars are browseui.dll's, and DirectUI is within the DLLs
that use it, not in a dui70.dll.
`

// What differs between the two.
var (
	product       = "Windows 7"
	servicePack   = 1
	wallpaperFile = "Windows/img0.jpg"
	classicTheme  = `%SystemRoot%\resources\Ease of Access Themes\classic.theme`
	basicTheme    = `%SystemRoot%\resources\Ease of Access Themes\basic.theme`
	// shellVersion is WIN4WINE_SHELL_VERSION: Vista's shell runs as Windows 7's (WIN4WINE_SHELL=win7) but where this tells it apart.
	shellVersion = ""
)

func without(list []string, names ...string) []string {
	var out []string
	for _, x := range list {
		if !contains(names, x) {
			out = append(out, x)
		}
	}
	return out
}

func useVista() {
	product, servicePack, wallpaperFile, shellVersion = "Windows Vista", 2, "img24.jpg", "vista"
	classicTheme = `%SystemRoot%\resources\themes\Windows Classic.theme`
	marker = "vista-shell.json"
	native = append(without(native, "dui70", "profapi"), "browseui")
	noBuiltin = without(noBuiltin, "dui70")
	resources = without(resources, "DeviceCenter")
	appDefaults["cmd.exe"][0][2] = "vista"
}

// MainVista runs `w4w vista create|theme|stage|builtin ...` and returns the exit status.
func MainVista(args []string) int {
	useVista()
	return run("w4w vista", vistaDescription, args)
}

// vistaLicences: a value of Vista's product policy (the same in every
// edition). Without it shell32 fails to enumerate the Control Panel, whose
// pages stay empty.
func vistaLicences(p *prefix) {
	const name = "shell32-EnableProxyFeature"
	if shellVersion != "vista" {
		return
	}
	if _, ok := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"), `Software\\Wine\\LicenseInformation`)[name]; !ok {
		defer p.stop()
		p.regDword(`HKLM\Software\Wine\LicenseInformation`, name, 1)
	}
}

// vistaPowerPlans: Windows 7's manifests carry the three power plans, but
// Vista's Setup writes them itself, so its image has them in the SYSTEM hive
// only. Their settings' values are DefaultPowerSchemeValues in the manifests.
func vistaPowerPlans(p *prefix) {
	const plans = `HKLM\System\CurrentControlSet\Control\Power\User\PowerSchemes`
	const personality = `245d8541-3943-4422-b025-13a784f679b7`
	if shellVersion != "vista" || len(shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"),
		`System\\ControlSet001\\Control\\Power\\User\\PowerSchemes\\381b4222-f694-41f0-9685-ff5bb260df2e`)) > 0 {
		return
	}
	defer p.stop()
	for _, plan := range []struct {
		guid              string
		name, description int
		englishName       string
		english           string
		index             int64
	}{
		{"a1841308-3541-4fab-bc81-f71556f20b4a", 11, 10, "Power Saver",
			"Saves energy by reducing your computer performance where possible.", 0},
		{"8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c", 13, 12, "High Performance",
			"Favors performance, but may use more energy.", 1},
		{"381b4222-f694-41f0-9685-ff5bb260df2e", 15, 14, "Balanced (recommended)",
			"Automatically balances performance with energy consumption on capable hardware.", 2},
	} {
		key := plans + `\` + plan.guid
		p.regKind(key, "FriendlyName", fmt.Sprintf(`@%%SystemRoot%%\system32\powrprof.dll,-%d,%s`, plan.name, plan.englishName), "REG_EXPAND_SZ")
		p.regKind(key, "Description", fmt.Sprintf(`@%%SystemRoot%%\system32\powrprof.dll,-%d,%s`, plan.description, plan.english), "REG_EXPAND_SZ")
		p.regDword(key+`\`+personality, "ACSettingIndex", plan.index)
		p.regDword(key+`\`+personality, "DCSettingIndex", plan.index)
	}
}

// profileArguments: user-profile.exe makes Vista's Favorite Links, and no libraries.
func profileArguments() []string {
	if shellVersion == "vista" {
		return []string{"vista"}
	}
	return nil
}

func linksNames() string {
	if shellVersion == "vista" {
		return "[LocalizedFileNames]\r\nDocuments.lnk=@shell32.dll,-21770\r\nPictures.lnk=@shell32.dll,-21779\r\n" +
			"Music.lnk=@shell32.dll,-21790\r\n"
	}
	return linksINI
}

// vistaClients: the top of the Start menu, "Internet" and "E-mail", which
// Windows 7 no longer has. Both open the Linux desktop's default program.
// Wine's mail client entry keeps its MAPI DLL.
func vistaClients(p *prefix) {
	const clients = `HKLM\Software\Clients`
	if shellVersion != "vista" || len(shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"),
		`Software\\Clients\\StartMenuInternet\\Linux\\shell\\open\\command`)) > 0 {
		return
	}
	defer p.stop()
	// (gtk-launch starts a desktop entry by its ID)
	const start = `C:\windows\system32\start.exe /unix /bin/sh -c "`
	for _, c := range []struct{ kind, key, name, icon, command string }{
		{"StartMenuInternet", "Linux", "Web browser", "shell32.dll,-14",
			`gtk-launch $(xdg-settings get default-web-browser) || xdg-open http://`},
		{"Mail", "Native Mail Client", "Mail program", "imageres.dll,-20",
			`gtk-launch $(xdg-mime query default x-scheme-handler/mailto) || xdg-open mailto:`},
	} {
		key := clients + `\` + c.kind
		p.regDefault(key, c.key, "REG_SZ")
		p.regDefault(key+`\`+c.key, c.name, "REG_SZ")
		p.reg(key+`\`+c.key, "LocalizedString", c.name)
		p.regDefault(key+`\`+c.key+`\DefaultIcon`, `%SystemRoot%\system32\`+c.icon, "REG_EXPAND_SZ")
		p.regDefault(key+`\`+c.key+`\shell\open\command`, start+c.command+`"`, "REG_SZ")
		p.regDword(key+`\`+c.key+`\InstallInfo`, "IconsVisible", 1)
	}
}
