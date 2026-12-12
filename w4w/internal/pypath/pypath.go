// Package pypath has the semantics of Python's pathlib.PurePosixPath where
// they differ from path/filepath: joining an absolute part starts over, and
// paths are normalized without resolving "..".
package pypath

import (
	"errors"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
)

// Clean is str(Path(p)): repeated slashes and "." parts dropped, ".." kept,
// no trailing slash; "" is ".". A leading "//" (exactly two) is kept, as
// POSIX allows it a meaning.
func Clean(p string) string {
	if p == "" {
		return "."
	}
	root := ""
	if strings.HasPrefix(p, "/") {
		root = "/"
		if strings.HasPrefix(p, "//") && !strings.HasPrefix(p, "///") {
			root = "//"
		}
	}
	var parts []string
	for _, part := range strings.Split(p, "/") {
		if part != "" && part != "." {
			parts = append(parts, part)
		}
	}
	s := root + strings.Join(parts, "/")
	if s == "" {
		return "."
	}
	return s
}

// Join is Path(base) / part / ...: an absolute part replaces what is before it.
func Join(base string, parts ...string) string {
	p := base
	for _, part := range parts {
		switch {
		case strings.HasPrefix(part, "/"):
			p = part
		case part == "":
		case p == "" || p == ".":
			p = part
		default:
			p = p + "/" + part
		}
	}
	return Clean(p)
}

// Name is Path(p).name.
func Name(p string) string {
	c := Clean(p)
	if c == "/" || c == "//" || c == "." {
		return ""
	}
	if i := strings.LastIndex(c, "/"); i >= 0 {
		return c[i+1:]
	}
	return c
}

// Suffix is Path(p).suffix.
func Suffix(p string) string {
	name := Name(p)
	i := strings.LastIndex(name, ".")
	if 0 < i && i < len(name)-1 {
		return name[i:]
	}
	return ""
}

// Parent is Path(p).parent.
func Parent(p string) string {
	c := Clean(p)
	i := strings.LastIndex(c, "/")
	switch {
	case c == "/" || c == "//" || c == ".":
		return c
	case i < 0:
		return "."
	case i == 0:
		return "/"
	case i == 1 && strings.HasPrefix(c, "//"):
		return "//"
	}
	return c[:i]
}

// Parts is Path(p).parts.
func Parts(p string) []string {
	c := Clean(p)
	if c == "." {
		return nil
	}
	var out []string
	if strings.HasPrefix(c, "//") {
		out = append(out, "//")
		c = c[2:]
	} else if strings.HasPrefix(c, "/") {
		out = append(out, "/")
		c = c[1:]
	}
	if c != "" {
		out = append(out, strings.Split(c, "/")...)
	}
	return out
}

// Resolve is Path(p).resolve() (strict=False): absolute, symbolic links
// resolved as far as the path exists, the rest appended as it is.
func Resolve(p string) (string, error) {
	abs, err := filepath.Abs(p)
	if err != nil {
		return "", err
	}
	parts := strings.Split(abs, "/")
	resolved := "/"
	for i, part := range parts {
		if part == "" {
			continue
		}
		next := filepath.Join(resolved, part)
		real, err := filepath.EvalSymlinks(next)
		if err != nil {
			if errors.Is(err, fs.ErrNotExist) || errors.Is(err, os.ErrNotExist) {
				rest := append([]string{next}, parts[i+1:]...)
				return filepath.Clean(strings.Join(rest, "/")), nil
			}
			return "", err
		}
		resolved = real
	}
	return resolved, nil
}

// ResolveStrict is Path(p).resolve(strict=True): an error when it does not exist.
func ResolveStrict(p string) (string, error) {
	abs, err := filepath.Abs(p)
	if err != nil {
		return "", err
	}
	return filepath.EvalSymlinks(abs)
}
