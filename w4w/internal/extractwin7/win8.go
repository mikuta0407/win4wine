package extractwin7

// `w4w extract-win8`: the same files from a Windows 8 x64 ISO, whose desktop
// is Windows 7's grown further. What Windows 8 does not have is left out.

const win8Description = `Extract the files of Windows 8's shell from a user supplied Windows 8 x64 ISO.

  w4w extract-win8 ISO OUTPUT

As w4w extract-win7, from the Professional image when there is one (else the
last), for the Windows 8 shell prefix (w4w win8).
`

// Win8ExtractVersion is ExtractVersion of extract-win8.
const Win8ExtractVersion = 12

// win8: the media is Windows 8's.
var win8 bool

// win8OnlyFiles: what Windows 8's shell has over Windows 7's: twinui.dll (the
// Start screen, the charms, the "Open with" window and the notifications),
// the drawing of its controls (Windows.UI.Immersive.dll), the folder
// windows' ribbon (UIRibbon.dll with its pictures), SHCore.dll, to which
// shell32 and shlwapi moved some of their functions, and the user's languages
// (winlangdb.dll, bcp47langs.dll) with the input indicator's (input*.dll).
var win8OnlyFiles = []string{"twinui.dll", "twinapi.dll", "windows.ui.immersive.dll", "uiribbon.dll", "uiribbonres.dll", "shcore.dll",
	"windows.immersiveshell.serviceprovider.dll", "winlangdb.dll", "bcp47langs.dll", "input.dll", "inputswitch.dll"}

// networkParts: from Windows 8 on the network icon has a component of its own.
func networkParts() []string {
	if vista {
		return append(append([]string{}, networkComponents...), vistaNetworkComponents...)
	}
	if win8 {
		return append(append([]string{}, networkComponents...), "microsoft-windows-pnidui",
			"microsoft-windows-networkstatus")
	}
	return networkComponents
}

// win8SystemFiles: what the network icon (pnidui.dll) loads, and the class
// that tells it which picture to show ("Network Status Interface").
var win8SystemFiles = []string{"ncaapi.dll", "networkstatus.dll"}
var win8OnlyComponents = []string{"microsoft-windows-twinui", "microsoft-windows-uiribbon", "microsoft-windows-shcore",
	"microsoft-windows-twinapi", "microsoft-windows-windowsuiimmersive", "microsoft-windows-i..ell-serviceprovider",
	"microsoft-windows-inputswitch", "microsoft-windows-bcp47languages", "microsoft-windows-wallpaperhost",
	"microsoft-windows-s..esktopwallpaperhost"}

// taskManagerCharts adds what Task Manager's graphs are drawn with from Windows 8 on.
func taskManagerCharts() {
	apps[0].files = append(apps[0].files, app{"amd64", "chartv.dll"})
}

// MainWin8 runs `w4w extract-win8 ISO OUTPUT`.
func MainWin8(args []string) int {
	win8 = true
	taskManagerCharts()
	return command("w4w extract-win8", win8Description, args)
}
