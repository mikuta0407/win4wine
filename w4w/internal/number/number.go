// Package number reads numbers as INF files, manifests and .reg files write them.
package number

import (
	"errors"
	"fmt"
	"strconv"
	"strings"
)

// Parse is TEXT in BASE, or in the base that its prefix names when BASE is 0.
// 64-bit values with the top bit set give a negative number of the same bits.
func Parse(text string, base int) (int64, error) {
	text = strings.ToLower(strings.TrimSpace(text))
	if base == 16 {
		text = strings.TrimPrefix(text, "0x")
	}
	n, err := strconv.ParseInt(text, base, 64)
	if errors.Is(err, strconv.ErrRange) {
		var bits uint64
		bits, err = strconv.ParseUint(text, base, 64)
		n = int64(bits)
	}
	return n, err
}

// Must is Parse of a TEXT that must be a number.
func Must(text string, base int) int64 {
	n, err := Parse(text, base)
	if err != nil {
		panic(err)
	}
	return n
}

// Byte is TEXT, which must be a byte in hexadecimal.
func Byte(text string) byte {
	n := Must(text, 16)
	if n < 0 || n > 255 {
		panic(fmt.Errorf("not a byte: %q", text))
	}
	return byte(n)
}
