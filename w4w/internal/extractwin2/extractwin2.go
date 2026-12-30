// Package extractwin2 is `w4w extract-win211` and `w4w extract-win101`: the
// MS-DOS Executive and the applications of Windows 2.11 and 1.01, 16-bit
// programs both, from the user's own copy of their disks.
package extractwin2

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

// ExtractVersion: bump when the extracted files change; setup extracts again.
const ExtractVersion = 1

type version struct {
	command, name string
	iconSize      int
	// Not taken: what is part of the system itself (kernel, drivers) and what
	// starts DOS programs.
	windows string
	// what a disk may be without
	optional string
	// (file of the disk, or of the packed system: a font of it)
	fonts string
	// the display driver, with the system's icons, pointers and bitmaps: that
	// for a VGA; and the name it has in the packed system
	drivers []string
	// the packed system: Setup makes it of the disks' files
	bin, ovl string
}

var versions = map[string]version{
	"win211": {
		command: "extract-win211", name: "Windows 2.11", iconSize: 32,
		windows: `msdos.exe msdosd.exe calc.exe calendar.exe cardfile.exe clipbrd.exe clock.exe control.exe cvtpaint.exe notepad.exe
			paint.exe pifedit.exe reversi.exe spooler.exe terminal.exe write.exe`,
		optional: `abc.txt dothis.txt practice.wri readme.txt`,
		fonts:    `fontsq.fon fontsqus.fon helve.fon coure.fon tmsre.fon roman.fon script.fon modern.fon`,
		drivers:  []string{"vga450.drv", "egahires.drv", "display"},
		bin:      "win200.bin", ovl: "win200.ovl",
	},
	"win101": {
		command: "extract-win101", name: "Windows 1.01", iconSize: 32,
		windows: `msdos.exe msdosd.exe calc.exe calendar.exe cardfile.exe clipbrd.exe clock.exe control.exe notepad.exe
			paint.exe reversi.exe spooler.exe terminal.exe write.exe`,
		optional: `abc.txt dothis.txt practice.doc readme.doc write.dat`,
		fonts:    `hifonts.fon helvb.fon courb.fon tmsrb.fon roman.fon script.fon modern.fon`,
		drivers:  []string{"egahires.drv", "display"},
		bin:      "win100.bin", ovl: "win100.ovl",
	},
}

const description = `Extract %s's shell and applications from your own copy.

  w4w %s SOURCE OUTPUT

SOURCE is an image of a disk, an archive with them, or a folder with images or
with the disks' files (English). A copy that Setup has installed will do, too.
Needs 7z.`

// collect gives the files of SOURCE, and of the archives and disk images in it,
// by their names in small letters.
func collect(source, scratch string, files map[string][]byte, depth int) {
	list := []string{source}
	if !extract.IsFile(source) {
		list = extract.Files(source)
	}
	for _, path := range list {
		info, err := os.Stat(path)
		extract.Must(err)
		name := pystr.Lower(filepath.Base(path))
		ext := filepath.Ext(name)
		image := ext == ".img" || ext == ".ima" || ext == ".vfd" || ext == ".flp" || ext == ".dsk" || ext == ".7z" || ext == ".zip" || ext == ".iso"
		if image && depth < 3 {
			folder, err := os.MkdirTemp(scratch, "disk-")
			extract.Must(err)
			// (a disk's image without a partition table is a FAT file system)
			if code, err := winerun.Run(winerun.Opts{Quiet: true}, "7z", "x", "-y", "-o"+folder, path); err != nil || code != 0 && len(extract.Files(folder)) == 0 {
				_, err = winerun.Run(winerun.Opts{Quiet: true}, "7z", "x", "-y", "-tfat", "-o"+folder, path)
				extract.Must(err)
			}
			collect(folder, scratch, files, depth+1)
			continue
		}
		if info.Size() > 1<<21 {
			continue
		}
		data, err := os.ReadFile(path)
		extract.Must(err)
		if _, ok := files[name]; !ok {
			files[name] = data
		}
	}
}

func isProgram(data []byte) bool {
	if len(data) < 0x80 || data[0] != 'M' || data[1] != 'Z' {
		return false
	}
	at := int(data[60]) | int(data[61])<<8
	return at+2 < len(data) && data[at] == 'N' && data[at+1] == 'E'
}

