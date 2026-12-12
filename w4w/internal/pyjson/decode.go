package pyjson

import (
	"encoding/json"
	"fmt"
	"math/big"
	"os"
	"strings"
	"unicode/utf16"
	"unicode/utf8"
)

// Loads is json.loads on text: objects become *Object, numbers json.Number
// (as written; ints stay exact), and NaN, Infinity and -Infinity are read as
// Python reads them (as the json.Number "NaN", "Infinity", "-Infinity").
// Strings keep lone surrogates as Python does: U+DC80-U+DCFF as the bytes
// they stand for (surrogateescape), others as their three-byte (WTF-8) form,
// which Quote writes back as \uXXXX. A later duplicate key replaces the
// value and keeps the first one's place, as in a dict.
func Loads(data []byte) (any, error) {
	p := &parser{s: string(data)}
	p.space()
	v, err := p.value()
	if err != nil {
		return nil, err
	}
	p.space()
	if p.i != len(p.s) {
		return nil, p.fail("Extra data")
	}
	return v, nil
}

// Load is json.loads(Path(path).read_text()): the file must be UTF-8.
func Load(path string) (any, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	if !utf8.Valid(data) {
		return nil, fmt.Errorf("%s: 'utf-8' codec can't decode the file", path)
	}
	return Loads(data)
}

// LoadObject reads a JSON file that holds an object.
func LoadObject(path string) (*Object, error) {
	v, err := Load(path)
	if err != nil {
		return nil, err
	}
	o, ok := v.(*Object)
	if !ok {
		return nil, fmt.Errorf("%s: not a JSON object", path)
	}
	return o, nil
}

type parser struct {
	s string
	i int
}

func (p *parser) fail(msg string) error {
	return fmt.Errorf("%s: char %d", msg, p.i)
}

// space skips JSON's whitespace (space, tab, LF, CR), as Python's scanner.
func (p *parser) space() {
	for p.i < len(p.s) && strings.IndexByte(" \t\n\r", p.s[p.i]) >= 0 {
		p.i++
	}
}

func (p *parser) literal(word string) bool {
	if strings.HasPrefix(p.s[p.i:], word) {
		p.i += len(word)
		return true
	}
	return false
}

func (p *parser) value() (any, error) {
	if p.i >= len(p.s) {
		return nil, p.fail("Expecting value")
	}
	switch c := p.s[p.i]; {
	case c == '{':
		return p.object()
	case c == '[':
		return p.array()
	case c == '"':
		return p.str()
	case p.literal("null"):
		return nil, nil
	case p.literal("true"):
		return true, nil
	case p.literal("false"):
		return false, nil
	case p.literal("NaN"):
		return json.Number("NaN"), nil
	case p.literal("Infinity"):
		return json.Number("Infinity"), nil
	case p.literal("-Infinity"):
		return json.Number("-Infinity"), nil
	case c == '-' || c >= '0' && c <= '9':
		return p.number()
	}
	return nil, p.fail("Expecting value")
}

func digits(s string, i int) int {
	for i < len(s) && s[i] >= '0' && s[i] <= '9' {
		i++
	}
	return i
}

// number matches -?(0|[1-9]\d*)(\.\d+)?([eE][-+]?\d+)?, as Python's scanner.
func (p *parser) number() (any, error) {
	start, i := p.i, p.i
	if p.s[i] == '-' {
		i++
	}
	switch {
	case i < len(p.s) && p.s[i] == '0':
		i++
	case i < len(p.s) && p.s[i] >= '1' && p.s[i] <= '9':
		i = digits(p.s, i)
	default:
		return nil, p.fail("Expecting value")
	}
	if i+1 < len(p.s) && p.s[i] == '.' && p.s[i+1] >= '0' && p.s[i+1] <= '9' {
		i = digits(p.s, i+1)
	}
	if i < len(p.s) && (p.s[i] == 'e' || p.s[i] == 'E') {
		j := i + 1
		if j < len(p.s) && (p.s[j] == '+' || p.s[j] == '-') {
			j++
		}
		if k := digits(p.s, j); k > j {
			i = k
		}
	}
	p.i = i
	return json.Number(p.s[start:i]), nil
}

