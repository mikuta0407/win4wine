// Package textenc decodes and encodes text as Python's codecs do: latin-1,
// cp1252, cp932 and gbk (with errors='replace'), UTF-16 with or without its byte
// order mark, and UTF-8 with errors='replace'. Decoded text is a Go string
// (UTF-8) of the same code points as Python's str.
package textenc

import (
	"bytes"
	_ "embed"
	"fmt"
	"os"
	"regexp"
	"strings"
	"sync"
	"unicode/utf16"
	"unicode/utf8"
)

// Latin1 is bytes.decode('latin-1').
func Latin1(data []byte) string {
	var b strings.Builder
	b.Grow(len(data))
	for _, c := range data {
		b.WriteRune(rune(c))
	}
	return b.String()
}

// cp1252High is what bytes 0x80-0x9f are in cp1252; the other bytes are the
// same as in latin-1. U+FFFD stands for an undefined byte.
var cp1252High = []rune("€\ufffd‚ƒ„…†‡ˆ‰Š‹Œ\ufffdŽ\ufffd\ufffd‘’“”•–—˜™š›œ\ufffdžŸ")

func cp1252Rune(c byte) rune {
	if c >= 0x80 && c <= 0x9f {
		return cp1252High[c-0x80]
	}
	return rune(c)
}

// CP1252 is bytes.decode('cp1252', 'replace').
func CP1252(data []byte) string {
	var b strings.Builder
	for _, c := range data {
		b.WriteRune(cp1252Rune(c))
	}
	return b.String()
}

// cp932.txt is the double-byte part of Python's cp932 codec: a line for each
// lead byte (0x81-0x9f, 0xe0-0xfc) with the characters of the trail bytes
// 0x40-0xfc, U+FFFD where unmapped.
//
//go:embed cp932.txt
var cp932Text string

var cp932Rows = sync.OnceValue(func() (rows [][]rune) {
	for line := range strings.Lines(cp932Text) {
		rows = append(rows, []rune(line))
	}
	return rows
})

// cp932Rune decodes the character DATA starts with, and says how many bytes
// it takes. Bytes that are no character give U+FFFD and 1.
func cp932Rune(data []byte) (rune, int) {
	c := data[0]
	switch {
	case c <= 0x80:
		return rune(c), 1
	case c == 0xa0:
		return 0xf8f0, 1
	case c > 0xa0 && c < 0xe0: // half-width katakana
		return 0xff61 + rune(c-0xa1), 1
	case c >= 0xfd:
		return 0xf8f1 + rune(c-0xfd), 1
	}
	row := int(c) - 0x81
	if c >= 0xe0 {
		row -= 0x40
	}
	if len(data) > 1 && data[1] >= 0x40 && data[1] <= 0xfc {
		if r := cp932Rows()[row][data[1]-0x40]; r != utf8.RuneError {
			return r, 2
		}
	}
	return utf8.RuneError, 1
}

// CP932 is bytes.decode('cp932', 'replace'): a byte that does not start a
// character is replaced, and the decoding goes on at the next byte.
func CP932(data []byte) string {
	var b strings.Builder
	for len(data) > 0 {
		r, size := cp932Rune(data)
		b.WriteRune(r)
		data = data[size:]
	}
	return b.String()
}

// GBK is bytes.decode('gbk', 'replace'), with Windows code page 936's euro
// sign at 0x80: a byte that does not start a character is replaced, and the
// decoding goes on at the next byte.
func GBK(data []byte) string {
	var b strings.Builder
	for i := 0; i < len(data); {
		c := data[i]
		if c < 0x80 {
			b.WriteByte(c)
			i++
			continue
		}
		if c == 0x80 {
			b.WriteRune('€')
			i++
			continue
		}
		if c <= 0xfe && i+1 < len(data) {
			if t := data[i+1]; t >= 0x40 && t <= 0xfe {
				if r := gbkPairs[c-0x81][t-0x40]; r != 0 {
					b.WriteRune(rune(r))
					i += 2
					continue
				}
			}
		}
		b.WriteRune(utf8.RuneError)
		i++
	}
	return b.String()
}

