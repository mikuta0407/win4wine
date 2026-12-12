// Package create is `w4w create`, the port of prefix/create.py (not ported yet).
package create

import (
	"fmt"
	"os"
)

// Main runs `w4w create ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w create: not ported yet")
	return 2
}
