package win2k

import (
	"os"
	"path/filepath"
	"sort"
	"strings"

	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xpreg"
)

const regHeader = "Windows Registry Editor Version 5.00\r\n\r\n"

// codepage is the encoding of the media's INFs and registration data.
func codepage(lang string) string {
	if lang == "ja" {
		return "cp932"
	}
	return "cp1252"
}

// importReg imports TEXT, a .reg file's, into the 32-bit view.
func (p *prefix) importReg(text string) {
	temp, err := os.MkdirTemp("", "tmp")
	must(err)
	defer os.RemoveAll(temp)
	reg := filepath.Join(temp, "win2k.reg")
	must(textenc.WriteUTF16(reg, text))
	p.run(`C:\windows\syswow64\regedit.exe`, "/S", winerun.WindowsPath(reg))
}

// searchClasses are the classes of the Search bar, by the DLL that serves them
// and whose registration data names them. Without them the bar was empty.
var searchClasses = []struct {
	dll     string
	classes []string
}{
	// The form, the folders of the files and computers found, the command
	// that searches, and a search's place in the history.
	{"shell32.dll", []string{"{C4EE31F3-4768-11D2-BE5C-00A0C9A83DA1}", "{E17D4FC0-5564-11D1-83F2-00A0C90DC849}",
		"{1F4DE370-D627-11D1-BA4F-00A0C91EEDBA}", "{B005E690-678D-11D1-B758-00A0C90564FE}",
		"{BAB33640-1280-11D2-AA30-00A0C91EEDBA}"}},
	// The Search menus' commands.
	{"browseui.dll", []string{"{169A0691-8DF9-11D1-A1C4-00C04FD75D13}", "{07798131-AF23-11D1-9111-00A0C98BA67D}"}},
	{"shdocvw.dll", []string{"{9461B922-3C5A-11D2-BF8B-00C04FB93661}", "{B45FF030-4447-11D2-85DE-00C04FA35C89}",
		"{CFBFAE00-17A6-11D0-99CB-00C04FD64497}"}},
}

