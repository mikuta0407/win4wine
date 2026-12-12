package pyjson

import "testing"

func TestUnicode(t *testing.T) {
	v := NewObject("a", "日本\n\x01\x7f\"\\é", "b", []any{1})
	got := DumpsOpts(v, Options{Indent: 2, Unicode: true})
	// json.dumps({'a': '日本\n\x01\x7f"\\é', 'b': [1]}, ensure_ascii=False, indent=2)
	want := "{\n  \"a\": \"日本\\n\\u0001\x7f\\\"\\\\é\",\n  \"b\": [\n    1\n  ]\n}"
	if got != want {
		t.Errorf("got %q, want %q", got, want)
	}
}
