// Command deccmp prints a file decoded as cp932, cp1252 and UTF-8 (errors
// replaced), one after the other, for comparing textenc with Python:
//
//	go run ./testdata/deccmp FILE > go.txt
//	python3 -c 'import sys; d = open(sys.argv[1], "rb").read()
//	sys.stdout.buffer.write("".join(d.decode(e, "replace") for e in
//	("cp932", "cp1252", "utf-8")).encode("utf-8", "surrogatepass"))' FILE > py.txt
package main

import (
	"os"

	"win4wine/w4w/internal/textenc"
)

func main() {
	data, err := os.ReadFile(os.Args[1])
	if err != nil {
		panic(err)
	}
	os.Stdout.WriteString(textenc.CP932(data) + textenc.CP1252(data) + textenc.UTF8Replace(data))
}
