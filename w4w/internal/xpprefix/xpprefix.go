// Package xpprefix is `w4w xp-prefix`, the port of xp-explorer/scripts/prefix.py (not ported yet).
package xpprefix

import (
	"fmt"
	"os"
)

// Main runs `w4w xp-prefix ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w xp-prefix: not ported yet")
	return 2
}
