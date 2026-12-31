// Package patchstate is `w4w patch-state`:
// detect an ordered, overlapping patch series without changing local edits.
package patchstate

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"

	"win4wine/w4w/internal/cli"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

type runtimeError struct{ msg string }

func (e *runtimeError) Error() string { return e.msg }

// gitApply runs `git -C SOURCE apply OPTIONS PATCH`. Without CHECK a
// failure is an error with git's message; with it, the result is returned.
func gitApply(source, patch string, check bool, options ...string) (bool, error) {
	// A source without its own .git (an unpacked tarball) must not be taken
	// for a subdirectory of an enclosing repository: git apply would then
	// skip every path outside it and still succeed.
	resolved := files.Resolve(source)
	env := winerun.Env(nil, "GIT_CEILING_DIRECTORIES="+filepath.Dir(resolved))
	cmd := append([]string{"git", "-C", source, "apply"}, options...)
	cmd = append(cmd, patch)
	var stderr strings.Builder
	status, err := winerun.Run(winerun.Opts{Env: env, Stdout: io.Discard, Stderr: &stderr, NoStdin: false}, cmd...)
	if err != nil {
		return false, err
	}
	if status != 0 && !check {
		return false, &runtimeError{filepath.Base(patch) + ": " + strings.TrimSpace(stderr.String())}
	}
	return status == 0, nil
}

func readText(path string) (string, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	return textenc.Universal(string(data)), nil
}

// patchPaths are the files the patches touch (old names too, so deletion
// and rename patches remain safe), as paths relative to the source.
func patchPaths(patches []string) ([]string, error) {
	seen := map[string]bool{}
	var paths []string
	for _, patch := range patches {
		text, err := readText(patch)
		if err != nil {
			return nil, err
		}
		for _, line := range textenc.Lines(text) {
			var names []string
			if strings.HasPrefix(line, "+++ b/") || strings.HasPrefix(line, "--- a/") {
				names = []string{strings.SplitN(line[6:], "\t", 2)[0]}
			} else if strings.HasPrefix(line, "diff --git a/") && strings.Contains(line, " b/") {
				// A binary patch (GIT binary patch) names its file here only.
				old, new, _ := strings.Cut(line[len("diff --git a/"):], " b/")
				names = []string{old, new}
			} else {
				continue
			}
			for _, name := range names {
				unsafe := strings.HasPrefix(name, "/")
				for _, part := range strings.Split(name, "/") {
					if part == ".." {
						unsafe = true
					}
				}
				if unsafe {
					return nil, &runtimeError{"Unsafe patch path: " + name}
				}
				p := filepath.Clean(name)
				if !seen[p] {
					seen[p] = true
					paths = append(paths, p)
				}
			}
		}
	}
	return paths, nil
}

// seriesPatches are the patches the series file of DIRECTORY names.
func seriesPatches(directory string) ([]string, error) {
	text, err := readText(filepath.Join(directory, "series"))
	if err != nil {
		return nil, err
	}
	var patches []string
	for _, line := range textenc.Lines(text) {
		if strings.TrimSpace(line) != "" && !strings.HasPrefix(strings.TrimSpace(line), "#") {
			patches = append(patches, filepath.Join(directory, strings.TrimSpace(line)))
		}
	}
	return patches, nil
}

// EnsureSeries is the names of the patches of DIRECTORY's series missing
// from SOURCE; with APPLY they are applied.
func EnsureSeries(source, directory string, apply bool) ([]string, error) {
	source = files.Resolve(source)
	directory = files.Resolve(directory)
	patches, err := seriesPatches(directory)
	if err != nil {
		return nil, err
	}
	var missing []string
	err = func() error {
		temp, err := os.MkdirTemp("", "win4wine-patches-")
		if err != nil {
			return err
		}
		defer os.RemoveAll(temp)
		if _, err := winerun.Run(winerun.Opts{Check: true}, "git", "init", "-q", temp); err != nil {
			panic(err)
		}
		paths, err := patchPaths(patches)
		if err != nil {
			return err
		}
		for _, relative := range paths {
			original, copied := filepath.Join(source, relative), filepath.Join(temp, relative)
			if files.IsFile(original) {
				if err := os.MkdirAll(filepath.Dir(copied), 0o777); err != nil {
					return err
				}
				files.Clone(original, copied)
			}
		}
		// Later patches can modify earlier hunks. Undo them on the copy first.
		for i := len(patches) - 1; i >= 0; i-- {
			ok, err := gitApply(temp, patches[i], true, "--reverse", "--check")
			if err != nil {
				return err
			}
			if ok {
				if _, err := gitApply(temp, patches[i], false, "--reverse"); err != nil {
					return err
				}
			} else {
				missing = append(missing, patches[i])
			}
		}
		// Validate the entire reconstruction before touching the real source.
		for _, patch := range patches {
			if _, err := gitApply(temp, patch, false, "--check"); err != nil {
				return err
			}
			if _, err := gitApply(temp, patch, false); err != nil {
				return err
			}
		}
		return nil
	}()
	if err != nil {
		return nil, err
	}
	for i, j := 0, len(missing)-1; i < j; i, j = i+1, j-1 {
		missing[i], missing[j] = missing[j], missing[i]
	}
	if apply {
		for _, patch := range missing {
			if _, err := gitApply(source, patch, false, "--check"); err != nil {
				return nil, err
			}
			if _, err := gitApply(source, patch, false); err != nil {
				return nil, err
			}
		}
	}
	names := make([]string, len(missing))
	for i, p := range missing {
		names[i] = filepath.Base(p)
	}
	return names, nil
}

// Digest is a digest of the series and patches in DIRECTORIES, to tell a
// build's patches.
func Digest(directories []string) (string, error) {
	h := sha256.New()
	for _, directory := range directories {
		series, err := readText(filepath.Join(directory, "series"))
		if err != nil {
			return "", err
		}
		h.Write([]byte(series))
		for _, line := range textenc.Lines(series) {
			if strings.TrimSpace(line) != "" && !strings.HasPrefix(strings.TrimSpace(line), "#") {
				data, err := os.ReadFile(filepath.Join(directory, strings.TrimSpace(line)))
				if err != nil {
					return "", err
				}
				h.Write([]byte(strings.TrimSpace(line)))
				h.Write([]byte{0})
				h.Write(data)
			}
		}
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

// Main runs `w4w patch-state [SOURCE PATCHES] [--apply] [--digest PATCHES...]`.
func Main(args []string) int {
	fs := cli.New("w4w patch-state", "SOURCE PATCHES", "Detect an ordered, overlapping patch series without changing local edits.")
	apply := fs.Bool("apply", false, "apply the missing patches")
	digest := fs.Bool("digest", false, "print a digest of the patch directories given, any number of them")
	given := cli.Parse(fs, args, 1, -1)
	if *digest {
		d, err := Digest(given)
		if err != nil {
			panic(err)
		}
		fmt.Println(d)
		return 0
	}
	if len(given) != 2 {
		cli.Fail(fs, "give the source and the patch directory")
	}
	missing, err := EnsureSeries(given[0], given[1], *apply)
	if err != nil {
		fmt.Fprintf(os.Stderr, "Patch series validation failed: %s\n", err)
		return 1
	}
	for _, name := range missing {
		if *apply {
			fmt.Println("Applied " + name)
		} else {
			fmt.Println("Missing " + name)
		}
	}
	return 0
}
