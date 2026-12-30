// Package reactos is `w4w reactos`: create
// or stage a dedicated 64-bit (WoW64) prefix for ReactOS's shell, or apply
// one of its themes.
package reactos

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/fontreg"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xpreg"
)

const description = `Create or stage a dedicated 64-bit (WoW64) prefix for ReactOS's shell.

  w4w reactos create ASSETS PREFIX [--home DIR] [--wine WINE] [--lang ja|en] [--theme THEME]
  w4w reactos stage PREFIX [--wine WINE]
  w4w reactos theme PREFIX THEME [--wine WINE]

THEME is classic (ReactOS's default classic look, the default) or one of
ReactOS's visual styles: lautus, lunar or mizu.

ASSETS comes from w4w extract-reactos. ReactOS's explorer runs as
C:\ros\ros-explorer.exe, a 32-bit process; it loads ReactOS's shell DLLs,
which are placed in syswow64 (several are KnownDlls, so the explorer's own
directory is not searched). The prefix keeps Wine's DLLs for every other
program (DllOverrides builtin) and gives ros-explorer.exe the native ones
(AppDefaults), as w4w create does for XP's explorer. The session runs
"stage" before each start: a Wine update of the prefix replaces the DLLs and
the shell's registrations, and Wine rewrites the font links when the prefix
starts under another locale.
`

const (
	marker = "reactos-shell.json"
	// VERSION: bump when the registry settings below change; stage then applies them again.
	VERSION = 20
	// TCP/IP's instance among the network protocols (ReactOS's setup makes a new one).
	tcpipInstance = "{8A1F5D2C-3B44-4E0B-9D6E-57696E347734}"
	sxs           = "x86_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.2982_none_deadbeef"
	appsFolder    = "drive_c/reactos/apps"
	tempPrefix    = ".ros-stage-"
)

// Loaded natively by ros-explorer.exe only; Wine has builtin modules of these names.
var shellDLLs = []string{"shell32", "browseui", "shdocvw", "shlwapi", "comctl32", "zipfldr"}

// ReactOS-only modules (no Wine builtin of the name): ros-explorer.exe loads them by name.
var extraDLLs = []string{"msgina"}

var locales = map[string]string{"ja": "ja_JP.UTF-8", "en": "en_US.UTF-8"}

type change struct {
	offset   int
	old, new []byte
}

type fix struct {
	name, original string
	changes        []change
	fixed          string
}

func unhex(s string) []byte {
	b, err := hex.DecodeString(s)
	if err != nil {
		panic(err)
	}
	return b
}

// Fixes to ReactOS 0.4.16's own DLLs, applied to C:\ros\native before they
// are placed (fixDLLs): shell32.dll's
// CChangeNotifyServer::ShouldNotify no longer sends SHCNE_DRIVEADD to every
// window.
var fixes = []fix{
	{"shell32", "88858710130e8e97eecfc246e61dd1aaf45b410718f4b818be39a9a69a01cf72",
		[]change{{0x15ee0, unhex("81e2e081050c"), unhex("81e2e080050c")}},
		"bd0ca5fa32731b2affb9c4cf6040edac5899b05b3d2694fac45a576fe1ed1d71"},
}

// The code pages Wine records for each language (locale_current)
var codepages = map[string]string{"ja": "932,932", "en": "1252,437"}

// ReactOS's visual styles: directory and file, color and size names.
type theme struct{ name, directory, color, size string }

var themes = []theme{{"lautus", "Lautus", "Normal Color", "Normal Size"}, {"lunar", "Lunar", "ReactOS", "Normal Size"},
	{"mizu", "Mizu", "Normal Color", "Normal Size"}}

func themeOf(name string) theme {
	for _, t := range themes {
		if t.name == name {
			return t
		}
	}
	panic(fmt.Errorf("KeyError: %s", pystr.Repr(name)))
}

type color struct {
	name    string
	r, g, b int
}

// ReactOS's default classic colors (win32ss/gdi/ntgdi/stockobj.c).
var colors = []color{
	{"Scrollbar", 212, 208, 200}, {"Background", 58, 110, 165}, {"ActiveTitle", 10, 36, 106},
	{"InactiveTitle", 128, 128, 128}, {"Menu", 212, 208, 200}, {"Window", 255, 255, 255},
	{"WindowFrame", 0, 0, 0}, {"MenuText", 0, 0, 0}, {"WindowText", 0, 0, 0},
	{"TitleText", 255, 255, 255}, {"ActiveBorder", 212, 208, 200}, {"InactiveBorder", 212, 208, 200},
	{"AppWorkSpace", 128, 128, 128}, {"Hilight", 10, 36, 106}, {"HilightText", 255, 255, 255},
	{"ButtonFace", 212, 208, 200}, {"ButtonShadow", 128, 128, 128}, {"GrayText", 128, 128, 128},
	{"ButtonText", 0, 0, 0}, {"InactiveTitleText", 212, 208, 200}, {"ButtonHilight", 255, 255, 255},
	{"ButtonDkShadow", 64, 64, 64}, {"ButtonLight", 212, 208, 200}, {"InfoText", 0, 0, 0},
	{"InfoWindow", 255, 255, 225}, {"ButtonAlternateFace", 181, 181, 181}, {"HotTrackingColor", 0, 0, 128},
	{"GradientActiveTitle", 166, 202, 240}, {"GradientInactiveTitle", 192, 192, 192},
	{"MenuHilight", 49, 106, 197}, {"MenuBar", 236, 233, 216},
}

// ReactOS's default window metrics (boot/bootdata/hivedef.inf).
var metrics = [][2]string{{"CaptionWidth", "18"}, {"CaptionHeight", "18"}, {"SmCaptionWidth", "12"},
	{"SmCaptionHeight", "15"}, {"MenuWidth", "18"}, {"MenuHeight", "18"}, {"ScrollWidth", "16"},
	{"ScrollHeight", "16"}, {"BorderWidth", "1"}, {"IconSpacing", "75"}, {"IconVerticalspacing", "75"}}

type font struct {
	name   string
	weight int32
}

var fonts = []font{{"CaptionFont", 700}, {"SmCaptionFont", 400}, {"MenuFont", 400}, {"StatusFont", 400},
	{"MessageFont", 400}, {"IconFont", 400}}

// The user interface fonts that the CJK fallback is linked to.
var linkedFonts = []string{"Tahoma", "MS Shell Dlg", "MS Shell Dlg 2", "Microsoft Sans Serif", "Segoe UI", "MS UI Gothic"}

