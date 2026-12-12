// Command libcmp prints what the Go ports' library functions return, in the
// format of testdata/libcmp.py, so that diff compares them with the Python
// modules (see that file). Not part of w4w; run with go run ./testdata/libcmp.
package main

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"os"
	"sort"
	"strconv"
	"strings"

	"win4wine/w4w/internal/hive"
	"win4wine/w4w/internal/manifests"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/registry"
	"win4wine/w4w/internal/samefile"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/xpcomponents"
	"win4wine/w4w/internal/xpnetwork"
	"win4wine/w4w/internal/xpreg"
)

func check(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

func atoi(s string) uint32 {
	n, err := strconv.ParseUint(s, 0, 32)
	check(err)
	return uint32(n)
}

func list(items []string) []any {
	out := make([]any, len(items))
	for i, s := range items {
		out[i] = s
	}
	return out
}

func main() {
	// A failure exits 1 with its message, as the Python harness does.
	defer func() {
		if r := recover(); r != nil {
			fmt.Fprintf(os.Stderr, "error: %v\n", r)
			os.Exit(1)
		}
	}()
	args := os.Args[2:]
	switch os.Args[1] {
	case "resource-ids":
		ids, err := media.ResourceIDs(args[0], atoi(args[1]))
		check(err)
		var items []any
		for _, id := range ids {
			if id == media.Named {
				items = append(items, nil)
			} else {
				items = append(items, id)
			}
		}
		if items == nil {
			items = []any{}
		}
		fmt.Println(pyjson.Dumps(items))
	case "string-table":
		table, err := media.StringTable(args[0])
		check(err)
		var keys []int
		for k := range table {
			keys = append(keys, k)
		}
		sort.Ints(keys)
		for _, k := range keys {
			fmt.Printf("%d\t%s\n", k, pystr.Repr(table[k]))
		}
	case "payloads":
		payloads, err := media.ResourcePayloads(args[0], atoi(args[1]), atoi(args[2]))
		check(err)
		for _, p := range payloads {
			name := strconv.Itoa(int(p.ID))
			if p.IsName {
				name = pystr.Repr(p.Name)
			}
			sum := sha256.Sum256(p.Data)
			fmt.Printf("%s\t%d\t%s\n", name, len(p.Data), hex.EncodeToString(sum[:]))
		}
	case "languages":
		langs, err := media.ResourceLanguages(args[0], atoi(args[1]))
		check(err)
		items := []any{}
		for _, l := range langs {
			items = append(items, int(l))
		}
		fmt.Println(pyjson.Dumps(items))
	case "reginst":
		enc := ""
		if len(args) > 1 {
			enc = args[1]
		}
		text, err := xpreg.Reginst(args[0], enc)
		check(err)
		fmt.Print(text)
	case "hive-entries":
		var install []string
		if len(args) > 3 && args[3] != "" {
			install = strings.Split(args[3], "|")
		}
		text, err := xpreg.ReadINF(args[0])
		check(err)
		fmt.Print(xpreg.HiveEntries(text, args[1], strings.Split(args[2], "|"), xpreg.Options{
			Extra:   map[string]string{"10": `C:\windows`, "11": `C:\windows\system32`},
			Install: install, Renames: []xpreg.Rename{{Old: "iexplore.exe", New: "xp-iexplore.exe"}},
			Exclude: []string{`Software\Microsoft\Windows\CurrentVersion\Run`}}))
	case "hive-entries-reginst":
		text, err := xpreg.Reginst(args[0], args[3])
		check(err)
		fmt.Print(xpreg.HiveEntries(text, args[1], strings.Split(args[2], "|"), xpreg.Options{
			Extra: map[string]string{"_SYS_MOD_PATH": `C:\x\y.dll`}}))
	case "convert":
		text, err := xpreg.Reginst(args[0], "")
		check(err)
		keys := xpreg.Convert(text, pypath.Name(args[0]), strings.Split(args[1], ","),
			[]xpreg.Rename{{Old: "shell32.dll", New: "xpshell.dll"}})
		for k, v := range keys.All() {
			fmt.Printf("[%s]\n", k)
			for _, x := range *v {
				fmt.Println(x)
			}
		}
	case "hive-export":
		h, err := hive.Open(args[0])
		check(err)
		var lines []string
		hive.Export(h, args[1], args[2], &lines, map[string]bool{"enum": true}, map[string]bool{"start": true},
			args[3] == "1", func(key, name string, kind uint32, data []byte) (uint32, []byte) {
				if kind != 3 {
					return kind, data
				}
				r := make([]byte, len(data))
				for i, b := range data {
					r[len(data)-1-i] = b
				}
				return kind, r
			})
		fmt.Print(strings.Join(lines, "\n") + "\n")
	case "manifests":
		var icons map[string][]int
		if args[0] != "-" {
			icons = map[string][]int{}
			for _, p := range strings.Split(args[0], "|") {
				ids, err := media.ResourceIDs(p, 14)
				check(err)
				icons[pystr.Lower(pypath.Name(p))] = ids
			}
		}
		var runtime map[string]string
		if args[1] == "1" {
			runtime = map[string]string{}
			for k, v := range manifests.Runtime {
				runtime[k] = v
			}
			runtime["runtime.system32"] = `C:\windows\syswow64`
		}
		text, missing, err := manifests.Convert(args[2:], icons, runtime)
		check(err)
		fmt.Print(text)
		fmt.Println(pyjson.Dumps(list(append([]string{}, missing...))))
	case "components":
		copies, infs, items, err := xpcomponents.Plan(args[0], args[1], "someone")
		check(err)
		for _, c := range copies {
			var ts []string
			for _, t := range c.Targets {
				ts = append(ts, pystr.Repr(t))
			}
			fmt.Printf("%s -> [%s]\n", c.Source, strings.Join(ts, ", "))
		}
		for _, item := range items {
			o := pyjson.NewObject()
			if item.File == "" {
				o.Set("file", "")
				o.Set("folder", item.Folder)
				o.Set("link", item.Link)
				o.Set("name", item.Name)
			} else {
				o.Set("directory", item.Directory)
				o.Set("file", item.File)
				o.Set("folder", item.Folder)
				o.Set("link", item.Link)
				o.Set("name", item.Name)
				o.Set("subfolder", item.Subfolder)
				o.Set("target", item.Target)
				o.Set("tip", item.Tip)
				o.Set("working", []any{item.Working[0], item.Working[1]})
				o.Set("working_path", item.WorkingPath)
			}
			fmt.Println(dumpsUnicode(o))
		}
		fmt.Print(xpcomponents.LinksInput(items))
		for _, text := range xpcomponents.Registry(infs, "someone") {
			fmt.Print(text)
		}
		fmt.Print(xpcomponents.Overrides())
		fmt.Print(xpcomponents.MidiRegistry())
		fmt.Println(pyjson.Dumps(list(xpcomponents.SourceFiles(infs))))
		fmt.Println(xpcomponents.Templates(args[1], "someone"))
	case "components-install":
		var calls []string
		_, _, err := xpcomponents.Install(args[0], args[1], "someone",
			func(t string) error { calls = append(calls, "regedit "+t); return nil },
			func(t string) error { calls = append(calls, "links "+t); return nil },
			func(t string) error { calls = append(calls, "register "+t); return nil })
		check(err)
		for _, c := range calls {
			fmt.Println(c)
		}
		walk(args[1])
	case "samefile":
		for _, op := range args {
			kind, rest, _ := strings.Cut(op, ":")
			switch kind {
			case "use":
				samefile.Use(rest)
			case "same":
				a, b, _ := strings.Cut(rest, ":")
				if samefile.Same(a, b) {
					fmt.Println("True")
				} else {
					fmt.Println("False")
				}
			case "save":
				samefile.Save()
			}
		}
		samefile.Save()
	case "network":
		components := xpnetwork.Components
		if len(args) > 1 && args[1] == "win2k" {
			components = xpnetwork.Win2kComponents
		}
		text, ok, err := xpnetwork.Registry(args[0], components)
		check(err)
		if ok {
			fmt.Println(pystr.Repr(text))
		} else {
			fmt.Println("None")
		}
	case "registry":
		var calls [][]string
		run := func(a ...string) error { calls = append(calls, registry.ShellView(a)); return nil }
		exists := func(k, n string) bool { return args[1] == "1" }
		check(registry.Install(run, exists, args[0]))
		check(registry.InstallClassicFonts(run, exists, args[0]))
		for _, c := range calls {
			fmt.Println(dumpsUnicode(list(c)))
		}
		o := pyjson.NewObject()
		for _, v := range registry.FontProfileDefaults() {
			o.Set(v.Name, []any{v.Kind, v.Data})
		}
		fmt.Println(pyjson.Dumps(o))
		fmt.Println(pyjson.Dumps(list(registry.ShellView([]string{"reg", "add", "x", "/reg:64"}))))
		fmt.Println(pyjson.Dumps(list(registry.ShellView([]string{"wineboot", "-u"}))))
	case "fields":
		data, err := os.ReadFile(args[0])
		check(err)
		for _, line := range pystr.SplitLines(textenc.Latin1(data)) {
			fmt.Println(pyjson.Dumps([]any{list(xpreg.Fields(line)), list(xpcomponents.Fields(line)),
				list(xpnetwork.Fields(line)), xpcomponents.Strip(line)}))
		}
	default:
		fmt.Fprintln(os.Stderr, "unknown case", os.Args[1])
		os.Exit(1)
	}
}

// walk prints the files (with their SHA-256) and folders below DIR as the
// Python harness does (sorted os.walk).
func walk(dir string) {
	type entry struct {
		dir         string
		dirs, files []string
	}
	var all []entry
	var visit func(string)
	visit = func(d string) {
		entries, err := os.ReadDir(d)
		check(err)
		e := entry{dir: d}
		for _, x := range entries {
			if x.IsDir() {
				e.dirs = append(e.dirs, x.Name())
			} else {
				e.files = append(e.files, x.Name())
			}
		}
		all = append(all, e)
		for _, x := range e.dirs {
			visit(d + "/" + x)
		}
	}
	visit(dir)
	sort.Slice(all, func(i, j int) bool { return all[i].dir < all[j].dir })
	for _, e := range all {
		for _, f := range e.files {
			p := e.dir + "/" + f
			data, err := os.ReadFile(p)
			check(err)
			sum := sha256.Sum256(data)
			fmt.Printf("%s %s\n", p, hex.EncodeToString(sum[:]))
		}
		for _, f := range e.dirs {
			fmt.Println(e.dir + "/" + f + "/")
		}
	}
}

// dumpsUnicode is json.dumps(..., ensure_ascii=False).
func dumpsUnicode(v any) string {
	s := pyjson.Dumps(v)
	// Undo the \uXXXX escapes of non-ASCII characters.
	var b strings.Builder
	for i := 0; i < len(s); i++ {
		if s[i] == '\\' && i+1 < len(s) && s[i+1] == 'u' {
			r, err := strconv.ParseUint(s[i+2:i+6], 16, 32)
			if err == nil && r >= 0x80 && (r < 0xd800 || r > 0xdfff) {
				b.WriteRune(rune(r))
				i += 5
				continue
			}
		}
		if s[i] == '\\' && i+1 < len(s) {
			b.WriteByte(s[i])
			b.WriteByte(s[i+1])
			i++
			continue
		}
		b.WriteByte(s[i])
	}
	return b.String()
}
