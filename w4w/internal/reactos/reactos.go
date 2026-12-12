// Package reactos is `w4w reactos`, the port of prefix/reactos.py (not ported yet).
package reactos

import (
	"fmt"
	"os"
)

// Main runs `w4w reactos ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w reactos: not ported yet")
	return 2
}