// The Start menu folders that ReactOS names in the user's language: Wine's
// name (the user's value in Shell Folders) and the common folder's value.
var menuFolders = [][2]string{{"StartUp", "Common StartUp"}, {"Administrative Tools", "Common Administrative Tools"}}
var menuFolderNames = map[string][]string{"ja": {"スタートアップ", "管理ツール"}}

// ReactOS's own accessories and games and the sections of its shortcuts.inf
// that list them, with the folder of each, in the INF's strings.
type appSection struct {
	section string
	parts   []string
}

var appSections = []appSection{{"accessoriesshortcuts", []string{"ACCESSORIES"}},
	{"systemtoolsshortcuts", []string{"ACCESSORIES", "SYSTOOLS"}},
	{"accessibilityshortcuts", []string{"ACCESSORIES", "ACCESSIBILITY"}},
	{"entertainmentshortcuts", []string{"ACCESSORIES", "ENTERTAINMENT"}}, {"gamesshortcuts", []string{"GAMES"}}}
var appFolderNames = map[string][][2]string{"ja": {{"ACCESSORIES", "アクセサリ"}, {"SYSTOOLS", "システム ツール"},
	{"ENTERTAINMENT", "エンターテイメント"}, {"GAMES", "ゲーム"}}}
var infLanguages = map[string]string{"ja": "0411"}
var hiddenDesktopItems = []string{"{871C5380-42A0-1069-A2EA-08002B30309D}", "{9D20AAE8-0625-44B0-9CA7-71889C2254D9}"}

func logfont(height, weight int32) string {
	var b bytes.Buffer
	for _, v := range []int32{height, 0, 0, 0, weight} {
		_ = binary.Write(&b, binary.LittleEndian, v)
	}
	b.Write([]byte{0, 0, 0, 1, 0, 0, 0, 0})
	face := make([]byte, 64)
	copy(face, textenc.UTF16LEBytes("Tahoma"))
	b.Write(face)
	return hex.EncodeToString(b.Bytes())
}

type prefix struct {
	shellprefix.Prefix
}

func newPrefix(path, wine, lang string) *prefix {
	locale, ok := locales[lang]
	resolved := shellprefix.ResolveWine(wine)
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(lang)))
	}
	return &prefix{shellprefix.Prefix{Path: path, Wine: resolved, Lang: lang, Env: shellprefix.Env(path, locale)}}
}

func (p *prefix) system() string { return filepath.Join(p.Path, "drive_c/windows/syswow64") }

// reg is reg(key, name, value, kind, view): name "" with ve true is /ve.
func (p *prefix) regArgs(key string, name *string, value, kind string, view int) {
	args := []string{"reg", "add", key}
	if name == nil {
		args = append(args, "/ve")
	} else {
		args = append(args, "/v", *name)
	}
	args = append(args, "/t", kind, "/d", value, "/f")
	if view != 0 {
		args = append(args, "/reg:"+strconv.Itoa(view))
	}
	p.Run(args...)
}

func (p *prefix) reg(key, name, value string) { p.regArgs(key, &name, value, "REG_SZ", 0) }
func (p *prefix) regKind(key, name, value, kind string) {
	p.regArgs(key, &name, value, kind, 0)
}
func (p *prefix) regDword(key, name string, value int) {
	p.regArgs(key, &name, strconv.Itoa(value), "REG_DWORD", 0)
}
func (p *prefix) regView(key, name, value, kind string, view int) {
	p.regArgs(key, &name, value, kind, view)
}
func (p *prefix) regDefault(key, value string, view int) { p.regArgs(key, nil, value, "REG_SZ", view) }

func (p *prefix) stop() {
	p.Kill()
	p.Wait()
}

func (p *prefix) place(source, target string) { shellprefix.Place(source, target, tempPrefix) }

func (p *prefix) placeSettings(assets string) {
	settings := pypath.Join(assets, "settings")
	if shellprefix.IsDir(settings) {
		for _, source := range shellprefix.IterDir(settings) {
			name := filepath.Base(source)
			if pystr.Lower(name) == "w32time.dll" {
				placed := filepath.Join(p.system(), name)
				builtin := filepath.Join(p.WineRoot(), "lib/wine/i386-windows/w32time.dll")
				if shellprefix.IsFile(placed) && shellprefix.SameFile(source, placed) && shellprefix.IsFile(builtin) {
					p.place(builtin, placed)
				}
				continue
			}
			p.place(source, filepath.Join(p.system(), name))
		}
	}
	for _, name := range []string{"msmouse.inf", "keyboard.inf", "input.inf"} {
		if shellprefix.IsFile(pypath.Join(assets, "inf", name)) {
			p.place(pypath.Join(assets, "inf", name), filepath.Join(p.Path, "drive_c/windows/inf/win4wine", name))
		}
	}
	if shellprefix.IsFile(pypath.Join(assets, "resources/setupapi.dll")) {
		p.place(pypath.Join(assets, "resources/setupapi.dll"), filepath.Join(p.Path, "drive_c/reactos/res/setupapi.dll"))
	}
}

// infTexts are setup's INFs in registry.inf, one after another, each in
// UTF-16 with its byte order mark.
func infTexts(path string) []string {
	data, err := os.ReadFile(path)
	shellprefix.Must(err)
	parts := bytes.Split(data, []byte{0xff, 0xfe})
	var texts []string
	for _, part := range parts[1:] {
		texts = append(texts, textenc.UTF16LEReplace(part))
	}
	return texts
}

func firstContaining(texts []string, s string) (string, bool) {
	for _, t := range texts {
		if strings.Contains(t, s) {
			return t, true
		}
	}
	return "", false
}

// regeditAll writes each of REGS to NAME in a temporary folder and imports
// it with the 32-bit regedit.
func (p *prefix) regeditAll(name string, regs []string) {
	temp, err := os.MkdirTemp("", "tmp")
	shellprefix.Must(err)
	defer os.RemoveAll(temp)
	path := filepath.Join(temp, name)
	for _, reg := range regs {
		shellprefix.Must(textenc.WriteUTF16(path, reg))
		p.Run(`C:\windows\syswow64\regedit.exe`, "/S", winerun.WindowsPath(path))
	}
}

// strings is an INF's strings in the order they were found, for xpreg's extra.
type infStrings struct {
	keys   []string
	values map[string]string
}

func newStrings() *infStrings { return &infStrings{values: map[string]string{}} }

func (s *infStrings) set(k, v string) {
	if _, ok := s.values[k]; !ok {
		s.keys = append(s.keys, k)
	}
	s.values[k] = v
}

func (s *infStrings) update(o *infStrings) {
	for _, k := range o.keys {
		s.set(k, o.values[k])
	}
}

