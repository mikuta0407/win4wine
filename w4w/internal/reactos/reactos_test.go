package reactos

import "testing"

// The expected values are what the Python version's functions returned.
func TestLogfont(t *testing.T) {
	want := "f5ffffff000000000000000000000000bc02000000000001000000005400610068006f006d0061" +
		"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
	if got := logfont(-11, 700); got != want {
		t.Errorf("logfont = %s, want %s", got, want)
	}
}

func TestInfSection(t *testing.T) {
	text := "[Strings]\r\nA = \"x\"\r\n;B=1\r\n[ strings.0411 ]\r\nA=y\r\nC = \"z\" \r\n[other]\r\nA=q\r\n"
	s := infSection(text, "strings.0411")
	if len(s.keys) != 2 || s.values["A"] != "y" || s.values["C"] != "z" {
		t.Errorf("infSection = %v %v", s.keys, s.values)
	}
	if lines := infLines(text, "strings"); len(lines) != 1 || lines[0] != `A = "x"` {
		t.Errorf("infLines = %q", lines)
	}
}