// searchText is the .reg text that registers Search from ASSETS' DLLs.
func searchText(assets, lang string) string {
	var b strings.Builder
	b.WriteString(regHeader)
	for _, c := range searchClasses {
		text, err := xpreg.Reginst(filepath.Join(assets, "system32", c.dll), codepage(lang))
		must(err)
		for key, values := range xpreg.Convert(text, c.dll, c.classes, nil).All() {
			b.WriteString("[" + key + "]\r\n" + strings.Join(append(*values, ""), "\r\n") + "\r\n")
		}
		if c.dll != "shell32.dll" {
			continue
		}
		const explorer = `Software\Microsoft\Windows\CurrentVersion\Explorer\`
		const commands, desktop = explorer + `FindExtensions\Static\ShellSearch`, explorer + `Desktop\NameSpace\`
		entries := xpreg.HiveEntries(text, "HKLM", []string{commands, desktop + c.classes[1], desktop + c.classes[2]},
			// The printers of an Active Directory.
			xpreg.Options{Exclude: []string{commands + `\2`}, Extra: map[string]string{"11": `%SystemRoot%\system32`}})
		_, entries, _ = strings.Cut(entries, "\r\n\r\n")
		b.WriteString(entries)
	}
	// IFileSearchBand, of shell32's type library: through it a new search
	// window shows the folder of the files found before the search starts.
	const band = `[HKEY_CLASSES_ROOT\Interface\{2D91EEA1-9932-11D2-BE86-00A0C9A83DA1}`
	b.WriteString(band + "]\r\n@=\"IFileSearchBand\"\r\n\r\n" +
		band + "\\ProxyStubClsid32]\r\n@=\"{00020424-0000-0000-C000-000000000046}\"\r\n\r\n" +
		band + "\\TypeLib]\r\n@=\"{50A7E9B0-70EF-11D1-B75A-00A0C90564FE}\"\r\n\"Version\"=\"1.0\"\r\n\r\n")
	return b.String()
}

// search registers the Search bar and the Search menus. (Wine's query.dll will
// do: without an index Windows 2000 does not use the text filters either.)
func (p *prefix) search(assets string) { p.importReg(searchText(assets, p.lang)) }

// hiveTypes are the extensions of HIVECLS.INF whose programs the prefix has.
var hiveTypes = []string{".ani", ".bat", ".chk", ".cmd", ".cur", ".dll", ".doc", ".drv", ".fon", ".hlp", ".ico", ".inf",
	".ini", ".log", ".otf", ".pif", ".pnf", ".reg", ".scp", ".scr", ".sys", ".ttc", ".ttf", ".txt", ".wav", ".wtx", ".zap"}

// pictureTypes are mshtml.dll's.
var pictureTypes = []string{".gif", ".jfif", ".jpe", ".jpeg", ".jpg", ".png"}

// pictureOpen opens a picture as Wine opens a page: Internet Explorer, which
// Windows 2000 opens both in, is the Linux browser here.
const pictureOpen = `"C:\windows\system32\winebrowser.exe" "%1"`

// programTypes are the types that Windows 2000's programs register
// themselves, as an installed Windows 2000 has them. MIDI files are left out:
// Wine's DirectShow, which Media Player plays with, cannot read them.
var programTypes = []struct {
	class, ja, en, icon, verb, command string
	extensions                         []string
}{
	{"Paint.Picture", "ビットマップ イメージ", "Bitmap Image", "mspaint.exe,1", "open", `mspaint.exe "%1"`, []string{".bmp"}},
	{"TIFImage.Document", "TIFF イメージ ドキュメント", "TIFF Image Document", imaging + `KodakImg.exe,1`, "open",
		`"` + imaging + `KodakPrv.exe" "%1"`, []string{".tif", ".tiff"}},
	{"WordPad.Document.1", "ワードパッド ドキュメント", "WordPad Document", wordpad + ",1", "open", wordpad + ` "%1"`,
		[]string{".doc"}},
	{"SoundRec", "WAVE サウンド", "Wave Sound", quartz + "200", "play", mediaPlayer, []string{".wav"}},
	{"AUFile", "AU 形式サウンド", "AU Format Sound", quartz + "201", "play", mediaPlayer, []string{".au", ".snd"}},
	{"AIFFFile", "AIFF 形式サウンド", "AIFF Format Sound", quartz + "202", "play", mediaPlayer,
		[]string{".aif", ".aifc", ".aiff"}},
	{"mp3file", "MP3 形式サウンド", "MP3 Format Sound", quartz + "203", "play", mediaPlayer, []string{".mp3"}},
	{"AVIFile", "ビデオ クリップ", "Video Clip", quartz + "100", "play", mediaPlayer, []string{".avi"}},
	{"mpegfile", "ムービー ファイル (MPEG)", "Movie File (MPEG)", quartz + "103", "play", mediaPlayer,
		[]string{".m1v", ".mp2", ".mpa", ".mpe", ".mpeg", ".mpg"}},
	{"ASFFile", "Windows Media オーディオ/ビデオ ファイル", "Windows Media Audio/Video file", "dxmasf.dll,-500", "play",
		mediaPlayer, []string{".asf"}},
	{"WMAFile", "Windows Media オーディオ ファイル", "Windows Media Audio file", "dxmasf.dll,-500", "play", mediaPlayer,
		[]string{".wma"}},
	{"WMVFile", "Windows Media オーディオ/ビデオ ファイル", "Windows Media Audio/Video file", "dxmasf.dll,-500", "play",
		mediaPlayer, []string{".wmv"}},
}

const (
	imaging     = `C:\Program Files\Windows NT\Accessories\ImageVue\`
	wordpad     = `"C:\Program Files\Windows NT\Accessories\wordpad.exe"`
	quartz      = `C:\win2k\res\quartz-win2k.dll,-`
	mediaPlayer = `"C:\Program Files\Windows Media Player\mplayer2.exe" /Play "%L"`
)

// wineNames are the names that Wine gives classes, in English in every
// language: Windows 2000's own replace them.
var wineNames = map[string]string{"chm.file": "Compiled HTML Help File", "cplfile": "Control Panel Item",
	"exefile": "Application", "hlpfile": "Help File", "htmlfile": "HTML Document", "inffile": "Setup Information",
	"inifile": "Configuration Settings", "lnkfile": "Shortcut", "rtffile": "Rich Text Document",
	"txtfile": "Text Document"}

// typesText is the .reg text of Windows 2000's file types that PRESENT, an
// export of HKEY_CLASSES_ROOT, does not have: HIVECLS and MSHTML are the texts
// of HIVECLS.INF and of mshtml.dll's registration data. An extension that has
// another class keeps it, and so does each value.
func typesText(hivecls, mshtml, presentText, lang string) string {
	const root = `HKEY_CLASSES_ROOT\`
	present := xpreg.RegValues(presentText)
	unquote := func(line string) string {
		return strings.TrimSuffix(strings.TrimPrefix(line, `@="`), `"`)
	}
	quoted := func(text string) string {
		return `@="` + strings.NewReplacer(`\`, `\\`, `"`, `\"`).Replace(text) + `"`
	}
	var b strings.Builder
	b.WriteString(regHeader)
	for class, name := range wineNames {
		if key, ok := present.Get(pystr.Lower(root + class)); ok && key.Values[xpreg.NoneName] == quoted(name) {
			delete(key.Values, xpreg.NoneName)
		}
	}
	add := func(text string) {
		for _, key := range xpreg.RegValues(text).All() {
			var lines []string
			for name, line := range key.Values {
				if old, ok := xpreg.Lookup(present, key.Key, name); !ok || old == `@=""` {
					lines = append(lines, line)
				}
			}
			if len(lines) == 0 {
				continue
			}
			sort.Strings(lines)
			b.WriteString("[" + key.Key + "]\r\n" + strings.Join(lines, "\r\n") + "\r\n\r\n")
		}
	}
	// free is whether EXTENSION has no other class than CLASS.
	free := func(extension, class string) bool {
		line, _ := xpreg.Lookup(present, root+extension, xpreg.NoneName)
		old := unquote(line)
		return old == "" || strings.EqualFold(old, class)
	}
	fromINF := func(text string, extensions []string, options xpreg.Options) {
		all := xpreg.RegValues(xpreg.HiveEntries(text, "HKCR", extensions, options))
		var keys []string
		for _, extension := range extensions {
			line, _ := xpreg.Lookup(all, root+extension, xpreg.NoneName)
			if class := unquote(line); class != "" && free(extension, class) {
				keys = append(keys, extension, class)
			}
		}
		if len(keys) > 0 {
			add(xpreg.HiveEntries(text, "HKCR", keys, options))
		}
	}
	// Before HIVECLS.INF, whose .wav has no command to play it.
	for _, t := range programTypes {
		label := t.en
		if lang == "ja" {
			label = t.ja
		}
		var keys strings.Builder
		for _, extension := range t.extensions {
			if free(extension, t.class) {
				keys.WriteString("[" + root + extension + "]\r\n" + quoted(t.class) + "\r\n")
			}
		}
		if keys.Len() == 0 {
			continue
		}
		class := "[" + root + t.class
		keys.WriteString(class + "]\r\n" + quoted(label) + "\r\n" + class + `\DefaultIcon]` + "\r\n" + quoted(t.icon) + "\r\n" +
			class + `\shell]` + "\r\n" + quoted(t.verb) + "\r\n" +
			class + `\shell\open\command]` + "\r\n" + quoted(t.command) + "\r\n")
		if t.verb != "open" {
			keys.WriteString(class + `\shell\` + t.verb + `\command]` + "\r\n" + quoted(t.command) + "\r\n")
		}
		add(keys.String())
	}
	// The names of the classes whose extensions are not in the lists.
	names := func(text string) {
		for _, key := range xpreg.RegValues(text).All() {
			class := strings.TrimPrefix(key.Key, root)
			if _, ok := wineNames[class]; ok && key.Values[xpreg.NoneName] != "" {
				add("[" + key.Key + "]\r\n" + key.Values[xpreg.NoneName] + "\r\n")
			}
		}
	}
	classes := make([]string, 0, len(wineNames))
	for class := range wineNames {
		classes = append(classes, class)
	}
	if hivecls != "" {
		names(xpreg.HiveEntries(hivecls, "HKCR", classes, xpreg.Options{}))
		// There is no font viewer (fontview.exe).
		fromINF(hivecls, hiveTypes, xpreg.Options{Exclude: []string{`fonfile\shell`, `otffile\shell`, `ttcfile\shell`,
			`ttffile\shell`, `SoundRec\DefaultIcon`}})
	}
	if mshtml != "" {
		const browser = `C:\win2k\res\iexplore-win2k.exe`
		options := xpreg.Options{Extra: map[string]string{"IEXPLORE": browser},
			Install: []string{"RegGIF", "RegPJPG", "RegJPE", "RegJPEG", "RegJPG", "RegPNG"}}
		for _, class := range []string{"giffile", "jpegfile", "pjpegfile", "pngfile"} {
			options.Exclude = append(options.Exclude, class+`\CLSID`, class+`\shell`)
		}
		fromINF(mshtml, pictureTypes, options)
		commands := "[" + root + `htmlfile\DefaultIcon]` + "\r\n" + quoted(browser+",1") + "\r\n"
		for _, class := range []string{"giffile", "jpegfile", "pjpegfile", "pngfile"} {
			commands += "[" + root + class + `\shell\open\command]` + "\r\n" + quoted(pictureOpen) + "\r\n"
		}
		add(commands)
		names(xpreg.HiveEntries(mshtml, "HKCR", []string{"htmlfile"}, xpreg.Options{Install: []string{"Install"}}))
	}
	return b.String()
}

// fileTypes registers Windows 2000's file types that Wine does not.
func (p *prefix) fileTypes(assets string) {
	hivecls, mshtml := "", ""
	var err error
	// (An extract before version 47 has no HIVECLS.INF.)
	if inf := filepath.Join(assets, "setup/hivecls.inf"); isFile(inf) {
		hivecls, err = xpreg.ReadINF(inf)
		must(err)
	}
	if dll := filepath.Join(assets, "resources/mshtml.dll"); isFile(dll) {
		mshtml, err = xpreg.Reginst(dll, codepage(p.lang))
		must(err)
	}
	temp, err := os.MkdirTemp("", "tmp")
	must(err)
	defer os.RemoveAll(temp)
	export := filepath.Join(temp, "classes.reg")
	p.run(`C:\windows\syswow64\regedit.exe`, "/E", winerun.WindowsPath(export), "HKEY_CLASSES_ROOT")
	present, err := xpreg.ReadINF(export)
	must(err)
	p.importReg(typesText(hivecls, mshtml, present, p.lang))
}
