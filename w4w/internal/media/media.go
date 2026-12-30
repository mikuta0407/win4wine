// Package media is `w4w media`: the language
// of extracted XP files (Japanese, English, or German), and the PE
// resource readers other modules use.
//
// It is the language of the version resource of the extraction's
// shell32.dll, read from the PE resource directory (no code is read or
// run). XP in any other language is set up as English XP.
package media

import (
	"fmt"
	"os"
	"strings"
	"win4wine/w4w/internal/pypath"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pe"
	"win4wine/w4w/internal/textenc"
)

const usage = `w4w media [--warn] ASSETS    prints the language of w4w extract's output;
                            --warn also warns on stderr about an untested language
w4w media --check DIR       fails, and says why, unless w4w extract's output or the XP prefix DIR
                            is from Windows XP with Service Pack 3`

// RTVersion is RT_VERSION.
const RTVersion = 16

// Languages are the recognized LANGIDs.
var Languages = map[uint32]string{0x411: "ja", 0x409: "en", 0x407: "de"}

// Locales are the Unix locale of each language's session and Wine processes.
var Locales = map[string]string{"ja": "ja_JP.UTF-8", "en": "en_US.UTF-8", "de": "de_DE.UTF-8"}

// Directory is resource_directory(path): a PE file's data and resource directory.
type Directory struct {
	*pe.File
	Base int // the resource directory's file offset
}

// ResourceDirectory is PATH's PE resources, or nil without resources.
func ResourceDirectory(path string) (*Directory, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	f := pe.Parse(data)
	if !f.HasSignature() {
		return nil, fmt.Errorf("%s: not a PE file", path)
	}
	base, ok := f.Offset(f.ResRVA)
	if !ok {
		return nil, nil
	}
	return &Directory{f, base}, nil
}

// ResourceLanguages are the LANGIDs of the resources of type RTYPE in the PE file PATH.
func ResourceLanguages(path string, rtype uint32) ([]uint32, error) {
	d, err := ResourceDirectory(path)
	if d == nil || err != nil {
		return nil, err
	}
	var languages []uint32
	for _, e := range d.Entries(d.Base) {
		if e.Name != rtype || e.Target&0x80000000 == 0 {
			continue
		}
		for _, names := range d.Entries(d.Base + int(e.Target&0x7fffffff)) {
			if names.Target&0x80000000 != 0 {
				for _, lang := range d.Entries(d.Base + int(names.Target&0x7fffffff)) {
					languages = append(languages, lang.Name)
				}
			}
		}
	}
	return languages, nil
}

// Named marks a named resource in ResourceIDs (Python's None).
const Named = -1

// ResourceIDs are the names of the resources of type RTYPE in the PE file
// PATH, in the file's order: an ID, or Named for a named resource (named
// resources come first).
func ResourceIDs(path string, rtype uint32) ([]int, error) {
	d, err := ResourceDirectory(path)
	if d == nil || err != nil {
		return nil, err
	}
	for _, e := range d.Entries(d.Base) {
		if e.Name == rtype && e.Target&0x80000000 != 0 {
			ids := []int{}
			for _, n := range d.Entries(d.Base + int(e.Target&0x7fffffff)) {
				if n.Name&0x80000000 != 0 {
					ids = append(ids, Named)
				} else {
					ids = append(ids, int(n.Name))
				}
			}
			return ids, nil
		}
	}
	return nil, nil
}

// StringTable is the string table of the PE file PATH (a .mui too):
// {ID: text}, of the first language it has.
func StringTable(path string) (map[int]string, error) {
	d, err := ResourceDirectory(path)
	if d == nil || err != nil {
		return map[int]string{}, err
	}
	data := d.Data
	table := map[int]string{}
	for _, kind := range d.Entries(d.Base) {
		if kind.Name != 6 || kind.Target&0x80000000 == 0 {
			continue
		}
		for _, block := range d.Entries(d.Base + int(kind.Target&0x7fffffff)) {
			if block.Target&0x80000000 == 0 {
				continue
			}
			langs := d.Entries(d.Base + int(block.Target&0x7fffffff))
			if len(langs) > 1 {
				langs = langs[:1]
			}
			for _, leaf := range langs {
				rva := pe.U32(data, d.Base+int(leaf.Target))
				at, ok := d.Offset(rva)
				if !ok {
					return nil, fmt.Errorf("%s: RVA outside the image", path)
				}
				for k := 0; k < 16; k++ {
					length := int(pe.U16(data, at))
					if length > 0 {
						table[(int(block.Name)-1)*16+k] = textenc.UTF16LE(pe.Slice(data, at+2, at+2+2*length))
					}
					at += 2 + 2*length
				}
			}
		}
	}
	return table, nil
}

