package win2k

import (
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"

	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// regQueue holds reg's additions and deletions until something needs them in
// the registry: regedit then writes them together. A process for each of the
// hundreds of them made an update take minutes.
type regQueue struct {
	batches []regBatch
	written map[string]bool // the keys written so far, and those above them, in lower case
}

// regBatch are .reg entries that may be imported by view, the 64-bit first.
type regBatch struct {
	text64, text32 strings.Builder
	shared32       []string // the keys that both views share which text32 changes
}

var regRoots = map[string]string{"HKCU": "HKEY_CURRENT_USER", "HKLM": "HKEY_LOCAL_MACHINE", "HKCR": "HKEY_CLASSES_ROOT",
	"HKU": "HKEY_USERS"}

// add queues the reg command ARGS (add or delete); false: it has to be run.
func (q *regQueue) add(args []string) bool {
	if len(args) < 3 || args[0] != "reg" || args[1] != "add" && args[1] != "delete" {
		return false
	}
	root, rest, _ := strings.Cut(args[2], `\`)
	if long, ok := regRoots[strings.ToUpper(root)]; ok {
		root = long
	}
	if rest == "" || strings.HasSuffix(rest, `\`) || strings.ContainsAny(rest, "]\r\n") {
		return false
	}
	key := root + `\` + rest
	name, kind, data, view := "", "REG_SZ", "", 64
	hasValue := false
	for i := 3; i < len(args); i++ {
		switch args[i] {
		case "/f", "/reg:64":
		case "/reg:32":
			view = 32
		case "/ve":
			hasValue = true
		case "/v", "/t", "/d":
			if i+1 == len(args) {
				return false
			}
			switch args[i] {
			case "/v":
				name, hasValue = args[i+1], true
			case "/t":
				kind = args[i+1]
			default:
				data = args[i+1]
			}
			i++
		default:
			return false
		}
	}
	left := "@"
	if name != "" {
		left = regQuote(name)
	}
	entry := "[" + key + "]\r\n"
	lower := fmt.Sprintf(`%d\%s`, view, pystr.Lower(key))
	switch {
	case args[1] == "delete" && !hasValue:
		entry = "[-" + key + "]\r\n"
		for k := range q.written {
			if k == lower || strings.HasPrefix(k, lower+`\`) {
				delete(q.written, k)
			}
		}
	case args[1] == "delete":
		// (regedit would make a missing key.)
		if !q.written[lower] {
			return false
		}
		entry += left + "=-\r\n"
	default:
		// (Without a value's name reg sets the default one.)
		value, ok := regData(kind, data)
		if !ok {
			return false
		}
		entry += left + "=" + value + "\r\n"
		if q.written == nil {
			q.written = map[string]bool{}
		}
		for k := lower; strings.Contains(k, `\`); k = k[:strings.LastIndexByte(k, '\\')] {
			q.written[k] = true
		}
	}
	q.queue(key, view, entry+"\r\n")
	return true
}

func (q *regQueue) queue(key string, view int, entry string) {
	lower := pystr.Lower(key)
	const software = `hkey_local_machine\software\`
	shared := !strings.HasPrefix(lower, software) || strings.HasPrefix(lower, software+"classes")
	if len(q.batches) == 0 {
		q.batches = append(q.batches, regBatch{})
	}
	last := &q.batches[len(q.batches)-1]
	if view == 32 {
		last.text32.WriteString(entry)
		if shared {
			last.shared32 = append(last.shared32, lower)
		}
		return
	}
	if shared {
		for _, k := range last.shared32 {
			if k == lower || strings.HasPrefix(k, lower+`\`) || strings.HasPrefix(lower, k+`\`) {
				// After what the 32-bit view has written there.
				q.batches = append(q.batches, regBatch{})
				last = &q.batches[len(q.batches)-1]
				break
			}
		}
	}
	last.text64.WriteString(entry)
}

func regQuote(text string) string {
	return `"` + strings.NewReplacer(`\`, `\\`, `"`, `\"`).Replace(text) + `"`
}

// regData is reg's /d DATA of type KIND as a .reg file has it.
func regData(kind, data string) (string, bool) {
	text := func(s string) string { return winerun.HexBytes(textenc.UTF16LEBytes(s)) }
	switch kind {
	case "REG_SZ":
		if strings.ContainsAny(data, "\r\n") {
			return "hex(1):" + text(data+"\x00"), true
		}
		return regQuote(data), true
	case "REG_EXPAND_SZ":
		return "hex(2):" + text(data+"\x00"), true
	case "REG_MULTI_SZ":
		return "hex(7):" + text(strings.ReplaceAll(data, `\0`, "\x00")+"\x00\x00"), true
	case "REG_DWORD":
		base, digits := 10, data
		if len(data) > 1 && (data[1] == 'x' || data[1] == 'X') {
			base, digits = 16, data[2:]
		}
		n, err := strconv.ParseUint(digits, base, 32)
		return fmt.Sprintf("dword:%08x", n), err == nil
	case "REG_BINARY":
		bytes := fromhex(data)
		return "hex:" + winerun.HexBytes(bytes), bytes != nil || data == ""
	}
	return "", false
}

// flush writes what is queued to the registry.
func (p *prefix) flush() {
	batches := p.queue.batches
	p.queue.batches = nil
	for i := range batches {
		p.regedit(`C:\windows\regedit.exe`, batches[i].text64.String())
		p.regedit(`C:\windows\syswow64\regedit.exe`, batches[i].text32.String())
	}
}

// regedit imports ENTRIES, a .reg file's without its header, with PROGRAM.
func (p *prefix) regedit(program, entries string) {
	if entries == "" {
		return
	}
	temp, err := os.MkdirTemp("", "tmp")
	must(err)
	defer os.RemoveAll(temp)
	reg := filepath.Join(temp, "win2k.reg")
	must(textenc.WriteUTF16(reg, regHeader+entries))
	p.run(program, "/S", winerun.WindowsPath(reg))
}
