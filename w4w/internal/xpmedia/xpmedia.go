// Package xpmedia is `w4w xp-media`, the port of xp-explorer/scripts/media.py:
// the language of extracted XP files, ja (Japanese XP) or en (English XP).
//
// It is the language of the version resource of the extraction's
// shell32.dll, read from the PE resource directory (no code is read or
// run). XP in any other language is set up as English XP; no other language
// has been tested.
package xpmedia

import (
	"fmt"
	"os"
	"strings"

	"win4wine/w4w/internal/pe"
	"win4wine/w4w/internal/pypath"
)

const usage = `w4w xp-media [--warn] ASSETS    prints the language of an extract/extract.py output;
                               --warn also warns on stderr about an untested language`

// RTVersion is RT_VERSION.
const RTVersion = 16

// Languages are the tested LANGIDs.
var Languages = map[uint32]string{0x411: "ja", 0x409: "en"}

// Locales are the Unix locale of each language's session and Wine processes.
var Locales = map[string]string{"ja": "ja_JP.UTF-8", "en": "en_US.UTF-8"}

// ResourceLanguages are the LANGIDs of the resources of type RTYPE in the PE file PATH.
func ResourceLanguages(path string, rtype uint32) ([]uint32, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	f := pe.Parse(data)
	if !f.HasSignature() {
		return nil, fmt.Errorf("%s: not a PE file", path)
	}
	base, ok := f.LastOffset(f.ResRVA)
	if !ok {
		return nil, nil
	}
	var languages []uint32
	for _, e := range f.Entries(base) {
		if e.Name != rtype || e.Target&0x80000000 == 0 {
			continue
		}
		for _, names := range f.Entries(base + int(e.Target&0x7fffffff)) {
			if names.Target&0x80000000 != 0 {
				for _, lang := range f.Entries(base + int(names.Target&0x7fffffff)) {
					languages = append(languages, lang.Name)
				}
			}
		}
	}
	return languages, nil
}

// Tested is the tested language (ja or en) of the extracted XP files in ASSETS, or "".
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

// Language is ja or en for the extracted XP files in ASSETS; en for XP in other languages.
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
	return fmt.Sprintf("Warning: this XP is neither Japanese nor English (language of %s: %s).\n"+
		"It is set up as English XP. XP in other languages has not been tested at all.", shell32, text), nil
}

// Main runs `w4w xp-media [--warn] ASSETS`.
func Main(args []string) int {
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
