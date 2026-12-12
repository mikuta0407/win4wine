// Package xpnetwork is `w4w xp-network`, the port of prefix/xp_network.py:
// XP's network components, installed from the user's XP INFs.
//
// XP's Network Connections (netshell.dll) shows a connection's Properties
// with XP's INetCfg (netcfgx.dll): the adapter, the items the connection
// uses and their own properties, Internet Protocol (TCP/IP)'s among them.
// INetCfg reads the components from the registry, where XP's setup installs
// them from their INFs: each one's key under Control\Network\{its class} is
// named by its instance GUID and holds the INF's description of it, its
// characteristics and what its install section's AddReg writes relative to
// the key (HKR): Ndi, with its notify object, service and binding
// interfaces. INetCfg builds the bindings (Control\Network's Config) itself
// when there are none.
//
// This writes XP's default components so, from nettcpip.inf, netmscli.inf,
// netserv.inf and netpschd.inf (extract/extract.py's tray group), in the
// INFs' language, and the NetBIOS over TCP/IP service's key (NetBT), whose
// settings TCP/IP's properties write when they are applied. The instance
// GUIDs are fixed, so that writing them again changes nothing. Wine patches
// 0269 and 0270 give the Linux interfaces' adapters the driver values
// INetCfg wants. prefix/extras.py imports it.
package xpnetwork

