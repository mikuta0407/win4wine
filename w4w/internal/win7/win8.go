package win7

import "strings"

// windowsVersion is winecfg's name of the version that Windows 8's programs see.
var windowsVersion = "win8"

// `w4w win8`: the same prefix for Windows 8's desktop, which is Windows 7's
// grown further. As Vista's, its files have Windows 7's places (C:\\w7), so
// that the Wine changes for Windows 7's shell hold for it too.

const win8Description = `Create and stage a dedicated 64-bit (WoW64) prefix for Windows 8's desktop (experimental).

  w4w win8 create ASSETS PREFIX [--home HOME] [--wine WINE] 
  w4w win8 stage PREFIX [--wine WINE]
  w4w win8 builtin PREFIX PROGRAM... [--undo] [--wine WINE]

ASSETS is w4w extract-win8's output. As w4w win7, with Windows 8's shell DLLs.
`

// useWin8 sets what differs from Windows 7.
func useWin8() {
	product, servicePack, shellVersion = "Windows 8", 0, "8"
	marker = "win8-shell.json"
	native = append(native, "twinapi", "shcore", "bcp47langs", "inputswitch", "winlangdb")
	// intl.cpl (Region), which rundll32 runs, needs bcp47langs too
	noBuiltin = append(noBuiltin, "twinapi", "winlangdb", "bcp47langs")
	shellOnly = append(shellOnly, "twinui", "windows.ui.immersive")
	// The immersive shell (the Start screen, the charms) ends Explorer where a part
	// of it is missing. Explorer goes on without it, and win4wine has its own Start
	// screen (xp-explorer/helpers/startscreen.c). Windows 8's own runs from files
	// that have all of it (useImmersive).
	shellDisabled = append(shellDisabled, "windows.immersiveshell.serviceprovider")
	appDefaults["cmd.exe"][0][2] = "win8"
	themes = []string{"basic"}
}

const win81Description = `Create and stage a dedicated 64-bit (WoW64) prefix for Windows 8.1's desktop (experimental).

  w4w win81 create ASSETS PREFIX [--home HOME] [--wine WINE] 
  w4w win81 stage PREFIX [--wine WINE]
  w4w win81 builtin PREFIX PROGRAM... [--undo] [--wine WINE]

ASSETS is w4w extract-win81's output. As w4w win8, with Windows 8.1's shell DLLs.
`

// useWin81 sets what differs from Windows 8. shellVersion stays "8": Wine and
// the session draw and do the same for both.
func useWin81() {
	useWin8()
	product, windowsVersion = "Windows 8.1", "win81"
	// The last three are loaded by twinui.dll, shell32.dll and explorer.exe; Wine has none.
	shellOnly = append(shellOnly, "twinapi.appcore", "settingsyncpolicy", "appxalluserstore", "iuilp")
	marker = "win81-shell.json"
	appDefaults["cmd.exe"][0][2] = windowsVersion
}

const win10Description = `Create and stage a dedicated 64-bit (WoW64) prefix for Windows 10's desktop (experimental).

  w4w win10 create ASSETS PREFIX [--home HOME] [--wine WINE] 
  w4w win10 stage PREFIX [--wine WINE]
  w4w win10 builtin PREFIX PROGRAM... [--undo] [--wine WINE]

ASSETS is w4w extract-win10's output. As w4w win81, with Windows 10's shell DLLs.
`

// useWin10 sets what differs from Windows 8.1.
func useWin10() {
	useWin81()
	product, windowsVersion = "Windows 10", "win10"
	// A part of shell32.dll, for all that load it
	native = append(native, "windows.storage", "edputil")
	noBuiltin = append(noBuiltin, "edputil")
	shellOnly = append(shellOnly, "policymanager", "msvcp110_win", "wmiclnt")
	marker = "win10-shell.json"
	appDefaults["cmd.exe"][0][2] = windowsVersion
}

// MainWin10 runs `w4w win10 create|stage|builtin ...` and returns the exit status.
func MainWin10(args []string) int {
	useWin10()
	return run("w4w win10", win10Description, args)
}

// MainWin81 runs `w4w win81 create|stage|builtin ...` and returns the exit status.
func MainWin81(args []string) int {
	useWin81()
	return run("w4w win81", win81Description, args)
}

// MainWin8 runs `w4w win8 create|stage|builtin ...` and returns the exit status.
func MainWin8(args []string) int {
	useWin8()
	return run("w4w win8", win8Description, args)
}

// MainWin1507 runs `w4w win1507 create|stage|builtin ...`: the same shell from the media
// of version 1507's usual editions, whose Store apps come with it, in a prefix of its own.
func MainWin1507(args []string) int {
	useWin10()
	marker = "win1507-shell.json"
	return run("w4w win1507", strings.NewReplacer("w4w win10", "w4w win1507", "w4w extract-win10", "w4w extract-win1507").Replace(win10Description), args)
}
