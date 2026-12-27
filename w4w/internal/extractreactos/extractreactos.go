// Package extractreactos is `w4w extract-reactos`: download a ReactOS
// release and extract the files of its shell.
package extractreactos

import (
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"strings"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/winerun"
)

const description = `Download a ReactOS release and extract the files of its shell.

ReactOS is free software (GPL-2.0-or-later as a whole; the shell DLLs used
here are mostly LGPL-2.1-or-later). The release is fetched from the ReactOS
project's GitHub release page and checked against a fixed SHA-256; its
source is the tag named in the manifest. Only files that the ReactOS shell
prefix needs are kept (w4w reactos).`

// The release.
const (
	Version = "0.4.16"
	URL     = "https://github.com/reactos/reactos/releases/download/" + Version + "-release/ReactOS-" + Version + "-i386.zip"
	SHA256  = "e5851510cf5b79ef51a76b8155dd5ef7faca1155f44d0a1d41c35b77ece4ce2a"
	Source  = "https://github.com/reactos/reactos/tree/" + Version + "-release"
	ISO     = "ReactOS-" + Version + "-i386.iso"
)

var settings = []string{"timedate.cpl", "main.cpl", "devmgr.dll", "mmsys.cpl", "sndvol32.exe", "powercfg.cpl",
	"sysdm.cpl", "netid.dll", "desk.cpl", "deskadp.dll", "deskmon.dll", "stobject.dll",
	"netshell.dll", "ncpa.cpl", "netcfgx.dll", "console.dll"}

// apps are ReactOS's own accessories and games (`w4w reactos` apps),
// with the shortcuts.inf of ReactOS's setup that names their Start menu
// items.
var apps = []string{"calc.exe", "charmap.exe", "mspaint.exe", "wordpad.exe", "sndrec32.exe", "magnify.exe", "osk.exe",
	"sol.exe", "spider.exe", "winmine.exe", "cards.dll"}

type pair struct{ name, target string }

// isoFiles are paths inside the ISO outside reactos/ -> path in the
// output: the registry's defaults (Power Options' schemes in the user's
// language, `w4w reactos`).
var isoFiles = []pair{{"i386/registry.inf", "inf/registry.inf"}}

func each(format, target string, names ...string) []pair {
	out := make([]pair, len(names))
	for i, n := range names {
		out[i] = pair{strings.ReplaceAll(format, "{}", n), strings.ReplaceAll(target, "{}", n)}
	}
	return out
}

func concat(lists ...[]pair) []pair {
	var out []pair
	for _, l := range lists {
		out = append(out, l...)
	}
	return out
}

