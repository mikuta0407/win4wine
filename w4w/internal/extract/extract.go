// Package extract is `w4w extract`, the port of extract/extract.py (not ported yet).
package extract

import (
	"fmt"
	"os"
)

// Main runs `w4w extract ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w extract: not ported yet")
	return 2
}