// Payload is a resource: its ID, or its name when IsName.
type Payload struct {
	ID     uint32
	Name   string
	IsName bool
	Data   []byte
}

// ResourcePayloads are (name or ID, bytes) of one PE resource type and
// language. On an invalid extent, the payloads before it come with the error
// (Python's generator yielded them before it raised).
func ResourcePayloads(path string, rtype, lang uint32) ([]Payload, error) {
	d, err := ResourceDirectory(path)
	if d == nil || err != nil {
		return nil, err
	}
	data := d.Data
	var out []Payload
	for _, kind := range d.Entries(d.Base) {
		if kind.Name != rtype || kind.Target&0x80000000 == 0 {
			continue
		}
		for _, n := range d.Entries(d.Base + int(kind.Target&0x7fffffff)) {
			for _, language := range d.Entries(d.Base + int(n.Target&0x7fffffff)) {
				if language.Name != lang {
					continue
				}
				rva := pe.U32(data, d.Base+int(language.Target))
				size := int(pe.U32(data, d.Base+int(language.Target)+4))
				start, ok := d.Offset(rva)
				if !ok || start+size > len(data) {
					return out, fmt.Errorf("%s: invalid resource extent", path)
				}
				p := Payload{ID: n.Name, Data: data[start : start+size]}
				if n.Name&0x80000000 != 0 {
					pos := d.Base + int(n.Name&0x7fffffff)
					length := int(pe.U16(data, pos))
					p.Name, p.IsName = textenc.UTF16LE(pe.Slice(data, pos+2, pos+2+2*length)), true
				}
				out = append(out, p)
			}
		}
	}
	return out, nil
}

// Tested is the recognized language of the extracted XP files in ASSETS, or "".
func Tested(assets string) (string, error) {
	langs, err := ResourceLanguages(pypath.Join(assets, "system32/shell32.dll"), RTVersion)
	if err != nil {
		return "", err
	}
	for _, lang := range langs {
		if l, ok := Languages[lang]; ok {
			return l, nil
		}
	}
	return "", nil
}

// Language is the recognized language of ASSETS; en for XP in other languages.
func Language(assets string) (string, error) {
	l, err := Tested(assets)
	if l == "" && err == nil {
		l = "en"
	}
	return l, err
}

// Warning is a warning when the XP files in ASSETS are in an untested language, or "".
func Warning(assets string) (string, error) {
	if l, err := Tested(assets); l != "" || err != nil {
		return "", err
	}
	shell32 := pypath.Join(assets, "system32/shell32.dll")
	langs, err := ResourceLanguages(shell32, RTVersion)
	if err != nil {
		return "", err
	}
	var found []string
	for _, l := range langs {
		found = append(found, fmt.Sprintf("0x%04x", l))
	}
	text := strings.Join(found, ", ")
	if text == "" {
		text = "none"
	}
	return fmt.Sprintf("Warning: this XP is not Japanese, English, or German (language of %s: %s).\n"+
		"It is set up as English XP.", shell32, text), nil
}

// Main runs `w4w media [--warn] ASSETS` and `w4w media --check DIR`.
func Main(args []string) int {
	if len(args) == 2 && args[0] == "--check" {
		return exit.Report("w4w media", Check(args[1]))
	}
	warn := len(args) > 0 && args[0] == "--warn"
	want := 1
	if warn {
		want = 2
	}
	if len(args) != want {
		fmt.Fprintln(os.Stderr, usage)
		return 1
	}
	assets := args[len(args)-1]
	if warn {
		text, err := Warning(assets)
		if err != nil {
			panic(err)
		}
		if text != "" {
			fmt.Fprintln(os.Stderr, text)
		}
	}
	l, err := Language(assets)
	if err != nil {
		panic(err)
	}
	fmt.Println(l)
	return 0
}
