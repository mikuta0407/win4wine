package reactos

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/testkit"
	"win4wine/w4w/internal/textenc"
)

// reactosAssets is `w4w extract-reactos`'s output: $W4W_REACTOS_ASSETS,
// else the checkout's .local/assets-reactos. Tests that need it skip
// without it.
func reactosAssets(t *testing.T, file string) string {
	t.Helper()
	assets := os.Getenv("W4W_REACTOS_ASSETS")
	if assets == "" {
		assets = filepath.Join("..", "..", "..", ".local/assets-reactos")
	}
	if !files.IsFile(filepath.Join(assets, file)) {
		t.Skipf("no %s (set W4W_REACTOS_ASSETS to `w4w extract-reactos`'s output)", filepath.Join(assets, file))
	}
	return assets
}

// fakePrefix is a prefix of two empty hives in ROOT/prefix whose wine
// (ROOT/wine/bin/wine) only takes notes.
func fakePrefix(t *testing.T, lang string) (*prefix, *testkit.Wine) {
	t.Helper()
	root := t.TempDir()
	wine := testkit.Install(t, filepath.Join(root, "wine"))
	path := filepath.Join(root, "prefix")
	if err := os.MkdirAll(path, 0o777); err != nil {
		t.Fatal(err)
	}
	for _, hive := range []string{"user.reg", "system.reg"} {
		if err := os.WriteFile(filepath.Join(path, hive), []byte("WINE REGISTRY Version 2\n"), 0o666); err != nil {
			t.Fatal(err)
		}
	}
	return &prefix{shellprefix.Prefix{Path: path, Wine: wine.Path, Lang: lang, Env: wine.Env("PATH=" + os.Getenv("PATH"))}}, wine
}

func appendFile(t *testing.T, path, text string) {
	t.Helper()
	f, err := os.OpenFile(path, os.O_APPEND|os.O_WRONLY, 0)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	if _, err := f.WriteString(text); err != nil {
		t.Fatal(err)
	}
}

func TestInfSectionValues(t *testing.T) {
	text := "[Strings]\nA = \"one\"\n; B = no\n[strings.0411]\nA=\"ichi\"\nC = x=y\n[Other]\nA=two\n"
	if s := infSection(text, "strings"); len(s.keys) != 1 || s.values["A"] != "one" {
		t.Errorf("strings: %v %v", s.keys, s.values)
	}
	if s := infSection(text, "strings.0411"); len(s.keys) != 2 || s.values["A"] != "ichi" || s.values["C"] != "x=y" {
		t.Errorf("strings.0411: %v %v", s.keys, s.values)
	}
	if s := infSection(text, "none"); len(s.keys) != 0 {
		t.Errorf("none: %v", s.keys)
	}
}

