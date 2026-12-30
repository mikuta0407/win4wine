// Command w4w runs win4wine's tools, one subcommand each.
package main

import (
	"fmt"
	"os"

	"win4wine/w4w/internal/checkstaged"
	"win4wine/w4w/internal/create"
	"win4wine/w4w/internal/daclbackup"
	"win4wine/w4w/internal/display"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/extract9x"
	"win4wine/w4w/internal/extractnt4"
	"win4wine/w4w/internal/extractreactos"
	"win4wine/w4w/internal/extractwfw"
	"win4wine/w4w/internal/extractwin2"
	"win4wine/w4w/internal/extractwin2k"
	"win4wine/w4w/internal/extractwin7"
	"win4wine/w4w/internal/extras"
	"win4wine/w4w/internal/hivetoreg"
	"win4wine/w4w/internal/manifests"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/migrate"
	"win4wine/w4w/internal/patchstate"
	"win4wine/w4w/internal/pins"
	"win4wine/w4w/internal/progress"
	"win4wine/w4w/internal/reactos"
	"win4wine/w4w/internal/scripttools"
	"win4wine/w4w/internal/sharerights"
	"win4wine/w4w/internal/showrights"
	"win4wine/w4w/internal/stage"
	"win4wine/w4w/internal/win2k"
	"win4wine/w4w/internal/win7"
	"win4wine/w4w/internal/wineinstall"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xpcomponents"
	"win4wine/w4w/internal/xpmedia"
	"win4wine/w4w/internal/xpnetwork"
	"win4wine/w4w/internal/xpprefix"
	"win4wine/w4w/internal/xpreg"
	"win4wine/w4w/internal/xpschemes"
)

type command struct {
	name  string
	about string
	main  func([]string) int
}

