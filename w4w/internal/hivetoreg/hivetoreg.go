// Package hivetoreg is `w4w hive-to-reg`, the port of prefix/hive-to-reg.py:
// read local XP hives without modifying them; export a bounded shell
// allowlist. The Python version read the hives with hivex; this reads them
// with internal/hive and looks keys and values up as hivex does (names
// compared without regard to ASCII case).
package hivetoreg

import (
	"encoding/binary"
	"fmt"
	"math/big"
	"os"
	"slices"
	"strings"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/hive"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

// Namespace are the classes whose registrations are exported.
var Namespace = []string{
	"{20D04FE0-3AEA-1069-A2D8-08002B30309D}",
	"{450D8FBA-AD25-11D0-98A8-0800361B1103}",
	"{645FF040-5081-101B-9F08-00AA002F954E}",
	"{21EC2020-3AEA-1069-A2DD-08002B30309D}",
}

func asciiFold(a, b string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := 0; i < len(a); i++ {
		x, y := a[i], b[i]
		if 'A' <= x && x <= 'Z' {
			x += 'a' - 'A'
		}
		if 'A' <= y && y <= 'Z' {
			y += 'a' - 'A'
		}
		if x != y {
			return false
		}
	}
	return true
}

// nodeAt is the key at PATH (hivex's node_get_child for each component), or nil.
func nodeAt(h *hive.Hive, path string) *hive.Key {
	node := h.Key(h.Root)
	for _, component := range strings.Split(path, `\`) {
		var found *hive.Key
		for _, s := range h.Subkeys(node) {
			if asciiFold(s.Name, component) {
				found = s.Key
				break
			}
		}
		if found == nil {
			return nil
		}
		node = found
	}
	return node
}

// readValue is the (type, data) of NAME at PATH, or ok false when there is
// no key PATH. A key without the value fails, as python3-hivex's
// node_get_value raises there (RuntimeError "Success"): the script stops
// with status 1 and writes nothing.
func readValue(h *hive.Hive, path, name string) (uint32, []byte, bool) {
	node := nodeAt(h, path)
	if node == nil {
		return 0, nil, false
	}
	for _, v := range h.Values(node) {
		if asciiFold(v.Name, name) {
			return v.Kind, v.Data, true
		}
	}
	panic(fmt.Errorf("RuntimeError: %s has no value %s (python3-hivex fails here too)", path, pystr.Repr(name)))
}

func quote(text string) string {
	r := strings.NewReplacer(`\`, `\\`, `"`, `\"`, "\r", "", "\n", "")
	return `"` + r.Replace(text) + `"`
}

func openHive(path string) *hive.Hive {
	real, err := pypath.ResolveStrict(path)
	if err != nil {
		panic(err)
	}
	h, err := hive.Open(real)
	if err != nil {
		panic(err)
	}
	return h
}

// Main runs `w4w hive-to-reg [--software HIVE] [--system HIVE] --output FILE`.
func Main(args []string) int {
	parser := argparse.New("w4w hive-to-reg", "Read local XP hives without modifying them; export a bounded shell allowlist.")
	parser.Option(argparse.Arg{}, "--software")
	parser.Option(argparse.Arg{}, "--system")
	parser.Option(argparse.Arg{Required: true}, "--output")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	software, system, output := ns.String("software"), ns.String("system"), ns.String("output")
	if software == "" && system == "" {
		return parser.Error("Supply a local SOFTWARE and/or SYSTEM hive").Code
	}
	if _, err := os.Stat(output); err == nil {
		return parser.Error("Refusing existing output").Code
	}
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	emit := func(h *hive.Hive, src, dest string, names []string) {
		var values []string
		for _, name := range names {
			kind, data, ok := readValue(h, src, name)
			if !ok {
				continue
			}
			label := "@"
			if name != "" {
				label = quote(name)
			}
			if kind == 1 {
				text := strings.TrimRight(textenc.UTF16LE(data), "\x00")
				// Keep shell COM registrations pointed at the prefix's local DLL.
				if strings.HasSuffix(pystr.Lower(src), "inprocserver32") && name == "" {
					parts := strings.Split(strings.ReplaceAll(text, "/", `\`), `\`)
					dll := pystr.Lower(parts[len(parts)-1])
					if dll != "shell32.dll" {
						continue
					}
					text = dll
				}
				values = append(values, label+"="+quote(text))
			} else if kind == 4 && len(data) == 4 {
				values = append(values, label+"=dword:"+fmt.Sprintf("%08x", binary.LittleEndian.Uint32(data)))
			}
		}
		if len(values) > 0 {
			lines = append(lines, "["+dest+"]")
			lines = append(lines, values...)
			lines = append(lines, "")
		}
	}
	if software != "" {
		h := openHive(software)
		for _, clsid := range Namespace {
			base := `Classes\CLSID\` + clsid
			emit(h, base, `HKEY_LOCAL_MACHINE\Software\`+base, []string{"", "LocalizedString"})
			emit(h, base+`\InprocServer32`, `HKEY_LOCAL_MACHINE\Software\`+base+`\InprocServer32`, []string{"", "ThreadingModel"})
		}
	}
	if system != "" {
		h := openHive(system)
		// int.from_bytes(data, 'little'): any length.
		number := big.NewInt(1)
		if kind, data, ok := readValue(h, "Select", "Current"); ok && kind == 4 {
			reversed := slices.Clone(data)
			slices.Reverse(reversed)
			number.SetBytes(reversed)
		}
		digits := number.String()
		for len(digits) < 3 {
			digits = "0" + digits
		}
		base := `ControlSet` + digits + `\Control\Nls\`
		for _, s := range []struct {
			suffix string
			names  []string
		}{{"CodePage", []string{"ACP", "OEMCP", "MACCP"}}, {"Language", []string{"Default", "InstallLanguage"}}} {
			emit(h, base+s.suffix, `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\Nls\`+s.suffix, s.names)
		}
	}
	if err := os.MkdirAll(pypath.Parent(output), 0o777); err != nil {
		panic(err)
	}
	f, err := os.OpenFile(output, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o666)
	if err != nil {
		panic(err)
	}
	if _, err := f.Write(textenc.UTF16Bytes(strings.Join(lines, "\r\n"))); err != nil {
		panic(err)
	}
	if err := f.Close(); err != nil {
		panic(err)
	}
	fmt.Printf("Wrote bounded shell settings to %s; review before wine reg import\n", pypath.Clean(output))
	return 0
}