// Volume Control shows the master line once; a choice of the user's stays.
func TestVolumeLines(t *testing.T) {
	p, wine := fakePrefix(t, "en")
	p.volumeLines()
	calls := wine.Calls(t)
	if len(calls) != 1 {
		t.Fatalf("%d runs", len(calls))
	}
	args := calls[0].Args
	key := args[2]
	if args[0] != "reg" || args[1] != "add" || !strings.HasPrefix(key, `HKCU\`) ||
		!strings.HasSuffix(key, `\PulseAudio Output\Master Volume`) {
		t.Fatalf("%q", args)
	}
	if testkit.Value(args, "/v") != "LineStates" || testkit.Value(args, "/t") != "REG_BINARY" {
		t.Errorf("%q", args)
	}
	data, err := hex.DecodeString(testkit.Value(args, "/d"))
	if err != nil || len(data) != 4+128 {
		t.Fatalf("data %q", testkit.Value(args, "/d"))
	}
	if binary.LittleEndian.Uint32(data) != 0 {
		t.Error("not shown")
	}
	if name := strings.TrimRight(textenc.UTF16LE(data[4:]), "\x00"); name != "Master Volume" {
		t.Errorf("line %q", name)
	}
	appendFile(t, filepath.Join(p.Path, "user.reg"), "\n["+strings.ReplaceAll(key[5:], `\`, `\\`)+"] 1\n")
	wine.Reset(t)
	p.volumeLines()
	if calls := wine.Calls(t); len(calls) != 0 {
		t.Errorf("the user's choice written over: %q", calls)
	}
}

// placeSettingsFixture: ReactOS's settings dialogs in ASSETS, and Wine's
// 32-bit w32time.dll beside bin/wine, as an installed Wine has it.
func placeSettingsFixture(t *testing.T) (*prefix, string) {
	t.Helper()
	p, _ := fakePrefix(t, "en")
	assets := filepath.Join(t.TempDir(), "assets")
	for path, data := range map[string]string{
		filepath.Join(assets, "settings/timedate.cpl"):                   "ReactOS timedate",
		filepath.Join(assets, "settings/w32time.dll"):                    "ReactOS w32time",
		filepath.Join(p.WineRoot(), "lib/wine/i386-windows/w32time.dll"): "Wine w32time",
	} {
		if err := os.MkdirAll(filepath.Dir(path), 0o777); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(data), 0o666); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.MkdirAll(p.system(), 0o777); err != nil {
		t.Fatal(err)
	}
	return p, assets
}

func readString(t *testing.T, path string) string {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	return string(data)
}

func TestPlaceSettingsNewPrefix(t *testing.T) {
	p, assets := placeSettingsFixture(t)
	p.placeSettings(assets)
	if got := readString(t, filepath.Join(p.system(), "timedate.cpl")); got != "ReactOS timedate" {
		t.Errorf("timedate.cpl %q", got)
	}
	if files.Exists(filepath.Join(p.system(), "w32time.dll")) {
		t.Error("ReactOS's w32time.dll is placed")
	}
}

// A prefix that had ReactOS's w32time.dll gets Wine's.
func TestPlaceSettingsReactOSReplaced(t *testing.T) {
	p, assets := placeSettingsFixture(t)
	placed := filepath.Join(p.system(), "w32time.dll")
	if err := os.WriteFile(placed, []byte("ReactOS w32time"), 0o666); err != nil {
		t.Fatal(err)
	}
	p.placeSettings(assets)
	if got := readString(t, placed); got != "Wine w32time" {
		t.Errorf("w32time.dll %q", got)
	}
}

// Anything else there stays (Wine's own, or the user's).
func TestPlaceSettingsOtherKept(t *testing.T) {
	p, assets := placeSettingsFixture(t)
	placed := filepath.Join(p.system(), "w32time.dll")
	if err := os.WriteFile(placed, []byte("another w32time"), 0o666); err != nil {
		t.Fatal(err)
	}
	p.placeSettings(assets)
	if got := readString(t, placed); got != "another w32time" {
		t.Errorf("w32time.dll %q", got)
	}
}

// imported are the .reg files the prefix's regedit was given.
func imported(t *testing.T, wine *testkit.Wine) []string {
	t.Helper()
	var regs []string
	for _, call := range wine.Calls(t) {
		if strings.HasSuffix(call.Args[0], "regedit.exe") {
			regs = append(regs, textenc.UTF16Replace(call.File))
		}
	}
	return regs
}

func powerSchemes(t *testing.T, assets, lang string) []string {
	t.Helper()
	p, wine := fakePrefix(t, lang)
	p.powerSchemes(assets)
	return imported(t, wine)
}

// Power Options' schemes from ReactOS's registry.inf, in both hives.
func TestPowerSchemes(t *testing.T) {
	assets := reactosAssets(t, "inf/registry.inf")
	regs := powerSchemes(t, assets, "en")
	if len(regs) != 2 {
		t.Fatalf("%d .reg files", len(regs))
	}
	user, machine := regs[0], regs[1]
	for _, s := range []string{`[HKEY_CURRENT_USER\Control Panel\PowerCfg]`, "CurrentPowerPolicy",
		`[HKEY_CURRENT_USER\Control Panel\PowerCfg\PowerPolicies\0]`, "Home/Office Desk"} {
		if !strings.Contains(user, s) {
			t.Errorf("user: no %q", s)
		}
	}
	if !strings.Contains(machine, `Controls Folder\PowerCfg\GlobalPowerPolicy]`) {
		t.Error("machine: no GlobalPowerPolicy")
	}
	for _, reg := range regs {
		if !strings.HasPrefix(reg, "Windows Registry Editor Version 5.00") {
			t.Errorf("starts %q", reg[:40])
		}
		_, rest, _ := strings.Cut(reg, "\n")
		if strings.Contains(strings.ReplaceAll(rest, "%%", ""), "%") {
			t.Error("a string not replaced")
		}
	}
}

// The schemes' names are in the prefix's language.
func TestPowerSchemesLanguage(t *testing.T) {
	assets := reactosAssets(t, "inf/registry.inf")
	english, japanese := powerSchemes(t, assets, "en")[0], powerSchemes(t, assets, "ja")[0]
	if english == japanese {
		t.Error("the same in English and Japanese")
	}
	if !strings.ContainsFunc(japanese, func(r rune) bool { return r > 0x3000 }) {
		t.Error("no Japanese names")
	}
}

// A prefix with schemes keeps them, hive by hive.
func TestPowerSchemesKept(t *testing.T) {
	assets := reactosAssets(t, "inf/registry.inf")
	p, wine := fakePrefix(t, "en")
	appendFile(t, filepath.Join(p.Path, "user.reg"), "\n[Control Panel\\\\PowerCfg\\\\GlobalPowerPolicy] 1\n")
	p.powerSchemes(assets)
	regs := imported(t, wine)
	if len(regs) != 1 || !strings.Contains(regs[0], "Controls Folder") {
		t.Errorf("%d .reg files", len(regs))
	}
}

// ReactOS's file types are added where the prefix has none of its own.
func TestFileTypes(t *testing.T) {
	p, wine := fakePrefix(t, "en")
	assets := t.TempDir()
	inf := "[AddReg]\r\nHKCR,\".txt\",\"\",0x00000000,\"txtfile\"\r\nHKCR,\".bat\",\"\",0x00000000,\"batfile\"\r\n" +
		"HKCR,\"batfile\",\"\",0x00000000,\"ReactOS Batch File\"\r\nHKCR,\".bmp\",\"\",0x00000000,\"bmpfile\"\r\n" +
		"HKCR,\"bmpfile\\shell\\open\\command\",\"\",0x00000000,\"rundll32.exe %SystemRoot%\\system32\\shimgvw.dll,ImageView_Fullscreen %1\"\r\n"
	if err := os.MkdirAll(filepath.Join(assets, "inf"), 0o777); err != nil {
		t.Fatal(err)
	}
	if err := textenc.WriteUTF16(filepath.Join(assets, "inf/registry.inf"), inf); err != nil {
		t.Fatal(err)
	}
	appendFile(t, filepath.Join(p.Path, "system.reg"), "\n[Software\\\\Classes\\\\.bat] 1\n")
	p.registerFileTypes(assets)
	regs := imported(t, wine)
	if len(regs) != 1 || !strings.Contains(regs[0], `CLASSES_ROOT\.txt]`) || strings.Contains(regs[0], "batfile") ||
		!strings.Contains(regs[0], `@="C:\\reactos\\apps\\mspaint.exe \"%1\""`) ||
		!strings.Contains(regs[0], "\n[HKEY_CLASSES_ROOT\\Applications\\notepad.exe\\shell\\open\\command]\r\n@=\"C:") {
		t.Errorf("%q", regs)
	}
}

// A name in a program that the prefix lacks is written out; one in shell32 is
// ReactOS's own.
func TestTypeNames(t *testing.T) {
	hivecls := "[AddReg]\r\nHKCR,\"exefile\",\"\",0x00000000,\"Application\"\r\n" +
		"HKCR,\"exefile\",\"FriendlyTypeName\",0x00000000,\"@shell32.dll,-208\"\r\n"
	types := "[HKEY_CLASSES_ROOT\\txtfile]\r\n@=\"Text Document\"\r\n\r\n"
	want := "[HKEY_CLASSES_ROOT\\exefile]\r\n\"FriendlyTypeName\"=\"@shell32.dll,-208\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\txtfile]\r\n\"FriendlyTypeName\"=-\r\n"
	if got := typeNames(hivecls, types, "", "en"); got != want+"\r\n" {
		t.Errorf("%q", got)
	}
	if got := typeNames(hivecls, "", `"friendlytypename"=str(2):"@%systemroot%\\system32\\notepad.exe,-512"`, "ja"); got != want+"@=\"テキスト文書\"\r\n\r\n" {
		t.Errorf("%q", got)
	}
}

func sha(data []byte) string {
	sum := sha256.Sum256(data)
	return hex.EncodeToString(sum[:])
}

// standIn makes FIXES one fix of test.dll in NATIVE, from DATA, and
// returns the fixed bytes.
func standIn(t *testing.T, native string, data []byte, changes []change) []byte {
	t.Helper()
	saved := fixes
	t.Cleanup(func() { fixes = saved })
	fixed := bytes.Clone(data)
	for _, c := range changes {
		copy(fixed[c.offset:], c.new)
	}
	fixes = []fix{{"test", sha(data), changes, sha(fixed)}}
	if err := os.WriteFile(filepath.Join(native, "test.dll"), data, 0o666); err != nil {
		t.Fatal(err)
	}
	return fixed
}

func TestFixedOnce(t *testing.T) {
	native := t.TempDir()
	data := append(append([]byte("MZ"), make([]byte, 30)...), 0x81, 0xe2, 0xe0, 0x81, 0x05, 0x0c)
	fixed := standIn(t, native, data, []change{{34, []byte{0xe0, 0x81}, []byte{0xe0, 0x80}}})
	fixDLLs(native)
	if got := readString(t, filepath.Join(native, "test.dll")); got != string(fixed) {
		t.Errorf("not fixed: %x", got)
	}
	fixDLLs(native) // a fixed file has another digest: left as it is
	if got := readString(t, filepath.Join(native, "test.dll")); got != string(fixed) {
		t.Errorf("fixed again: %x", got)
	}
}

func TestOtherFilesUntouched(t *testing.T) {
	native := t.TempDir()
	standIn(t, native, append([]byte("MZ"), make([]byte, 40)...), []change{{10, []byte{0}, []byte{1}}})
	other := append([]byte("MZ another build"), make([]byte, 30)...)
	if err := os.WriteFile(filepath.Join(native, "test.dll"), other, 0o666); err != nil {
		t.Fatal(err)
	}
	fixDLLs(native)
	if got := readString(t, filepath.Join(native, "test.dll")); got != string(other) {
		t.Errorf("changed: %x", got)
	}
}

func TestMissingFile(t *testing.T) {
	native := t.TempDir()
	standIn(t, native, append([]byte("MZ"), make([]byte, 40)...), []change{{10, []byte{0}, []byte{1}}})
	if err := os.Remove(filepath.Join(native, "test.dll")); err != nil {
		t.Fatal(err)
	}
	fixDLLs(native)
}

func TestWrongBytesRefused(t *testing.T) {
	native := t.TempDir()
	standIn(t, native, append([]byte("MZ"), make([]byte, 40)...), []change{{10, []byte{7}, []byte{1}}})
	defer func() {
		if _, ok := recover().(*exit.Error); !ok {
			t.Error("not refused")
		}
	}()
	fixDLLs(native)
}

// The release's own shell32.dll gets its mask and its Japanese heading fixed.
func TestReleaseShell32(t *testing.T) {
	assets := reactosAssets(t, "system32/shell32.dll")
	original, err := os.ReadFile(filepath.Join(assets, "system32/shell32.dll"))
	if err != nil {
		t.Fatal(err)
	}
	native := t.TempDir()
	path := filepath.Join(native, "shell32.dll")
	if err := os.WriteFile(path, original, 0o666); err != nil {
		t.Fatal(err)
	}
	first, last := fixes[0], fixes[1]
	if sha(original) != first.original || last.original != first.fixed {
		t.Fatalf("another shell32.dll: %s", sha(original))
	}
	fixDLLs(native)
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	if sha(data) != last.fixed {
		t.Errorf("fixed: %s", sha(data))
	}
	// SHCNE_GLOBALEVENTS 0x0C0581E0 without SHCNE_DRIVEADD (0x100).
	if got := hex.EncodeToString(data[0x15ee0:0x15ee6]); got != "81e2e080050c" {
		t.Errorf("at 0x15ee0: %s", got)
	}
	// "名前" and "サイズ", two strings of the same table, one after the other.
	if got := hex.EncodeToString(data[0x8083de:0x8083ec]); got != "02000d544d520300b530a430ba30" {
		t.Errorf("at 0x8083de: %s", got)
	}
	for i := range data {
		if data[i] != original[i] && i != 0x15ee3 && (i < 0x8083de || i >= 0x80841e) {
			t.Errorf("%#x differs", i)
		}
	}
}
