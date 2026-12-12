// Package migrate is `w4w migrate`, the port of prefix/migrate.py: move a
// dedicated 32-bit XP prefix to a new 64-bit (WoW64) prefix, with create's
// and stage's functions called in-process.
//
//	w4w migrate OLD NEW [--wine WINE] [--assets ASSETS] [--home HOME]
package migrate

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/create"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pyshutil"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/stage"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xputil"
)

// description as argparse fills it (80 columns).
const description = `Move a dedicated 32-bit XP prefix to a new 64-bit (WoW64) prefix. A WoW64 Wine
cannot run a 32-bit prefix. The new prefix is created with create.py from the
same local XP extraction, then receives the old prefix's user settings (HKCU,
which both registry views share) and the files of its user profiles. The old
prefix is only read and stays as it is. Windows applications installed in the
old prefix are not moved; install them again.`

func must(err error) { xputil.Must(err) }

// serverRunning is whether a wineserver serves PREFIX (Wine's socket for
// its directory).
func serverRunning(prefix string) bool {
	info, err := os.Stat(prefix)
	must(err)
	st := info.Sys().(*syscall.Stat_t)
	return pyshutil.Exists(filepath.Join(fmt.Sprintf("/tmp/.wine-%d", os.Getuid()),
		fmt.Sprintf("server-%x-%x", uint64(st.Dev), uint64(st.Ino)), "socket"))
}

// arch is the #arch= line of PREFIX's system.reg ("" none).
func arch(prefix string) string {
	data, err := os.ReadFile(filepath.Join(prefix, "system.reg"))
	must(err)
	for _, line := range strings.SplitAfter(textenc.Universal(textenc.UTF8Replace(data)), "\n") {
		if strings.HasPrefix(line, "#arch=") {
			r := []rune(pystr.Strip(line))
			if len(r) < 6 {
				return ""
			}
			return string(r[6:])
		}
	}
	return ""
}

// merge copies SOURCE's tree into TARGET without writing through symbolic
// links. Links are copied as links, except over a real directory. Files
// replace those of the new prefix unless REPLACE is false. Attributes,
// including Wine's DOS attributes in extended attributes, are kept.
func merge(source, target string, replace bool) {
	if err := os.Mkdir(target, 0o777); err != nil && !os.IsExist(err) {
		panic(err)
	}
	entries, err := pyshutil.ScanDir(source)
	must(err)
	for _, entry := range entries {
		path := filepath.Join(source, entry.Name())
		dest := filepath.Join(target, entry.Name())
		switch {
		case entry.Type()&os.ModeSymlink != 0:
			if pyshutil.IsSymlink(dest) || !pyshutil.Exists(dest) {
				must(pyshutil.Unlink(dest))
				link, err := os.Readlink(path)
				must(err)
				must(os.Symlink(link, dest))
			}
		case entry.IsDir():
			if !pyshutil.IsSymlink(dest) {
				merge(path, dest, replace)
			}
		default:
			if !pyshutil.IsSymlink(dest) && (replace || !pyshutil.Exists(dest)) {
				must(pyshutil.Copy2(path, dest))
			}
		}
	}
	must(pyshutil.CopyStat(source, target))
}

func configString(o *pyjson.Object, key string) string {
	v, ok := o.Get(key)
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(key)))
	}
	s, ok := v.(string)
	if !ok {
		panic(fmt.Errorf("TypeError: expected str, not %T", v))
	}
	return s
}

