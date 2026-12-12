// Package extractwin2k is `w4w extract-win2k`, the port of extract/win2k.py (not ported yet).
package extractwin2k

import (
	"fmt"
	"os"
)

// Main runs `w4w extract-win2k ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w extract-win2k: not ported yet")
	return 2
}