func (s *infStrings) get(k, fallback string) string {
	if v, ok := s.values[k]; ok {
		return v
	}
	return fallback
}

// extra is {k.lower(): v for k, v in strings.items()}, as hive_entries makes it.
func (s *infStrings) extra() map[string]string {
	out := map[string]string{}
	for _, k := range s.keys {
		out[pystr.Lower(k)] = s.values[k]
	}
	return out
}

func language(lang string) int {
	if lang == "ja" {
		return 0x411
	}
	return 0x409
}

func (p *prefix) powerSchemes(assets string) {
	inf := pypath.Join(assets, "inf/registry.inf")
	if !shellprefix.IsFile(inf) {
		return
	}
	texts := infTexts(inf)
	lang := language(p.Lang)
	var regs []string
	for _, item := range [][3]string{{"HKCU", `Control Panel\PowerCfg`, "user.reg"},
		{"HKLM", `SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\PowerCfg`, "system.reg"}} {
		root, key, hive := item[0], item[1], item[2]
		_, rest, _ := strings.Cut(key, `\`)
		present := strings.ReplaceAll(rest, `\`, `\\`) + `\\GlobalPowerPolicy]`
		if strings.Contains(pystr.Lower(shellprefix.ReadTextReplace(filepath.Join(p.Path, hive))), pystr.Lower(present)) {
			continue
		}
		text, ok := firstContaining(texts, root+`,"`+key)
		if !ok {
			continue
		}
		strs := newStrings()
		for _, name := range []string{fmt.Sprintf("strings.%04x", lang&0x3ff), fmt.Sprintf("strings.%04x", lang)} {
			strs.update(infSection(text, name))
		}
		regs = append(regs, xpreg.HiveEntries(text, root, []string{key}, xpreg.Options{Extra: strs.extra()}))
	}
	p.regeditAll("power.reg", regs)
}

func (p *prefix) pointerSchemes(assets string) {
	inf := pypath.Join(assets, "inf/registry.inf")
	key := `SOFTWARE\Microsoft\Windows\CurrentVersion\Control Panel\Cursors\Schemes`
	if !shellprefix.IsFile(inf) {
		return
	}
	_, rest, _ := strings.Cut(key, `\`)
	section := `[software\\` + pystr.Lower(strings.ReplaceAll(rest, `\`, `\\`)) + "]"
	lines := pystr.SplitLines(shellprefix.ReadTextReplace(filepath.Join(p.Path, "system.reg")))
	for i, line := range lines {
		if strings.HasPrefix(pystr.Lower(line), section) {
			for _, l := range lines[i+1:] {
				if strings.HasPrefix(l, "[") {
					break
				}
				if strings.HasPrefix(l, `"`) {
					return
				}
			}
			break
		}
	}
	texts := infTexts(inf)
	var regs []string
	for _, item := range [][2]string{{"HKLM", key}, {"HKCU", `Control Panel\Cursors`}} {
		if text, ok := firstContaining(texts, item[0]+`,"`+item[1]+`"`); ok {
			regs = append(regs, xpreg.HiveEntries(text, item[0], []string{item[1]}, xpreg.Options{}))
		}
	}
	p.regeditAll("pointers.reg", regs)
}

func (p *prefix) folderOptions(assets string) {
	inf := pypath.Join(assets, "inf/registry.inf")
	if !shellprefix.IsFile(inf) {
		return
	}
	key := `SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\Advanced\Folder`
	text, ok := firstContaining(infTexts(inf), `HKLM,"`+key)
	if !ok {
		return
	}
	p.regeditAll("folder.reg", []string{xpreg.HiveEntries(text, "HKLM", []string{key}, xpreg.Options{})})
}

// fileTypes are ReactOS's file types that Wine does not register, as far as
// this prefix has the programs that open them.
var fileTypes = []struct {
	class      string
	extensions []string
}{
	{"txtfile", []string{".txt", ".log", ".c", ".cpp", ".h", ".hpp"}},
	{"batfile", []string{".bat"}}, {"cmdfile", []string{".cmd"}}, {"regfile", []string{".reg"}},
	{"bmpfile", []string{".bmp", ".dib"}}, {"jpegfile", []string{".jpg", ".jpeg", ".jpe", ".jfif"}},
	{"pngfile", []string{".png"}}, {"giffile", []string{".gif"}}, {"TIFImage.Document", []string{".tif", ".tiff"}},
	{"dllfile", []string{".dll"}}, {"sysfile", []string{".sys"}}, {"drvfile", []string{".drv"}},
	{"ocxfile", []string{".ocx"}}, {"tlbfile", []string{".tlb"}}, {"nlsfile", []string{".nls"}},
	{"vxdfile", []string{".vxd", ".386"}}, {"dbfile", []string{".db"}},
	{"curfile", []string{".cur"}}, {"anifile", []string{".ani"}},
}

