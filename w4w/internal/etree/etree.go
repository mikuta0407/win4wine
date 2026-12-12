// Package etree is the part of Python's xml.etree.ElementTree the modules
// use: parse a file into elements whose tags and attribute names are
// "{namespace}local", iter() and findall() of a tag, get() of an attribute.
// As expat, it normalizes literal tabs and line breaks in attribute values
// to spaces and leaves the xmlns declarations out of the attributes.
package etree

import (
	"bytes"
	"encoding/xml"
	"io"
	"os"

	"win4wine/w4w/internal/textenc"
)

// Attr is an attribute: its "{namespace}local" name and value.
type Attr struct {
	Name, Value string
}

// Element is an XML element.
type Element struct {
	Tag      string
	Attrib   []Attr // in document order
	Children []*Element
	Text     string
	Tail     string
}

// Get is element.get(name): the attribute's value and whether it is there.
func (e *Element) Get(name string) (string, bool) {
	for _, a := range e.Attrib {
		if a.Name == name {
			return a.Value, true
		}
	}
	return "", false
}

// GetDefault is element.get(name, default).
func (e *Element) GetDefault(name, def string) string {
	if v, ok := e.Get(name); ok {
		return v
	}
	return def
}

// Iter is element.iter(tag): the element and its descendants in document
// order whose tag is TAG ("" for all).
func (e *Element) Iter(tag string) []*Element {
	var out []*Element
	var walk func(*Element)
	walk = func(x *Element) {
		if tag == "" || x.Tag == tag {
			out = append(out, x)
		}
		for _, c := range x.Children {
			walk(c)
		}
	}
	walk(e)
	return out
}

// FindAll is element.findall(tag) for a plain tag: the children with it.
func (e *Element) FindAll(tag string) []*Element {
	var out []*Element
	for _, c := range e.Children {
		if c.Tag == tag {
			out = append(out, c)
		}
	}
	return out
}

// Find is element.find(tag): the first child with the tag, or nil.
func (e *Element) Find(tag string) *Element {
	for _, c := range e.Children {
		if c.Tag == tag {
			return c
		}
	}
	return nil
}

func name(n xml.Name) string {
	if n.Space == "" {
		return n.Local
	}
	return "{" + n.Space + "}" + n.Local
}

// normalize replaces literal tabs and line breaks (\r\n as one) in the
// attribute values of the tags of DATA with spaces, as expat does; values
// written as character references keep them.
func normalize(data []byte) []byte {
	var out bytes.Buffer
	out.Grow(len(data))
	i := 0
	for i < len(data) {
		switch {
		case bytes.HasPrefix(data[i:], []byte("<!--")):
			end := bytes.Index(data[i+4:], []byte("-->"))
			if end < 0 {
				out.Write(data[i:])
				return out.Bytes()
			}
			out.Write(data[i : i+4+end+3])
			i += 4 + end + 3
		case bytes.HasPrefix(data[i:], []byte("<![CDATA[")):
			end := bytes.Index(data[i:], []byte("]]>"))
			if end < 0 {
				out.Write(data[i:])
				return out.Bytes()
			}
			out.Write(data[i : i+end+3])
			i += end + 3
		case bytes.HasPrefix(data[i:], []byte("<?")):
			end := bytes.Index(data[i:], []byte("?>"))
			if end < 0 {
				out.Write(data[i:])
				return out.Bytes()
			}
			out.Write(data[i : i+end+2])
			i += end + 2
		case data[i] == '<' && i+1 < len(data) && data[i+1] != '!':
			// A tag: copy up to its end, normalizing quoted values.
			var quote byte
			for i < len(data) {
				c := data[i]
				if quote != 0 {
					if c == quote {
						quote = 0
					} else if c == '\r' {
						if i+1 < len(data) && data[i+1] == '\n' {
							i++
						}
						c = ' '
					} else if c == '\n' || c == '\t' {
						c = ' '
					}
				} else if c == '"' || c == '\'' {
					quote = c
				} else if c == '>' {
					out.WriteByte(c)
					i++
					break
				}
				out.WriteByte(c)
				i++
			}
		default:
			out.WriteByte(data[i])
			i++
		}
	}
	return out.Bytes()
}

// Parse is ElementTree.parse(path).getroot().
func Parse(path string) (*Element, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	return ParseBytes(data)
}

// ParseBytes parses a document in UTF-8 (a byte order mark allowed) or
// UTF-16 with its byte order mark.
func ParseBytes(data []byte) (*Element, error) {
	switch {
	case bytes.HasPrefix(data, []byte{0xef, 0xbb, 0xbf}):
		data = data[3:]
	case bytes.HasPrefix(data, []byte{0xff, 0xfe}), bytes.HasPrefix(data, []byte{0xfe, 0xff}):
		data = []byte(textenc.UTF16Replace(data))
	}
	dec := xml.NewDecoder(bytes.NewReader(normalize(data)))
	dec.CharsetReader = func(label string, input io.Reader) (io.Reader, error) {
		// The text is UTF-8 by now (UTF-16 was converted above).
		return input, nil
	}
	var root *Element
	var stack []*Element
	for {
		tok, err := dec.Token()
		if err == io.EOF {
			break
		}
		if err != nil {
			return nil, err
		}
		switch t := tok.(type) {
		case xml.StartElement:
			e := &Element{Tag: name(t.Name)}
			for _, a := range t.Attr {
				if a.Name.Space == "xmlns" || (a.Name.Space == "" && a.Name.Local == "xmlns") {
					continue
				}
				e.Attrib = append(e.Attrib, Attr{name(a.Name), a.Value})
			}
			if len(stack) > 0 {
				parent := stack[len(stack)-1]
				parent.Children = append(parent.Children, e)
			} else if root == nil {
				root = e
			}
			stack = append(stack, e)
		case xml.EndElement:
			stack = stack[:len(stack)-1]
		case xml.CharData:
			if len(stack) == 0 {
				continue
			}
			top := stack[len(stack)-1]
			if n := len(top.Children); n > 0 {
				top.Children[n-1].Tail += string(t)
			} else {
				top.Text += string(t)
			}
		}
	}
	if root == nil {
		return nil, io.ErrUnexpectedEOF
	}
	return root, nil
}
