// Package xmltree reads XML into elements. The names of elements and
// attributes are "{namespace}name", or "name" without a namespace.
package xmltree

import (
	"bytes"
	"encoding/xml"
	"io"
	"os"
	"regexp"

	"win4wine/w4w/internal/textenc"
)

// Element is an XML element.
type Element struct {
	XMLName  xml.Name
	Attrs    []xml.Attr `xml:",any,attr"`
	Children []*Element `xml:",any"`
	Text     string     `xml:",chardata"`
}

func is(name xml.Name, wanted string) bool {
	if name.Space == "" {
		return name.Local == wanted
	}
	return "{"+name.Space+"}"+name.Local == wanted
}

// Lookup is the attribute NAME, and whether the element has it.
func (e *Element) Lookup(name string) (string, bool) {
	for _, a := range e.Attrs {
		if is(a.Name, name) {
			return a.Value, true
		}
	}
	return "", false
}

// Get is the attribute NAME, "" when the element lacks it.
func (e *Element) Get(name string) string {
	value, _ := e.Lookup(name)
	return value
}

// Find is the first child NAME, or nil.
func (e *Element) Find(name string) *Element {
	for _, c := range e.Children {
		if is(c.XMLName, name) {
			return c
		}
	}
	return nil
}

// All are the elements NAME in the document's order: the element itself and
// those below it.
func (e *Element) All(name string) []*Element {
	var out []*Element
	if is(e.XMLName, name) {
		out = append(out, e)
	}
	for _, c := range e.Children {
		out = append(out, c.All(name)...)
	}
	return out
}

var (
	tag   = regexp.MustCompile(`<[^!?][^>]*>`)
	space = regexp.MustCompile(`\r\n|[\r\n\t]`)
)

// Parse reads a document in UTF-8, or in UTF-16 with its byte order mark.
func Parse(data []byte) (*Element, error) {
	if bytes.HasPrefix(data, []byte{0xff, 0xfe}) || bytes.HasPrefix(data, []byte{0xfe, 0xff}) {
		data = []byte(textenc.UTF16Replace(data))
	}
	// A line break or tab in an attribute is a space, which encoding/xml
	// leaves to its caller.
	data = tag.ReplaceAllFunc(data, func(t []byte) []byte { return space.ReplaceAll(t, []byte(" ")) })
	d := xml.NewDecoder(bytes.NewReader(bytes.TrimPrefix(data, []byte("\ufeff"))))
	d.CharsetReader = func(_ string, input io.Reader) (io.Reader, error) { return input, nil }
	root := &Element{}
	return root, d.Decode(root)
}

// Read is Parse of the file at PATH.
func Read(path string) (*Element, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	return Parse(data)
}
