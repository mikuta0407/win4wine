// Command w4w runs win4wine's tools: one subcommand for each Python script
// it replaces, with the same arguments and results.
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
	"win4wine/w4w/internal/extractreactos"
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
	"win4wine/w4w/internal/xpcomponents"
	"win4wine/w4w/internal/xpmedia"
	"win4wine/w4w/internal/xpnetwork"
	"win4wine/w4w/internal/xpprefix"
	"win4wine/w4w/internal/xpreg"
	"win4wine/w4w/internal/xpschemes"
)

type command struct {
	name   string
	script string
	main   func([]string) int
}

var commands = []command{
	{"extract", "extract/extract.py", extract.Main},
	{"extract-win7", "extract/win7.py", extractwin7.Main},
	{"extract-win2k", "extract/win2k.py", extractwin2k.Main},
	{"extract-reactos", "extract/reactos.py", extractreactos.Main},
	{"media", "extract/media.py", media.Main},
	{"manifests", "extract/manifests.py", manifests.Main},
	{"create", "prefix/create.py", create.Main},
	{"stage", "prefix/stage.py", stage.Main},
	{"extras", "prefix/extras.py", extras.Main},
	{"display", "prefix/display.py", display.Main},
	{"migrate", "prefix/migrate.py", migrate.Main},
	{"hive-to-reg", "prefix/hive-to-reg.py", hivetoreg.Main},
	{"win7", "prefix/win7.py", win7.Main},
	{"reactos", "prefix/reactos.py", reactos.Main},
	{"win2k", "prefix/win2k.py", win2k.Main},
	{"xp-components", "prefix/xp_components.py", xpcomponents.Main},
	{"xp-network", "prefix/xp_network.py", xpnetwork.Main},
	{"xp-schemes", "prefix/xp_schemes.py", xpschemes.Main},
	{"xp-prefix", "xp-explorer/scripts/prefix.py", xpprefix.Main},
	{"pins", "xp-explorer/scripts/pins.py", pins.Main},
	{"xp-media", "xp-explorer/scripts/media.py", xpmedia.Main},
	{"xpreg", "xp-explorer/scripts/xpreg.py", xpreg.Main},
	{"patch-state", "wine/patch-state.py", patchstate.Main},
	{"progress", "scripts/progress.py", progress.Main},
	{"check-staged", "scripts/check-staged.py", checkstaged.Main},
	{"dacl-backup", "tools/dacl-backup.py", daclbackup.Main},
	{"share-rights", "tools/share-rights.py", sharerights.Main},
	{"show-rights", "tools/show-rights.py", showrights.Main},
	{"json-get", "inline Python in the shell scripts", scripttools.JSONGet},
	{"session-config", "scripts/setup.sh's session settings", scripttools.SessionConfig},
	{"xp-session-config", "xp.sh's session settings", scripttools.XPSessionConfig},
	{"greeter-dpi", "scripts/setup.sh's greeter DPI", scripttools.GreeterDPI},
	{"xattr-probe", "scripts/setup.sh's ea_inode check", scripttools.XattrProbe},
	{"extract-version", "EXTRACT_VERSION of extract/win7.py, win2k.py", scripttools.ExtractVersion},
}

func usage() {
	fmt.Fprintln(os.Stderr, "usage: w4w COMMAND [ARG...]")
	fmt.Fprintln(os.Stderr, "")
	fmt.Fprintln(os.Stderr, "Commands (each replaces the script shown):")
	for _, c := range commands {
		fmt.Fprintf(os.Stderr, "  %-16s %s\n", c.name, c.script)
	}
}

func main() {
	if len(os.Args) < 2 {
		usage()
		os.Exit(2)
	}
	for _, c := range commands {
		if c.name == os.Args[1] {
			os.Exit(exit.Run("w4w "+c.name, func() int { return c.main(os.Args[2:]) }))
		}
	}
	fmt.Fprintf(os.Stderr, "w4w: unknown command %q\n\n", os.Args[1])
	usage()
	os.Exit(2)
}
