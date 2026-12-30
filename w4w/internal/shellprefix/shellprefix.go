// Package shellprefix has what `w4w win7` and `w4w reactos` share:
// a dedicated prefix's Wine (found and resolved as shutil.which and
// Path.resolve(strict=True) did), its environment, running wine and its
// server as subprocess.run did, placing files without truncating a mapped
// image, reading values from a prefix's registry files and file helpers
// with shutil's and pathlib's semantics.
package shellprefix

import (
	"bytes"
	"errors"
	"io"
	"io/fs"
	"os"
	"os/user"
	"path/filepath"
	"sort"
	"strings"
	"syscall"
	"time"
	"unicode/utf8"

	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xattr"
)

// Must panics with ERR (an uncaught exception in Python).
func Must(err error) {
	if err != nil {
		panic(err)
	}
}

// Which is shutil.which(NAME): NAME itself when it has a slash and is an
// executable file, else the first executable file of that name in $PATH.
func Which(name string) (string, bool) {
	executable := func(p string) bool {
		info, err := os.Stat(p)
		return err == nil && !info.IsDir() && syscall.Access(p, 1) == nil
	}
	if strings.Contains(name, "/") {
		return name, executable(name)
	}
	path, ok := os.LookupEnv("PATH")
	if !ok {
		path = "/bin:/usr/bin"
	}
	if path == "" {
		return "", false
	}
	seen := map[string]bool{}
	for _, dir := range strings.Split(path, ":") {
		if dir == "" {
			dir = "."
		}
		if seen[dir] {
			continue
		}
		seen[dir] = true
		p := dir + "/" + name
		if executable(p) {
			return p, true
		}
	}
	return "", false
}

// ResolveWine is Path(shutil.which(str(wine)) or wine).resolve(strict=True);
// it panics when the program does not exist.
func ResolveWine(wine string) string {
	path := wine
	if found, ok := Which(wine); ok {
		path = found
	}
	resolved, err := pypath.ResolveStrict(path)
	Must(err)
	return resolved
}

// Home is Path.home().
func Home() string {
	if home, ok := os.LookupEnv("HOME"); ok {
		return home
	}
	if u, err := user.Current(); err == nil {
		return u.HomeDir
	}
	return "~"
}

// Env is the prefix's environment: dict(os.environ, WINEPREFIX=PATH,
// WINEDEBUG=os.environ.get('WINEDEBUG', '-all'),
// WINEDLLOVERRIDES='mscoree,mshtml=', LANG=LOCALE, LC_ALL=LOCALE) without
// WINEARCH.
func Env(path, locale string) []string {
	debug, ok := os.LookupEnv("WINEDEBUG")
	if !ok {
		debug = "-all"
	}
	env := winerun.Env(nil, "WINEPREFIX="+path, "WINEDEBUG="+debug, "WINEDLLOVERRIDES=mscoree,mshtml=",
		"LANG="+locale, "LC_ALL="+locale)
	return winerun.Unset(env, "WINEARCH")
}

// OtherLocale tells whether the session that is being started
// (WIN4WINE_LOCALE, from the supervisor) runs in another language or country
// than LOCALE, the prefix's. Wine then sets its fonts up for that one at each
// login, and there is no use in setting them up for the prefix's before.
func OtherLocale(locale string) bool {
	session := os.Getenv("WIN4WINE_LOCALE")
	if session == "" {
		return false
	}
	session, _, _ = strings.Cut(session, ".")
	locale, _, _ = strings.Cut(locale, ".")
	return session != locale
}

// Call are run()'s keywords: Timeout (0: 300 seconds), NoCheck
// (check=False) and Env (nil: the prefix's).
type Call struct {
	Timeout time.Duration
	NoCheck bool
	Env     []string
}

// Prefix is a dedicated prefix and its Wine.
type Prefix struct {
	Path string   // the prefix
	Wine string   // the wine program, resolved
	Lang string   // ja or en
	Env  []string // the environment of wine and wineserver
}

// Call runs wine with ARGS, its output to /dev/null, and returns the status.
// A failure with check (CalledProcessError), a timeout or a program that
// cannot run panics, as Python raised.
func (p *Prefix) Call(c Call, args ...string) int {
	timeout := c.Timeout
	if timeout == 0 {
		timeout = 300 * time.Second
	}
	env := c.Env
	if env == nil {
		env = p.Env
	}
	status, err := winerun.Run(winerun.Opts{Env: env, Check: !c.NoCheck, Timeout: timeout, Quiet: true},
		append([]string{p.Wine}, args...)...)
	Must(err)
	return status
}

// Run is run(*ARGS): check=True, 300 seconds.
func (p *Prefix) Run(args ...string) { p.Call(Call{}, args...) }

// Try is run(*ARGS, check=False): the status.
func (p *Prefix) Try(args ...string) int { return p.Call(Call{NoCheck: true}, args...) }

// Server is str(self.wine.with_name('wineserver')).
func (p *Prefix) Server() string { return filepath.Join(filepath.Dir(p.Wine), "wineserver") }