// registerFileTypes registers fileTypes from ReactOS's own registry.inf. An
// extension that the prefix has, of a program installed since, stays.
func (p *prefix) registerFileTypes(assets string) {
	inf := pypath.Join(assets, "inf/registry.inf")
	if !shellprefix.IsFile(inf) {
		return
	}
	text, ok := firstContaining(infTexts(inf), `HKCR,".txt"`)
	if !ok {
		return
	}
	present := ""
	for _, hive := range []string{"system.reg", "user.reg"} {
		present += pystr.Lower(shellprefix.ReadTextReplace(filepath.Join(p.Path, hive)))
	}
	var keys []string
	for _, t := range fileTypes {
		var missing []string
		for _, extension := range t.extensions {
			if !strings.Contains(present, `[software\\classes\\`+extension+"]") {
				missing = append(missing, extension)
			}
		}
		if len(missing) > 0 {
			keys = append(append(keys, missing...), t.class)
		}
	}
	// A file of a type without a program: opening it asks for one.
	keys = append(keys, "Unknown")
	paint := `C:\reactos\apps\mspaint.exe`
	types := xpreg.HiveEntries(text, "HKCR", keys, xpreg.Options{Renames: []xpreg.Rename{
		// The image viewer is not extracted: Paint opens the pictures.
		{Old: `rundll32.exe %SystemRoot%\system32\shimgvw.dll,ImageView_Fullscreen %1`, New: paint + ` "%1"`},
		{Old: `%SystemRoot%\system32\mspaint.exe`, New: paint},
	}})
	// The programs it offers.
	for _, program := range []string{`C:\windows\system32\notepad.exe`, `C:\reactos\apps\wordpad.exe`, paint} {
		types += `[HKEY_CLASSES_ROOT\Applications\` + program[strings.LastIndex(program, `\`)+1:] + `\shell\open\command]` + "\r\n" +
			`@="` + strings.ReplaceAll(program, `\`, `\\`) + ` \"%1\""` + "\r\n\r\n"
	}
	p.regeditAll("types.reg", []string{types + typeNames(text, types, present, p.Lang)})
}

// unreadableNames are the classes of fileTypes whose names are in programs of
// ReactOS that the prefix does not have, with the names in Japanese (the
// registry has the English ones): the folder windows looked for a name in the
// file again for each line they painted.
var unreadableNames = []struct{ class, source, ja string }{
	{"txtfile", "notepad.exe,-512", "テキスト文書"}, {"regfile", "regedit.exe,-31000", "登録ファイル"},
	{"bmpfile", "shimgvw.dll,-304", "ビットマップ画像"}, {"jpegfile", "shimgvw.dll,-303", "JPEG 画像"},
	{"pngfile", "shimgvw.dll,-305", "PNG 画像"}, {"giffile", "shimgvw.dll,-302", "GIF 画像"},
	{"TIFImage.Document", "shimgvw.dll,-306", "TIFF 画像"}}

// typeNames is the .reg text that follows TYPES with the names of the classes:
// ReactOS's own for those that Wine names in English, from its shell32
// (HIVECLS is the text of its hivecls.inf), and those of unreadableNames, also
// where an earlier version left them in the prefix (PRESENT, its hives in lower
// case).
func typeNames(hivecls, types, present, lang string) string {
	var b strings.Builder
	for _, class := range []string{"cplfile", "exefile", "hlpfile", "inifile", "lnkfile"} {
		key := `HKEY_CLASSES_ROOT\` + class
		own := xpreg.RegValues(xpreg.HiveEntries(hivecls, "HKCR", []string{class}, xpreg.Options{}))
		if line, _ := xpreg.Lookup(own, key, "friendlytypename"); line != "" {
			b.WriteString("[" + key + "]\r\n" + line + "\r\n\r\n")
		}
	}
	for _, name := range unreadableNames {
		key := `[HKEY_CLASSES_ROOT\` + name.class + "]\r\n"
		if !strings.Contains(types, key) && !strings.Contains(present, name.source+`"`) {
			continue
		}
		b.WriteString(key + "\"FriendlyTypeName\"=-\r\n")
		if lang == "ja" {
			b.WriteString(`@="` + name.ja + "\"\r\n")
		}
		b.WriteString("\r\n")
	}
	return b.String()
}

