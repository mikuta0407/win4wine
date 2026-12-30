package extractwin7

import "strings"

// `w4w extract-win10`: as extract-win81, from a Windows 10 x64 ISO (build
// 10240: Enterprise 2015 LTSB, or version 1507's usual editions, which have Store apps).

const win10Description = `Extract the files of Windows 10's shell from a user supplied Windows 10 x64 ISO.

  w4w extract-win10 ISO OUTPUT [--wine WINE]

As w4w extract-win81, for the Windows 10 shell prefix (w4w win10). The ISO is
build 10240's, with sources/install.wim: Windows 10 Enterprise 2015 LTSB's, or
that of Windows 10 version 1507 (Home, Pro), whose Calculator, Alarms and Voice
Recorder apps are taken as well.
`

// Win10ExtractVersion is ExtractVersion of extract-win10.
const Win10ExtractVersion = 12

// win10: the media is Windows 10's (win8 and win81 are set too).
var win10 bool

// win10OnlyFiles: what Windows 10's shell has over Windows 8.1's: the part of shell32.dll
// that is windows.storage.dll now, and what settingsyncpolicy.dll, shell32.dll and
// stobject.dll (the tray's icons) load.
var win10OnlyFiles = []string{"windows.storage.dll", "policymanager.dll", "msvcp110_win.dll", "edputil.dll", "wmiclnt.dll"}
var win10OnlyComponents = []string{"microsoft-windows-m..ecore-winrt-storage"}

// win10SystemFiles: the search folders' part of shell32.dll, and what cmd.exe
// has outside itself, and the App-V events that shell32.dll reports to.
var win10SystemFiles = []string{"Windows.Storage.Search.dll", "cmdext.dll", "VEEventDispatcher.dll", "windows.immersiveshell.serviceprovider.dll", "dsreg.dll"}

// MainWin1507 runs `w4w extract-win1507 ISO OUTPUT [--wine WINE]`: the same for a
// desktop of its own beside that of the LTSB.
func MainWin1507(args []string) int {
	return mainWin10("w4w extract-win1507", strings.ReplaceAll(win10Description, "w4w extract-win10", "w4w extract-win1507"), args)
}

// MainWin10 runs `w4w extract-win10 ISO OUTPUT [--wine WINE]`.
func MainWin10(args []string) int { return mainWin10("w4w extract-win10", win10Description, args) }

func mainWin10(command, description string, args []string) int {
	win10 = true
	// calc.exe only starts the app where there is one; the program is this
	apps[0].files = append(apps[0].files, app{"amd64", "win32calc.exe"})
	return mainExpanded(command, description, args)
}
