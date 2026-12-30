// Package extractwfw is `w4w extract-wfw311`: the shell, the applets and the
// accessories of Windows for Workgroups 3.11, all of them 16-bit, from the
// user's own copy of its disks.
package extractwfw

import (
	"bytes"
	"fmt"
	"os"
	"path/filepath"
	"strings"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/winerun"
)

const description = `Extract Windows for Workgroups 3.11's shell from your own copy.

  w4w extract-wfw311 SOURCE OUTPUT

SOURCE is an ISO with the files of the installation disks (English), or a
folder with them (all disks in one). Needs 7z.`

// ExtractVersion: bump when the extracted files change; setup extracts again.
const ExtractVersion = 1

// groups are the folders of OUTPUT and their files. Not taken: what is part of
// the system itself (its own kernel, drivers and DOS programs), Mail,
// Schedule+, fax and Remote Access, which need services of their time; and
// REGEDIT.EXE, for the prefix keeps Wine's, which programs' installers call.
var groups = []struct{ folder, names string }{
	{"windows", `progman.exe winfile.exe control.exe printman.exe clipbrd.exe pifedit.exe notepad.exe write.exe pbrush.exe terminal.exe
		recorder.exe cardfile.exe calc.exe clock.exe packager.exe charmap.exe mplayer.exe soundrec.exe sol.exe winmine.exe mshearts.exe
		winchat.exe netwatch.exe winmeter.exe winpopup.exe winhelp.exe taskman.exe winver.exe wintutor.exe wintutor.dat
		netdde.exe clipsrv.exe cards.dll pbrush.dll recorder.dll moricons.dll
		scrnsave.scr ssflywin.scr ssmarque.scr ssstars.scr
		calc.hlp cardfile.hlp charmap.hlp clipbrd.hlp control.hlp glossary.hlp mplayer.hlp mshearts.hlp netwatch.hlp notepad.hlp packager.hlp
		pbrush.hlp pifedit.hlp printman.hlp progman.hlp recorder.hlp sol.hlp soundrec.hlp terminal.hlp wfwnet.hlp
		winchat.hlp winfile.hlp winhelp.hlp winmine.hlp winpopup.hlp write.hlp
		networks.wri printers.wri readme.wri sysini.wri winini.wri
		arcade.bmp argyle.bmp castle.bmp egypt.bmp honey.bmp redbrick.bmp rivets.bmp squares.bmp thatch.bmp winlogo.bmp zigzag.bmp
		canyon.mid chimes.wav ding.wav ringin.wav ringout.wav setup.reg`},
	{"system", `commctrl.dll commdlg.dll shell.dll olecli.dll olesvr.dll sconfig.dll nddeapi.dll nddenb.dll netapi.dll pmspl.dll
		wfwaudit.dll langeng.dll main.cpl snd.cpl control.inf`},
	{"fonts", `coure.fon courf.fon modern.fon roman.fon script.fon serife.fon seriff.fon smalle.fon smallf.fon sserife.fon sseriff.fon
		symbole.fon symbolf.fon vgafix.fon vgaoem.fon vgasys.fon 8514fix.fon 8514oem.fon 8514sys.fon dosapp.fon
		arial.ttf arialbd.ttf arialbi.ttf ariali.ttf cour.ttf courbd.ttf courbi.ttf couri.ttf symbol.ttf times.ttf timesbd.ttf timesbi.ttf
		timesi.ttf wingding.ttf`},
	// what Setup makes WIN.INI, SYSTEM.INI and CONTROL.INI from
	{"settings", "win.src system.src control.src"},
}