// Decode decodes DATA with one of Python's codec names used by win4wine:
// latin-1, cp1252, cp932, gbk (errors='replace' but for the first).
func Decode(data []byte, encoding string) (string, error) {
	switch strings.ToLower(strings.ReplaceAll(encoding, "_", "-")) {
	case "latin-1", "latin1", "iso-8859-1", "iso8859-1":
		return Latin1(data), nil
	case "cp1252", "windows-1252":
		return CP1252(data), nil
	case "cp932", "ms932", "windows-31j", "mskanji":
		return CP932(data), nil
	case "gbk", "cp936", "936", "ms936":
		return GBK(data), nil
	case "utf-8", "utf8":
		return UTF8Replace(data), nil
	}
	return "", fmt.Errorf("unknown encoding: %s", encoding)
}

// DecodeError is Python's UnicodeDecodeError. The strict decoders panic
// with one, as Python raises it; exit.Run reports it with status 1.
type DecodeError struct {
	Codec  string
	Start  int
	End    int
	Reason string
}

func (e *DecodeError) Error() string {
	if e.End-e.Start == 1 {
		return fmt.Sprintf("'%s' codec can't decode byte at position %d: %s", e.Codec, e.Start, e.Reason)
	}
	return fmt.Sprintf("'%s' codec can't decode bytes in position %d-%d: %s", e.Codec, e.Start, e.End-1, e.Reason)
}

// UTF16LE is bytes.decode('utf-16-le'), strict: a lone surrogate or a
// trailing odd byte panics with a *DecodeError.
func UTF16LE(data []byte) string {
	return utf16Strict(data, false, 0, "utf-16-le")
}

// UTF16LEReplace is bytes.decode('utf-16-le', 'replace'): a lone surrogate
// and a trailing odd byte become U+FFFD.
func UTF16LEReplace(data []byte) string {
	return utf16Decode(data, false)
}

func unit(data []byte, i int, big bool) uint16 {
	if big {
		return uint16(data[2*i])<<8 | uint16(data[2*i+1])
	}
	return uint16(data[2*i]) | uint16(data[2*i+1])<<8
}

func utf16Decode(data []byte, big bool) string {
	units := make([]uint16, len(data)/2)
	for i := range units {
		units[i] = unit(data, i, big)
	}
	s := string(utf16.Decode(units))
	if len(data)%2 == 1 {
		s += string(utf8.RuneError)
	}
	return s
}

// utf16Strict decodes as Python's strict UTF-16 codecs; OFFSET is where
// DATA starts in the bytes Python was given (after a byte order mark).
func utf16Strict(data []byte, big bool, offset int, codec string) string {
	n := len(data) / 2
	units := make([]uint16, n)
	for i := range units {
		units[i] = unit(data, i, big)
	}
	for i := 0; i < n; i++ {
		u := units[i]
		switch {
		case u >= 0xd800 && u < 0xdc00:
			if i+1 >= n {
				if len(data)%2 == 1 {
					panic(&DecodeError{codec, offset + 2*i, offset + len(data), "unexpected end of data"})
				}
				panic(&DecodeError{codec, offset + 2*i, offset + 2*i + 2, "unexpected end of data"})
			}
			if v := units[i+1]; v < 0xdc00 || v >= 0xe000 {
				panic(&DecodeError{codec, offset + 2*i, offset + 2*i + 2, "illegal UTF-16 surrogate"})
			}
			i++
		case u >= 0xdc00 && u < 0xe000:
			panic(&DecodeError{codec, offset + 2*i, offset + 2*i + 2, "illegal encoding"})
		}
	}
	if len(data)%2 == 1 {
		panic(&DecodeError{codec, offset + len(data) - 1, offset + len(data), "truncated data"})
	}
	return string(utf16.Decode(units))
}

// UTF16 is bytes.decode('utf-16'), strict: the byte order mark, when there
// is one, gives the byte order and is dropped; without one the text is
// little-endian.
func UTF16(data []byte) string {
	if bytes.HasPrefix(data, []byte{0xff, 0xfe}) {
		return utf16Strict(data[2:], false, 2, "utf-16")
	}
	if bytes.HasPrefix(data, []byte{0xfe, 0xff}) {
		return utf16Strict(data[2:], true, 2, "utf-16")
	}
	return utf16Strict(data, false, 0, "utf-16")
}

// UTF16Replace is bytes.decode('utf-16', 'replace').
func UTF16Replace(data []byte) string {
	if bytes.HasPrefix(data, []byte{0xff, 0xfe}) {
		return utf16Decode(data[2:], false)
	}
	if bytes.HasPrefix(data, []byte{0xfe, 0xff}) {
		return utf16Decode(data[2:], true)
	}
	return utf16Decode(data, false)
}

