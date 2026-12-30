package win7

import (
	"fmt"
	"os"
	"strconv"
	"strings"

	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
)

// A stage writes hundreds of registry values, and each `reg` is a Windows
// program that Wine starts. They are kept, and one regedit writes them before
// the next other program runs, the prefix stops or its files are read.

var registryRoots = map[string]string{"HKCU": "HKEY_CURRENT_USER", "HKLM": "HKEY_LOCAL_MACHINE",
	"HKCR": "HKEY_CLASSES_ROOT", "HKU": "HKEY_USERS"}

func (p *prefix) Call(c shellprefix.Call, args ...string) int {
	p.flush()
	return p.Prefix.Call(c, args...)
}

func (p *prefix) Run(args ...string) {
	if lines, ok := registryLines(args); ok {
		p.registry = append(p.registry, lines...)
		return
	}
	p.Call(shellprefix.Call{}, args...)
}

func (p *prefix) Try(args ...string) int {
	if lines, ok := registryLines(args); ok {
		p.registry = append(p.registry, lines...)
		return 0
	}
	return p.Call(shellprefix.Call{NoCheck: true}, args...)
}

func (p *prefix) Wait() {
	p.flush()
	p.Prefix.Wait()
}

func (p *prefix) Kill() {
	p.flush()
	p.Prefix.Kill()
}

// flush writes what is kept.
func (p *prefix) flush() {
	if len(p.registry) == 0 {
		return
	}
	text := "Windows Registry Editor Version 5.00\r\n\r\n" + strings.Join(p.registry, "\r\n") + "\r\n"
	p.registry = nil
	file, err := os.CreateTemp("", "w4w-*.reg")
	shellprefix.Must(err)
	defer os.Remove(file.Name())
	_, err = file.Write(textenc.UTF16Bytes(text))
	shellprefix.Must(err)
	shellprefix.Must(file.Close())
	p.Prefix.Run("regedit", "/s", windowsPath(file.Name()))
}

// registryLines are a .reg file's lines for a `reg add` or `reg delete` of
// the 64-bit view, if there are any for it.
func registryLines(args []string) ([]string, bool) {
	if len(args) < 3 || args[0] != "reg" || args[1] != "add" && args[1] != "delete" {
		return nil, false
	}
	root, rest, _ := strings.Cut(args[2], `\`)
	if registryRoots[root] == "" || rest == "" {
		return nil, false
	}
	key := registryRoots[root] + `\` + rest
	name, kind, data, value := "", "REG_SZ", "", false
	for i := 3; i < len(args); i++ {
		switch args[i] {
		case "/f", "/reg:64":
			continue
		case "/ve":
			name, value = "@", true
			continue
		}
		if i+1 == len(args) {
			return nil, false
		}
		switch args[i] {
		case "/v":
			name, value = `"`+registryEscape(args[i+1])+`"`, true
		case "/t":
			kind = args[i+1]
		case "/d":
			data = args[i+1]
		default:
			return nil, false
		}
		i++
	}
	if strings.ContainsAny(key+name+data, "\r\n") {
		return nil, false
	}
	if args[1] == "delete" {
		if !value {
			return []string{"[-" + key + "]"}, true
		}
		return []string{"[" + key + "]", name + "=-"}, true
	}
	if !value {
		return nil, false
	}
	switch kind {
	case "REG_SZ":
		data = `"` + registryEscape(data) + `"`
	case "REG_DWORD":
		number, err := strconv.ParseInt(data, 0, 64)
		if err != nil {
			return nil, false
		}
		data = fmt.Sprintf("dword:%08x", uint32(number))
	case "REG_EXPAND_SZ":
		data = "hex(2):" + registryBytes(textenc.UTF16LEBytes(data+"\x00"))
	default:
		return nil, false
	}
	return []string{"[" + key + "]", name + "=" + data}, true
}

func registryEscape(text string) string {
	return strings.NewReplacer(`\`, `\\`, `"`, `\"`).Replace(text)
}

func registryBytes(data []byte) string {
	out := make([]string, len(data))
	for i, b := range data {
		out[i] = fmt.Sprintf("%02x", b)
	}
	return strings.Join(out, ",")
}
