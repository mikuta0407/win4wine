// Package jsonfile reads and writes the JSON files of the prefixes, the
// extracted media and the session.
package jsonfile

import (
	"bytes"
	"encoding/json"
	"fmt"
	"os"
)

// Object is a JSON object. Files have its keys in alphabetical order.
type Object = map[string]any

// Load reads the file at PATH into a T.
func Load[T any](path string) (value T, err error) {
	data, err := os.ReadFile(path)
	if err == nil {
		err = json.Unmarshal(data, &value)
	}
	if err != nil {
		return value, fmt.Errorf("%s: %w", path, err)
	}
	return value, nil
}

// Read is the object in the file at PATH, which must be there.
func Read(path string) Object {
	o, err := Load[Object](path)
	if err != nil {
		panic(err)
	}
	return o
}

// Text is V as a file has it.
func Text(v any) string {
	var b bytes.Buffer
	e := json.NewEncoder(&b)
	e.SetEscapeHTML(false)
	e.SetIndent("", "  ")
	if err := e.Encode(v); err != nil {
		panic(err)
	}
	return b.String()
}

// Show is V as text: a string as it is, and other values as JSON.
func Show(v any) string {
	if s, ok := v.(string); ok {
		return s
	}
	data, err := json.Marshal(v)
	if err != nil {
		panic(err)
	}
	return string(data)
}

// String is O's string of the name KEY, which must be there.
func String(o Object, key string) string {
	s, ok := o[key].(string)
	if !ok {
		panic(fmt.Errorf("no string %q in the JSON object", key))
	}
	return s
}

// StringOr is String, or FALLBACK when O has no KEY, or null.
func StringOr(o Object, key, fallback string) string {
	if o[key] == nil {
		return fallback
	}
	return String(o, key)
}