// UTF16LEBytes is str.encode('utf-16-le').
func UTF16LEBytes(s string) []byte {
	units := utf16.Encode([]rune(s))
	out := make([]byte, 2*len(units))
	for i, u := range units {
		out[2*i] = byte(u)
		out[2*i+1] = byte(u >> 8)
	}
	return out
}

// UTF16Bytes is str.encode('utf-16') on a little-endian machine: a byte
// order mark, then UTF-16LE.
func UTF16Bytes(s string) []byte {
	return append([]byte{0xff, 0xfe}, UTF16LEBytes(s)...)
}

// WriteUTF16 is Path.write_text(text, encoding='utf-16').
func WriteUTF16(path, text string) error {
	return os.WriteFile(path, UTF16Bytes(text), 0o666)
}

// UTF8Replace is bytes.decode('utf-8', 'replace'): each maximal invalid
// part of a sequence becomes one U+FFFD, as Python replaces them.
func UTF8Replace(data []byte) string {
	if utf8.Valid(data) {
		return string(data)
	}
	var b strings.Builder
	for i := 0; i < len(data); {
		c := data[i]
		if c < 0x80 {
			b.WriteByte(c)
			i++
			continue
		}
		r, size := utf8.DecodeRune(data[i:])
		if r != utf8.RuneError || size > 1 {
			b.WriteRune(r)
			i += size
			continue
		}
		// Invalid: skip the longest prefix of a well-formed sequence.
		i += invalidLength(data[i:])
		b.WriteRune(utf8.RuneError)
	}
	return b.String()
}

// invalidLength is how many bytes Python's decoder replaces with one U+FFFD
// at the start of DATA, which does not start a valid sequence.
func invalidLength(data []byte) int {
	c := data[0]
	var need int
	lo, hi := byte(0x80), byte(0xbf)
	switch {
	case c >= 0xc2 && c <= 0xdf:
		need = 1
	case c == 0xe0:
		need, lo = 2, 0xa0
	case c >= 0xe1 && c <= 0xec, c == 0xee, c == 0xef:
		need = 2
	case c == 0xed:
		need, hi = 2, 0x9f
	case c == 0xf0:
		need, lo = 3, 0x90
	case c >= 0xf1 && c <= 0xf3:
		need = 3
	case c == 0xf4:
		need, hi = 3, 0x8f
	default:
		return 1
	}
	n := 1
	for k := 0; k < need && n < len(data); k++ {
		b := data[n]
		if k > 0 {
			lo, hi = 0x80, 0xbf
		}
		if b < lo || b > hi {
			break
		}
		n++
	}
	return n
}

// ReadUTF8Replace is Path.read_text(errors='replace') in a UTF-8 locale,
// without newline translation (use Universal for read_text's).
func ReadUTF8Replace(path string) (string, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	return UTF8Replace(data), nil
}

// Universal is the newline translation of read_text(): \r\n and \r become \n.
func Universal(s string) string {
	if !strings.Contains(s, "\r") {
		return s
	}
	return strings.ReplaceAll(strings.ReplaceAll(s, "\r\n", "\n"), "\r", "\n")
}

// CP932Strict is bytes.decode('cp932'), strict: a byte that does not start
// a character panics with a *DecodeError, as Python raises.
func CP932Strict(data []byte) string {
	var b strings.Builder
	for i := 0; i < len(data); {
		r, size := cp932Rune(data[i:])
		if r == utf8.RuneError {
			reason := "illegal multibyte sequence"
			if i+1 == len(data) {
				reason = "incomplete multibyte sequence"
			}
			panic(&DecodeError{"cp932", i, i + 1, reason})
		}
		b.WriteRune(r)
		i += size
	}
	return b.String()
}

// CP1252Strict is bytes.decode('cp1252'), strict: an undefined byte panics
// with a *DecodeError, as Python raises.
func CP1252Strict(data []byte) string {
	var b strings.Builder
	for i, c := range data {
		r := cp1252Rune(c)
		if r == utf8.RuneError {
			panic(&DecodeError{"charmap", i, i + 1, "character maps to <undefined>"})
		}
		b.WriteRune(r)
	}
	return b.String()
}

var lineEnd = regexp.MustCompile(`\r\n|[\n\r\v\f\x1c-\x1e\x{85}\x{2028}\x{2029}]`)

// Lines are the lines of TEXT without their ends. Besides newlines, a form
// feed and Unicode's separators end a line.
func Lines(text string) []string {
	lines := lineEnd.Split(text, -1)
	if last := len(lines) - 1; lines[last] == "" {
		lines = lines[:last]
	}
	return lines
}
