package shellprefix

import (
	"os"
	"path/filepath"
	"strconv"
	"strings"

	"win4wine/w4w/internal/files"
)

// Updating is what .update-timestamp has while UpdateWine works. Wine reads
// any text that starts with "disable" as "never update this prefix by
// yourself", so no Wine program starts a second update; and it is no time,
// so an update that was cut off is not taken for a finished one.
const Updating = "disable:w4w-update"

// WineInf is the wine.inf of WINE (the program, or its name in $PATH),
// whose time a prefix records.
func WineInf(wine string) string {
	path := wine
	if found, ok := Which(wine); ok {
		path = found
	}
	if resolved, err := filepath.EvalSymlinks(path); err == nil {
		path = resolved
	}
	return filepath.Join(filepath.Dir(filepath.Dir(path)), "share/wine/wine.inf")
}

// infTime is the time of wine.inf as Wine writes it to .update-timestamp.
func infTime(wine string) (string, bool) {
	info, err := os.Stat(WineInf(wine))
	if err != nil || !info.Mode().IsRegular() {
		return "", false
	}
	return strconv.FormatInt(info.ModTime().Unix(), 10), true
}

// WineOutdated tells whether PREFIX needs UpdateWine: it was last updated
// from another wine.inf than WINE's, which is when Wine's next program would
// update it by itself, or an UpdateWine did not get to its end. A prefix
// whose updates the user disabled is not.
func WineOutdated(prefix, wine string) bool {
	time, ok := infTime(wine)
	if !ok {
		return false
	}
	data, err := os.ReadFile(filepath.Join(prefix, ".update-timestamp"))
	if err != nil {
		return true
	}
	text := strings.TrimSpace(string(data))
	if strings.HasPrefix(text, "disable") {
		return text == Updating
	}
	return text != time
}

// HoldWineUpdate keeps Wine from updating an outdated PREFIX by itself until
// a later UpdateWine does it: .update-timestamp says Updating, as during the
// update. For work that has its own place for the update (XP's additions
// register XP's DLLs first, and Wine's registrations have to come after them).
func HoldWineUpdate(prefix, wine string) error {
	if !WineOutdated(prefix, wine) {
		return nil
	}
	return os.WriteFile(filepath.Join(prefix, ".update-timestamp"), []byte(Updating+"\n"), 0o666)
}

// UpdateWine brings PREFIX up to date with WINE, once. RUN runs wine with
// the arguments it is given and returns when that has ended; an error (or a
// panic) leaves the update as not done.
//
// Wine by itself updates twice here: its first program in a prefix runs
// `wineboot --init`, which updates an outdated prefix, and `wineboot -u`
// then does all of it again. It also writes the time before the update, so
// one that the power cut off looks finished. So .update-timestamp says
// Updating while `wineboot -u` works, and gets the time only afterwards.
//
// A prefix that does not exist yet cannot do this: only that first
// `wineboot --init` can load Wine's DLLs before they are in the prefix. It
// is the update there, and `wineboot` without -u follows it.
func UpdateWine(prefix, wine string, run func(args ...string) error) error {
	if !files.IsFile(filepath.Join(prefix, "system.reg")) {
		return run("wineboot")
	}
	time, ok := infTime(wine)
	if !ok {
		// A Wine without an installed wine.inf (a build tree): its own record.
		return run("wineboot", "-u")
	}
	file := filepath.Join(prefix, ".update-timestamp")
	after := time + "\n"
	if old, err := os.ReadFile(file); err == nil && strings.HasPrefix(string(old), "disable") &&
		strings.TrimSpace(string(old)) != Updating {
		after = string(old) // the user's own "disable" stays
	}
	if err := os.WriteFile(file, []byte(Updating+"\n"), 0o666); err != nil {
		return err
	}
	if err := run("wineboot", "-u"); err != nil {
		return err
	}
	temp := file + ".tmp"
	if err := os.WriteFile(temp, []byte(after), 0o666); err != nil {
		return err
	}
	return os.Rename(temp, file)
}

// UpdateWine is UpdateWine for the prefix; C is for the wineboot it runs.
func (p *Prefix) UpdateWine(c Call) {
	Must(UpdateWine(p.Path, p.Wine, func(args ...string) error {
		p.Call(c, args...)
		return nil
	}))
}
