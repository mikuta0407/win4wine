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

func TestGBK(t *testing.T) {
	// As Python: b'...'.decode('gbk', 'replace'); 0x80 is code page 936's euro sign.
	if got := GBK([]byte("a\xb5\xe7\xbb\xb0\x81\x40\xfe\x4f\x80z")); got != "a电话丂﨩€z" {
		t.Errorf("GBK = %q", got)
	}
	if got := GBK([]byte("\xb5 \xff\xb5\x7f\xb5")); got != "\ufffd \ufffd\ufffd\x7f\ufffd" {
		t.Errorf("GBK of bad bytes = %q", got)
	}
	if got, err := Decode([]byte("\xb9\xd8\xbb\xfa"), "cp936"); got != "关机" || err != nil {
		t.Errorf("Decode cp936 = %q, %v", got, err)
	}
}