func run(v version, source, output string) {
	source, err := pypath.ResolveStrict(source)
	extract.Must(err)
	output, err = pypath.Resolve(output)
	extract.Must(err)
	if extract.Exists(output) {
		panic(exit.Fail("Refusing existing destination: %s", output))
	}
	extract.MkdirAll(filepath.Dir(output))
	root, err := os.MkdirTemp(filepath.Dir(output), v.command+"-")
	extract.Must(err)
	defer os.RemoveAll(root)
	files := map[string][]byte{}
	collect(source, root, files, 0)
	if bin, ok := files[v.bin]; ok && files[v.ovl] != nil {
		modules, err := media.Unpack(bin, files[v.ovl])
		if err != nil {
			panic(exit.Fail("%s: %s", source, err))
		}
		for name, data := range modules {
			name = pystr.Lower(name)
			files[name] = data
			if !isProgram(files[name+".exe"]) {
				files[name+".exe"] = data
			}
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
	resources := func(name string) []media.NEResource {
		path := filepath.Join(root, "module")
		extract.Must(os.WriteFile(path, files[name], 0o666))
		list, _ := media.NEResources(path)
		return list
	}
	for _, name := range strings.Fields(v.windows) {
		if isProgram(files[name]) {
			put("windows/"+name, name, files[name])
		} else {
			missing = append(missing, name)
		}
	}
	for _, name := range strings.Fields(v.optional) {
		if data, ok := files[name]; ok {
			put("windows/"+name, name, data)
		}
	}
	for _, name := range strings.Fields(v.fonts) {
		if !isProgram(files[name]) {
			missing = append(missing, name)
			continue
		}
		data, changed := files[name], false
		var fonts [][]byte
		for _, r := range resources(name) {
			if r.Type != 8 {
				continue
			}
			font := media.Font2(r.Data)
			changed = changed || !bytes.Equal(font, r.Data)
			fonts = append(fonts, font)
		}
		if changed {
			data = media.FontFile(strings.ToUpper(strings.TrimSuffix(name, ".fon")), fonts)
		}
		put("fonts/"+name, name, data)
	}
	var system []media.NEResource
	for _, driver := range v.drivers {
		if !isProgram(files[driver]) {
			continue
		}
		for _, r := range resources(driver) {
			system = append(system, media.OldPicture(r, v.iconSize)...)
		}
		if len(system) > 0 {
			put("resources/user32-win2k.dll", driver, media.ResourceDLL(system))
			break
		}
	}
	if len(system) == 0 {
		missing = append(missing, v.drivers[0])
	}
	if data, ok := files["win.ini"]; ok {
		put("settings/win.ini", "win.ini", data)
	} else {
		missing = append(missing, "win.ini")
	}
	if len(missing) > 0 {
		extract.Must(os.RemoveAll(staging))
		panic(exit.Fail("Not %s (English), or not all of its files: %s", v.name, strings.Join(missing, ", ")))
	}
	extract.WriteText(filepath.Join(staging, "manifest.json"), extract.Manifest(manifest))
	extract.WriteText(filepath.Join(staging, "media.json"),
		pyjson.DumpsIndent(pyjson.NewObject("lang", "en", "extract_version", ExtractVersion), 2)+"\n")
	extract.Must(os.Rename(staging, output))
	fmt.Printf("Extracted %d files to %s\n", len(manifest), output)
}

func command(key string, args []string) int {
	v := versions[key]
	p := argparse.New("w4w "+v.command, fmt.Sprintf(description, v.name, v.command))
	p.Positional("source", argparse.Arg{Help: "a disk image, an archive, or a folder"})
	p.Positional("output", argparse.Arg{})
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report("w4w "+v.command, failure)
	}
	run(v, ns.String("source"), ns.String("output"))
	return 0
}

// Main211 runs `w4w extract-win211 SOURCE OUTPUT`.
func Main211(args []string) int { return command("win211", args) }

// Main101 runs `w4w extract-win101 SOURCE OUTPUT`.
func Main101(args []string) int { return command("win101", args) }
