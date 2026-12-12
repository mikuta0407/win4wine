package extractwin2k

import (
	"reflect"
	"testing"
)

// The expected fields are next(csv.reader([line], skipinitialspace=True))
// of Python 3.14.
func TestCSVFields(t *testing.T) {
	for _, c := range []struct {
		line string
		want []string
	}{
		{`HKCU,"Control Panel\Patterns","(None)",0,"(None)"`, []string{"HKCU", `Control Panel\Patterns`, "(None)", "0", "(None)"}},
		{`a, "b""c" ,d`, []string{"a", `b"c `, "d"}},
		{`a,"b"x,`, []string{"a", "bx", ""}},
		{`"open`, []string{"open"}},
		{`x,,  y`, []string{"x", "", "y"}},
		{`a,b"c"`, []string{"a", `b"c"`}},
	} {
		if got := csvFields(c.line); !reflect.DeepEqual(got, c.want) {
			t.Errorf("csvFields(%q) = %q, want %q", c.line, got, c.want)
		}
	}
}