func (p *parser) object() (any, error) {
	o := NewObject()
	p.i++
	p.space()
	if p.i < len(p.s) && p.s[p.i] == '}' {
		p.i++
		return o, nil
	}
	for {
		if p.i >= len(p.s) || p.s[p.i] != '"' {
			return nil, p.fail("Expecting property name enclosed in double quotes")
		}
		k, err := p.str()
		if err != nil {
			return nil, err
		}
		p.space()
		if p.i >= len(p.s) || p.s[p.i] != ':' {
			return nil, p.fail("Expecting ':' delimiter")
		}
		p.i++
		p.space()
		v, err := p.value()
		if err != nil {
			return nil, err
		}
		o.Set(k.(string), v)
		p.space()
		if p.i < len(p.s) && p.s[p.i] == '}' {
			p.i++
			return o, nil
		}
		if p.i >= len(p.s) || p.s[p.i] != ',' {
			return nil, p.fail("Expecting ',' delimiter")
		}
		p.i++
		p.space()
	}
}

func (p *parser) array() (any, error) {
	list := []any{}
	p.i++
	p.space()
	if p.i < len(p.s) && p.s[p.i] == ']' {
		p.i++
		return list, nil
	}
	for {
		v, err := p.value()
		if err != nil {
			return nil, err
		}
		list = append(list, v)
		p.space()
		if p.i < len(p.s) && p.s[p.i] == ']' {
			p.i++
			return list, nil
		}
		if p.i >= len(p.s) || p.s[p.i] != ',' {
			return nil, p.fail("Expecting ',' delimiter")
		}
		p.i++
		p.space()
	}
}

func hex4(s string) (rune, bool) {
	if len(s) < 4 {
		return 0, false
	}
	var r rune
	for _, c := range []byte(s[:4]) {
		switch {
		case c >= '0' && c <= '9':
			r = r<<4 | rune(c-'0')
		case c >= 'a' && c <= 'f':
			r = r<<4 | rune(c-'a'+10)
		case c >= 'A' && c <= 'F':
			r = r<<4 | rune(c-'A'+10)
		default:
			return 0, false
		}
	}
	return r, true
}

// str reads a string (strict: no control characters in it).
func (p *parser) str() (any, error) {
	var b strings.Builder
	p.i++
	for {
		if p.i >= len(p.s) {
			return nil, p.fail("Unterminated string starting at")
		}
		c := p.s[p.i]
		switch {
		case c == '"':
			p.i++
			return b.String(), nil
		case c < 0x20:
			return nil, p.fail("Invalid control character at")
		case c != '\\':
			b.WriteByte(c)
			p.i++
			continue
		}
		p.i++
		if p.i >= len(p.s) {
			return nil, p.fail("Unterminated string starting at")
		}
		e := p.s[p.i]
		p.i++
		switch e {
		case '"', '\\', '/':
			b.WriteByte(e)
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
			r, ok := hex4(p.s[p.i:])
			if !ok {
				return nil, p.fail("Invalid \\uXXXX escape")
			}
			p.i += 4
			if r >= 0xd800 && r < 0xdc00 && strings.HasPrefix(p.s[p.i:], `\u`) {
				if lo, ok := hex4(p.s[p.i+2:]); ok && lo >= 0xdc00 && lo < 0xe000 {
					b.WriteRune(utf16.DecodeRune(r, lo))
					p.i += 6
					continue
				}
			}
			writeUnit(&b, r)
		default:
			p.i -= 2
			return nil, p.fail("Invalid \\escape")
		}
	}
}

// writeUnit writes a UTF-16 unit: a lone surrogate as described at Loads.
func writeUnit(b *strings.Builder, r rune) {
	switch {
	case r >= 0xdc80 && r <= 0xdcff:
		b.WriteByte(byte(r - 0xdc00))
	case r >= 0xd800 && r < 0xe000:
		b.Write([]byte{0xed, byte(0xa0 | (r>>6)&0x1f), byte(0x80 | r&0x3f)})
	default:
		b.WriteRune(r)
	}
}

// numberFloat is float() of a parsed number, Python's way: out of range is
// an infinity, not an error.
func numberFloat(s string) float64 {
	f, _, err := big.ParseFloat(s, 10, 53, big.ToNearestEven)
	if err != nil {
		return 0
	}
	v, _ := f.Float64()
	return v
}
