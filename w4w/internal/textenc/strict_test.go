package textenc

import "testing"

func decodePanics(f func([]byte) string, data []byte) (reason string) {
	defer func() {
		if r := recover(); r != nil {
			reason = r.(*DecodeError).Reason
		}
	}()
	f(data)
	return ""
}

func TestStrict(t *testing.T) {
	if got := CP932Strict([]byte("\x82\xa0x\xa0")); got != "あx" {
		t.Errorf("CP932Strict = %q", got)
	}
	// As Python: b'\x81'.decode('cp932') and b'\x81 '.decode('cp932').
	if r := decodePanics(CP932Strict, []byte("\x81")); r != "incomplete multibyte sequence" {
		t.Errorf("trailing lead byte: %q", r)
	}
	if r := decodePanics(CP932Strict, []byte("\x81 ")); r != "illegal multibyte sequence" {
		t.Errorf("bad trail byte: %q", r)
	}
	if got := CP1252Strict([]byte("\x80a")); got != "€a" {
		t.Errorf("CP1252Strict = %q", got)
	}
	if r := decodePanics(CP1252Strict, []byte("a\x8d")); r != "character maps to <undefined>" {
		t.Errorf("undefined byte: %q", r)
	}
}
