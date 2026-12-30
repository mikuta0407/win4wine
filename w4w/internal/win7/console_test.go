package win7

import (
	"encoding/base64"
	"encoding/xml"
	"fmt"
	"hash/crc32"
	"strings"
	"testing"
)

const testConsole = `<?xml version="1.0"?>
<MMC_ConsoleFile ConsoleVersion="3.0">
  <View ID="4" ScopePaneWidth="122"><BookMark Name="RootNode" NodeID="3"/><BookMark Name="SelectedNode" NodeID="3"/></View>
  <Nodes>
      <Node ID="1" CLSID="{C96401CC-0E17-11D3-885B-00C04F72C717}">
          <Node ID="3" CLSID="{58221C66-EA27-11CF-ADCF-00AA00A80033}" Preload="true">
            <String Name="Name" ID="5"/>
            <Stream BinaryRefIndex="1"/>
          </Node>
      </Node>
  </Nodes>
  <IdentifierPool NextAvailable="6"/>
        <String ID="5" Refs="1">Services (Local)</String>
  <BinaryStorage>
    <Binary Name="X">AAAA</Binary>
    <Binary>
ECcAAAQAAAABAAAAAgAAAAAA
    </Binary>
  </BinaryStorage>
</MMC_ConsoleFile>
`

func TestLinuxServices(t *testing.T) {
	got, ok := linuxServices([]byte(testConsole))
	if !ok {
		t.Fatal("refused")
	}
	if err := xml.Unmarshal([]byte(got), new(struct{})); err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{
		`<BookMark Name="RootNode" NodeID="1"/>`, `<BookMark Name="SelectedNode" NodeID="3"/>`,
		`<Node ID="1000" CLSID="{58221C66-EA27-11CF-ADCF-00AA00A80033}" Preload="true">`,
		`<String Name="Name" ID="6"/>`, `<Stream BinaryRefIndex="2"/>`, `NextAvailable="7"`,
		`<String ID="6" Refs="1">Services (Linux)</String>`,
		fmt.Sprintf("<SourceChecksum>%d</SourceChecksum>", crc32.ChecksumIEEE([]byte(testConsole)))} {
		if strings.Count(got, want) != 1 {
			t.Errorf("%d times %s in\n%s", strings.Count(got, want), want, got)
		}
	}
	all := consoleBinary.FindAllStringSubmatch(got, -1)
	if len(all) != 3 {
		t.Fatalf("%d binaries", len(all))
	}
	data, err := base64.StdEncoding.DecodeString(strings.TrimSpace(all[2][1]))
	if err != nil || !strings.HasSuffix(string(data), "\x0c\x00\x00\x00L\x00i\x00n\x00u\x00x\x00\x00\x00") {
		t.Errorf("%q %v", data, err)
	}
	if _, ok := linuxServices([]byte("<other/>")); ok {
		t.Error("took another file")
	}
}
