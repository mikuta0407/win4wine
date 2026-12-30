package extractwin7

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/winerun"
)

// `w4w extract-win81`: as extract-win8, from a Windows 8.1 x64 ISO, whose
// component manifests are compressed.

const win81Description = `Extract the files of Windows 8.1's shell from a user supplied Windows 8.1 x64 ISO.

  w4w extract-win81 ISO OUTPUT [--wine WINE]

As w4w extract-win8, for the Windows 8.1 shell prefix (w4w win81). Windows 8.1
keeps its component manifests compressed: its own msdelta.dll expands them, in
Wine and a temporary prefix (.local/bridge/expand-manifests.exe).
`

// Win81ExtractVersion is ExtractVersion of extract-win81.
const Win81ExtractVersion = 10

// win81: the media is Windows 8.1's (win8 is set too).
var win81 bool

// win81OnlyFiles: what Windows 8.1's shell has over Windows 8's: the interfaces
// that a window or a process offers to others (twinapi.appcore.dll, in 8.0 a
// part of twinapi.dll), and what twinui.dll and shell32.dll load at the start.
// iuilp.dll lists the apps of a new user's Start screen: explorer.exe asks it soon
// after the first logons, and crashes when the file is missing.
var win81OnlyFiles = []string{"twinapi.appcore.dll", "settingsyncpolicy.dll", "appxalluserstore.dll", "iuilp.dll"}

// win81SystemFiles: what System Properties (sysdm.cpl) loads for its startup settings.
var win81SystemFiles = []string{"bcd.dll"}

// win81Wine runs msdelta.dll.
var win81Wine string

var servicingRe = regexp.MustCompile(`^windows/winsxs/amd64_microsoft-windows-servicingstack_31bf3856ad364e35_[0-9.]+_none_[0-9a-f]+/wcp\.dll$`)

// wantExpander selects what expands the manifests; only read.
func (s *selection) wantExpander(paths *omap.Map[string, string]) {
	if !win81 {
		return
	}
	found := sortByVersion(matching(paths.Keys(), servicingRe))
	if len(found) == 0 {
		panic(exit.Fail("Not in this %s image: the servicing stack's wcp.dll", product()))
	}
	real, _ := paths.Get(found[len(found)-1])
	s.wanted.Set(real, "hive/wcp.dll")
	s.want("Windows/SysWOW64/msdelta.dll", "hive/msdelta.dll", true)
}

// expandManifests expands the image's manifests in FOLDER in place.
func expandManifests(folder, msdelta, wcp, temp string) {
	program := filepath.Join(winerun.Root(), ".local/bridge/expand-manifests.exe")
	if !extract.IsFile(program) {
		panic(exit.Fail("%s is missing: run bridge-wm/build.sh", program))
	}
	prefix := filepath.Join(temp, "wine")
	extract.MkdirAll(prefix)
	wine := &winerun.Wine{Path: win81Wine, Env: winerun.Unset(winerun.Env(nil, "WINEPREFIX="+prefix, "WINEDEBUG=-all",
		"WINEDLLOVERRIDES=msdelta=n;mscoree,mshtml=;winemenubuilder.exe=d"), "DISPLAY", "WAYLAND_DISPLAY")}
	defer wine.ServerWait(false, time.Minute)
	defer wine.ServerKill(false, time.Minute)
	windows := func(path string) string { return `Z:` + strings.ReplaceAll(path, "/", `\`) }
	for _, args := range [][]string{{"wineboot", "-i"}, {program, windows(msdelta), windows(wcp), windows(folder)}} {
		var out strings.Builder
		if status, err := wine.RunOpts(winerun.Opts{Timeout: 5 * time.Minute, NoStdin: true, Stdout: &out, Stderr: &out}, args...); err != nil || status != 0 {
			os.Stderr.WriteString(out.String())
			panic(exit.Fail("The manifests could not be expanded with %s (%s: %d %v)", win81Wine, filepath.Base(args[0]), status, err))
		}
	}
	// msdelta.dll wrote what it could; one left compressed would be read as XML
	extract.Must(filepath.WalkDir(folder, func(path string, d os.DirEntry, err error) error {
		if err != nil || d.IsDir() || pypath.Suffix(path) != ".manifest" {
			return err
		}
		data, err := os.ReadFile(path)
		if err == nil && strings.HasPrefix(string(data), "DCM\x01") {
			panic(exit.Fail("%s is still compressed", path))
		}
		return err
	}))
}

// MainWin81 runs `w4w extract-win81 ISO OUTPUT [--wine WINE]`.
func MainWin81(args []string) int {
	return mainExpanded("w4w extract-win81", win81Description, args)
}

// mainExpanded extracts from media with compressed manifests.
func mainExpanded(name, description string, args []string) int {
	win8, win81 = true, true
	taskManagerCharts()
	useImmersive81()
	p := argparse.New(name, description)
	p.Positional("iso", argparse.Arg{})
	p.Positional("output", argparse.Arg{})
	p.Option(argparse.Arg{Default: filepath.Join(winerun.Root(), ".local/wine-install/bin/wine")}, "--wine")
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report(name, failure)
	}
	win81Wine = ns.String("wine")
	run(ns.String("iso"), ns.String("output"))
	return 0
}
