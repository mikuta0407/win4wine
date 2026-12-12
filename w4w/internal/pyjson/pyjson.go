// Package pyjson reads and writes JSON as Python's json module does: objects
// keep their order (Object), and Dumps formats as json.dumps(value, indent=...,
// sort_keys=...) with its defaults (ensure_ascii, ", " and ": ").
//
// Values: nil, bool, string, int, int64, float64, json.Number, []any,
// *Object, map[string]any (written in sorted key order).
package pyjson

import (
	"encoding/json"
	"fmt"
	"math"
	"sort"
	"strconv"
	"strings"
	"unicode/utf16"
	"unicode/utf8"
)

// Object is a JSON object in insertion order, as a Python dict.
type Object struct {
	keys   []string
	values map[string]any
}

// NewObject makes an object of KEY, VALUE pairs.
func NewObject(pairs ...any) *Object {
	o := &Object{values: map[string]any{}}
	for i := 0; i+1 < len(pairs); i += 2 {
		o.Set(pairs[i].(string), pairs[i+1])
	}
	return o
}

// Set adds KEY at the end, or replaces its value where it is.
func (o *Object) Set(key string, value any) {
	if o.values == nil {
		o.values = map[string]any{}
	}
	if _, ok := o.values[key]; !ok {
		o.keys = append(o.keys, key)
	}
	o.values[key] = value
}

// Get is the value of KEY.
func (o *Object) Get(key string) (any, bool) {
	v, ok := o.values[key]
	return v, ok
}

// String is the value of KEY when it is a string, else "".
func (o *Object) String(key string) string {
	s, _ := o.values[key].(string)
	return s
}

// Delete removes KEY (dict.pop).
func (o *Object) Delete(key string) bool {
	if _, ok := o.values[key]; !ok {
		return false
	}
	delete(o.values, key)
	for i, k := range o.keys {
		if k == key {
			o.keys = append(o.keys[:i], o.keys[i+1:]...)
			break
		}
	}
	return true
}

// Keys are the keys in order.
func (o *Object) Keys() []string { return append([]string(nil), o.keys...) }

// Len is the number of keys.
func (o *Object) Len() int { return len(o.keys) }

// Copy is dict(o).
func (o *Object) Copy() *Object {
	c := &Object{keys: append([]string(nil), o.keys...), values: map[string]any{}}
	for k, v := range o.values {
		c.values[k] = v
	}
	return c
}

// Options of Dumps: Indent < 0 is indent=None.
type Options struct {
	Indent   int
	SortKeys bool
	Unicode  bool // ensure_ascii=False: non-ASCII characters as they are
}

// Dumps is json.dumps(value) (ensure_ascii, separators ", " and ": ").
func Dumps(v any) string { return DumpsOpts(v, Options{Indent: -1}) }

// DumpsIndent is json.dumps(value, indent=n).
func DumpsIndent(v any, indent int) string { return DumpsOpts(v, Options{Indent: indent}) }

// DumpsOpts is json.dumps with indent and sort_keys.
func DumpsOpts(v any, opts Options) string {
	var b strings.Builder
	write(&b, v, opts, 0)
	return b.String()
}

func newline(b *strings.Builder, opts Options, level int) {
	b.WriteByte('\n')
	b.WriteString(strings.Repeat(" ", opts.Indent*level))
}