import (
	"bytes"
	"crypto/sha1"
	"fmt"
	"os"
	"regexp"
	"strings"
	"unicode/utf8"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

const description = `XP's network components, installed from the user's XP INFs.

This writes XP's default components (Client for Microsoft Networks, File and
Printer Sharing, QoS Packet Scheduler, Internet Protocol (TCP/IP)) from the
INFs of extract/extract.py's tray group, as a .reg file.

  w4w xp-network TRAY      print the registry file`

// Classes of the components.
const (
	Network  = `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\Network`
	Client   = "{4D36E973-E325-11CE-BFC1-08002BE10318}"
	Service  = "{4D36E974-E325-11CE-BFC1-08002BE10318}"
	Protocol = "{4D36E975-E325-11CE-BFC1-08002BE10318}"
)

// Component is a component's class, INF and component ID.
type Component struct {
	Class, INF, ID string
}

// Components are XP's components after its setup, as a connection's
// Properties lists them (Client for Microsoft Networks, File and Printer
// Sharing, QoS Packet Scheduler, Internet Protocol (TCP/IP)), with the
// NetBIOS over TCP/IP ones the client and the server bind to.
var Components = []Component{
	{Protocol, "nettcpip.inf", "ms_tcpip"},
	{Protocol, "nettcpip.inf", "ms_netbt"},
	{Protocol, "nettcpip.inf", "ms_netbt_smb"},
	{Client, "netmscli.inf", "ms_msclient"},
	{Service, "netserv.inf", "ms_server"},
	{Service, "netpschd.inf", "ms_psched"},
}

// Win2kComponents are Windows 2000's components after its setup: the same,
// but no QoS Packet Scheduler (Windows 2000 Professional does not install
// it), from Windows 2000's INFs (prefix/win2k.py).
var Win2kComponents = func() []Component {
	var out []Component
	for _, c := range Components {
		if c.ID != "ms_psched" {
			out = append(out, c)
		}
	}
	return out
}()

// ServicesKey is the services' key.
const ServicesKey = `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services`

// Services are the services of the components whose keys the components'
// settings write to and Wine has none of: NetBIOS over TCP/IP's (NetBT), its
// interfaces' settings. XP's TCP/IP settings ask for a restart when they
// can't open it.
var Services = []string{"netbt"}

// namespace is the UUID namespace of the instance GUIDs.
var namespace = [16]byte{0x9b, 0x4a, 0x4c, 0x55, 0x5f, 0x43, 0x4a, 0x43, 0x9f, 0x1d, 0x6c, 0x1e, 0x1c, 0x2b, 0x5a, 0x10}

// AddReg's flags: the value's type.
const (
	flgBinary    = 0x1
	flgNoclobber = 0x2
	flgMultiSz   = 0x10000
	flgExpandSz  = 0x20000
	flgDword     = 0x10001
)

// Instance is the component's instance GUID: the same in every prefix (uuid5).
func Instance(component string) string {
	h := sha1.New()
	h.Write(namespace[:])
	h.Write([]byte(component))
	u := h.Sum(nil)[:16]
	u[6] = u[6]&0x0f | 0x50
	u[8] = u[8]&0x3f | 0x80
	s := fmt.Sprintf("%x-%x-%x-%x-%x", u[0:4], u[4:6], u[6:8], u[8:10], u[10:16])
	return "{" + strings.ToUpper(s) + "}"
}

// ReadINF decodes an INF: UTF-16 or UTF-8 with a byte order mark, or cp932.
func ReadINF(path string) (string, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	if len(data) >= 2 && ((data[0] == 0xff && data[1] == 0xfe) || (data[0] == 0xfe && data[1] == 0xff)) {
		return textenc.UTF16(data), nil
	}
	if bytes.HasPrefix(data, []byte{0xef, 0xbb, 0xbf}) {
		if !utf8.Valid(data[3:]) {
			return "", fmt.Errorf("%s: 'utf-8' codec can't decode the file", path)
		}
		return string(data[3:]), nil
	}
	return textenc.CP932(data), nil
}

// Fields are the comma-separated fields of a line, quotes and comments taken out.
func Fields(text string) []string {
	var out []string
	var field strings.Builder
	quoted := false
	r := []rune(text)
	for i := 0; i < len(r); i++ {
		c := r[i]
		switch {
		case c == '"':
			if quoted && i+1 < len(r) && r[i+1] == '"' {
				field.WriteRune('"')
				i++
			} else {
				quoted = !quoted
			}
		case c == ';' && !quoted:
			return append(out, pystr.Strip(field.String()))
		case c == ',' && !quoted:
			out = append(out, pystr.Strip(field.String()))
			field.Reset()
		default:
			field.WriteRune(c)
		}
	}
	return append(out, pystr.Strip(field.String()))
}

// Inf is an INF's sections and strings.
type Inf struct {
	Sections *omap.Map[string, *[]string]
	Strings  map[string]string
}

// NewInf parses an INF's text.
func NewInf(text string) *Inf {
	inf := &Inf{Sections: omap.New[string, *[]string](), Strings: map[string]string{}}
	var joined []string
	for _, raw := range pystr.SplitLines(text) {
		if n := len(joined); n > 0 && strings.HasSuffix(pystr.RStrip(joined[n-1]), `\`) {
			last := pystr.RStrip(joined[n-1])
			joined[n-1] = last[:len(last)-1] + pystr.Strip(raw)
		} else {
			joined = append(joined, raw)
		}
	}
	var section *[]string
	for _, raw := range joined {
		line := pystr.Strip(raw)
		if line == "" || strings.HasPrefix(line, ";") {
			continue
		}
		if strings.HasPrefix(line, "[") {
			name := pystr.Lower(pystr.Strip(strings.SplitN(line[1:], "]", 2)[0]))
			section = inf.Sections.SetDefault(name, &[]string{})
		} else if section != nil {
			*section = append(*section, line)
		}
	}
	names := []string{"strings"}
	for _, s := range inf.Sections.Keys() {
		if strings.HasPrefix(s, "strings.") {
			names = append(names, s)
		}
	}
	for _, name := range names {
		lines, _ := inf.Sections.Get(name)
		if lines == nil {
			continue
		}
		for _, line := range *lines {
			if strings.Contains(line, "=") {
				key, value, _ := strings.Cut(line, "=")
				inf.Strings[pystr.Lower(pystr.Strip(key))] = Fields(value)[0]
			}
		}
	}
	return inf
}

var percent = regexp.MustCompile(`%([^%]*)%`)

// Expand replaces %STRING% with the INF's strings, %% with %.
func (inf *Inf) Expand(text string) string {
	return percent.ReplaceAllStringFunc(text, func(m string) string {
		name := m[1 : len(m)-1]
		if name == "" {
			return "%"
		}
		if v, ok := inf.Strings[pystr.Lower(name)]; ok {
			return v
		}
		return m
	})
}

func (inf *Inf) section(name string) []string {
	lines, _ := inf.Sections.Get(pystr.Lower(name))
	if lines == nil {
		return nil
	}
	return *lines
}

// Entry is a KEY = VALUE line: the key and the expanded fields.
type Entry struct {
	Key    string
	Values []string
}

func (inf *Inf) expandAll(fields []string) []string {
	out := make([]string, len(fields))
	for i, f := range fields {
		out[i] = inf.Expand(f)
	}
	return out
}

// Entries are the KEY = VALUE lines of SECTION.
func (inf *Inf) Entries(section string) []Entry {
	var out []Entry
	for _, line := range inf.section(section) {
		if strings.Contains(strings.SplitN(line, ";", 2)[0], "=") {
			key, value, _ := strings.Cut(line, "=")
			out = append(out, Entry{pystr.Strip(key), inf.expandAll(Fields(value))})
		}
	}
	return out
}

// Lines are the expanded fields of each line of SECTION.
func (inf *Inf) Lines(section string) [][]string {
	var out [][]string
	for _, line := range inf.section(section) {
		out = append(out, inf.expandAll(Fields(line)))
	}
	return out
}

// Model is the (description, install section) of COMPONENT in the INF's
// models; ok false when there is none.
func (inf *Inf) Model(component string) (string, string, bool) {
	for _, m := range inf.Entries("manufacturer") {
		models := m.Values[0]
		names := []string{models}
		for _, d := range m.Values[1:] {
			if d != "" {
				names = append(names, models+"."+d)
			}
		}
		for _, name := range names {
			for _, e := range inf.Entries(name) {
				if len(e.Values) > 1 && pystr.Lower(e.Values[1]) == component {
					description := e.Key
					if description != "" {
						description = inf.Expand(description)
					}
					return description, e.Values[0], true
				}
			}
		}
	}
	return "", "", false
}

// Value is the expanded fields of SECTION's NAME = line, or nil.
func (inf *Inf) Value(section, name string) []string {
	for _, e := range inf.Entries(section) {
		if pystr.Lower(e.Key) == pystr.Lower(name) {
			return e.Values
		}
	}
	return nil
}

// RegString is a .reg string.
func RegString(text string) string {
	return `"` + strings.ReplaceAll(strings.ReplaceAll(text, `\`, `\\`), `"`, `\"`) + `"`
}

func regHex(kind int, data []byte) string {
	parts := make([]string, len(data))
	for i, b := range data {
		parts[i] = fmt.Sprintf("%02x", b)
	}
	return fmt.Sprintf("hex(%x):", kind) + strings.Join(parts, ",")
}

func mustInt(text string, base int) int64 { return pyint.Must(text, base) }

// RegValue is a .reg value for AddReg's FLAGS and DATA fields, or "" (None).
func RegValue(flags int64, data []string) string {
	kind := flags &^ flgNoclobber
	first := ""
	if len(data) > 0 {
		first = data[0]
	}
	switch {
	case kind == flgDword:
		var number uint64
		if first != "" {
			n, err := pyint.ParseBig(first, 0)
			if err != nil {
				panic(err)
			}
			number = pyint.Mask(n, 32)
		}
		return fmt.Sprintf("dword:%08x", number)
	case kind == flgMultiSz:
		var b strings.Builder
		for _, s := range data {
			if s != "" {
				b.WriteString(s + "\x00")
			}
		}
		return regHex(7, append(textenc.UTF16LEBytes(b.String()), 0, 0))
	case kind == flgExpandSz:
		return regHex(2, textenc.UTF16LEBytes(first+"\x00"))
	case kind&flgBinary != 0 && kind&0xffff0000 == 0:
		var parts []string
		for _, b := range data {
			if b != "" {
				n, err := pyint.ParseBig(b, 16)
				if err != nil {
					panic(err)
				}
				parts = append(parts, fmt.Sprintf("%02x", n))
			}
		}
		return "hex:" + strings.Join(parts, ",")
	case kind == 0:
		return RegString(first)
	}
	return ""
}

// Keys are .reg keys in order, each with its named values in order.
type Keys = omap.Map[string, *omap.Map[string, string]]

func values(keys *Keys, key string) *omap.Map[string, string] {
	return keys.SetDefault(key, omap.New[string, string]())
}

// AddReg writes what SECTION's AddReg writes relative to ROOT (HKR) into KEYS.
func AddReg(inf *Inf, section, root string, keys *Keys) {
	for _, name := range inf.Value(section, "AddReg") {
		for _, line := range inf.Lines(name) {
			if len(line) < 3 || strings.ToUpper(line[0]) != "HKR" {
				continue
			}
			subkey, valueName := line[1], line[2]
			var flags int64
			if len(line) > 3 && line[3] != "" {
				flags = mustInt(line[3], 0)
			}
			var data []string
			if len(line) > 4 {
				data = line[4:]
			}
			value := RegValue(flags, data)
			key := root
			if subkey != "" {
				key += `\` + subkey
			}
			v := values(keys, key)
			if value != "" {
				name := "@"
				if valueName != "" {
					name = RegString(valueName)
				}
				v.Set(name, value)
			}
		}
	}
}

func dword(text string) string {
	n, err := pyint.ParseBig(text, 0)
	if err != nil {
		panic(err)
	}
	return fmt.Sprintf("dword:%08x", n)
}

// ComponentKeys are the keys of one component, or nil when the INF lacks it.
func ComponentKeys(inf *Inf, class, component string) *Keys {
	description, install, ok := inf.Model(component)
	if !ok || install == "" {
		return nil
	}
	root := Network + `\` + class + `\` + Instance(component)
	keys := omap.New[string, *omap.Map[string, string]]()
	v := values(keys, root)
	if description == "" {
		description = component
	}
	v.Set(`"ComponentId"`, RegString(component))
	v.Set(`"Description"`, RegString(description))
	v.Set(`"InfSection"`, RegString(install))
	if c := inf.Value(install, "Characteristics"); len(c) > 0 {
		v.Set(`"Characteristics"`, dword(c[0]))
	}
	AddReg(inf, install, root, keys)
	return keys
}

// ServiceKeys are the keys of the Services the component's install adds.
//
// The INF's service, but demand-started and without its driver: there is
// none to load, only its settings to keep.
func ServiceKeys(inf *Inf, component string) *Keys {
	keys := omap.New[string, *omap.Map[string, string]]()
	_, install, ok := inf.Model(component)
	if !ok || install == "" {
		return keys
	}
	for _, e := range inf.Entries(install + ".Services") {
		if pystr.Lower(e.Key) != "addservice" || len(e.Values) < 3 {
			continue
		}
		known := false
		for _, s := range Services {
			if s == pystr.Lower(e.Values[0]) {
				known = true
			}
		}
		if !known {
			continue
		}
		name, section := e.Values[0], e.Values[2]
		root := ServicesKey + `\` + name
		v := omap.New[string, string]()
		keys.Set(root, v)
		v.Set(`"Start"`, "dword:00000003")
		for _, f := range [][2]string{{"DisplayName", "DisplayName"}, {"Description", "Description"}, {"LoadOrderGroup", "Group"}} {
			if text := inf.Value(section, f[0]); len(text) > 0 && text[0] != "" {
				v.Set(`"`+f[1]+`"`, RegString(text[0]))
			}
		}
		for _, f := range [][2]string{{"ServiceType", "Type"}, {"ErrorControl", "ErrorControl"}} {
			if number := inf.Value(section, f[0]); len(number) > 0 && number[0] != "" {
				v.Set(`"`+f[1]+`"`, dword(number[0]))
			}
		}
		AddReg(inf, section, root, keys)
	}
	return keys
}

func isFile(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}

// Registry is the .reg text of XP's components (or COMPONENTS', nil for
// XP's) from the INFs in TRAY; ok false (None) when an INF or component is
// missing.
func Registry(tray string, components []Component) (string, bool, error) {
	if components == nil {
		components = Components
	}
	keys := omap.New[string, *omap.Map[string, string]]()
	for _, c := range components {
		path := pypath.Join(tray, c.INF)
		if !isFile(path) {
			return "", false, nil
		}
		text, err := ReadINF(path)
		if err != nil {
			return "", false, err
		}
		inf := NewInf(text)
		found := ComponentKeys(inf, c.Class, c.ID)
		if found == nil {
			return "", false, nil
		}
		root := Network + `\` + c.Class + `\` + Instance(c.ID)
		v, _ := found.Get(root)
		v.Set(`"InfPath"`, RegString(c.INF))
		for k, v := range found.All() {
			keys.Set(k, v)
		}
		for k, v := range ServiceKeys(inf, c.ID).All() {
			keys.Set(k, v)
		}
	}
	out := []string{"Windows Registry Editor Version 5.00", ""}
	for key, vals := range keys.All() {
		out = append(out, "["+key+"]")
		for name, value := range vals.All() {
			out = append(out, name+"="+value)
		}
		out = append(out, "")
	}
	return strings.Join(out, "\r\n") + "\r\n", true, nil
}

// Main runs `w4w xp-network TRAY`.
func Main(args []string) int {
	parser := argparse.New("w4w xp-network", description)
	parser.Positional("tray", argparse.Arg{})
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	text, ok, err := Registry(ns.String("tray"), nil)
	if err != nil {
		panic(err)
	}
	if !ok {
		fmt.Fprintln(os.Stderr, "The INFs lack a component")
		return 1
	}
	fmt.Print(text)
	return 0
}
