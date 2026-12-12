package xpprefix

import (
	"encoding/hex"
	"fmt"
	"strings"

	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// Default names a key's default value (None in Python) in Reg.Add.
const Default = "\x00default"

type regValue struct {
	name  string
	value string
	multi []string
	kind  string
}

// Reg collects values and imports them in one regedit run per registry
// view (prefix.py's Reg).
type Reg struct {
	keys *omap.Map[string, *[]regValue]
}

// NewReg is Reg().
func NewReg() *Reg { return &Reg{omap.New[string, *[]regValue]()} }

func (r *Reg) add(key string, v regValue) {
	values, ok := r.keys.Get(key)
	if !ok {
		values = &[]regValue{}
		r.keys.Set(key, values)
	}
	*values = append(*values, v)
}

// Add is add(KEY, NAME, VALUE, KIND): KIND is REG_SZ when not given; NAME
// Default is the key's default value.
func (r *Reg) Add(key, name, value string, kind ...string) {
	k := "REG_SZ"
	if len(kind) > 0 {
		k = kind[0]
	}
	r.add(key, regValue{name: name, value: value, kind: k})
}

// AddMulti is add(KEY, NAME, VALUES, 'REG_MULTI_SZ').
func (r *Reg) AddMulti(key, name string, values []string) {
	r.add(key, regValue{name: name, multi: values, kind: "REG_MULTI_SZ"})
}

func esc(s string) string {
	return strings.ReplaceAll(strings.ReplaceAll(s, `\`, `\\`), `"`, `\"`)
}

var roots = map[string]string{"HKCU": "HKEY_CURRENT_USER", "HKLM": "HKEY_LOCAL_MACHINE", "HKCR": "HKEY_CLASSES_ROOT"}

// Text is the .reg text.
func (r *Reg) Text() string {
	out := []string{"Windows Registry Editor Version 5.00", ""}
	for key, values := range r.keys.All() {
		root, rest, _ := strings.Cut(key, `\`)
		long, ok := roots[root]
		if !ok {
			panic(fmt.Errorf("KeyError: %q", root))
		}
		out = append(out, "["+long+`\`+rest+"]")
		for _, v := range *values {
			lhs := `"` + esc(v.name) + `"`
			if v.name == Default {
				lhs = "@"
			}
			switch v.kind {
			case "REG_DWORD":
				n := pyint.Must(v.value, 10)
				out = append(out, fmt.Sprintf("%s=dword:%08x", lhs, n))
			case "REG_EXPAND_SZ":
				out = append(out, lhs+"=hex(2):"+winerun.HexBytes(textenc.UTF16LEBytes(v.value+"\x00")))
			case "REG_BINARY":
				data, err := hex.DecodeString(v.value)
				if err != nil {
					panic(err)
				}
				out = append(out, lhs+"=hex:"+winerun.HexBytes(data))
			case "REG_MULTI_SZ":
				var b strings.Builder
				for _, s := range v.multi {
					b.WriteString(s + "\x00")
				}
				data := append(textenc.UTF16LEBytes(b.String()), 0, 0)
				out = append(out, lhs+"=hex(7):"+winerun.HexBytes(data))
			default:
				out = append(out, lhs+`="`+esc(v.value)+`"`)
			}
		}
		out = append(out, "")
	}
	return strings.Join(out, "\r\n") + "\r\n"
}