func (p *prefix) network(assets string) {
	settings, inf := pypath.Join(assets, "settings"), pypath.Join(assets, "inf/nettcpip.inf")
	if !shellprefix.IsFile(filepath.Join(settings, "netshell.dll")) || !shellprefix.IsFile(inf) {
		return
	}
	p.reg(`HKCU\Software\Wine\AppDefaults\ros-explorer.exe\DllOverrides`, "netcfgx", "native")
	clsid := `HKCR\CLSID\{A907657F-6FDF-11D0-8EFB-00C04FD912B2}\InProcServer32`
	p.regDefault(clsid, `C:\windows\system32\netcfgx.dll`, 32)
	p.regView(clsid, "ThreadingModel", "Both", "REG_SZ", 32)
	data, err := os.ReadFile(inf)
	shellprefix.Must(err)
	text := textenc.UTF16Replace(data)
	lang := language(p.Lang)
	strs := infSection(text, "strings")
	for _, name := range []string{fmt.Sprintf("strings.%04x", lang&0x3ff), fmt.Sprintf("strings.%04x", lang)} {
		strs.update(infSection(text, name))
	}
	key := `HKLM\System\CurrentControlSet\Control\Network\{4D36E975-E325-11CE-BFC1-08002BE10318}` + `\` + tcpipInstance
	p.reg(key, "ComponentId", "ms_tcpip")
	p.reg(key, "Description", strs.get("MS_TCPIP.DisplayName", "Internet Protocol Version 4 (TCP/IPv4)"))
	p.regDword(key, "Characteristics", 0xa0)
	p.reg(key+`\Ndi`, "ClsId", "{A907657F-6FDF-11D0-8EFB-00C04FD912B2}")
	p.reg(key+`\Ndi`, "HelpText", strs.get("TCPIP_DEF", "Transmission Control Protocol/Internet Protocol"))
	p.reg(key+`\Ndi`, "Service", "Tcpip")
	parameters := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"),
		`System\\ControlSet001\\Services\\Tcpip\\Parameters`)
	if _, ok := parameters["SearchList"]; !ok {
		p.reg(`HKLM\System\CurrentControlSet\Services\Tcpip\Parameters`, "SearchList", "")
	}
	p.Run(`C:\windows\syswow64\regsvr32.exe`, "/s", `C:\windows\system32\netshell.dll`)
}

func (p *prefix) volumeLines() {
	key := `Software\Microsoft\Windows\CurrentVersion\Applets\Volume Control\PulseAudio Output\Master Volume`
	if strings.Contains(shellprefix.ReadTextReplace(filepath.Join(p.Path, "user.reg")),
		"["+strings.ReplaceAll(key, `\`, `\\`)+"]") {
		return
	}
	state := make([]byte, 4+128)
	copy(state[4:], textenc.UTF16LEBytes("Master Volume"))
	p.regKind(`HKCU\`+key, "LineStates", hex.EncodeToString(state), "REG_BINARY")
}

// completionHelper is our DLL in front of ReactOS's list of file names.
func completionHelper() string {
	return pypath.Join(winerun.Root(), ".local/bridge/roscomplete.dll")
}

func (p *prefix) placeFiles() {
	native := filepath.Join(p.Path, "drive_c/ros/native")
	fixDLLs(native)
	for _, name := range append(append([]string{}, shellDLLs...), extraDLLs...) {
		p.place(filepath.Join(native, name+".dll"), filepath.Join(p.system(), name+".dll"))
	}
	p.place(filepath.Join(native, "sxs/comctl32.dll"), filepath.Join(p.Path, "drive_c/ros/comctl32.dll"))
	if helper := completionHelper(); shellprefix.IsFile(helper) {
		p.place(helper, filepath.Join(p.Path, "drive_c/ros/roscomplete.dll"))
	}
	rundll32 := filepath.Join(p.WineRoot(), "lib/wine/i386-windows/rundll32.exe")
	if shellprefix.IsFile(rundll32) {
		p.place(rundll32, filepath.Join(p.Path, "drive_c/ros/ros-rundll32.exe"))
	}
	wineControls := filepath.Join(p.WineRoot(), "lib/wine/i386-windows/comctl32_v6.dll")
	assembly := filepath.Join(p.Path, "drive_c/windows/winsxs", sxs, "comctl32.dll")
	if shellprefix.IsFile(wineControls) && shellprefix.IsFile(assembly) {
		p.place(wineControls, assembly)
	}
}

func (p *prefix) registrations() {
	p.reg(`HKLM\Software\Wine\Setupapi`, "ClassIcons", `C:\reactos\res\setupapi.dll`)
	for _, name := range shellDLLs {
		p.reg(`HKCU\Software\Wine\DllOverrides`, name, "builtin")
		p.reg(`HKCU\Software\Wine\AppDefaults\ros-explorer.exe\DllOverrides`, name, "native")
		if name != "comctl32" {
			p.reg(`HKCU\Software\Wine\AppDefaults\ros-rundll32.exe\DllOverrides`, name, "native")
		}
	}
	p.reg(`HKCU\Software\Wine\DllOverrides`, "desk.cpl", "native,builtin")
	for _, view := range []int{32, 64} {
		p.regView(`HKLM\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`, "Shell", "ros-explorer.exe", "REG_SZ", view)
	}
	key := `HKCU\Software\Wine\AppDefaults\regsvr32.exe\DllOverrides`
	for _, name := range shellDLLs {
		if name != "comctl32" {
			p.reg(key, name, "native")
		}
	}
	func() {
		defer p.Try("reg", "delete", `HKCU\Software\Wine\AppDefaults\regsvr32.exe`, "/f")
		for _, name := range []string{"shell32", "browseui", "shdocvw"} {
			p.Run(`C:\windows\syswow64\regsvr32.exe`, "/s", `C:\windows\system32\`+name+".dll")
		}
		if shellprefix.IsFile(filepath.Join(p.system(), "stobject.dll")) {
			p.Run(`C:\windows\syswow64\regsvr32.exe`, "/s", `C:\windows\system32\stobject.dll`)
		}
	}()
	// The file names offered while typing: ReactOS's list crashes when it is
	// started again while a thread reads it (xp-explorer/helpers/roscomplete.c).
	if shellprefix.IsFile(filepath.Join(p.Path, "drive_c/ros/roscomplete.dll")) {
		p.regDefault(`HKCR\CLSID\{03C036F1-A186-11D0-824A-00AA005B4383}\InprocServer32`, `C:\ros\roscomplete.dll`, 32)
	}
	p.regDefault(`HKCR\Folder\shell\open\command`, `C:\ros\ros-explorer.exe "%1"`, 0)
	p.regDefault(`HKCR\Folder\shell\explore\command`, `C:\ros\ros-explorer.exe /e,"%1"`, 0)
	// Only the commands, as in ReactOS's hivecls.inf: through the ddeexec of
	// Wine's wine.inf a folder typed in the Run dialog did not open.
	p.Try("reg", "delete", `HKCR\Folder\shell\open\ddeexec`, "/f")
	for _, extension := range []string{".exe", ".com"} {
		p.regDefault(`HKCR\`+extension, "exefile", 0)
	}
	p.regDword(`HKCU\Software\Microsoft\Windows\CurrentVersion\Policies\Explorer`, "NoSMHelp", 1)
	p.menuFolders()
	for _, font := range fontreg.Missing(p.Path) {
		p.reg(fontreg.Key, font.Name, font.File)
	}
	if p.Lang == "ja" {
		for _, face := range linkedFonts {
			for _, view := range []int{32, 64} {
				p.regView(`HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink`, face,
					"DroidSansFallback.ttf,Droid Sans Fallback", "REG_MULTI_SZ", view)
			}
		}
	}
	// Japanese text in a font without it (the folder windows' address bar,
	// Notepad): Wine's Uniscribe, which edit controls draw with, takes the
	// characters from SimSun, which the prefix lacks, and they showed as
	// boxes. The scripts' tags: hani, kana (as `w4w extras`).
	for _, tag := range []string{"696e6168", "616e616b"} {
		p.reg(`HKCU\Software\Wine\Uniscribe\Fallback`, tag, "Droid Sans Fallback")
	}
	// It asks for that font with the ANSI character set, which ReactOS's file
	// does not claim to have: another font without the characters was taken.
	p.reg(`HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes`,
		"Droid Sans Fallback,0", "Droid Sans Fallback,128")
}

func (p *prefix) menuFolders() {
	names, ok := menuFolderNames[p.Lang]
	if !ok || len(names) == 0 {
		return
	}
	user := winerun.LoginName()
	type root struct {
		root, variable, hive string
		common               bool
	}
	roots := []root{{"users/" + user + "/AppData/Roaming", `%USERPROFILE%\AppData\Roaming`, "HKCU", false},
		{"ProgramData", "%ProgramData%", "HKLM", true}}
	for i, folder := range menuFolders {
		if i >= len(names) {
			break
		}
		english, common, name := folder[0], folder[1], names[i]
		for _, r := range roots {
			programs := pypath.Join(p.Path, "drive_c", r.root, "Microsoft/Windows/Start Menu/Programs")
			if shellprefix.IsDir(filepath.Join(programs, english)) && !shellprefix.Exists(filepath.Join(programs, name)) {
				shellprefix.Must(os.Rename(filepath.Join(programs, english), filepath.Join(programs, name)))
			}
			relative := `\Microsoft\Windows\Start Menu\Programs\` + name
			key := r.hive + `\Software\Microsoft\Windows\CurrentVersion\Explorer`
			valueName := english
			if r.common {
				valueName = common
			}
			p.regKind(key+`\User Shell Folders`, valueName, r.variable+relative, "REG_EXPAND_SZ")
			p.reg(key+`\Shell Folders`, valueName, `C:\`+strings.ReplaceAll(r.root, "/", `\`)+relative)
		}
	}
}

// apps places ReactOS's accessories and games and, once, their Start menu
// items; true when it ran Wine.
func (p *prefix) apps(assets string) bool {
	source := pypath.Join(assets, "apps")
	inf := pypath.Join(assets, "inf/shortcuts.inf")
	if !shellprefix.IsDir(source) || !shellprefix.IsFile(inf) {
		return false
	}
	folder := filepath.Join(p.Path, appsFolder)
	for _, path := range shellprefix.IterDir(source) {
		p.place(path, filepath.Join(folder, filepath.Base(path)))
	}
	markerPath := filepath.Join(p.Path, ".ros-apps")
	if shellprefix.IsFile(markerPath) {
		return false
	}
	data, err := os.ReadFile(inf)
	shellprefix.Must(err)
	text := textenc.UTF16(data)
	strs := infSection(text, "strings")
	if code, ok := infLanguages[p.Lang]; ok {
		strs.update(infSection(text, "strings."+code))
	}
	for _, kv := range appFolderNames[p.Lang] {
		strs.set(kv[0], kv[1])
	}
	names := map[string]bool{}
	for _, path := range shellprefix.IterDir(source) {
		names[pystr.Lower(filepath.Base(path))] = true
	}
	var lines []string
	for _, s := range appSections {
		var menuParts []string
		for _, part := range s.parts {
			v, ok := strs.values[part]
			if !ok {
				panic(fmt.Errorf("KeyError: %s", pystr.Repr(part)))
			}
			menuParts = append(menuParts, v)
		}
		menu := strings.Join(menuParts, `\`)
		for _, line := range infLines(text, s.section) {
			var fields []string
			for _, field := range strings.Split(line, ",") {
				fields = append(fields, pystr.Strip(field))
			}
			program := fields[0]
			if i := strings.LastIndex(program, `\`); i >= 0 {
				program = program[i+1:]
			}
			program = pystr.Lower(program)
			if !names[program] || len(fields) < 3 {
				continue
			}
			title := strs.get(pystr.StripChars(fields[1], "%"), fields[1])
			desc := strs.get(pystr.StripChars(fields[2], "%"), fields[2])
			target := `C:\reactos\apps\` + program
			lines = append(lines, strings.Join([]string{`C:\ProgramData\Microsoft\Windows\Start Menu\Programs` + `\` + menu +
				`\` + title + ".lnk", target, "", "", target + "|0", desc}, "\t"))
		}
	}
	overrides, _ := winerun.Getenv(p.Env, "WINEDLLOVERRIDES")
	env := winerun.Env(p.Env, "WINEDLLOVERRIDES="+overrides+";winemenubuilder.exe=d")
	var stderr bytes.Buffer
	out, _, err := winerun.Output(winerun.Opts{Env: env, Timeout: 120 * time.Second, Stderr: &stderr,
		Stdin: strings.NewReader(strings.Join(lines, "\n") + "\n")},
		p.Wine, pypath.Join(winerun.Root(), ".local/bridge/linux-links.exe"))
	shellprefix.Must(err)
	for _, line := range pystr.SplitLines(textenc.Universal(shellprefix.StrictUTF8(out))) {
		if strings.HasPrefix(line, "fail ") {
			fmt.Println("* Start menu item not made:", line[5:])
		}
	}
	shellprefix.WriteText(markerPath, "1\n")
	return true
}

// setTheme turns visual styles off (classic) or applies one of ReactOS's.
func (p *prefix) setTheme(name string) {
	helper := pypath.Join(winerun.Root(), ".local/bridge/theme-settings.exe")
	if !shellprefix.IsFile(helper) {
		panic(exit.Fail("Run bridge-wm/build.sh first: missing self-built theme settings helper"))
	}
	var args []string
	if name == "classic" {
		args = []string{"classic"}
	} else {
		t := themeOf(name)
		lower := pystr.Lower(t.directory)
		path := `C:\windows\Resources\Themes\` + t.directory + `\` + lower + ".msstyles"
		if !shellprefix.IsFile(filepath.Join(p.Path, "drive_c/windows/Resources/Themes", t.directory, lower+".msstyles")) {
			panic(exit.Fail("Missing the %s theme: extract the ReactOS files again", t.directory))
		}
		args = []string{"msstyles", path, t.color, t.size}
	}
	_, err := winerun.Run(winerun.Opts{Env: winerun.Env(p.Env, "WIN4WINE_EXTERNAL_SHELL=1"), Check: true,
		Stdout: winerun.Discard, Timeout: 300 * time.Second}, append([]string{p.Wine, helper}, args...)...)
	shellprefix.Must(err)
}

func (p *prefix) appearance(themeName string) {
	p.setTheme("classic")
	for _, c := range colors {
		p.reg(`HKCU\Control Panel\Colors`, c.name, fmt.Sprintf("%d %d %d", c.r, c.g, c.b))
	}
	windowMetrics := `HKCU\Control Panel\Desktop\WindowMetrics`
	for _, m := range metrics {
		p.reg(windowMetrics, m[0], m[1])
	}
	for _, f := range fonts {
		p.regKind(windowMetrics, f.name, logfont(-11, f.weight), "REG_BINARY")
	}
	desktop := `HKCU\Control Panel\Desktop`
	p.reg(desktop, "Wallpaper", `C:\windows\Web\Wallpaper\Nebula.bmp`)
	p.reg(desktop, "WallpaperStyle", "10")
	p.reg(desktop, "TileWallpaper", "0")
	p.reg(desktop, "FontSmoothing", "0")
	explorer := `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer`
	for _, kv := range []struct {
		name  string
		value int
	}{{"StartMenuLogoff", 1}, {"HideFileExt", 0}, {"ListviewShadow", 1}} {
		p.regDword(explorer+`\Advanced`, kv.name, kv.value)
	}
	p.reg(explorer, "Logon User Name", winerun.LoginName())
	for _, clsid := range hiddenDesktopItems {
		p.regDword(explorer+`\HideDesktopIcons\ClassicStartMenu`, clsid, 1)
	}
	if themeName != "classic" {
		p.Wait()
		p.setTheme(themeName)
	}
}

// infSection is the KEY=VALUE lines of section NAME (lowercase) of an INF's TEXT.
func infSection(text, name string) *infStrings {
	values := newStrings()
	section, have := "", false
	for _, raw := range pystr.SplitLines(text) {
		line := pystr.Strip(raw)
		if strings.HasPrefix(line, "[") {
			head, _, _ := strings.Cut(line[1:], "]")
			section, have = pystr.Lower(pystr.Strip(head)), true
		} else if have && section == name && strings.Contains(line, "=") && !strings.HasPrefix(line, ";") {
			key, value, _ := strings.Cut(line, "=")
			values.set(pystr.Strip(key), pystr.StripChars(pystr.Strip(value), `"`))
		}
	}
	return values
}

