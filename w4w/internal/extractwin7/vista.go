package extractwin7

import (
	"fmt"
	"os"
	"strings"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/hive"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

// `w4w extract-vista`: the same files from a Windows Vista SP2 x64 ISO,
// whose shell Windows 7's grew from. What Vista does not have is left out.

const vistaDescription = `Extract the files of Windows Vista's shell from a user supplied Vista SP2 x64 ISO.

  w4w extract-vista ISO OUTPUT

As w4w extract-win7, from the Ultimate image when there is one (else the
last), for the Vista shell prefix (w4w vista).
`

// VistaExtractVersion is ExtractVersion of extract-vista.
const VistaExtractVersion = 11

// vista: the media is Windows Vista's.
var vista bool

// vistaOnlyFiles: what Vista's shell has and Windows 7's session does not use:
// the folder windows' bars and bands (browseui.dll; ExplorerFrame.dll has
// them in Windows 7).
var vistaOnlyFiles = []string{"browseui.dll"}

// vistaSystemFiles: Windows Search's query parser (StructuredQuery.dll in
// Windows 7) with the property names it knows. The Start menu's search page
// needs it: without it the menu is never made. And the names of the
// accessible roles and actions, which Personalization's Desktop Background
// page loads by name (Wine has them within oleacc.dll).
var vistaSystemFiles = []string{"msshsq.dll", "oleaccrc.dll", "StructuredQuerySchema.bin", "StructuredQuerySchemaTrivial.bin"}
var vistaOnlyComponents = []string{"microsoft-windows-browseui"}

// vistaNetwork: the wizards' framework, in which "Connect to a network"
// (VAN.dll) is a window; Windows 7's has its own.
var vistaNetwork = []string{"xwizards.dll", "xwreg.dll", "xwtpw32.dll", "xwizard.dtd"}
var vistaNetworkComponents = []string{"microsoft-windows-xwizards", "microsoft-windows-xwizards-registration",
	"microsoft-windows-xwizards-win32plugin"}

func networkFiles() []string {
	if vista {
		return append(append([]string{}, network...), vistaNetwork...)
	}
	return network
}

// essential: the files that an image has to have: the shell is nothing without them.
var essential = map[string]bool{"Windows/explorer.exe": true, "Windows/System32/shell32.dll": true,
	"Windows/System32/browseui.dll": true, "Windows/System32/explorerframe.dll": true}

// vistaEditions: Vista's install.wim names an image's edition by its FLAGS.
var vistaEditions = map[string]string{"ULTIMATE": "Ultimate", "ENTERPRISE": "Enterprise", "BUSINESS": "Business",
	"HOMEPREMIUM": "Home Premium", "HOMEBASIC": "Home Basic", "STARTER": "Starter"}

func product() string {
	if vista {
		return "Windows Vista"
	}
	if win10 {
		return "Windows 10"
	}
	if win81 {
		return "Windows 8.1"
	}
	if win8 {
		return "Windows 8"
	}
	return "Windows 7"
}

// lacking reports something that every Windows 7 image has. Vista's lacks
// some of it (DirectUI is within its shell32.dll, and it has no Devices and Printers).
func lacking(format string, args ...any) {
	if !vista && !win8 || len(args) > 0 && essential[fmt.Sprint(args[0])] {
		panic(exit.Fail("Not in this "+product()+" image: "+format, args...))
	}
	if os.Getenv("W4W_VERBOSE") != "" {
		fmt.Fprintf(os.Stderr, "Not in "+product()+": "+format+"\n", args...)
	}
}

func vistaFiles() []string {
	if vista {
		return vistaOnlyFiles
	}
	if win10 {
		return append(append(append([]string{}, win8OnlyFiles...), win81OnlyFiles...), win10OnlyFiles...)
	}
	if win81 {
		return append(append([]string{}, win8OnlyFiles...), win81OnlyFiles...)
	}
	if win8 {
		return win8OnlyFiles
	}
	return nil
}

func vistaSystem() []string {
	if vista {
		return vistaSystemFiles
	}
	if win10 {
		return append(append(append([]string{}, win8SystemFiles...), win81SystemFiles...), win10SystemFiles...)
	}
	if win81 {
		return append(append([]string{}, win8SystemFiles...), win81SystemFiles...)
	}
	if win8 {
		return win8SystemFiles
	}
	return nil
}

func vistaComponents() []string {
	if vista {
		return vistaOnlyComponents
	}
	if win10 {
		return append(append([]string{}, win8OnlyComponents...), win10OnlyComponents...)
	}
	if win8 {
		return win8OnlyComponents
	}
	return nil
}

// wallpaper is the default desktop background.
func wallpaper() string {
	if vista {
		return "Windows/Web/Wallpaper/img24.jpg"
	}
	return "Windows/Web/Wallpaper/Windows/img0.jpg"
}

func preferredEdition() string {
	if vista {
		return "Ultimate"
	}
	return "Professional"
}

func extractVersion() int {
	if vista {
		return VistaExtractVersion
	}
	if win10 {
		return Win10ExtractVersion
	}
	if win81 {
		return Win81ExtractVersion
	}
	if win8 {
		return Win8ExtractVersion
	}
	return ExtractVersion
}

// MainVista runs `w4w extract-vista ISO OUTPUT`.
func MainVista(args []string) int {
	vista = true
	return command("w4w extract-vista", vistaDescription, args)
}

// actxprxy is the class of actxprxy.dll's interface proxies.
const actxprxy = "{c90250f3-4d7d-4991-9b69-a5c5bc1c2ae6}"

// proxyInterfaces is the .reg text of the shell's interfaces that
// actxprxy.dll marshals, from KEY of the software hive at PATH. Windows 7's
// component manifests register them; Vista's do not, and there the finished
// registry alone has them. Without them no shell object (thumbnail handlers
// in dllhost.exe, for one) can be used from another apartment or process.
func proxyInterfaces(path, key string) string {
	software := openHive(path)
	root := software.Open(key)
	if root == nil {
		return ""
	}
	var lines []string
	for _, i := range software.Subkeys(root) {
		proxy := software.Open(key + `\` + i.Name + `\ProxyStubClsid32`)
		if proxy == nil {
			continue
		}
		for _, v := range software.Values(proxy) {
			if v.Name == "" && pystr.Lower(strings.TrimRight(textenc.UTF16LEReplace(v.Data), "\x00")) == actxprxy {
				hive.Export(software, key+`\`+i.Name, `HKEY_CLASSES_ROOT\Interface\`+i.Name, &lines, nil, nil, true, nil)
				break
			}
		}
	}
	return "\n" + strings.Join(lines, "\n") + "\n"
}
