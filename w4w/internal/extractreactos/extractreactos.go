// Package extractreactos is `w4w extract-reactos`, the port of extract/reactos.py (not ported yet).
package extractreactos

import (
	"fmt"
	"os"
)

// Main runs `w4w extract-reactos ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w extract-reactos: not ported yet")
	return 2
}
