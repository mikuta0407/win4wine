// Package extras is `w4w extras`, the port of prefix/extras.py (not ported yet).
package extras

import (
	"fmt"
	"os"
)

// Main runs `w4w extras ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w extras: not ported yet")
	return 2
}
