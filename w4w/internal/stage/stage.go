// Package stage is `w4w stage`, the port of prefix/stage.py (not ported yet).
package stage

import (
	"fmt"
	"os"
)

// Main runs `w4w stage ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w stage: not ported yet")
	return 2
}
