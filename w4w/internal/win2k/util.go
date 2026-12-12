package win2k

import (
	"bytes"
	"crypto/md5"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"math/big"
	"os"
	"path/filepath"
	"strings"
	"time"
	"unicode/utf8"

	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/xattr"
)

func must(err error) {
	if err != nil {
		panic(err)
	}
}

// isFile is Path.is_file(): a regular file, symbolic links followed.
func isFile(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}

// isDir is Path.is_dir().
func isDir(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.IsDir()
}

// exists is Path.exists().
func exists(path string) bool {
	_, err := os.Stat(path)
	return err == nil
}

// isSymlink is Path.is_symlink().
func isSymlink(path string) bool {
	info, err := os.Lstat(path)
	return err == nil && info.Mode()&fs.ModeSymlink != 0
}

// listDir is os.listdir (Path.iterdir()): the names in the file system's
// order, not sorted.
func listDir(path string) []string {
	dir, err := os.Open(path)
	must(err)
	defer dir.Close()
	names, err := dir.Readdirnames(-1)
	must(err)
	return names
}

// emptyDir is `not any(path.iterdir())`.
func emptyDir(path string) bool { return len(listDir(path)) == 0 }

// sortedDir is sorted(path.iterdir()), the full paths.
func sortedDir(path string) []string {
	names := pystr.Sorted(listDir(path))
	out := make([]string, len(names))
	for i, n := range names {
		out[i] = filepath.Join(path, n)
	}
	return out
}

// globAll is sorted(path.glob('*')): nothing when PATH is not a folder.
func globAll(path string) []string {
	if !isDir(path) {
		return nil
	}
	return sortedDir(path)
}

// sameFile is filecmp.cmp(a, b, shallow=False): both regular files of the
// same contents. A path that cannot be read panics, as Python raises.
func sameFile(a, b string) bool {
	same, err := cmpFiles(a, b)
	must(err)
	return same
}

func cmpFiles(a, b string) (bool, error) {
	ia, err := os.Stat(a)
	if err != nil {
		return false, err
	}
	ib, err := os.Stat(b)
	if err != nil {
		return false, err
	}
	if !ia.Mode().IsRegular() || !ib.Mode().IsRegular() {
		return false, nil
	}
	if ia.Size() != ib.Size() {
		return false, nil
	}
	da, err := os.ReadFile(a)
	if err != nil {
		return false, err
	}
	db, err := os.ReadFile(b)
	if err != nil {
		return false, err
	}
	return bytes.Equal(da, db), nil
}

// copyFile is shutil.copyfile(source, target): the contents only; a new
// target gets the default mode.
func copyFile(source, target string) {
	in, err := os.Open(source)
	must(err)
	defer in.Close()
	if info, err := os.Stat(target); err == nil && info.IsDir() {
		panic(&fs.PathError{Op: "open", Path: target, Err: errors.New("Is a directory")})
	}
	out, err := os.OpenFile(target, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o666)
	must(err)
	if _, err := io.Copy(out, in); err != nil {
		out.Close()
		panic(err)
	}
	must(out.Close())
}

// mkdirs is Path.mkdir(parents=True, exist_ok=True).
func mkdirs(path string) { must(os.MkdirAll(path, 0o777)) }

// place is Prefix.place: copy SOURCE over TARGET unless equal, without
// truncating a mapped image (a new file, renamed over the target; it keeps
// the temporary file's mode, 0600, as Python's NamedTemporaryFile).
func place(source, target string) {
	if isFile(target) && sameFile(source, target) {
		return
	}
	mkdirs(filepath.Dir(target))
	temp, err := os.CreateTemp(filepath.Dir(target), ".w2k-stage-")
	must(err)
	path := temp.Name()
	temp.Close()
	defer os.Remove(path)
	copyFile(source, path)
	must(os.Rename(path, target))
}

// readText is Path.read_text(): strict UTF-8.
func readText(path string) string {
	data, err := os.ReadFile(path)
	must(err)
	if !utf8.Valid(data) {
		panic(fmt.Errorf("'utf-8' codec can't decode %s", path))
	}
	return string(data)
}

