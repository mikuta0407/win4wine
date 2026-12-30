package win7

import (
	"bytes"
	"encoding/binary"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

const testManifest = `<?xml version="1.0"?><Package xmlns="http://schemas.microsoft.com/appx/2010/manifest">
<Identity Name="Contoso.Notes" ProcessorArchitecture="x64" Version="1.2.3.4"/>
<Properties><PublisherDisplayName>Contoso</PublisherDisplayName></Properties>
<Resources><Resource Language="en-us"/><Resource Language="de-de"/></Resources>
<Prerequisites><OSMinVersion>6.2.1</OSMinVersion><OSMaxVersionTested>6.2.1</OSMaxVersionTested></Prerequisites>
<Capabilities><Capability Name="picturesLibrary"/><DeviceCapability Name="webcam"/></Capabilities>
<Applications><Application Id="Notes" Executable="notes.exe" EntryPoint="Notes.App">
<VisualElements DisplayName="ms-resource:Name" Logo="Images\logo.png" SmallLogo="Images\small.png" Description="Notes" BackgroundColor="#D24726" ForegroundText="light">
<DefaultTile ShowName="allLogos"/><SplashScreen Image="Images\splash.png"/></VisualElements></Application></Applications></Package>`

func TestStorePackage(t *testing.T) {
	assets := t.TempDir()
	writeTest(t, assets+"/apps8/WindowsApps/Contoso.Notes_1.2.3.4_x64__abc/AppxManifest.xml", testManifest)
	writeTest(t, assets+"/apps8/WindowsApps/Contoso.Library_1.0.0.0_x64__abc/AppxManifest.xml",
		`<Package><Identity Name="Contoso.Library"/></Package>`)
	found := storePackages(assets)
	if len(found) != 1 || found[0].family != "Contoso.Notes_abc" {
		t.Fatalf("packages %+v", found)
	}
	registry := found[0].registry()
	for _, want := range []string{
		`"DisplayName"="@{Contoso.Notes_1.2.3.4_x64__abc?ms-resource://Contoso.Notes/resources/Name}"`,
		`"Icon"="@{Contoso.Notes_1.2.3.4_x64__abc?ms-resource://Contoso.Notes/Files/Images/logo.png}"`,
		`"ExePath"="C:\\Program Files\\WindowsApps\\Contoso.Notes_1.2.3.4_x64__abc\\notes.exe"`,
		`"OSMinVersion"=hex(b):00,00,01,00,02,00,06,00`,
		`"CapabilitySids"=hex:01,02,00,00,00,00,00,0f,03,00,00,00,04,00,00,00,04,00,00,00`,
		`"ActivatableClasses"=hex(7):4e,00,6f,00,74,00,65,00,73,00,00,00,00,00` + "\n",
		`"BackgroundColor"="#D24726"`,
	} {
		if !strings.Contains(registry, want) {
			t.Errorf("not in the registry: %s", want)
		}
	}
	link := found[0].shortcut(found[0].manifest.Applications.Application[0])
	if size := binary.LittleEndian.Uint32(link[76:]); int(size)+80 != len(link) {
		t.Errorf("block of %d in a file of %d", size, len(link))
	}
	if !bytes.Contains(link, []byte{0xd2, 0x47, 0x26, 0xff}) || !bytes.Contains(link, utf16Bytes("Contoso.Notes_abc!Notes\x00")) {
		t.Error("the shortcut lacks the colour or the app's ID")
	}
}

// The security ID is Windows' own for the same name.
func TestPackageSid(t *testing.T) {
	p := storePackage{family: "Microsoft.Reader_8wekyb3d8bbwe"}
	if sid := sidText(p.sid()); sid != "S-1-15-2-1836922079-3315719509-1286091592-2257468071-2062031229-3984053578-3488308777" {
		t.Error(sid)
	}
}

// The end of the names of Microsoft's packages.
func TestPublisherID(t *testing.T) {
	if id := publisherID("CN=Microsoft Windows, O=Microsoft Corporation, L=Redmond, S=Washington, C=US"); id != "cw5n1h2txyewy" {
		t.Error(id)
	}
	if id := publisherID("CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US"); id != "8wekyb3d8bbwe" {
		t.Error(id)
	}
}

func writeTest(t *testing.T, path, text string) {
	if err := os.MkdirAll(filepath.Dir(path), 0o777); err != nil {
		t.Fatal(err)
	}
	writeFile(t, path, []byte(text))
}