// ServerRun runs `wineserver FLAG` with check=False and TIMEOUT.
func (p *Prefix) ServerRun(flag string, timeout time.Duration) {
	_, err := winerun.Run(winerun.Opts{Env: p.Env, Timeout: timeout}, p.Server(), flag)
	Must(err)
}

// Wait is `wineserver -w` (check=False, 120 seconds).
func (p *Prefix) Wait() { p.ServerRun("-w", 120*time.Second) }

// Kill is `wineserver -k` (check=False, 15 seconds).
func (p *Prefix) Kill() { p.ServerRun("-k", 15*time.Second) }

// WineRoot is self.wine.parent.parent: the Wine installation.
func (p *Prefix) WineRoot() string { return filepath.Dir(filepath.Dir(p.Wine)) }

// IsFile is Path.is_file().
func IsFile(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}

// IsDir is Path.is_dir().
func IsDir(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.IsDir()
}

// Exists is Path.exists().
func Exists(path string) bool {
	_, err := os.Stat(path)
	return err == nil
}

// IsSymlink is Path.is_symlink().
func IsSymlink(path string) bool {
	info, err := os.Lstat(path)
	return err == nil && info.Mode()&fs.ModeSymlink != 0
}

// SameFile is filecmp.cmp(A, B, shallow=False): both regular files of
// the same size and contents. A file that cannot be read panics.
// A stage that called samefile.Use does not read a pair again that was equal
// and has not been touched since.
func SameFile(a, b string) bool {
	sa, err := os.Stat(a)
	Must(err)
	sb, err := os.Stat(b)
	Must(err)
	if !sa.Mode().IsRegular() || !sb.Mode().IsRegular() || sa.Size() != sb.Size() {
		return false
	}
	return samefile.Same(a, b)
}

// CopyFile is shutil.copyfile(SOURCE, TARGET): the contents, the target's
// mode kept when it exists (0666 & ~umask when made).
func CopyFile(source, target string) {
	in, err := os.Open(source)
	Must(err)
	defer in.Close()
	if info, err := in.Stat(); err == nil && info.IsDir() {
		Must(&fs.PathError{Op: "open", Path: source, Err: syscall.EISDIR})
	}
	out, err := os.OpenFile(target, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o666)
	Must(err)
	if _, err := io.Copy(out, in); err != nil {
		out.Close()
		panic(err)
	}
	Must(out.Close())
}

// copyStat is shutil.copystat: mode, access and modification times and the
// extended attributes that can be copied.
func copyStat(source, target string) {
	info, err := os.Stat(source)
	Must(err)
	if names, err := xattr.List(source, true); err == nil {
		for _, name := range names {
			if value, err := xattr.Get(source, name, true); err == nil {
				_ = xattr.Set(target, name, value, true)
			}
		}
	}
	if st, ok := info.Sys().(*syscall.Stat_t); ok {
		atime := time.Unix(int64(st.Atim.Sec), int64(st.Atim.Nsec))
		Must(os.Chtimes(target, atime, info.ModTime()))
	} else {
		Must(os.Chtimes(target, info.ModTime(), info.ModTime()))
	}
	Must(os.Chmod(target, info.Mode().Perm()|info.Mode()&(fs.ModeSetuid|fs.ModeSetgid|fs.ModeSticky)))
}

// Copy2 is shutil.copy2: the contents and copystat's metadata.
func Copy2(source, target string) {
	CopyFile(source, target)
	copyStat(source, target)
}

// CopyTree is shutil.copytree(SOURCE, TARGET, dirs_exist_ok=True): links
// followed, files with copy2, each folder's metadata copied after its
// contents.
func CopyTree(source, target string) {
	entries, err := os.ReadDir(source)
	Must(err)
	Must(os.MkdirAll(target, 0o777))
	for _, entry := range entries {
		s, t := filepath.Join(source, entry.Name()), filepath.Join(target, entry.Name())
		if IsDir(s) {
			CopyTree(s, t)
		} else {
			Copy2(s, t)
		}
	}
	copyStat(source, target)
}

// Place copies SOURCE over TARGET unless they are equal, through a
// temporary file (PREFIX followed by random letters, mode 0600) beside it,
// so that a mapped image is not truncated.
func Place(source, target, prefix string) {
	if IsFile(target) && SameFile(source, target) {
		return
	}
	Must(os.MkdirAll(filepath.Dir(target), 0o777))
	temp, err := os.CreateTemp(filepath.Dir(target), prefix+"*")
	Must(err)
	path := temp.Name()
	Must(temp.Close())
	defer os.Remove(path)
	CopyFile(source, path)
	Must(os.Rename(path, target))
}

// WineFile tells whether PATH is one of Wine's own modules.
func WineFile(path string) bool {
	f, err := os.Open(path)
	if err != nil {
		return false
	}
	defer f.Close()
	head := make([]byte, 0x60)
	if _, err := io.ReadFull(f, head); err != nil {
		return false
	}
	return bytes.Contains(head[0x40:], []byte("Wine builtin DLL")) || bytes.Contains(head[0x40:], []byte("Wine placeholder DLL"))
}

// ReadText is Path.read_text() in a UTF-8 locale: strict UTF-8 (a decode
// error panics), universal newlines.
func ReadText(path string) string {
	data, err := os.ReadFile(path)
	Must(err)
	return textenc.Universal(StrictUTF8(data))
}

