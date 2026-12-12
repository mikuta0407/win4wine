// Package win7 is `w4w win7`, the port of prefix/win7.py (not ported yet).
package win7

import (
	"fmt"
	"os"
)

// Main runs `w4w win7 ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w win7: not ported yet")
	return 2
}
