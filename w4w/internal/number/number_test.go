package number

import "testing"

func TestParse(t *testing.T) {
	for _, c := range []struct {
		text string
		base int
		want int64
	}{{" 0x10001 ", 0, 0x10001}, {"0X2", 16, 2}, {"ff", 16, 255}, {"-1", 0, -1}, {"0xffffffff", 0, 0xffffffff},
		{"ffffffffffffffff", 16, -1}} {
		if n, err := Parse(c.text, c.base); err != nil || n != c.want {
			t.Errorf("%q in base %d: %d, %v", c.text, c.base, n, err)
		}
	}
	for _, text := range []string{"", "12x", "0x", "-ffffffffffffffff"} {
		if n, err := Parse(text, 16); err == nil {
			t.Errorf("%q: %d", text, n)
		}
	}
}

func TestByte(t *testing.T) {
	if b := Byte("fF"); b != 255 {
		t.Error(b)
	}
	defer func() {
		if recover() == nil {
			t.Error("100 is not a byte")
		}
	}()
	Byte("100")
}