// files are FILES: path inside the ISO (under reactos/) -> path in the output.
var files = concat(
	[]pair{{"explorer.exe", "shell/ros-explorer.exe"}},
	// The shell family. Wine's own DLLs of these names stay the default for
	// every other program; only ros-explorer.exe loads these.
	each("system32/{}", "system32/{}",
		"shell32.dll", "browseui.dll", "shdocvw.dll", "shlwapi.dll", "comctl32.dll", "zipfldr.dll",
		// The Shut Down and Log Off dialogs (Wine has no msgina).
		"msgina.dll"),
	// Common Controls 6; its manifest names the assembly.
	[]pair{
		{"winsxs/x86_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.2982_none_deadbeef/comctl32.dll",
			"sxs/comctl32.dll"},
		{"winsxs/manifests/x86_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.2982_none_deadbeef.manifest",
			"sxs/comctl32.manifest"},
	},
	// ReactOS's own fonts (free: Bitstream Vera based Tahoma, the Marlett glyphs
	// of its menus and the CJK fallback of its LiveCD).
	each("Fonts/{}", "fonts/{}", "tahoma.ttf", "tahomabd.ttf", "Marlett.ttf", "DroidSansFallback.ttf"),
	// ReactOS's own settings dialogs for its Control Panel (`w4w reactos`
	// SETTINGS), whose changes reach the Linux system through the same Wine
	// patches as XP's (dlls-date-time-to-linux and the dlls-*-to-linux ones in
	// wine/patches/settings): Date and Time (its Internet Time asks
	// Wine's w32time.dll, patch w32time-linux-ntp-service), Mouse and Keyboard and Sounds and Audio Devices
	// (their Hardware tabs are devmgr.dll), Power Options, Volume Control,
	// System Properties with its Computer Name tab (netid.dll), Display
	// Properties with its adapter and monitor pages, and Network Connections
	// (netshell.dll, netcfgx.dll; Wine patches iphlpapi-dhcp-enabled-from-tcpip-parameters and
	// setupapi-reactos-network-adapters), and the console windows' Properties and Defaults (console.dll; Wine patch
	// conhost-rundll32-windows-property-sheet).
	each("system32/{}", "settings/{}", settings...),
	// TCP/IP's names for Network Connections (`w4w reactos` network).
	[]pair{{"inf/nettcpip.inf", "inf/nettcpip.inf"}},
	// The Hardware tabs' mouse and keyboard devices (Wine patch setupapi-input-devices).
	each("inf/{}", "inf/{}", "msmouse.inf", "keyboard.inf", "input.inf"),
	[]pair{
		// The cursors are read from user32.dll's resources (greeter/cursors.c).
		{"system32/user32.dll", "resources/user32.dll"},
		// The permission prompt's banner of keys (greeter/permission.c).
		{"system32/credui.dll", "resources/credui.dll"},
		// The device classes' icons (`w4w reactos`'s placeSettings).
		{"system32/setupapi.dll", "resources/setupapi.dll"},
		// The lines of the logon and log-off screens (greeter/ros-splash.c).
		{"system32/winlogon.exe", "resources/winlogon.exe"},
	},
	each("system32/{}", "apps/{}", apps...),
	[]pair{
		{"inf/shortcuts.inf", "inf/shortcuts.inf"},
		{"Web/Wallpaper/Nebula.bmp", "wallpaper/Nebula.bmp"},
	},
	// ReactOS's visual styles, for the shell's optional themes (classic is the default).
	themes("Lautus", "Lunar", "Mizu"),
)

func themes(names ...string) []pair {
	out := make([]pair, len(names))
	for i, n := range names {
		lower := pystr.Lower(n)
		out[i] = pair{"Resources/Themes/" + n + "/" + lower + ".msstyles", "themes/" + n + "/" + lower + ".msstyles"}
	}
	return out
}

func download(url, target, sha string) {
	if extract.IsFile(target) && extract.FileSHA256(target) == sha {
		return
	}
	partial := target + ".part"
	fmt.Printf("Downloading %s\n", url)
	response, err := http.Get(url)
	extract.Must(err)
	defer response.Body.Close()
	if response.StatusCode != http.StatusOK {
		panic(fmt.Sprintf("urllib.error.HTTPError: HTTP Error %d: %s", response.StatusCode,
			strings.TrimPrefix(response.Status, fmt.Sprintf("%d ", response.StatusCode))))
	}
	out, err := os.Create(partial)
	extract.Must(err)
	_, err = io.Copy(out, response.Body)
	if cerr := out.Close(); err == nil {
		err = cerr
	}
	extract.Must(err)
	if digest := extract.FileSHA256(partial); digest != sha {
		extract.Must(os.Remove(partial))
		panic(exit.Fail("Unexpected SHA-256 %s for %s", digest, url))
	}
	extract.Must(os.Rename(partial, target))
}