func run(source, output string) {
	source, err := pypath.ResolveStrict(source)
	extract.Must(err)
	output, err = pypath.Resolve(output)
	extract.Must(err)
	if extract.Exists(output) {
		panic(exit.Fail("Refusing existing destination: %s", output))
	}
	extract.MkdirAll(filepath.Dir(output))
	root, err := os.MkdirTemp(filepath.Dir(output), "wfw311-extract-")
	extract.Must(err)
	defer os.RemoveAll(root)
	folder := source
	if extract.IsFile(source) {
		folder = filepath.Join(root, "media")
		// (the disc of this Windows that one finds has a header that 7z complains
		// of, but reads: what is missing shows below)
		_, err := winerun.Run(winerun.Opts{Quiet: true}, "7z", "x", "-y", "-o"+folder, source)
		extract.Must(err)
	}
	// a compressed file has its name inside: PROGMAN.EX_ is PROGMAN.EXE
	files := map[string][]byte{}
	for _, path := range extract.Files(folder) {
		data, err := os.ReadFile(path)
		extract.Must(err)
		contents, name, err := media.Expand(data)
		if err != nil {
			continue
		}
		if name = pystr.Lower(strings.TrimRight(name, " .")); name == "" {
			name = pystr.Lower(filepath.Base(path))
		}
		if name == "winver" {
			name = "winver.exe"
		}
		if _, ok := files[name]; !ok {
			files[name] = contents
		}
	}
	staging := output + ".part"
	extract.Must(os.RemoveAll(staging))
	var manifest []*pyjson.Object
	var missing []string
	put := func(name, source string, data []byte) {
		target := filepath.Join(staging, name)
		extract.MkdirAll(filepath.Dir(target))
		extract.Must(os.WriteFile(target, data, 0o666))
		manifest = append(manifest, extract.Entry(name, source, extract.SHA256(data)))
	}
	for _, g := range groups {
		for _, name := range strings.Fields(g.names) {
			if data, ok := files[name]; ok {
				put(g.folder+"/"+name, name, data)
			} else {
				missing = append(missing, name)
			}
		}
	}
	// The system's icons and pointers are in the display driver: as a DLL that
	// Wine can load.
	driver := filepath.Join(root, "vga.drv")
	extract.Must(os.WriteFile(driver, files["vga.drv"], 0o666))
	var system []media.NEResource
	if list, err := media.NEResources(driver); err == nil {
		for _, r := range list {
			if r.Type == 1 || r.Type == 3 || r.Type == 12 || r.Type == 14 {
				system = append(system, r)
			}
		}
	}
	if len(system) > 0 {
		put("resources/user32-win2k.dll", "vga.drv", media.ResourceDLL(system))
	} else {
		missing = append(missing, "vga.drv")
	}
	// SHELL.DLL is Wine's, but its About box is the disc's: the same file under
	// another module name (the first of its names), as two can't have one.
	if data := bytes.Replace(files["shell.dll"], []byte("\x05SHELL"), []byte("\x05ABOUT"), 1); !bytes.Equal(data, files["shell.dll"]) {
		put("resources/about.dll", "shell.dll", data)
	} else {
		missing = append(missing, "shell.dll")
	}
	if len(missing) > 0 {
		extract.Must(os.RemoveAll(staging))
		panic(exit.Fail("Not Windows for Workgroups 3.11 (English), or not all of its files: %s", strings.Join(missing, ", ")))
	}
	extract.WriteText(filepath.Join(staging, "manifest.json"), extract.Manifest(manifest))
	extract.WriteText(filepath.Join(staging, "media.json"),
		pyjson.DumpsIndent(pyjson.NewObject("lang", "en", "extract_version", ExtractVersion), 2)+"\n")
	extract.Must(os.Rename(staging, output))
	fmt.Printf("Extracted %d files to %s\n", len(manifest), output)
}

// Main runs `w4w extract-wfw311 SOURCE OUTPUT`.
func Main(args []string) int {
	p := argparse.New("w4w extract-wfw311", description)
	p.Positional("source", argparse.Arg{Help: "the ISO, or a folder with the disks' files"})
	p.Positional("output", argparse.Arg{})
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report("w4w extract-wfw311", failure)
	}
	run(ns.String("source"), ns.String("output"))
	return 0
}
