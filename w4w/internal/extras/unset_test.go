package extras

import "testing"

func TestUnset(t *testing.T) {
	for text, want := range map[string]bool{"(value not set)": true, "(値の設定なし)": true, "(Wert nicht gesetzt)": true,
		"": false, "MIDFile": false, "win4wine.isoimage": false} {
		if unset(text) != want {
			t.Errorf("unset(%q) = %v", text, !want)
		}
	}
}