// Migrate is migrate(old, new, wine, assets, home) ("" for the old
// prefix's assets and home).
func Migrate(old, new, wine, assets, home string) error {
	var err error
	if old, err = pypath.ResolveStrict(old); err != nil {
		panic(err)
	}
	if new, err = pypath.Resolve(new); err != nil {
		panic(err)
	}
	config, err := pyjson.LoadObject(filepath.Join(old, "xp-shell.json"))
	must(err)
	if arch(old) != "win32" {
		return exit.Fail("Not a 32-bit prefix: %s", old)
	}
	if serverRunning(old) {
		return exit.Fail("End the session and the wineserver of the old prefix first")
	}
	if assets == "" {
		assets = configString(config, "assets")
	}
	if home == "" {
		home = configString(config, "home")
	}
	if err := create.Create(assets, new, home, wine); err != nil {
		return err
	}
	found := wine
	if !strings.Contains(wine, "/") {
		if p, err := exec.LookPath(wine); err == nil {
			found = p
		}
	}
	winePath, err := pypath.ResolveStrict(found)
	must(err)
	server := filepath.Join(filepath.Dir(winePath), "wineserver")
	env := winerun.Env(nil, "WINEPREFIX="+new)
	xputil.Run(env, false, 15*time.Second, server, "-k")
	xputil.Run(env, false, 15*time.Second, server, "-w")
	// HKCU is the same in both views; only the file's architecture differs.
	text, err := xputil.ReadText(filepath.Join(old, "user.reg"))
	must(err)
	if !strings.Contains(text, "\n#arch=win32\n") {
		return exit.Fail("Unexpected user.reg in the old prefix")
	}
	temp := filepath.Join(new, "user.reg.tmp")
	must(xputil.WriteText(temp, strings.Replace(text, "\n#arch=win32\n", "\n#arch=win64\n", 1)))
	must(os.Rename(temp, filepath.Join(new, "user.reg")))
	// User profiles, the shared Start menu and the account pictures.
	for _, name := range []string{"users", "ProgramData"} {
		merge(filepath.Join(old, "drive_c", name), filepath.Join(new, "drive_c", name), true)
	}
	// Fonts and XP files added to the old prefix by hand, such as msgina.dll.
	merge(filepath.Join(old, "drive_c/windows/Fonts"), filepath.Join(new, "drive_c/windows/Fonts"), false)
	merge(filepath.Join(old, "drive_c/xp/native"), filepath.Join(new, "drive_c/xp/native"), false)
	created, err := pyjson.LoadObject(filepath.Join(new, "xp-shell.json"))
	must(err)
	language, ok := created.Get("language")
	if !ok {
		panic(fmt.Errorf("KeyError: 'language'"))
	}
	// Path(assets), Path(home): as given, not resolved.
	out := config.Copy()
	out.Set("assets", pathStr(assets))
	out.Set("home", pathStr(home))
	out.Set("wine", wine)
	out.Set("language", language)
	out.Set("migrated_from", old)
	must(xputil.WriteText(filepath.Join(new, "xp-shell.json"), pyjson.DumpsIndent(out, 2)+"\n"))
	stage.Prepare(new, winePath)
	if err := stage.Stage(new, winePath); err != nil {
		return err
	}
	stage.StageMedia(new, winePath)
	stage.StageFolders(new, winePath)
	fmt.Printf("Moved to the 64-bit prefix: %s\n", new)
	return nil
}

// pathStr is str(Path(S)): Python's normalization of a path's text.
func pathStr(s string) string {
	if s == "" {
		return "."
	}
	double := strings.HasPrefix(s, "//") && !strings.HasPrefix(s, "///")
	var parts []string
	for _, p := range strings.Split(s, "/") {
		if p != "" && p != "." {
			parts = append(parts, p)
		}
	}
	joined := strings.Join(parts, "/")
	switch {
	case double:
		return "//" + joined
	case strings.HasPrefix(s, "/"):
		return "/" + joined
	case joined == "":
		return "."
	}
	return joined
}

// Main runs `w4w migrate ARGS...` and returns the exit status.
func Main(args []string) int {
	defer samefile.Save()
	parser := argparse.New("w4w migrate", description)
	parser.Positional("old", argparse.Arg{Help: "the 32-bit XP prefix (left unchanged)"})
	parser.Positional("new", argparse.Arg{Help: "the 64-bit XP prefix to create"})
	parser.Option(argparse.Arg{Default: getenv("WINE", "wine"), Help: "the WoW64 build of the patched Wine"}, "--wine")
	parser.Option(argparse.Arg{Help: "local XP extraction (default: the old prefix's)"}, "--assets")
	parser.Option(argparse.Arg{Help: "home for H: (default: the old prefix's)"}, "--home")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	// A given Path is true even when empty ('.').
	given := func(name string) string {
		if !ns.IsSet(name) {
			return ""
		}
		return pathStr(ns.String(name))
	}
	return exit.Report("w4w migrate", Migrate(ns.String("old"), ns.String("new"), ns.String("wine"),
		given("assets"), given("home")))
}

func getenv(name, def string) string {
	if v, ok := os.LookupEnv(name); ok {
		return v
	}
	return def
}
