// Package win2k is `w4w win2k`, the port of prefix/win2k.py (not ported yet).
package win2k

import (
	"fmt"
	"os"
)

// Main runs `w4w win2k ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w win2k: not ported yet")
	return 2
}
