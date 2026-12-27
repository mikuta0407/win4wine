// Package wineupdate is `w4w wine-update`: the Wine update of a prefix that
// a session is about to run in, done before its first program.
//
// A shell's own prefix has the update from its stage, and the prefix that
// all shells share has it from the shell's template (w4w shared). This is
// for what they leave: an .update-timestamp that says another Wine than the
// session's, with which the session's first Wine program would update the
// prefix by itself, among the user's programs and with Wine's offer to
// install Wine Mono.
package wineupdate

import (
	"fmt"
	"path/filepath"
	"time"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

const usage = `usage: w4w wine-update PREFIX --wine WINE   update PREFIX to WINE, if it is outdated`

// Update brings PREFIX up to date with WINE when it is outdated
// (shellprefix.WineOutdated), and tells whether it did. ENV is the
// environment of the prefix's programs (nil: this program's): the update
// runs as one of them, but without mscoree and mshtml, so that it offers
// neither Wine Mono nor Wine Gecko.
func Update(prefix, wine string, env []string, timeout time.Duration) (bool, error) {
	if !shellprefix.IsFile(filepath.Join(prefix, "system.reg")) {
		return false, exit.Fail("%s is not a prefix", prefix)
	}
	if !shellprefix.WineOutdated(prefix, wine) {
		return false, nil
	}
	env = winerun.Env(env, "WINEPREFIX="+prefix)
	// A later entry for a DLL replaces an earlier one.
	overrides, _ := winerun.Getenv(env, "WINEDLLOVERRIDES")
	if overrides != "" {
		overrides += ";"
	}
	env = winerun.Env(env, "WINEDLLOVERRIDES="+overrides+"mscoree,mshtml=")
	env = winerun.Unset(env, "WINEARCH") // The existing prefix decides.
	server := filepath.Join(filepath.Dir(wine), "wineserver")
	// The session's shell starts the desktop, in its own environment.
	defer func() {
		_, _ = winerun.Run(winerun.Opts{Env: env, Timeout: 15 * time.Second, Quiet: true}, server, "-k")
		_, _ = winerun.Run(winerun.Opts{Env: env, Timeout: 15 * time.Second, Quiet: true}, server, "-w")
	}()
	err := shellprefix.UpdateWine(prefix, wine, func(args ...string) error {
		_, err := winerun.Run(winerun.Opts{Env: env, Check: true, Timeout: timeout, Stdout: winerun.Discard},
			append([]string{wine}, args...)...)
		return err
	})
	return err == nil, err
}

// Main runs `w4w wine-update`.
func Main(args []string) int {
	if len(args) != 3 || args[1] != "--wine" {
		panic(&exit.Error{Code: 2, Msg: usage})
	}
	prefix, err := filepath.Abs(args[0])
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	updated, err := Update(prefix, args[2], nil, 900*time.Second)
	if err != nil {
		panic(exit.Fail("%v", err))
	}
	if updated {
		fmt.Printf("Updated %s to this Wine\n", prefix)
	}
	return 0
}
