package win2k

import (
	"encoding/binary"
	"fmt"
	"strings"
	"unicode/utf8"

	"win4wine/w4w/internal/textenc"
)

// byLang is a text by language ("*" for any).
type byLang map[string]string

type pfGroup struct {
	Sub   string
	Names []string
}

// classKey is a device setup class: GUID, Icon, Installer32 and
// EnumPropPages32, "" where the genuine key has no such value.
type classKey struct {
	GUID, Icon, Installer, Pages string
}

type clsidNames struct {
	CLSID string
	Names byLang
	Tips  byLang
}

type color struct {
	Name    string
	R, G, B int
}

// shortcutDef is one of SHORTCUT_DEFS. Common is "true", "false", "ql",
// "smc" or "smu"; "" stands for None in Args, Workdir, Icon, Relpath and
// Replaces, and in a name's description key.
type shortcutDef struct {
	Common    string
	Sub       byLang
	Target    string
	Args      string
	Workdir   string
	Icon      string
	IconIndex int32
	Relpath   string
	Replaces  string
	Names     map[string][2]string
}

// showDesktopSCF is SHOW_DESKTOP_SCF: show the desktop using Explorer's
// .scf shell command format. Windows 2000's file names explorer.exe's icon
// 3; the prefix's explorer.exe is Wine's, so it names Windows 2000's
// Explorer by its path. showDesktopSCFBefore is the line earlier versions
// planted, replaced on update.
var showDesktopSCF = []byte("[Shell]\r\nCommand=2\r\nIconFile=C:\\win2k\\w2k-explorer.exe,3\r\n" +
	"[Taskbar]\r\nCommand=ToggleDesktop\r\n")

const showDesktopSCFBefore = "IconFile=explorer.exe,3"

// ieIcon is the icon of the Internet Explorer shortcuts. Their target,
// iexplore.exe, is Wine's in the prefix; Windows 2000's shows Internet
// Explorer's own icon, which the media's mshtml.dll also has as its first
// (the desktop's Internet Explorer uses it too).
const ieIcon = `C:\win2k\res\mshtml-win2k.dll`

// ansi is TEXT.encode('cp932') for the shortcuts' paths, which are ASCII.
func ansi(text string) []byte {
	for _, r := range text {
		if r >= 0x80 {
			panic(fmt.Errorf("'cp932' codec: the shortcut paths are ASCII: %q", text))
		}
	}
	return []byte(text)
}

// shortcutAlias is _shortcut_alias: the 8.3 alias a shortcut item carries
// for a long name.
func shortcutAlias(name string) string {
	upper := strings.ToUpper(strings.ReplaceAll(name, " ", ""))
	runes := []rune(upper)
	if len(runes) > 6 {
		runes = runes[:6]
	}
	return string(runes) + "~1"
}

func le16(n int) []byte {
	b := make([]byte, 2)
	binary.LittleEndian.PutUint16(b, uint16(n))
	return b
}

func le32(n uint32) []byte {
	b := make([]byte, 4)
	binary.LittleEndian.PutUint32(b, n)
	return b
}

// shortcutItem is _shortcut_item: one folder (0x31) or file (0x32) item
// of a shortcut's IDList, in the form Windows 2000's own shortcuts use:
// the ANSI name, plus the 8.3 alias after it when the name is not itself
// 8.3 (an empty second string when it is).
func shortcutItem(kind byte, name string, attributes int) []byte {
	raw := ansi(name)
	var names []byte
	stem, ext, dot := "", "", false
	if i := strings.LastIndex(name, "."); i >= 0 {
		stem, ext, dot = name[:i], name[i+1:], true
	}
	base := name
	if dot {
		base = stem
	}
	if strings.Contains(name, " ") || utf8.RuneCountInString(base) > 8 || (dot && utf8.RuneCountInString(ext) > 3) {
		names = append(append(append(raw, 0), []byte(shortcutAlias(name))...), 0)
	} else {
		names = append(raw, 0, 0)
	}
	body := append([]byte{kind, 0}, make([]byte, 8)...)
	body = append(body, le16(attributes)...)
	body = append(body, names...)
	return append(le16(len(body)+2), body...)
}

// shortcutIDList is _shortcut_idlist: the My Computer root item, a drive
// item, one folder item per directory and a file item.
func shortcutIDList(target string, directory bool) []byte {
	parts := strings.Split(target, `\`)
	out := []byte("\x14\x00\x1f\x50\xe0\x4f\xd0\x20\xea\x3a\x69\x10\xa2\xd8\x08\x00\x2b\x30\x30\x9d")
	out = append(out, 0x19, 0x00, 0x23)
	out = append(out, ansi(parts[0]+`\`)...)
	out = append(out, make([]byte, 17)...)
	out = append(out, 0x31, 0x5f)
	for _, folder := range parts[1 : len(parts)-1] {
		out = append(out, shortcutItem(0x31, folder, 0x10)...)
	}
	if directory {
		out = append(out, shortcutItem(0x31, parts[len(parts)-1], 0x10)...)
	} else {
		out = append(out, shortcutItem(0x32, parts[len(parts)-1], 0x20)...)
	}
	return append(out, 0, 0)
}

// shortcutBytes is shortcut_bytes: a .lnk file for one of SHORTCUT_DEFS,
// laid out the way Windows 2000's own shortcuts are: header, target
// IDList, LinkInfo with the local base path, and the counted Unicode
// string data. DESCRIPTION "" is None.
func shortcutBytes(spec shortcutDef, description string, hasDescription bool) []byte {
	target := spec.Target
	base := append(ansi(target), 0)
	volume := append(append(append(append(le32(17), le32(3)...), le32(0)...), le32(16)...), 0)
	var linkinfo []byte
	for _, n := range []int{28 + len(volume) + len(base) + 1, 28, 1, 28, 28 + len(volume), 0, 28 + len(volume) + len(base)} {
		linkinfo = append(linkinfo, le32(uint32(n))...)
	}
	linkinfo = append(append(append(linkinfo, volume...), base...), 0)
	flags := uint32(0x01 | 0x02 | 0x80) // IDList, LinkInfo, Unicode
	var strs []byte
	add := func(text string, present bool, bit uint32) {
		if !present {
			return
		}
		flags |= bit
		raw := textenc.UTF16LEBytes(text)
		strs = append(strs, le16(len(raw)/2)...)
		strs = append(strs, raw...)
	}
	add(description, hasDescription, 0x04)
	add(spec.Relpath, spec.Relpath != "", 0x08)
	add(spec.Workdir, spec.Workdir != "", 0x10)
	add(spec.Args, spec.Args != "", 0x20)
	add(spec.Icon, spec.Icon != "", 0x40)
	idlist := shortcutIDList(target, false)
	header := le32(0x4C)
	header = append(header, 0x01, 0x14, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46)
	header = append(header, le32(flags)...)
	header = append(header, le32(0x20)...)
	header = append(header, make([]byte, 24)...) // three FILETIMEs
	header = append(header, le32(0)...)          // file size
	header = append(header, le32(uint32(spec.IconIndex))...)
	header = append(header, le32(1)...) // show command
	header = append(header, 0, 0, 0, 0) // hot key, reserved
	header = append(header, make([]byte, 8)...)
	out := append(header, le16(len(idlist))...)
	out = append(out, idlist...)
	out = append(out, linkinfo...)
	out = append(out, strs...)
	return append(out, 0, 0, 0, 0)
}
