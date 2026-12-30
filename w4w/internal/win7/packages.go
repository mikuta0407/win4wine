package win7

import (
	"crypto/sha1"
	"crypto/sha256"
	"encoding/binary"
	"encoding/xml"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"unicode/utf16"

	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

// The apps that come with Windows 8 as packages (Reader). Windows registers
// them for each user when the user logs on for the first time; this writes the
// same from the package's manifest: its classes, the app's launch contract, the
// user's folders and the shortcut that the Start screen reads.

// appManifest is what is used of a package's AppxManifest.xml.
type appManifest struct {
	Identity struct {
		Name         string `xml:"Name,attr"`
		Version      string `xml:"Version,attr"`
		Publisher    string `xml:"Publisher,attr"`
		Architecture string `xml:"ProcessorArchitecture,attr"`
		ResourceID   string `xml:"ResourceId,attr"`
	}
	Properties struct {
		DisplayName, Description, Logo string
		PublisherDisplayName           string
	}
	Resources struct {
		Resource []struct {
			Language string `xml:"Language,attr"`
		}
	}
	Prerequisites struct {
		OSMinVersion       string
		OSMaxVersionTested string
	}
	Dependencies struct {
		TargetDeviceFamily []struct { // Windows 10
			Name             string `xml:"Name,attr"`
			MinVersion       string `xml:"MinVersion,attr"`
			MaxVersionTested string `xml:"MaxVersionTested,attr"`
		}
		PackageDependency []struct {
			Name string `xml:"Name,attr"`
		}
	}
	Capabilities struct {
		Capability []struct {
			Name string `xml:"Name,attr"`
		}
	}
	Applications struct {
		Application []manifestApp
	}
	Extensions struct {
		Extension []struct {
			InProcessServer struct {
				Path             string
				ActivatableClass []struct {
					ID string `xml:"ActivatableClassId,attr"`
				}
			}
		}
	}
}

type manifestApp struct {
	ID             string `xml:"Id,attr"`
	Executable     string `xml:"Executable,attr"`
	EntryPoint     string `xml:"EntryPoint,attr"`
	VisualElements struct {
		DisplayName     string `xml:"DisplayName,attr"`
		Description     string `xml:"Description,attr"`
		Logo            string `xml:"Logo,attr"`
		SmallLogo       string `xml:"SmallLogo,attr"`
		BackgroundColor string `xml:"BackgroundColor,attr"`
		ForegroundText  string `xml:"ForegroundText,attr"`
		ToastCapable    string `xml:"ToastCapable,attr"`
		AppListEntry    string `xml:"AppListEntry,attr"`
		// Windows 8.1's names of the pictures
		Square150   string `xml:"Square150x150Logo,attr"`
		Square30    string `xml:"Square30x30Logo,attr"`
		Square44    string `xml:"Square44x44Logo,attr"` // Windows 10
		DefaultTile struct {
			ShowName        string `xml:"ShowName,attr"`
			WideLogo        string `xml:"WideLogo,attr"`
			Wide310         string `xml:"Wide310x150Logo,attr"`
			Square310       string `xml:"Square310x310Logo,attr"`
			Square70        string `xml:"Square70x70Logo,attr"`
			Square71        string `xml:"Square71x71Logo,attr"` // Windows 10
			ShowNameOnTiles struct {
				ShowOn []struct {
					Tile string `xml:"Tile,attr"`
				}
			}
		}
		SplashScreen struct {
			Image           string `xml:"Image,attr"`
			BackgroundColor string `xml:"BackgroundColor,attr"`
		}
	}
	Extensions struct {
		Extension []struct {
			Category string `xml:"Category,attr"`
		}
	}
}

// has: the app has an extension of CATEGORY.
func (app manifestApp) has(category string) bool {
	for _, e := range app.Extensions.Extension {
		if e.Category == category {
			return true
		}
	}
	return false
}

// notifications are the kinds of notifications that the app may show, as the
// notification platform has them.
func (p storePackage) notifications(app manifestApp) uint32 {
	kinds := uint32(0x5300)
	// Windows 10's manifests don't say it: there each app may show messages.
	if app.VisualElements.ToastCapable == "true" || len(p.manifest.Dependencies.TargetDeviceFamily) > 0 {
		kinds |= 0x2400
	}
	for _, c := range p.manifest.Capabilities.Capability {
		if strings.HasPrefix(c.Name, "internetClient") || c.Name == "privateNetworkClientServer" {
			kinds |= 0x800
		}
	}
	return kinds
}

// logo is the picture of the app's tile.
func (app manifestApp) logo() string {
	return first(app.VisualElements.Logo, app.VisualElements.Square150, app.VisualElements.Square44)
}

// nameFlags says on which tiles the app's name is shown: 1 the usual one, 0x20
// the wide one, 0x80 the large one.
func (app manifestApp) nameFlags() uint32 {
	look := app.VisualElements
	if look.Square150 != "" {
		var flags uint32
		for _, on := range look.DefaultTile.ShowNameOnTiles.ShowOn {
			flags |= map[string]uint32{"square150x150Logo": 1, "wide310x150Logo": 0x20, "square310x310Logo": 0x80}[on.Tile]
		}
		return flags
	}
	if strings.EqualFold(look.DefaultTile.ShowName, "allLogos") || look.DefaultTile.ShowName == "" {
		return 0x21
	}
	return 1
}

// capabilities are the numbers of the capabilities' security IDs, S-1-15-3-N.
var capabilities = map[string]uint32{"internetClient": 1, "internetClientServer": 2, "privateNetworkClientServer": 3,
	"picturesLibrary": 4, "videosLibrary": 5, "musicLibrary": 6, "documentsLibrary": 7, "enterpriseAuthentication": 8,
	"sharedUserCertificates": 9, "removableStorage": 10}

// storePackage is a package in the prefix.
type storePackage struct {
	full, family string // Microsoft.Reader_6.2.8516.0_x64__8wekyb3d8bbwe, Microsoft.Reader_8wekyb3d8bbwe
	root         string // its folder, a Windows path
	folder       string // the same in the assets
	manifest     appManifest
	system       bool // one of Windows 10's own ones
}

// storePackages are those of ASSETS that have an app of their own.
func storePackages(assets string) []storePackage {
	var found []storePackage
	folders := shellprefix.Glob(pypath.Join(assets, "apps8/WindowsApps"), "*")
	// Windows 10's own ones (Start), whose folder has the family's short name
	folders = append(folders, shellprefix.Glob(pypath.Join(assets, immersive10Folder+"/SystemApps"), "*")...)
	// and those next to them (Settings)
	folders = append(folders, pypath.Join(assets, immersive10Folder+"/ImmersiveControlPanel"))
	for _, path := range folders {
		data, err := os.ReadFile(filepath.Join(path, "AppxManifest.xml"))
		if err != nil {
			if data, err = os.ReadFile(filepath.Join(path, "appxmanifest.xml")); err != nil {
				continue
			}
		}
		full := filepath.Base(path)
		p := storePackage{full: full, root: `C:\Program Files\WindowsApps\` + full, folder: path}
		if err := xml.Unmarshal(data, &p.manifest); err != nil {
			fmt.Fprintf(os.Stderr, "Not added, its manifest cannot be read: %s (%v)\n", full, err)
			continue
		}
		identity := p.manifest.Identity
		switch parent := filepath.Base(filepath.Dir(path)); parent {
		case "WindowsApps":
			p.family = identity.Name + full[strings.LastIndex(full, "_"):]
		case "SystemApps", immersive10Folder:
			p.system = true
			p.root = `C:\windows\` + full
			if parent == "SystemApps" {
				p.root = `C:\windows\SystemApps\` + full
			}
			p.family = identity.Name + "_" + publisherID(identity.Publisher)
			p.full = strings.Join([]string{identity.Name, identity.Version, first(identity.Architecture, "neutral"), identity.ResourceID,
				publisherID(identity.Publisher)}, "_")
		}
		if len(p.manifest.Applications.Application) > 0 {
			found = append(found, p)
		}
	}
	return found
}

// publisherID is the short name of a publisher ("CN=Microsoft Windows, O=...")
// at the end of a package's name: 64 bits of a hash in groups of five.
func publisherID(publisher string) string {
	const digits = "0123456789abcdefghjkmnpqrstvwxyz"
	sum := sha256.Sum256(utf16Bytes(publisher))
	bits := binary.BigEndian.Uint64(sum[:])
	id := make([]byte, 13)
	id[12] = digits[bits&15<<1]
	bits >>= 4
	for i := 11; i >= 0; i-- {
		id[i] = digits[bits&31]
		bits >>= 5
	}
	return string(id)
}

// sid is the package's security ID, as Windows makes it from the family's name.
func (p storePackage) sid() []uint32 {
	sum := sha256.Sum256(utf16Bytes(strings.ToLower(p.family)))
	ids := []uint32{2}
	for i := 0; i < 7; i++ {
		ids = append(ids, binary.LittleEndian.Uint32(sum[4*i:]))
	}
	return ids
}

func sidText(ids []uint32) string {
	text := "S-1-15"
	for _, id := range ids {
		text += "-" + strconv.FormatUint(uint64(id), 10)
	}
	return text
}

func sidBytes(ids ...uint32) []byte {
	data := []byte{1, byte(len(ids)), 0, 0, 0, 0, 0, 15}
	for _, id := range ids {
		data = binary.LittleEndian.AppendUint32(data, id)
	}
	return data
}

func utf16Bytes(text string) []byte {
	var data []byte
	for _, unit := range utf16.Encode([]rune(text)) {
		data = binary.LittleEndian.AppendUint16(data, unit)
	}
	return data
}

// text is a text of the manifest as the registry has it: one that is a
// resource's name ("ms-resource:Name") with the package that has it. A name
// that starts with a slash counts from the top, any other is in "resources".
func (p storePackage) text(source, value string) string {
	name, ok := strings.CutPrefix(value, "ms-resource:")
	if !ok {
		return value
	}
	if !strings.HasPrefix(name, "//") {
		var top bool
		if name, top = strings.CutPrefix(name, "/"); !top {
			name = "resources/" + name
		}
		name = "//" + p.manifest.Identity.Name + "/" + name
	}
	return "@{" + source + "?ms-resource:" + name + "}"
}

// file is the resource of a file of the package.
func (p storePackage) file(source, path string) string {
	return "@{" + source + "?ms-resource://" + p.manifest.Identity.Name + "/Files/" + strings.ReplaceAll(path, `\`, "/") + "}"
}

// class is a class ID made from NAME, the same each time (a UUID of version 5).
func (p storePackage) class(name string) string {
	sum := sha1.Sum([]byte("win4wine " + p.full + " " + name))
	sum[6], sum[8] = sum[6]&15|0x50, sum[8]&0x3f|0x80
	return strings.ToUpper(fmt.Sprintf("{%x-%x-%x-%x-%x}", sum[:4], sum[4:6], sum[6:8], sum[8:10], sum[10:16]))
}

// osVersion is a version of the manifest ("6.2.1") as the registry has it.
func osVersion(text string) []byte {
	data := make([]byte, 8)
	for i, part := range strings.SplitN(text, ".", 4) {
		n, _ := strconv.ParseUint(part, 10, 16)
		binary.LittleEndian.PutUint16(data[6-2*i:], uint16(n))
	}
	return data
}

// regFile collects the text of a .reg file.
type regFile struct{ strings.Builder }

func (r *regFile) key(path string) { fmt.Fprintf(r, "\n[%s]\n", path) }
func (r *regFile) text(name, value string) {
	escape := strings.NewReplacer(`\`, `\\`, `"`, `\"`)
	fmt.Fprintf(r, "\"%s\"=\"%s\"\n", escape.Replace(name), escape.Replace(value))
}
func (r *regFile) dword(name string, value uint32) {
	fmt.Fprintf(r, "\"%s\"=dword:%08x\n", name, value)
}
func (r *regFile) data(name, kind string, value []byte) {
	fmt.Fprintf(r, "\"%s\"=%s:%s\n", name, kind, strings.TrimSuffix(strings.ReplaceAll(fmt.Sprintf("% x", value), " ", ","), ","))
}
func (r *regFile) texts(name string, values []string) {
	r.data(name, "hex(7)", utf16Bytes(strings.Join(values, "\x00")+"\x00\x00"))
}

// registry is the .reg text of the package and of the user's part of it.
func (p storePackage) registry() string {
	const classes = `HKEY_LOCAL_MACHINE\Software\Classes\`
	const local = `Local Settings\Software\Microsoft\Windows\CurrentVersion\`
	r := &regFile{}
	r.WriteString("Windows Registry Editor Version 5.00\n")
	pkg := classes + `ActivatableClasses\Package\` + p.full
	class := func(name string) string {
		id := p.class(name)
		r.key(classes + `ActivatableClasses\CLSID\` + id)
		r.text("ActivatableClassId", name)
		r.text("PackageMoniker", p.full)
		r.key(pkg + `\ActivatableClassId\` + name)
		r.text("CLSID", id)
		return id
	}
	r.key(pkg)
	r.dword("Win4WineApp", 1)
	for _, e := range p.manifest.Extensions.Extension {
		for _, c := range e.InProcessServer.ActivatableClass {
			class(c.ID)
			r.dword("ActivationType", 0)
			r.dword("Threading", 0)
			r.text("DllPath", p.root+`\`+e.InProcessServer.Path)
		}
	}
	model := classes + local + `AppModel\`
	r.key(model + `Repository\Families\` + p.family + `\` + p.full)
	entry := model + `Repository\Packages\` + p.full
	r.key(entry)
	r.data("PackageSid", "hex", sidBytes(p.sid()...))
	r.text("PackageRootFolder", p.root)
	r.text("PackageID", p.full)
	r.text("Publisher", p.manifest.Identity.Publisher)
	r.text("DisplayName", p.text(p.full, p.manifest.Applications.Application[0].VisualElements.DisplayName))
	r.data("OSMinVersion", "hex(b)", osVersion(p.manifest.Prerequisites.OSMinVersion))
	r.data("OSMaxVersionTested", "hex(b)", osVersion(p.manifest.Prerequisites.OSMaxVersionTested))
	var count uint32
	var sids []byte
	for _, c := range p.manifest.Capabilities.Capability {
		if id := capabilities[c.Name]; id != 0 {
			sids = binary.LittleEndian.AppendUint32(append(sids, sidBytes(3, id)...), 4) // SE_GROUP_ENABLED
			count++
		}
	}
	if count > 0 {
		r.dword("CapabilityCount", count)
		r.data("CapabilitySids", "hex", sids)
	}
	for _, app := range p.manifest.Applications.Application {
		look := app.VisualElements
		server := app.ID + ".server"
		class(app.ID)
		r.dword("ActivationType", 1)
		r.text("Server", server)
		r.key(pkg + `\ActivatableClassId\` + app.ID + `\CustomAttributes`)
		r.dword("AppObject.Aliased", 1)
		r.text("AppObject.EntryPoint", app.EntryPoint)
		r.key(pkg + `\Server\` + server)
		r.text("ExePath", p.root+`\`+app.Executable)
		r.text("AppUserModelId", p.family+"!"+app.ID)
		r.dword("IdentityType", 2)
		r.dword("Instancing", 0)
		r.texts("ActivatableClasses", []string{app.ID})
		r.key(classes + `Extensions\ContractId\Windows.Launch\PackageId\` + p.full + `\ActivatableClassId\` + app.ID)
		r.text("Vendor", p.manifest.Properties.PublisherDisplayName)
		r.text("Icon", p.file(p.full, app.logo()))
		r.text("DisplayName", p.text(p.full, look.DisplayName))
		r.text("Description", p.text(p.full, look.Description))
		r.key(entry + `\` + app.ID + `\Capabilities`)
		r.text("ApplicationName", p.text(p.full, look.DisplayName))
		r.text("ApplicationDescription", p.text(p.full, look.Description))
		r.key(model + `SystemAppData\` + p.family + `\SplashScreen\` + p.family + "!" + app.ID)
		r.text("BackgroundColor", first(look.SplashScreen.BackgroundColor, look.BackgroundColor))
		r.text("Image", p.file(p.root+`\resources.pri`, look.SplashScreen.Image))
		r.text("AppName", p.text(p.root+`\resources.pri`, look.DisplayName))
	}
	for _, app := range p.manifest.Applications.Application {
		id := p.family + "!" + app.ID
		r.key(`HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\PushNotifications\Applications\` + id)
		r.text("PackageMoniker", p.full)
		r.dword("Capabilities", p.notifications(app))
		r.dword("ApplicationType", 0x10000000)
		r.dword("RegistrationType", 0)
		if app.has("windows.alarm") {
			r.key(`HKEY_CURRENT_USER\Software\Classes\` + local + `AppModel\SystemAppData\` + p.family + `\AlarmCapable\` + id)
			// The user's alarm app: its alarms have Snooze and Dismiss. On Windows it asks to be that when it starts first.
			r.key(`HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Authentication\LogonUI\Notifications\Alarm\` + id)
			r.text("PackageFullName", p.full)
			r.text("Version", p.manifest.Identity.Version)
			r.dword("NCBEnabled", 0)
			r.dword("UiOrder", 0)
		}
	}
	container := `HKEY_CURRENT_USER\Software\Classes\` + local + `AppContainer\`
	r.key(container + `Mappings\` + sidText(p.sid()))
	r.text("DisplayName", p.text(p.full, p.manifest.Applications.Application[0].VisualElements.DisplayName))
	r.text("Moniker", strings.ToLower(p.family))
	r.key(container + `Storage\` + strings.ToLower(p.family))
	var languages []string
	for _, resource := range p.manifest.Resources.Resource {
		if resource.Language != "" {
			languages = append(languages, resource.Language)
		}
	}
	r.texts("ManifestLanguagesList", languages)
	return r.String()
}

func first(texts ...string) string {
	for _, text := range texts {
		if text != "" {
			return text
		}
	}
	return ""
}

// packageFolders are the user's folders of a package.
var packageFolders = []string{"AC/INetCache", "AC/INetCookies", "AC/INetHistory", "AC/Temp", "LocalState", "RoamingState", "TempState",
	"Settings", "LocalCache"}

// property is a value of a shortcut's property store: a text or a number.
type property struct {
	id    uint32
	value any
}

// propertyStorage is the serialized storage of the properties of one format.
func propertyStorage(format string, properties ...property) []byte {
	data := binary.LittleEndian.AppendUint32(nil, 0x53505331) // "1SPS"
	data = append(data, guidBytes(format)...)
	for _, p := range properties {
		var value []byte
		switch v := p.value.(type) {
		case string:
			if v == "" {
				continue
			}
			units := utf16Bytes(v + "\x00")
			value = binary.LittleEndian.AppendUint32(value, 31) // VT_LPWSTR
			value = append(binary.LittleEndian.AppendUint32(value, uint32(len(units)/2)), units...)
			for len(value)%4 != 0 {
				value = append(value, 0)
			}
		case uint32:
			value = binary.LittleEndian.AppendUint32(value, 19) // VT_UI4
			value = binary.LittleEndian.AppendUint32(value, v)
		}
		data = binary.LittleEndian.AppendUint32(data, uint32(9+len(value)))
		data = append(binary.LittleEndian.AppendUint32(data, p.id), 0)
		data = append(data, value...)
	}
	data = binary.LittleEndian.AppendUint32(data, 0)
	return append(binary.LittleEndian.AppendUint32(nil, uint32(len(data)+4)), data...)
}

// guidBytes is a GUID ("841e4f90-ff59-...") as a structure of Windows'.
func guidBytes(text string) []byte {
	var a uint32
	var b, c uint16
	var d uint16
	var e uint64
	fmt.Sscanf(text, "%08x-%04x-%04x-%04x-%012x", &a, &b, &c, &d, &e)
	data := binary.LittleEndian.AppendUint32(nil, a)
	data = binary.LittleEndian.AppendUint16(data, b)
	data = binary.LittleEndian.AppendUint16(data, c)
	data = binary.BigEndian.AppendUint16(data, d)
	return append(data, binary.BigEndian.AppendUint64(nil, e)[2:]...)
}

// color is a manifest's colour ("#D24726") as a shortcut has it.
func color(text string) uint32 {
	n, err := strconv.ParseUint(strings.TrimPrefix(text, "#"), 16, 32)
	if err != nil {
		return 0xff000000
	}
	return uint32(n>>16&0xff | n&0xff00 | n&0xff<<16 | 0xff000000)
}

// shortcut is the app's shortcut file (Application Shortcuts\FAMILY\ID.lnk): it
// has no target, but the properties that the list of the apps is made from.
func (p storePackage) shortcut(app manifestApp) []byte {
	look := app.VisualElements
	text := uint32(0xffffffff)
	if strings.EqualFold(look.ForegroundText, "dark") {
		text = 0xff000000
	}
	store := propertyStorage("841e4f90-ff59-4d16-8947-e81bbffab36d", property{2, p.manifest.Properties.PublisherDisplayName})
	store = append(store, propertyStorage("9f4c2855-9f79-4b39-a8d0-e1d42de1d5f3", property{15, p.root}, property{14, uint32(1)},
		property{17, p.family}, property{5, p.family + "!" + app.ID}, property{21, p.full})...)
	store = append(store, propertyStorage("b725f130-47ef-101a-a5f1-02608c9eebac", property{10, look.DisplayName})...)
	store = append(store, propertyStorage("86d40b4d-9069-443c-819a-2a54090dccec", property{11, look.DisplayName},
		property{4, color(look.BackgroundColor)}, property{2, first(look.SmallLogo, look.Square30)}, property{12, app.logo()},
		property{13, first(look.DefaultTile.WideLogo, look.DefaultTile.Wide310)}, property{5, text}, property{14, app.nameFlags()},
		property{19, look.DefaultTile.Square310}, property{20, look.DefaultTile.Square70})...)
	store = binary.LittleEndian.AppendUint32(store, 0)

	data := make([]byte, 76)
	copy(data, []byte{0x4c, 0, 0, 0, 1, 0x14, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46, 0x80})
	data[60] = 1 // SW_SHOWNORMAL
	data = binary.LittleEndian.AppendUint32(data, uint32(len(store)+8))
	data = binary.LittleEndian.AppendUint32(data, 0xa0000009) // EXP_PROPERTYSTORAGE_SIG
	return binary.LittleEndian.AppendUint32(append(data, store...), 0)
}

// storeAppPrograms are the programs of the packages' apps.
func storeAppPrograms(assets string) []string {
	var names []string
	for _, p := range storePackages(assets) {
		for _, app := range p.manifest.Applications.Application {
			names = append(names, filepath.Base(strings.ReplaceAll(app.Executable, `\`, "/")))
		}
	}
	return names
}

// installPackages puts the packages of ASSETS into the prefix, for its user.
func installPackages(p *prefix, assets string) {
	data := filepath.Join(p.Path, "drive_c/users", winerun.LoginName(), "AppData/Local")
	for _, pkg := range storePackages(assets) {
		target := filepath.Join(p.driveC(), filepath.FromSlash(strings.ReplaceAll(strings.TrimPrefix(pkg.root, `C:\`), `\`, "/")))
		placeTree(p, pkg.folder, target)
		// The libraries of the packages that it needs, next to its program
		for _, needed := range pkg.manifest.Dependencies.PackageDependency {
			for _, library := range shellprefix.Glob(pypath.Join(assets, "apps8/WindowsApps"), needed.Name+"_*/*.dll") {
				p.place(library, filepath.Join(target, filepath.Base(library)))
			}
		}
		for _, name := range packageFolders {
			shellprefix.Must(os.MkdirAll(filepath.Join(data, "Packages", pkg.family, name), 0o777))
		}
		if !pkg.system { // Windows 10 has a database in place of the shortcuts
			links := filepath.Join(data, "Microsoft/Windows/Application Shortcuts", pkg.family)
			shellprefix.Must(os.MkdirAll(links, 0o777))
			for _, app := range pkg.manifest.Applications.Application {
				shellprefix.Must(os.WriteFile(filepath.Join(links, app.ID+".lnk"), pkg.shortcut(app), 0o666))
			}
		}
		p.registryText(pkg.registry())
	}
}

// placeTree places the files of FOLDER in TARGET.
func placeTree(p *prefix, folder, target string) {
	shellprefix.Must(filepath.WalkDir(folder, func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() {
			return err
		}
		name, err := filepath.Rel(folder, path)
		if err == nil {
			p.place(path, filepath.Join(target, name))
		}
		return err
	}))
}
