package win2k

import (
	"errors"
	"fmt"
	"io/fs"
	"os"
	"time"

	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/xattr"
)

func must(err error) {
	if err != nil {
		panic(err)
	}
}

// mkdirs is Path.mkdir(parents=True, exist_ok=True).
func mkdirs(path string) { must(os.MkdirAll(path, 0o777)) }

// place copies SOURCE over TARGET unless they are equal.
func place(source, target string) { shellprefix.Place(source, target, ".w2k-stage-") }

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

func md5File(path string) string {
	sum, err := samefile.MD5(path)
	must(err)
	return sum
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