func write(b *strings.Builder, v any, opts Options, level int) {
	switch t := v.(type) {
	case nil:
		b.WriteString("null")
	case bool:
		if t {
			b.WriteString("true")
		} else {
			b.WriteString("false")
		}
	case string:
		b.WriteString(quote(t, opts))
	case int:
		b.WriteString(strconv.Itoa(t))
	case int64:
		b.WriteString(strconv.FormatInt(t, 10))
	case uint64:
		b.WriteString(strconv.FormatUint(t, 10))
	case json.Number:
		b.WriteString(number(t))
	case float64:
		b.WriteString(Float(t))
	case []string:
		list := make([]any, len(t))
		for i, s := range t {
			list[i] = s
		}
		write(b, list, opts, level)
	case []any:
		if len(t) == 0 {
			b.WriteString("[]")
			return
		}
		b.WriteByte('[')
		for i, item := range t {
			if i > 0 {
				if opts.Indent >= 0 {
					b.WriteByte(',')
				} else {
					b.WriteString(", ")
				}
			}
			if opts.Indent >= 0 {
				newline(b, opts, level+1)
			}
			write(b, item, opts, level+1)
		}
		if opts.Indent >= 0 {
			newline(b, opts, level)
		}
		b.WriteByte(']')
	case *Object:
		keys := t.Keys()
		if opts.SortKeys {
			sort.Strings(keys)
		}
		writeObject(b, keys, t.values, opts, level)
	case map[string]any:
		keys := make([]string, 0, len(t))
		for k := range t {
			keys = append(keys, k)
		}
		sort.Strings(keys)
		writeObject(b, keys, t, opts, level)
	default:
		panic(fmt.Sprintf("pyjson: Object of type %T is not JSON serializable", v))
	}
}

func writeObject(b *strings.Builder, keys []string, values map[string]any, opts Options, level int) {
	if len(keys) == 0 {
		b.WriteString("{}")
		return
	}
	b.WriteByte('{')
	for i, k := range keys {
		if i > 0 {
			if opts.Indent >= 0 {
				b.WriteByte(',')
			} else {
				b.WriteString(", ")
			}
		}
		if opts.Indent >= 0 {
			newline(b, opts, level+1)
		}
		b.WriteString(quote(k, opts))
		b.WriteString(": ")
		write(b, values[k], opts, level+1)
	}
	if opts.Indent >= 0 {
		newline(b, opts, level)
	}
	b.WriteByte('}')
}

// number re-dumps a parsed number as Python would after json.loads.
func number(n json.Number) string {
	s := string(n)
	if !strings.ContainsAny(s, ".eE") {
		// An int: Python keeps it exactly; drop a "-0" sign.
		if s == "-0" {
			return "0"
		}
		return s
	}
	switch s {
	case "NaN", "Infinity", "-Infinity":
		return s
	}
	return Float(numberFloat(s))
}

// Float is float.__repr__ as json.dumps writes it.
func Float(f float64) string {
	switch {
	case math.IsNaN(f):
		return "NaN"
	case math.IsInf(f, 1):
		return "Infinity"
	case math.IsInf(f, -1):
		return "-Infinity"
	}
	m := strconv.FormatFloat(f, 'e', -1, 64)
	mant, e, _ := strings.Cut(m, "e")
	exp, _ := strconv.Atoi(e)
	if exp < -4 || exp >= 16 {
		sign := "+"
		if exp < 0 {
			sign, exp = "-", -exp
		}
		return fmt.Sprintf("%se%s%02d", mant, sign, exp)
	}
	r := strconv.FormatFloat(f, 'f', -1, 64)
	if !strings.Contains(r, ".") {
		r += ".0"
	}
	return r
}

func quote(s string, opts Options) string {
	if opts.Unicode {
		return QuoteUnicode(s)
	}
	return Quote(s)
}

// QuoteUnicode is a JSON string as json.dumps writes it with
// ensure_ascii=False: only '"', '\\' and the control characters below
// U+0020 are escaped; everything else is written as it is.
func QuoteUnicode(s string) string {
	var b strings.Builder
	b.WriteByte('"')
	for i := 0; i < len(s); i++ {
		c := s[i]
		switch c {
		case '"':
			b.WriteString(`\"`)
		case '\\':
			b.WriteString(`\\`)
		case '\n':
			b.WriteString(`\n`)
		case '\r':
			b.WriteString(`\r`)
		case '\t':
			b.WriteString(`\t`)
		case '\b':
			b.WriteString(`\b`)
		case '\f':
			b.WriteString(`\f`)
		default:
			if c < 0x20 {
				fmt.Fprintf(&b, `\u%04x`, c)
			} else {
				b.WriteByte(c)
			}
		}
	}
	b.WriteByte('"')
	return b.String()
}

