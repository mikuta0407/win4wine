package xpreg

import (
	"fmt"
	"regexp"
	"strings"

	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pystr"
)

// RegKey is a key of RegValues: its name, and the lines of its values by their
// names in lower case (NoneName: the default value).
type RegKey struct {
	Key    string
	Values map[string]string
}

// NoneName is the name of the default value in a RegKey.
const NoneName = "\x00none"

var valueName = regexp.MustCompile(`^(@|"(?:[^"\\\n]|\\[^\n])*")=`)

// RegValues are the keys of a .reg TEXT by their name in lower case, in order:
// continuation lines are left out.
func RegValues(text string) *omap.Map[string, *RegKey] {
	keys := omap.New[string, *RegKey]()
	var values map[string]string
	for _, line := range pystr.SplitLines(text) {
		if strings.HasPrefix(line, "[") && !strings.HasPrefix(line, "[-") {
			end := strings.LastIndex(line, "]")
			if end < 0 {
				panic(fmt.Errorf("ValueError: substring not found"))
			}
			key := line[1:end]
			k, ok := keys.Get(pystr.Lower(key))
			if !ok {
				k = &RegKey{key, map[string]string{}}
				keys.Set(pystr.Lower(key), k)
			}
			values = k.Values
		} else if values != nil {
			if m := valueName.FindStringSubmatch(line); m != nil {
				name := NoneName
				if m[1] != "@" {
					name = pystr.Lower(m[1][1 : len(m[1])-1])
				}
				values[name] = line
			}
		}
	}
	return keys
}

// Lookup is the line of the value NAME of KEY.
func Lookup(keys *omap.Map[string, *RegKey], key, name string) (string, bool) {
	k, ok := keys.Get(pystr.Lower(key))
	if !ok {
		return "", false
	}
	line, ok := k.Values[name]
	return line, ok
}
