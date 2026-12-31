// Package winehold is `w4w wine-hold`: it keeps Wine from updating a prefix
// by itself when a session's first program starts in it.
//
// Wine updates a prefix whose .update-timestamp is not its wine.inf's time
// when its next program starts there. In a session that is wrong twice: the
// update offers to install Wine Mono (the session keeps mscoree for the
// programs' .NET), which XP's shell answers with its own Add or Remove
// Programs; and it writes Wine's registrations over the shell's, after which
// the shell does not start as the desktop. The update belongs to the shell's
// stage, which registers the shell again after it, and in the prefix that all
// shells share to `w4w shared`, which takes the record with the template's
// registrations. This is for what they leave outdated all the same: Wine
// leaves the prefix alone, and the next login's stage or `w4w shared` brings
// the update.
package winehold

import (
	"fmt"
	"path/filepath"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/shellprefix"
)

const usage = `usage: w4w wine-hold PREFIX --wine WINE   keep Wine from updating an outdated PREFIX by itself`

// Hold tells whether PREFIX was outdated for WINE, and if so has left it
// held (shellprefix.HoldWineUpdate).
func Hold(prefix, wine string) (bool, error) {
	if !files.IsFile(filepath.Join(prefix, "system.reg")) {
		return false, exit.Fail("%s is not a prefix", prefix)
	}
	if !shellprefix.WineOutdated(prefix, wine) {
		return false, nil
	}
	return true, shellprefix.HoldWineUpdate(prefix, wine)
}

// Main runs `w4w wine-hold`.
func Main(args []string) int {
	if len(args) != 3 || args[1] != "--wine" {
		panic(&exit.Error{Code: 2, Msg: usage})
	}
	prefix, err := filepath.Abs(args[0])
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	held, err := Hold(prefix, args[2])
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	if held {
		fmt.Printf("%s waits for its Wine update: Wine does not update it by itself\n", prefix)
	}
	return 0
}
