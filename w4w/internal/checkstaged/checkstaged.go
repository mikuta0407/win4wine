// Package checkstaged is `w4w check-staged`, the port of
// scripts/check-staged.py: reject executable/font/media/hive material from
// the Git index.
//
// The only binaries allowed are PNG images under docs/images/ (the README
// screenshot) and our own icons, .ico files under resources/ (drawn after
// "XP-Style Icon Guide.md").
package checkstaged

import (
	"bytes"
	"fmt"
	"os"
	"strings"
	"unicode/utf8"

	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

func output(cmd ...string) []byte {
	out, _, err := winerun.Output(winerun.Opts{Check: true}, cmd...)
	if err != nil {
		panic(err)
	}
	return out
}

// Main runs `w4w check-staged`.
func Main(args []string) int {
	paths := bytes.Split(output("git", "diff", "--cached", "--name-only", "-z", "--diff-filter=ACMR"), []byte{0})
	for _, raw := range paths {
		if len(raw) == 0 {
			continue
		}
		// raw.decode(): a name that is not UTF-8 stops the script.
		if !utf8.Valid(raw) {
			panic(fmt.Errorf("'utf-8' codec can't decode %s", pystr.Repr(textenc.Latin1(raw))))
		}
		name := string(raw)
		content := output("git", "show", ":"+name)
		parent := pypath.Parent(name)
		image := (parent == "docs/images" && bytes.HasPrefix(content, []byte("\x89PNG\r\n\x1a\n"))) ||
			(parent == "resources" && pypath.Suffix(name) == ".ico" && bytes.HasPrefix(content, []byte{0, 0, 1, 0}))
		first := ""
		if parts := pypath.Parts(name); len(parts) > 0 {
			first = parts[0]
		}
		suffix := strings.ToLower(pypath.Suffix(name))
		refused := false
		switch first {
		case "localres", ".local", "runtime", "build", "vendor":
			refused = true
		}
		switch suffix {
		case ".exe", ".dll", ".msstyles", ".ttf", ".ttc", ".fon", ".iso", ".cab", ".hiv":
			refused = true
		}
		if bytes.HasPrefix(content, []byte("MZ")) || bytes.HasPrefix(content, []byte("regf")) ||
			(bytes.IndexByte(content, 0) >= 0 && !image) {
			refused = true
		}
		if refused {
			fmt.Fprintf(os.Stderr, "Refusing local or binary artifact in index: %s\n", name)
			return 1
		}
	}
	return 0
}
