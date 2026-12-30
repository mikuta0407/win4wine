package win7

import "testing"

func TestCustomTheme(t *testing.T) {
	media := "[Theme]\r\nDisplayName=x\r\nThemeId={1}\r\n\r\n[VisualStyles]\r\nPath=a\r\nAutoColorization=1\r\n\r\n[Sounds]\r\nSchemeName=s\r\n"
	want := "[Theme]\r\nDisplayName=x\r\n\r\n[VisualStyles]\r\nAutoColorization=0\r\nColorizationColor=0XAFF6C34A\r\nPath=a\r\n\r\n" +
		"[Sounds]\r\nSchemeName=s\r\n\r\n[Control Panel\\Colors]\r\nBackground=0 99 177\r\n"
	if got := string(customTheme([]byte(media), 0xaff6c34a)); got != want {
		t.Errorf("customTheme: %q", got)
	}
	// until VERSION 29 the media's file had the background color
	changed := media + "\r\n[Control Panel\\Colors]\r\nBackground=0 99 177\r\n"
	if got := string(mediaTheme([]byte(changed))); got != media {
		t.Errorf("mediaTheme: %q", got)
	}
	if got := string(customTheme([]byte(changed), 0xaff6c34a)); got != want {
		t.Errorf("customTheme of a changed file: %q", got)
	}
	if got := string(mediaTheme([]byte(media))); got != media {
		t.Errorf("mediaTheme of the media's: %q", got)
	}
}
