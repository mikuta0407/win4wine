package setuptool

import (
	"os"
	"path/filepath"
	"testing"
)

func TestAeroGlassSettingRoundTrip(t *testing.T) {
	dir := t.TempDir()
	cfgDir := filepath.Join(dir, "config")
	if err := os.MkdirAll(cfgDir, 0o755); err != nil {
		t.Fatal(err)
	}
	cfgPath := filepath.Join(cfgDir, "win7-session.json")
	if err := os.WriteFile(cfgPath, []byte("{\n  \"shell\": \"win7\",\n  \"locale\": \"en_US.UTF-8\"\n}\n"), 0o644); err != nil {
		t.Fatal(err)
	}

	tool := &Tool{Root: dir, Config: cfgDir, Home: dir}

	// Default when aero_glass is omitted is enabled (true)
	if !tool.aeroGlass() {
		t.Fatal("expected aeroGlass() default true when key is absent")
	}

	// Disabling persists false without clobbering sibling keys
	if err := tool.setAeroGlass(false); err != nil {
		t.Fatal(err)
	}
	if tool.aeroGlass() {
		t.Fatal("expected aeroGlass() false after setAeroGlass(false)")
	}
	var raw map[string]any
	if !load(cfgPath, &raw) || raw["locale"] != "en_US.UTF-8" || raw["shell"] != "win7" {
		t.Fatalf("existing win7-session.json keys were altered: %#v", raw)
	}

	// Re-enabling sets aero_glass=true and tear_free=true
	if err := tool.setAeroGlass(true); err != nil {
		t.Fatal(err)
	}
	if !tool.aeroGlass() {
		t.Fatal("expected aeroGlass() true after setAeroGlass(true)")
	}
	if !load(cfgPath, &raw) || raw["tear_free"] != true {
		t.Fatalf("expected tear_free=true when aero_glass is enabled: %#v", raw)
	}
}
