// Package extractwin7 is `w4w extract-win7`, the port of extract/win7.py (not ported yet).
package extractwin7

import (
	"fmt"
	"os"
)

// Main runs `w4w extract-win7 ARGS...` and returns the exit status.
func Main(args []string) int {
	fmt.Fprintln(os.Stderr, "w4w extract-win7: not ported yet")
	return 2
}