// infLines is the lines of section NAME (lowercase) of an INF's TEXT, without comments.
func infLines(text, name string) []string {
	var lines []string
	section, have := "", false
	for _, raw := range pystr.SplitLines(text) {
		line := pystr.Strip(raw)
		if strings.HasPrefix(line, "[") {
			head, _, _ := strings.Cut(line[1:], "]")
			section, have = pystr.Lower(pystr.Strip(head)), true
		} else if have && section == name && line != "" && !strings.HasPrefix(line, ";") {
			lines = append(lines, line)
		}
	}
	return lines
}

// quickLaunch makes the Quick Launch folder, as ReactOS's setup does.
func quickLaunch(dest string) {
	folder := filepath.Join(dest, "drive_c/users", winerun.LoginName(), "AppData/Roaming/Microsoft/Internet Explorer/Quick Launch")
	if !shellprefix.Exists(folder) && !shellprefix.IsSymlink(folder) {
		shellprefix.Must(os.MkdirAll(folder, 0o777))
	}
}

// fixDLLs applies fixes to the DLLs in NATIVE (C:\ros\native).
func fixDLLs(native string) {
	for _, f := range fixes {
		path := filepath.Join(native, f.name+".dll")
		data, err := os.ReadFile(path)
		if err != nil {
			continue
		}
		if sum := sha256.Sum256(data); hex.EncodeToString(sum[:]) != f.original {
			continue
		}
		for _, c := range f.changes {
			end := c.offset + len(c.old)
			if end > len(data) || !bytes.Equal(data[c.offset:end], c.old) {
				panic(exit.Fail("Unexpected bytes in %s at %#x", path, c.offset))
			}
			copy(data[c.offset:], c.new)
		}
		if sum := sha256.Sum256(data); hex.EncodeToString(sum[:]) != f.fixed {
			panic(exit.Fail("Unexpected result fixing %s", path))
		}
		temp := path + ".tmp"
		shellprefix.Must(os.WriteFile(temp, data, 0o666))
		shellprefix.Must(os.Rename(temp, path))
	}
}

