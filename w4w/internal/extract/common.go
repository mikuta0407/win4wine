package extract

// Helpers the extractors share (extract, extract-win2k, extract-win7,
// extract-reactos): listing files, the manifest's entries and running
// programs.

import (
	"crypto/sha256"
	"encoding/hex"
	"io"
	"os"
	"path/filepath"
	"slices"
	"strconv"
	"strings"

	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// Must panics with ERR (an uncaught exception, or an *exit.Error).
func Must(err error) {
	if err != nil {
		panic(err)
	}
}

// Run is subprocess.run(ARGS, check=True, stdout=subprocess.DEVNULL).
func Run(args ...string) {
	_, err := winerun.Run(winerun.Opts{Check: true, Stdout: winerun.Discard}, args...)
	Must(err)
}

// ExtractISO is "7z x -y -oDEST ISO [PATHS...]" for installation media, with
// the files read from the disc's UDF file system when its ISO 9660 one lacks
// WANT (a slash-separated path under DEST, compared without case). Windows
// Vista and later discs keep only a stub (README.TXT) in ISO 9660 and their
// files in UDF, and 7z opens the ISO 9660 one; an image remastered or copied
// with another tool can do the same with older Windows. When neither has
// WANT, DEST keeps what the first extraction gave and the caller reports it.
func ExtractISO(dest, iso, want string, paths ...string) {
	args := append([]string{"7z", "x", "-y", "-ssc-", "-o" + dest, iso}, paths...)
	Run(args...)
	if HasPath(dest, want) {
		return
	}
	udf := filepath.Join(filepath.Dir(dest), "."+filepath.Base(dest)+".udf")
	Must(os.RemoveAll(udf))
	args = append([]string{"7z", "x", "-tudf", "-y", "-ssc-", "-o" + udf, iso}, paths...)
	// Not UDF at all: 7z fails, and the first extraction stays.
	status, err := winerun.Run(winerun.Opts{Quiet: true}, args...)
	if err == nil && status == 0 && HasPath(udf, want) {
		Must(os.RemoveAll(dest))
		Must(os.Rename(udf, dest))
		return
	}
	Must(os.RemoveAll(udf))
}

// HasPath reports whether ROOT has the slash-separated PATH, each part
// matched without regard to case.
func HasPath(root, path string) bool {
	return FindPath(root, path) != ""
}

// FindPath is ROOT joined with the slash-separated PATH as it is named on
// disk, each part matched without regard to case, or "" when ROOT has no
// such path. UDF media may name sources/install.wim in upper case.
func FindPath(root, path string) string {
	dir := root
	for _, part := range strings.Split(path, "/") {
		entries, err := os.ReadDir(dir)
		if err != nil {
			return ""
		}
		found := ""
		for _, e := range entries {
			if strings.EqualFold(e.Name(), part) {
				found = e.Name()
				break
			}
		}
		if found == "" {
			return ""
		}
		dir = filepath.Join(dir, found)
	}
	return dir
}

// Files is sorted(p for p in Path(top).rglob('*') if p.is_file()): symbolic
// links to folders are not walked into.
func Files(top string) []string {
	var out []string
	filepath.WalkDir(top, func(p string, d os.DirEntry, err error) error {
		if err != nil || p == top {
			return nil
		}
		if d.Type()&os.ModeSymlink != 0 {
			if files.IsFile(p) {
				out = append(out, p)
			}
			return nil
		}
		if d.Type().IsRegular() {
			out = append(out, p)
		}
		return nil
	})
	// Of two files with the same name the first is taken. Linux shows a
	// mounted CD's upper case names (ISO 9660) in lower case, which sorts "_"
	// before the letters instead of after them: sorted as they are on the CD.
	if slices.ContainsFunc(out, func(p string) bool { return Rel(p, top) != strings.ToLower(Rel(p, top)) }) {
		files.Sort(out)
		return out
	}
	slices.SortStableFunc(out, func(a, b string) int {
		return slices.Compare(strings.Split(strings.ToUpper(a), "/"), strings.Split(strings.ToUpper(b), "/"))
	})
	return out
}

// Rel is str(p.relative_to(base)) for a path below BASE.
func Rel(p, base string) string {
	if p == base {
		return "."
	}
	return strings.TrimPrefix(p, strings.TrimSuffix(base, "/")+"/")
}

// Name is Path(p).name.
func Name(p string) string { return filepath.Base(p) }

// MkdirAll is Path.mkdir(parents=True, exist_ok=True).
func MkdirAll(p string) { Must(os.MkdirAll(p, 0o777)) }

// FileSHA256 is hashlib.sha256(Path(p).read_bytes()).hexdigest().
func FileSHA256(p string) string {
	f, err := os.Open(p)
	Must(err)
	defer f.Close()
	h := sha256.New()
	_, err = io.Copy(h, f)
	Must(err)
	return hex.EncodeToString(h.Sum(nil))
}

// SHA256 is hashlib.sha256(data).hexdigest().
func SHA256(data []byte) string {
	sum := sha256.Sum256(data)
	return hex.EncodeToString(sum[:])
}

// Entry is a manifest entry: {'name': ..., 'source': ..., 'sha256': ...}.
func Entry(name, source, sha string) jsonfile.Object {
	return jsonfile.Object{"name": name, "source": source, "sha256": sha}
}

// WriteText is Path.write_text(text) (UTF-8, no newline translation).
func WriteText(p, text string) { Must(os.WriteFile(p, []byte(text), 0o666)) }

// Manifest is the text of manifest.json.
func Manifest(entries []jsonfile.Object) string {
	if entries == nil {
		entries = []jsonfile.Object{}
	}
	return jsonfile.Text(entries)
}

// ANSICodePage is the ANSI code page of the medium's language: the number
// that TXTSETUP.SIF (the first of PATHS so named) gives as AnsiCodepage in
// [nls] ("c_932.nls,932"), or 0 when it does not say.
func ANSICodePage(paths []string) int {
	for _, p := range paths {
		if strings.ToLower(Name(p)) != "txtsetup.sif" {
			continue
		}
		data, err := os.ReadFile(p)
		Must(err)
		section := ""
		for _, raw := range textenc.Lines(textenc.Latin1(data)) {
			line := strings.TrimSpace(strings.SplitN(raw, ";", 2)[0])
			if strings.HasPrefix(line, "[") {
				section = strings.ToLower(strings.Trim(line, "[]"))
			} else if section == "nls" && strings.Contains(line, "=") {
				kv := strings.SplitN(line, "=", 2)
				fields := strings.Split(kv[1], ",")
				if strings.ToLower(strings.TrimSpace(kv[0])) == "ansicodepage" && len(fields) > 1 {
					page, _ := strconv.Atoi(strings.TrimSpace(fields[1]))
					return page
				}
			}
		}
		break
	}
	return 0
}

// DecodeANSI is DATA, text in the ANSI code page PAGE, decoded: Japanese
// (932), Simplified Chinese (936) and Western (1252) as such, and any other
// page byte for byte as latin-1, which keeps ASCII and never fails.
func DecodeANSI(data []byte, page int) string {
	switch page {
	case 932:
		return textenc.CP932(data)
	case 936:
		return textenc.GBK(data)
	case 1252:
		return textenc.CP1252(data)
	}
	return textenc.Latin1(data)
}

// SetupSources is {installed name: name on the medium} for the files that
// TXTSETUP.SIF (the first of PATHS so named) installs under another name.
func SetupSources(paths []string) map[string]string {
	sources := map[string]string{}
	var sif string
	for _, p := range paths {
		if strings.ToLower(Name(p)) == "txtsetup.sif" {
			sif = p
			break
		}
	}
	if sif == "" {
		return sources
	}
	data, err := os.ReadFile(sif)
	Must(err)
	section, haveSection := "", false
	for _, raw := range textenc.Lines(textenc.Latin1(data)) {
		line := strings.TrimSpace(strings.SplitN(raw, ";", 2)[0])
		if strings.HasPrefix(line, "[") {
			section, haveSection = strings.ToLower(strings.Trim(line, "[]")), true
		} else if haveSection && strings.HasPrefix(section, "sourcedisksfiles") && strings.Contains(line, "=") {
			kv := strings.SplitN(line, "=", 2)
			name, value := strings.ToLower(strings.TrimSpace(kv[0])), strings.ToLower(strings.TrimSpace(kv[1]))
			fields := strings.Split(value, ",")
			for i := range fields {
				fields[i] = strings.TrimSpace(fields[i])
			}
			if len(fields) > 10 && fields[10] != "" && fields[10] != name {
				if _, ok := sources[fields[10]]; !ok {
					sources[fields[10]] = name
				}
			}
		}
	}
	return sources
}

// Compressed is the medium's name of NAME compressed (stem.ex_).
// It panics for a name without a dot.
func Compressed(name string) string {
	i := strings.LastIndex(name, ".")
	if i < 0 {
		panic("no extension: " + name)
	}
	return name[:min(i+3, len(name))] + "_"
}