// StrictUTF8 is bytes.decode('utf-8'), panicking on bad data.
func StrictUTF8(data []byte) string {
	if !utf8.Valid(data) {
		panic(&textenc.DecodeError{Codec: "utf-8", Reason: "invalid start byte"})
	}
	return string(data)
}

// ReadTextReplace is Path.read_text(errors='replace'): universal newlines.
func ReadTextReplace(path string) string {
	data, err := os.ReadFile(path)
	Must(err)
	return textenc.Universal(textenc.UTF8Replace(data))
}

// WriteText is Path.write_text(TEXT).
func WriteText(path, text string) {
	Must(os.WriteFile(path, []byte(text), 0o666))
}

// registry has the lines of the registry files read so far: a stage asks for
// a dozen keys of the same 5 MB. Wine replaces a file it saves, so that its
// inode and times tell a new one.
var registry = map[string]struct {
	info  os.FileInfo
	lines []string
}{}

func registryLines(path string) ([]string, error) {
	info, err := os.Stat(path)
	if err != nil {
		return nil, err
	}
	if known, ok := registry[path]; ok && os.SameFile(known.info, info) && known.info.Size() == info.Size() &&
		known.info.ModTime().Equal(info.ModTime()) &&
		known.info.Sys().(*syscall.Stat_t).Ctim == info.Sys().(*syscall.Stat_t).Ctim {
		return known.lines, nil
	}
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	known := registry[path]
	known.info, known.lines = info, pystr.SplitLines(textenc.UTF8Replace(data))
	registry[path] = known
	return known.lines, nil
}

// RegistryValues is registry_values(path, key): the values of KEY (as a
// .reg section names it) in a prefix's registry file, by name, as they are
// written there (quoted strings, dword:...). Nothing for a missing file.
func RegistryValues(path, key string) map[string]string {
	values := map[string]string{}
	lines, err := registryLines(path)
	if err != nil {
		return values
	}
	section := false
	for _, line := range lines {
		if strings.HasPrefix(line, "[") {
			section = strings.HasPrefix(line, "["+key+"]")
		} else if section && strings.HasPrefix(line, `"`) && strings.Contains(line, `"=`) {
			name, value, _ := strings.Cut(line[1:], `"=`)
			values[name] = value
		}
	}
	return values
}

// SortPaths sorts PATHS as sorted() sorts pathlib paths: part by part.
func SortPaths(paths []string) {
	sort.SliceStable(paths, func(i, j int) bool {
		a, b := strings.Split(paths[i], "/"), strings.Split(paths[j], "/")
		for k := 0; k < len(a) && k < len(b); k++ {
			if a[k] != b[k] {
				return a[k] < b[k]
			}
		}
		return len(a) < len(b)
	})
}

// Glob is sorted(Path(DIR).glob(PATTERN)) for patterns of names separated
// by slashes ("*.dll", "*/*.mui"): hidden files match, case matters.
func Glob(dir, pattern string) []string {
	matches := []string{dir}
	for _, part := range strings.Split(pattern, "/") {
		var next []string
		for _, m := range matches {
			entries, err := os.ReadDir(m)
			if err != nil {
				continue
			}
			for _, e := range entries {
				if ok, _ := filepath.Match(part, e.Name()); ok {
					next = append(next, filepath.Join(m, e.Name()))
				}
			}
		}
		matches = next
	}
	SortPaths(matches)
	return matches
}

// RGlob is sorted(Path(DIR).rglob(NAME)) (NAME "*" for everything): files
// and folders below DIR, symbolic links to folders not entered.
func RGlob(dir, name string) []string {
	var out []string
	var walk func(string)
	walk = func(d string) {
		entries, err := os.ReadDir(d)
		if err != nil {
			return
		}
		for _, e := range entries {
			p := filepath.Join(d, e.Name())
			if ok, _ := filepath.Match(name, e.Name()); ok {
				out = append(out, p)
			}
			if e.IsDir() {
				walk(p)
			}
		}
	}
	walk(dir)
	SortPaths(out)
	return out
}

// IterDir is Path.iterdir(): the entries of DIR in the order the file
// system gives them (os.scandir's), which first-match lookups depend on.
func IterDir(dir string) []string {
	f, err := os.Open(dir)
	Must(err)
	defer f.Close()
	entries, err := f.ReadDir(-1)
	Must(err)
	out := make([]string, len(entries))
	for i, e := range entries {
		out[i] = filepath.Join(dir, e.Name())
	}
	return out
}

// Relative is str(PATH.relative_to(BASE)).
func Relative(path, base string) string {
	rel, err := filepath.Rel(base, path)
	Must(err)
	if strings.HasPrefix(rel, "..") {
		Must(errors.New(path + " is not in the subpath of " + base))
	}
	return rel
}

// WindowsC is 'C:\\' + str(PATH.relative_to(DRIVE_C)).replace('/', '\\').
func WindowsC(path, driveC string) string {
	return `C:\` + strings.ReplaceAll(Relative(path, driveC), "/", `\`)
}
