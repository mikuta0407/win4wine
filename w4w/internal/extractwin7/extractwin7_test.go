package extractwin7

import "testing"

func TestKeysUnder(t *testing.T) {
	text := "Windows Registry Editor Version 5.00\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\CLSID\\{1}]\r\n@=\"one\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\SystemFileAssociations\\.mp3]\r\n\"InfoTip\"=\"prop:System.Size\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\SystemFileAssociations\\.mp4]\r\n\r\n"
	want := "[HKEY_CLASSES_ROOT\\SystemFileAssociations\\.mp3]\r\n\"InfoTip\"=\"prop:System.Size\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\SystemFileAssociations\\.mp4]\r\n\r\n"
	if got := keysUnder(text, fileAssociations); got != want {
		t.Errorf("got %q, want %q", got, want)
	}
}