// copyThemes copies ReactOS's visual styles where Windows keeps themes.
func copyThemes(assets, dest string) {
	for _, t := range themes {
		lower := pystr.Lower(t.directory)
		source := pypath.Join(assets, "themes", t.directory, lower+".msstyles")
		if shellprefix.IsFile(source) {
			target := filepath.Join(dest, "drive_c/windows/Resources/Themes", t.directory)
			shellprefix.Must(os.MkdirAll(target, 0o777))
			shellprefix.CopyFile(source, filepath.Join(target, filepath.Base(source)))
		}
	}
}

func create(assets, dest, home, wine, lang, themeName string) {
	var err error
	assets, err = pypath.ResolveStrict(assets)
	shellprefix.Must(err)
	dest, err = pypath.Resolve(dest)
	shellprefix.Must(err)
	home, err = pypath.ResolveStrict(home)
	shellprefix.Must(err)
	if shellprefix.Exists(dest) {
		panic(exit.Fail("Refusing existing prefix: %s", dest))
	}
	manifest, err := pyjson.Loads([]byte(shellprefix.ReadText(filepath.Join(assets, "manifest.json"))))
	shellprefix.Must(err)
	p := newPrefix(dest, wine, lang)
	shellprefix.Must(os.MkdirAll(filepath.Dir(dest), 0o777))
	p.UpdateWine(shellprefix.Call{Timeout: 900 * time.Second, Env: winerun.Env(p.Env, "WINEARCH=win64")})
	// The update is Wine's own first one, which may go on after wineboot.
	p.ServerRun("-w", 900*time.Second)
	if !shellprefix.IsDir(p.system()) {
		panic(exit.Fail("Expected a 64-bit prefix: use the WoW64 build of the patched Wine"))
	}
	ros := filepath.Join(dest, "drive_c/ros")
	native := filepath.Join(ros, "native")
	shellprefix.Must(os.MkdirAll(filepath.Join(native, "sxs"), 0o777))
	shellprefix.CopyFile(filepath.Join(assets, "shell/ros-explorer.exe"), filepath.Join(ros, "ros-explorer.exe"))
	for _, name := range append(append([]string{}, shellDLLs...), extraDLLs...) {
		shellprefix.CopyFile(filepath.Join(assets, "system32", name+".dll"), filepath.Join(native, name+".dll"))
	}
	shellprefix.CopyFile(filepath.Join(assets, "sxs/comctl32.dll"), filepath.Join(native, "sxs/comctl32.dll"))
	fontsDir := filepath.Join(dest, "drive_c/windows/Fonts")
	for _, name := range []string{"tahoma.ttf", "tahomabd.ttf", "DroidSansFallback.ttf"} {
		shellprefix.CopyFile(filepath.Join(assets, "fonts", name), filepath.Join(fontsDir, name))
	}
	shellprefix.CopyFile(filepath.Join(assets, "fonts/Marlett.ttf"), filepath.Join(fontsDir, "ros-marlett.ttf"))
	copyThemes(assets, dest)
	quickLaunch(dest)
	wallpaper := filepath.Join(dest, "drive_c/windows/Web/Wallpaper")
	shellprefix.Must(os.MkdirAll(wallpaper, 0o777))
	shellprefix.CopyFile(filepath.Join(assets, "wallpaper/Nebula.bmp"), filepath.Join(wallpaper, "Nebula.bmp"))
	shellprefix.Must(os.Symlink(home, filepath.Join(dest, "dosdevices/h:")))
	func() {
		defer p.stop()
		p.reg(`HKCU\Software\Wine`, "Version", "win2003")
		for _, suffix := range []string{"Shell Folders", "User Shell Folders"} {
			p.reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\`+suffix, "Personal", `H:\`)
		}
		p.reg(`HKCU\Software\Wine\X11 Driver`, "Managed", "Y")
		p.reg(`HKCU\Software\Wine\X11 Driver`, "Decorated", "N")
		p.regDword(`HKCU\Control Panel\Desktop`, "LogPixels", 96)
		p.Wait()
		p.placeFiles()
		p.placeSettings(assets)
		p.registrations()
		p.powerSchemes(assets)
		p.pointerSchemes(assets)
		p.folderOptions(assets)
		p.registerFileTypes(assets)
		p.network(assets)
		p.volumeLines()
		p.appearance(themeName)
	}()
	shellprefix.MarkFolders(dest)
	update := pystr.Strip(shellprefix.ReadText(filepath.Join(dest, ".update-timestamp")))
	shellprefix.WriteText(filepath.Join(dest, ".ros-registry-version"), fmt.Sprintf("%d %s\n", VERSION, update))
	reactosVersion, ok := manifest.(*pyjson.Object).Get("reactos")
	if !ok {
		panic(fmt.Errorf("KeyError: 'reactos'"))
	}
	config := pyjson.NewObject("assets", assets, "home", home, "wine", p.Wine, "lang", lang, "reactos", reactosVersion)
	shellprefix.WriteText(filepath.Join(dest, marker), pyjson.DumpsIndent(config, 2)+"\n")
	fmt.Printf("Prefix ready: %s\n", dest)
}

// localeCurrent tells whether Wine's fonts are still set up for the prefix's language.
func localeCurrent(dest, lang string) bool {
	fontsKey := shellprefix.RegistryValues(filepath.Join(dest, "user.reg"), `Software\\Wine\\Fonts`)
	cp, ok := codepages[lang]
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(lang)))
	}
	if v, ok := fontsKey["Codepages"]; !ok || v != `"`+cp+`"` {
		return false
	}
	if lang == "ja" {
		links := shellprefix.RegistryValues(filepath.Join(dest, "system.reg"),
			`Software\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink`)
		for _, face := range linkedFonts {
			if !strings.Contains(links[face], "DroidSansFallback") {
				return false
			}
		}
	}
	return true
}

// mtime is str(int(path.stat().st_mtime)).
func mtime(info os.FileInfo) string {
	t := info.ModTime()
	sec := t.Unix()
	if sec < 0 && t.Nanosecond() > 0 {
		sec++
	}
	return strconv.FormatInt(sec, 10)
}

func loadConfig(dest string) *pyjson.Object {
	v, err := pyjson.Loads([]byte(shellprefix.ReadText(filepath.Join(dest, marker))))
	shellprefix.Must(err)
	o, ok := v.(*pyjson.Object)
	if !ok {
		panic(fmt.Errorf("AttributeError: the configuration is not an object"))
	}
	return o
}

func configString(config *pyjson.Object, key string) string {
	v, ok := config.Get(key)
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(key)))
	}
	s, ok := v.(string)
	if !ok {
		panic(fmt.Errorf("TypeError: %s is not a string", key))
	}
	return s
}

func configGet(config *pyjson.Object, key, fallback string) string {
	if _, ok := config.Get(key); !ok {
		return fallback
	}
	return configString(config, key)
}

func wineOr(wine string, config *pyjson.Object) string {
	if wine != "" {
		return wine
	}
	return configString(config, "wine")
}

func stage(dest, wine string) {
	samefile.Use(dest)
	defer samefile.Save()
	config := loadConfig(dest)
	p := newPrefix(dest, wineOr(wine, config), configGet(config, "lang", "en"))
	inf := filepath.Join(p.WineRoot(), "share/wine/wine.inf")
	timestamp := filepath.Join(dest, ".update-timestamp")
	version := filepath.Join(dest, ".ros-registry-version")
	current := ""
	if shellprefix.IsFile(timestamp) {
		current = pystr.Strip(shellprefix.ReadText(timestamp))
	}
	wineCurrent := false
	if info, err := os.Stat(inf); err == nil && info.Mode().IsRegular() {
		wineCurrent = current == mtime(info)
	}
	var applied []string
	if shellprefix.IsFile(version) {
		applied = pystr.Fields(shellprefix.ReadText(version))
	}
	lang := configGet(config, "lang", "en")
	quickLaunch(dest)
	shellprefix.MarkFolders(dest)
	if wineCurrent && len(applied) == 2 && applied[0] == strconv.Itoa(VERSION) && applied[1] == current &&
		(shellprefix.OtherLocale(locales[lang]) || localeCurrent(dest, lang)) {
		p.placeFiles()
		p.placeSettings(configString(config, "assets"))
		if p.apps(configString(config, "assets")) {
			p.stop()
		}
		return
	}
	fmt.Println("Updating the ReactOS shell prefix")
	defer p.stop()
	if !wineCurrent {
		p.UpdateWine(shellprefix.Call{Timeout: 900 * time.Second})
		p.Wait()
	}
	p.placeFiles()
	p.placeSettings(configString(config, "assets"))
	p.registrations()
	p.powerSchemes(configString(config, "assets"))
	p.pointerSchemes(configString(config, "assets"))
	p.folderOptions(configString(config, "assets"))
	p.registerFileTypes(configString(config, "assets"))
	p.network(configString(config, "assets"))
	p.volumeLines()
	p.apps(configString(config, "assets"))
	current = ""
	if shellprefix.IsFile(timestamp) {
		current = pystr.Strip(shellprefix.ReadText(timestamp))
	}
	temp := version + ".tmp"
	shellprefix.WriteText(temp, fmt.Sprintf("%d %s\n", VERSION, current))
	shellprefix.Must(os.Rename(temp, version))
}

// Main runs `w4w reactos create|stage|theme ...` and returns the exit status.
func Main(args []string) int {
	themeChoices := []string{"classic"}
	for _, t := range themes {
		themeChoices = append(themeChoices, t.name)
	}
	parser := argparse.New("w4w reactos", description)
	commands := parser.Subparsers("command", true)
	p := commands.AddParser("create", "")
	p.Positional("assets", argparse.Arg{})
	p.Positional("prefix", argparse.Arg{})
	p.Option(argparse.Arg{Default: shellprefix.Home()}, "--home")
	wine, ok := os.LookupEnv("WINE")
	if !ok {
		wine = "wine"
	}
	p.Option(argparse.Arg{Default: wine}, "--wine")
	p.Option(argparse.Arg{Choices: pystr.Sorted([]string{"ja", "en"}), Default: "en"}, "--lang")
	p.Option(argparse.Arg{Choices: themeChoices, Default: "classic"}, "--theme")
	p = commands.AddParser("stage", "")
	p.Positional("prefix", argparse.Arg{})
	p.Option(argparse.Arg{}, "--wine")
	p = commands.AddParser("theme", "")
	p.Positional("prefix", argparse.Arg{})
	p.Positional("name", argparse.Arg{Choices: themeChoices})
	p.Option(argparse.Arg{}, "--wine")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	if ns.String("command") == "create" {
		create(ns.String("assets"), ns.String("prefix"), ns.String("home"), ns.String("wine"), ns.String("lang"),
			ns.String("theme"))
		return 0
	}
	path, err := pypath.ResolveStrict(ns.String("prefix"))
	shellprefix.Must(err)
	if !shellprefix.IsFile(filepath.Join(path, marker)) {
		return exit.Report("", exit.Fail("Not a ReactOS shell prefix"))
	}
	if ns.String("command") == "stage" {
		stage(path, ns.String("wine"))
		return 0
	}
	config := loadConfig(path)
	copyThemes(configString(config, "assets"), path)
	pr := newPrefix(path, wineOr(ns.String("wine"), config), configGet(config, "lang", "en"))
	defer pr.stop()
	// The first Wine program in a prefix of another Wine build has Wine
	// update it (setup.sh sets the theme before the stage): once.
	if shellprefix.WineOutdated(pr.Path, pr.Wine) {
		pr.UpdateWine(shellprefix.Call{Timeout: 900 * time.Second})
	}
	pr.setTheme(ns.String("name"))
	return 0
}
