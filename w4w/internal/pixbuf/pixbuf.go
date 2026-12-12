// Package pixbuf stands in for the parts of GdkPixbuf that
// xp-explorer/scripts/prefix.py used for the wallpaper:
// Pixbuf.new_from_file of a JPEG, scale_simple with BILINEAR, and savev
// as "bmp". It gives the same pixels:
//
//   - LoadJPEG decodes baseline JPEGs as libjpeg(-turbo) does with
//     GdkPixbuf's settings: the accurate integer IDCT (JDCT_ISLOW), fancy
//     upsampling (GdkPixbuf turns it off only after jpeg_start_decompress,
//     where it no longer applies) and libjpeg's YCbCr tables. Other JPEGs
//     (progressive, CMYK) are decoded by image/jpeg, whose pixels may
//     differ by a few levels.
//   - Scale is gdk-pixbuf's pixops with PIXOPS_INTERP_BILINEAR.
//   - SaveBMP writes what gdk-pixbuf's BMP saver writes: a bottom-up 24-bit
//     BI_RGB bitmap with a 54-byte header.
package pixbuf

import (
	"encoding/binary"
	"os"
)

// Image is an RGB pixbuf without alpha: 3 bytes a pixel, rows of Stride
// bytes, as gdk_pixbuf_new makes them ((width * 3 + 3) & ~3).
type Image struct {
	Width, Height, Stride int
	Pix                   []byte
}

// New is gdk_pixbuf_new(RGB, FALSE, 8, WIDTH, HEIGHT).
func New(width, height int) *Image {
	stride := (width*3 + 3) &^ 3
	return &Image{width, height, stride, make([]byte, stride*height)}
}

// BMP is the file gdk-pixbuf's BMP saver writes for IMG.
func (img *Image) BMP() []byte {
	stride := (img.Width*3 + 3) &^ 3
	size := stride * img.Height
	out := make([]byte, 54+size)
	out[0], out[1] = 'B', 'M'
	le := binary.LittleEndian
	le.PutUint32(out[2:], uint32(size+54))
	le.PutUint32(out[10:], 54)
	le.PutUint32(out[14:], 40)
	le.PutUint32(out[18:], uint32(int32(img.Width)))
	le.PutUint32(out[22:], uint32(int32(img.Height)))
	le.PutUint16(out[26:], 1)
	le.PutUint16(out[28:], 24)
	le.PutUint32(out[34:], uint32(size))
	for y := 0; y < img.Height; y++ {
		src := img.Pix[(img.Height-1-y)*img.Stride:]
		dst := out[54+y*stride:]
		for x := 0; x < img.Width; x++ {
			dst[3*x], dst[3*x+1], dst[3*x+2] = src[3*x+2], src[3*x+1], src[3*x]
		}
	}
	return out
}

// SaveBMP is savev(PATH, 'bmp', [], []).
func (img *Image) SaveBMP(path string) error {
	return os.WriteFile(path, img.BMP(), 0o666)
}
