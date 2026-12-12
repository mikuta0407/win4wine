// Package pyint parses integers as Python's int(text, base) does.
package pyint

import (
	"fmt"
	"math/big"
	"strings"
	"unicode"

	"win4wine/w4w/internal/pystr"
)

// Error is Python's ValueError of int().
type Error struct {
	Text string
	Base int
}

func (e *Error) Error() string {
	return fmt.Sprintf("invalid literal for int() with base %d: %s", e.Base, pystr.Repr(e.Text))
}

// ParseBig is int(text, base) for base 0 or 2-36: surrounding whitespace,
// a sign, a 0x/0o/0b prefix (base 0, or the matching base) and underscores
// between digits; base 0 refuses leading zeros of a nonzero decimal.
func ParseBig(text string, base int) (*big.Int, error) {
	fail := &Error{text, base}
	s := pystr.Strip(asciiDigits(text))
	negative := false
	if s != "" && (s[0] == '+' || s[0] == '-') {
		negative = s[0] == '-'
		s = s[1:]
	}
	prefixed := false
	if len(s) >= 2 && s[0] == '0' {
		p := s[1] | 0x20
		switch {
		case p == 'x' && (base == 0 || base == 16):
			base, prefixed = 16, true
		case p == 'o' && (base == 0 || base == 8):
			base, prefixed = 8, true
		case p == 'b' && (base == 0 || base == 2):
			base, prefixed = 2, true
		}
		if prefixed {
			s = s[2:]
			// One underscore may follow the prefix.
			s = strings.TrimPrefix(s, "_")
		}
	}
	decimal0 := false
	if base == 0 {
		base, decimal0 = 10, true
	}
	if s == "" || s[0] == '_' || s[len(s)-1] == '_' || strings.Contains(s, "__") {
		return nil, fail
	}
	digits := strings.ReplaceAll(s, "_", "")
	for _, c := range digits {
		var d int
		switch {
		case c >= '0' && c <= '9':
			d = int(c - '0')
		case c >= 'a' && c <= 'z':
			d = int(c-'a') + 10
		case c >= 'A' && c <= 'Z':
			d = int(c-'A') + 10
		default:
			return nil, fail
		}
		if d >= base {
			return nil, fail
		}
	}
	if decimal0 && len(digits) > 1 && digits[0] == '0' && strings.Trim(digits, "0") != "" {
		return nil, fail
	}
	n, ok := new(big.Int).SetString(digits, base)
	if !ok {
		return nil, fail
	}
	if negative {
		n.Neg(n)
	}
	return n, nil
}

// asciiDigits is what int() parses: any Unicode decimal digit (category Nd)
// as its ASCII digit, any whitespace as a space.
func asciiDigits(text string) string {
	var b strings.Builder
	for _, r := range text {
		switch {
		case r < 0x80:
			b.WriteRune(r)
		case unicode.Is(unicode.Nd, r):
			// Decimal digits come in runs of whole sets of ten, 0 to 9.
			start := r
			for unicode.Is(unicode.Nd, start-1) {
				start--
			}
			b.WriteByte(byte('0' + (r-start)%10))
		case pystr.IsSpace(r):
			b.WriteByte(' ')
		default:
			b.WriteRune(r)
		}
	}
	return b.String()
}

// Parse is ParseBig for values that fit an int64.
func Parse(text string, base int) (int64, error) {
	n, err := ParseBig(text, base)
	if err != nil {
		return 0, err
	}
	if !n.IsInt64() {
		return 0, fmt.Errorf("integer out of range: %s", text)
	}
	return n.Int64(), nil
}

// Mask is n & mask (Python's two's complement semantics for negatives).
func Mask(n *big.Int, bits uint) uint64 {
	m := new(big.Int).Lsh(big.NewInt(1), bits)
	m.Sub(m, big.NewInt(1))
	return new(big.Int).And(n, m).Uint64()
}

// Must is Parse that panics with the ValueError, as an uncaught one ends
// a Python program.
func Must(text string, base int) int64 {
	n, err := Parse(text, base)
	if err != nil {
		panic(err)
	}
	return n
}