// Quote is a JSON string as json.dumps writes it with ensure_ascii: \uXXXX
// (lower-case hex, surrogate pairs) for all but printable ASCII. Bytes that
// are not UTF-8 are written as the lone surrogates \udc80-\udcff that
// Python's surrogateescape gives them (os.walk's names of such files).
func Quote(s string) string {
	var b strings.Builder
	b.WriteByte('"')
	for i := 0; i < len(s); {
		r, size := utf8.DecodeRuneInString(s[i:])
		// A lone surrogate as Loads keeps it (three bytes, ED A0-BF 80-BF).
		if r == utf8.RuneError && size == 1 && i+2 < len(s) && s[i] == 0xed && s[i+1]&0xe0 == 0xa0 && s[i+2]&0xc0 == 0x80 {
			fmt.Fprintf(&b, `\u%04x`, 0xd000|rune(s[i+1]&0x3f)<<6|rune(s[i+2]&0x3f))
			i += 3
			continue
		}
		if r == utf8.RuneError && size == 1 {
			fmt.Fprintf(&b, `\u%04x`, 0xdc00+int(s[i]))
			i++
			continue
		}
		i += size
		switch r {
		case '"':
			b.WriteString(`\"`)
		case '\\':
			b.WriteString(`\\`)
		case '\n':
			b.WriteString(`\n`)
		case '\r':
			b.WriteString(`\r`)
		case '\t':
			b.WriteString(`\t`)
		case '\b':
			b.WriteString(`\b`)
		case '\f':
			b.WriteString(`\f`)
		default:
			switch {
			case r >= 0x20 && r < 0x7f:
				b.WriteRune(r)
			case r > 0xffff:
				hi, lo := utf16.EncodeRune(r)
				fmt.Fprintf(&b, `\u%04x\u%04x`, hi, lo)
			default:
				fmt.Fprintf(&b, `\u%04x`, r)
			}
		}
	}
	b.WriteByte('"')
	return b.String()
}

// DecodeString decodes a JSON string literal as json.loads does, and turns
// the lone surrogates U+DC80-U+DCFF, which stand for bytes in Python's
// surrogateescape (os.walk's names), into those bytes. encoding/json would
// read them as U+FFFD.
func DecodeString(quoted string) (string, error) {
	if len(quoted) < 2 || quoted[0] != '"' || quoted[len(quoted)-1] != '"' {
		return "", fmt.Errorf("not a JSON string")
	}
	body := quoted[1 : len(quoted)-1]
	var b strings.Builder
	for i := 0; i < len(body); i++ {
		c := body[i]
		if c != '\\' {
			b.WriteByte(c)
			continue
		}
		i++
		if i >= len(body) {
			return "", fmt.Errorf("bad escape")
		}
		switch body[i] {
		case '"', '\\', '/':
			b.WriteByte(body[i])
		case 'n':
			b.WriteByte('\n')
		case 'r':
			b.WriteByte('\r')
		case 't':
			b.WriteByte('\t')
		case 'b':
			b.WriteByte('\b')
		case 'f':
			b.WriteByte('\f')
		case 'u':
			if i+5 > len(body) {
				return "", fmt.Errorf("bad escape")
			}
			u, err := strconv.ParseUint(body[i+1:i+5], 16, 16)
			if err != nil {
				return "", err
			}
			i += 4
			r := rune(u)
			if utf16.IsSurrogate(r) && r < 0xdc00 && i+6 < len(body) && body[i+1] == '\\' && body[i+2] == 'u' {
				if lo, err := strconv.ParseUint(body[i+3:i+7], 16, 16); err == nil && lo >= 0xdc00 && lo <= 0xdfff {
					b.WriteRune(utf16.DecodeRune(r, rune(lo)))
					i += 6
					continue
				}
			}
			if r >= 0xdc80 && r <= 0xdcff {
				b.WriteByte(byte(r - 0xdc00))
				continue
			}
			b.WriteRune(r)
		default:
			return "", fmt.Errorf("bad escape")
		}
	}
	return b.String(), nil
}
