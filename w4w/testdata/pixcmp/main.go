// Command pixcmp writes what pixbuf makes of a picture, to compare with
// GdkPixbuf (or libjpeg) on the same input:
//
//	go run ./testdata/pixcmp IN.jpg|IN.png OUT.bmp [WxH]
//
// A PNG is decoded with image/png (lossless, so only the scaler is
// compared); a JPEG with pixbuf.LoadJPEG.
package main

import (
	"fmt"
	"image"
	"image/color"
	"image/png"
	"os"
	"strings"

	"win4wine/w4w/internal/pixbuf"
)

func main() {
	if len(os.Args) < 3 {
		fmt.Fprintln(os.Stderr, "usage: pixcmp IN OUT.bmp [WxH]")
		os.Exit(2)
	}
	var img *pixbuf.Image
	var err error
	if strings.HasSuffix(os.Args[1], ".png") {
		img, err = loadPNG(os.Args[1])
	} else {
		img, err = pixbuf.LoadJPEG(os.Args[1])
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	if len(os.Args) > 3 {
		var w, h int
		if _, err := fmt.Sscanf(os.Args[3], "%dx%d", &w, &h); err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(2)
		}
		img = img.Scale(w, h)
	}
	if err := img.SaveBMP(os.Args[2]); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

func loadPNG(path string) (*pixbuf.Image, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	decoded, err := png.Decode(f)
	if err != nil {
		return nil, err
	}
	b := decoded.Bounds()
	img := pixbuf.New(b.Dx(), b.Dy())
	for y := 0; y < img.Height; y++ {
		for x := 0; x < img.Width; x++ {
			c := color.RGBAModel.Convert(decoded.At(b.Min.X+x, b.Min.Y+y)).(color.RGBA)
			p := img.Pix[y*img.Stride+3*x:]
			p[0], p[1], p[2] = c.R, c.G, c.B
		}
	}
	return img, nil
}

var _ image.Image