var commands = []command{
	{"extract", "extract XP's files from your own ISO", extract.Main},
	{"extract-win7", "extract Windows 7's files from your own ISO", extractwin7.Main},
	{"extract-vista", "extract Windows Vista's files from your own ISO", extractwin7.MainVista},
	{"extract-win8", "extract Windows 8's files from your own ISO", extractwin7.MainWin8},
	{"extract-win10", "extract Windows 10's files from your own ISO", extractwin7.MainWin10},
	{"extract-win1507", "extract Windows 10 1507's files from your own ISO", extractwin7.MainWin1507},
	{"extract-win81", "extract Windows 8.1's files from your own ISO", extractwin7.MainWin81},
	{"extract-win2k", "extract Windows 2000's files from your own ISO", extractwin2k.Main},
	{"extract-nt4", "extract Windows NT 4.0's files from your own ISO", extractnt4.Main},
	{"extract-winme", "extract Windows Me's files from your own ISO", extract9x.MainMe},
	{"extract-win98", "extract Windows 98's files from your own ISO", extract9x.Main98},
	{"extract-win95", "extract Windows 95's files from your own ISO", extract9x.Main95},
	{"extract-win101", "extract Windows 1.01's files from your own disk images", extractwin2.Main101},
	{"extract-win211", "extract Windows 2.11's files from your own disk images", extractwin2.Main211},
	{"extract-wfw311", "extract Windows for Workgroups 3.11's files from your own disks", extractwfw.Main},
	{"extract-nt351", "extract Windows NT 3.51's files from your own ISO", extractnt4.Main351},
	{"extract-reactos", "download ReactOS and extract its shell's files", extractreactos.Main},
	{"media", "the language of extracted XP files", media.Main},
	{"manifests", "Windows 7 component manifests as a .reg file", manifests.Main},
	{"create", "create an XP shell prefix", create.Main},
	{"stage", "restore an XP shell prefix after a Wine update", stage.Main},
	{"extras", "XP Explorer's additions in an XP shell prefix", extras.Main},
	{"display", "theme, Start menu, DPI and font smoothing", display.Main},
	{"migrate", "move a 32-bit XP prefix to a WoW64 one", migrate.Main},
	{"hive-to-reg", "export shell keys of local XP hives", hivetoreg.Main},
	{"win7", "create or stage a Windows 7 shell prefix", win7.Main},
	{"vista", "create or stage a Windows Vista shell prefix", win7.MainVista},
	{"win8", "create or stage a Windows 8 shell prefix", win7.MainWin8},
	{"win10", "create or stage a Windows 10 shell prefix", win7.MainWin10},
	{"win1507", "create or stage a Windows 10 1507 shell prefix", win7.MainWin1507},
	{"win81", "create or stage a Windows 8.1 shell prefix", win7.MainWin81},
	{"reactos", "create or stage a ReactOS shell prefix", reactos.Main},
	{"win2k", "create or stage a Windows 2000 shell prefix", win2k.Main},
	{"nt4", "create or stage a Windows NT 4.0 shell prefix", win2k.MainNT4},
	{"winme", "create or stage a Windows Me shell prefix", win2k.MainWinMe},
	{"win98", "create or stage a Windows 98 shell prefix", win2k.MainWin98},
	{"win95", "create or stage a Windows 95 shell prefix", win2k.MainWin95},
	{"wfw311", "create or stage a Windows for Workgroups 3.11 shell prefix", win2k.MainWfw311},
	{"win101", "create or stage a Windows 1.01 shell prefix", win2k.MainWin101},
	{"win211", "create or stage a Windows 2.11 shell prefix", win2k.MainWin211},
	{"nt351", "create or stage a Windows NT 3.51 shell prefix", win2k.MainNT351},
	{"xp-components", "XP's accessories and games", xpcomponents.Main},
	{"xp-network", "XP's network components", xpnetwork.Main},
	{"xp-schemes", "XP's color schemes for Display Properties", xpschemes.Main},
	{"xp-prefix", "XP Explorer's prefix for a stock Wine", xpprefix.Main},
	{"pins", "the left column of XP's Start menu", pins.Main},
	{"xp-media", "the language of extracted XP files (XP Explorer)", xpmedia.Main},
	{"xpreg", "registry entries of XP's self-registration", xpreg.Main},
	{"patch-state", "find and apply the missing patches of a series", patchstate.Main},
	{"progress", "run a build and show only how far it is", progress.Main},
	{"check-staged", "the pre-commit check of the Git index", checkstaged.Main},
	{"dacl-backup", "save and restore Wine's stored access lists", daclbackup.Main},
	{"share-rights", "let visitors read what was shared before", sharerights.Main},
	{"show-rights", "what Linux and XP say about paths' rights", showrights.Main},
	{"json-get", "a value of a JSON file, for the shell scripts", scripttools.JSONGet},
	{"session-config", "scripts/setup.sh's session settings", scripttools.SessionConfig},
	{"xp-session-config", "xp.sh's session settings", scripttools.XPSessionConfig},
	{"greeter-dpi", "scripts/setup.sh's greeter DPI", scripttools.GreeterDPI},
	{"xattr-probe", "scripts/setup.sh's ea_inode check", scripttools.XattrProbe},
	{"wine-install", "replace .local/wine-install once nothing runs from it", wineinstall.Main},
	{"extract-version", "EXTRACT_VERSION of extract-win7 and extract-win2k", scripttools.ExtractVersion},
}

func usage() {
	fmt.Fprintln(os.Stderr, "usage: w4w COMMAND [ARG...]")
	fmt.Fprintln(os.Stderr, "")
	fmt.Fprintln(os.Stderr, "Commands:")
	for _, c := range commands {
		fmt.Fprintf(os.Stderr, "  %-16s %s\n", c.name, c.about)
	}
}

func main() {
	if len(os.Args) < 2 {
		usage()
		os.Exit(2)
	}
	winerun.LeaveSession()
	for _, c := range commands {
		if c.name == os.Args[1] {
			os.Exit(exit.Run("w4w "+c.name, func() int { return c.main(os.Args[2:]) }))
		}
	}
	fmt.Fprintf(os.Stderr, "w4w: unknown command %q\n\n", os.Args[1])
	usage()
	os.Exit(2)
}