// writeFile is Path.write_text / write_bytes.
func writeFile(path string, data []byte) {
	must(os.WriteFile(path, data, 0o666))
}

// replaceText writes TEXT to PATH.tmp and renames it over PATH.
func replaceText(path, text string) {
	temp := path + ".tmp"
	writeFile(temp, []byte(text))
	must(os.Rename(temp, path))
}

// touch is Path.touch().
func touch(path string) {
	now := time.Now()
	if err := os.Chtimes(path, now, now); err == nil {
		return
	}
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE, 0o666)
	must(err)
	f.Close()
}

// unlinkMissingOK is Path.unlink(missing_ok=True).
func unlinkMissingOK(path string) {
	if err := os.Remove(path); err != nil && !errors.Is(err, fs.ErrNotExist) {
		panic(err)
	}
}

func md5File(path string) string {
	data, err := os.ReadFile(path)
	must(err)
	sum := md5.Sum(data)
	return hex.EncodeToString(sum[:])
}

// installDefaultINI is install_default_ini: write BODY unless PATH exists.
func installDefaultINI(path string, body []byte) {
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o666)
	if errors.Is(err, fs.ErrExist) {
		return
	}
	must(err)
	if _, err := f.Write(body); err != nil {
		f.Close()
		panic(err)
	}
	must(f.Close())
}

// setDOSAttrib is set_dos_attrib: the user.DOSATTRIB extended attribute
// Wine reads the hidden and system bits from. Best effort.
func setDOSAttrib(path string, attrib int) {
	_ = xattr.Set(path, "user.DOSATTRIB", []byte(fmt.Sprintf("0x%08x", attrib)), true)
}

// loadJSON is json.loads(Path(path).read_text()).
func loadJSON(path string) any {
	v, err := pyjson.Load(path)
	must(err)
	return v
}

// object is VALUE as a dict; anything else fails as .get() would.
func object(v any, what string) *pyjson.Object {
	o, ok := v.(*pyjson.Object)
	if !ok {
		panic(fmt.Errorf("AttributeError: %s has no attribute 'get'", what))
	}
	return o
}

// getObject is DICT.get(KEY, {}) as a dict.
func getObject(o *pyjson.Object, key string) *pyjson.Object {
	v, ok := o.Get(key)
	if !ok {
		return pyjson.NewObject()
	}
	return object(v, key)
}

// intNumber is VALUE when it is a JSON integer (Python's int, not bool or float).
func intNumber(v any) (*big.Int, bool) {
	n, ok := v.(interface{ String() string })
	if _, isStr := v.(string); isStr || !ok {
		return nil, false
	}
	text := n.String()
	if strings.ContainsAny(text, ".eE") || text == "NaN" || strings.HasSuffix(text, "Infinity") {
		return nil, false
	}
	b, ok := new(big.Int).SetString(text, 10)
	return b, ok
}

// pyStr is str(VALUE) of a JSON value.
func pyStr(v any) string {
	switch x := v.(type) {
	case string:
		return x
	case bool:
		if x {
			return "True"
		}
		return "False"
	case nil:
		return "None"
	}
	if b, ok := intNumber(v); ok {
		return b.String()
	}
	if n, ok := v.(interface{ Float64() (float64, error) }); ok {
		f, err := n.Float64()
		if err == nil {
			return pyjson.Float(f)
		}
	}
	panic(fmt.Errorf("unsupported value %v", v))
}

// truthy is bool(VALUE) of a JSON value.
func truthy(v any) bool {
	switch x := v.(type) {
	case nil:
		return false
	case string:
		return x != ""
	case bool:
		return x
	case []any:
		return len(x) > 0
	case *pyjson.Object:
		return x.Len() > 0
	}
	if b, ok := intNumber(v); ok {
		return b.Sign() != 0
	}
	if n, ok := v.(interface{ Float64() (float64, error) }); ok {
		f, _ := n.Float64()
		return f != 0
	}
	return true
}
