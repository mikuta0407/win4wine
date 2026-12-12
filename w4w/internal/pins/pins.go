// Package pins is `w4w pins`, the port of xp-explorer/scripts/pins.py (not ported yet).
package pins

import (
	"fmt"
	"os"
)

// Main runs `w4w pins ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w pins: not ported yet")
	return 2
}
