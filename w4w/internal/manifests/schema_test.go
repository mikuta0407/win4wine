package manifests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// A property reader's "Schema" is a resource's number; an icon's becomes a resource too.
func TestSchemaIsNoIcon(t *testing.T) {
	manifest := filepath.Join(t.TempDir(), "a.manifest")
	text := `<?xml version="1.0" encoding="utf-8"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v3" manifestVersion="1.0">
<assemblyIdentity name="a" version="1.0.0.0" processorArchitecture="amd64" language="neutral"/>
<registryKeys><registryKey keyName="HKEY_CLASSES_ROOT\CLSID\{0}">
<registryValue name="Schema" valueType="REG_SZ" value="C:\windows\system32\shell32.dll,2"/>
<registryValue name="Icon" valueType="REG_SZ" value="C:\windows\system32\shell32.dll,3"/>
<registryValue name="Known" valueType="REG_SZ" value="C:\windows\system32\shell32.dll,2"/>
</registryKey></registryKeys></assembly>`
	if err := os.WriteFile(manifest, []byte(text), 0o600); err != nil {
		t.Fatal(err)
	}
	out, _, err := Convert([]string{manifest}, map[string][]int{"shell32.dll": {1, 2, 3, 133}}, nil)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(out, `"Schema"="C:\\windows\\system32\\shell32.dll,2"`) || !strings.Contains(out, `"Icon"="C:\\windows\\system32\\shell32.dll,-133"`) ||
		!strings.Contains(out, `"Known"="C:\\windows\\system32\\shell32.dll,2"`) {
		t.Fatal(out)
	}
}
