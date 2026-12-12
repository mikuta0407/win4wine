// Package migrate is `w4w migrate`, the port of prefix/migrate.py (not ported yet).
package migrate

import (
	"fmt"
	"os"
)

// Main runs `w4w migrate ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w migrate: not ported yet")
	return 2
}