func run(output, archive string) {
	output, err := pypath.Resolve(output)
	extract.Must(err)
	if extract.Exists(output) {
		panic(exit.Fail("Refusing existing destination: %s", output))
	}
	if extract.FileSHA256(archive) != SHA256 {
		panic(exit.Fail("%s is not ReactOS %s (SHA-256 differs)", archive, Version))
	}
	root, err := os.MkdirTemp("", "reactos-extract-")
	extract.Must(err)
	defer os.RemoveAll(root)
	extract.Run("7z", "x", "-y", "-o"+root, archive, ISO)
	var all []pair
	for _, f := range files {
		all = append(all, pair{"reactos/" + f.name, f.target})
	}
	all = append(all, isoFiles...)
	args := []string{"7z", "x", "-y", "-o" + filepath.Join(root, "iso"), filepath.Join(root, ISO)}
	for _, f := range all {
		args = append(args, f.name)
	}
	_, err = winerun.Run(winerun.Opts{Check: true, Stdout: winerun.Discard}, args...)
	extract.Must(err)
	staging := output + ".part"
	if extract.Exists(staging) {
		extract.Must(os.RemoveAll(staging))
	}
	var manifest []any
	for _, f := range all {
		source := pypath.Join(root, "iso", f.name)
		if !extract.IsFile(source) {
			panic(exit.Fail("Missing %s in %s", f.name, ISO))
		}
		dest := pypath.Join(staging, f.target)
		extract.MkdirAll(filepath.Dir(dest))
		extract.CopyFile(source, dest)
		manifest = append(manifest, extract.Entry(f.target, ISO+"/"+f.name, extract.FileSHA256(dest)))
	}
	info := pyjson.NewObject("reactos", Version, "url", URL, "sha256", SHA256, "source", Source, "files", manifest)
	extract.WriteText(filepath.Join(staging, "manifest.json"), pyjson.DumpsIndent(info, 2)+"\n")
	extract.Must(os.Rename(staging, output))
	fmt.Printf("Extracted %d files of ReactOS %s to %s\n", len(manifest), Version, output)
}

// Main runs `w4w extract-reactos OUTPUT [--zip ZIP] [--cache DIR] [--missing]`.
func Main(args []string) int {
	p := argparse.New("w4w extract-reactos", description)
	p.Positional("output", argparse.Arg{Help: "new directory for the files"})
	p.Option(argparse.Arg{Help: "a local copy of ReactOS-" + Version + "-i386.zip (otherwise it is downloaded)"}, "--zip")
	p.Option(argparse.Arg{Help: "where to keep the downloaded zip (default: beside OUTPUT)"}, "--cache")
	p.Option(argparse.Arg{Action: argparse.StoreTrue, Help: "exit 1 when OUTPUT lacks files wanted now"}, "--missing")
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report("w4w extract-reactos", failure)
	}
	output := ns.String("output")
	if ns.Bool("missing") {
		// Exit 1 when OUTPUT was extracted before some of today's files were wanted.
		v, err := pyjson.Load(pypath.Join(output, "manifest.json"))
		extract.Must(err)
		have := map[string]bool{}
		obj, ok := v.(*pyjson.Object)
		if !ok {
			panic("TypeError: list indices must be integers or slices, not str")
		}
		list, _ := obj.Get("files")
		entries, ok := list.([]any)
		if !ok {
			panic("KeyError: 'files'")
		}
		for _, e := range entries {
			have[e.(*pyjson.Object).String("name")] = true
		}
		for _, f := range append(append([]pair(nil), files...), isoFiles...) {
			if !have[f.target] {
				return 1
			}
		}
		return 0
	}
	archive := ns.String("zip")
	if !ns.IsSet("zip") {
		cache := ns.String("cache")
		if !ns.IsSet("cache") {
			resolved, err := pypath.Resolve(output)
			extract.Must(err)
			cache = filepath.Dir(resolved)
		}
		extract.MkdirAll(cache)
		archive = pypath.Join(cache, URL[strings.LastIndex(URL, "/")+1:])
		download(URL, archive, SHA256)
	}
	archive, err := pypath.ResolveStrict(archive)
	extract.Must(err)
	run(output, archive)
	return 0
}
