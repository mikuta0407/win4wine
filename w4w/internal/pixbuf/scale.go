package pixbuf

import "math"

// gdk-pixbuf's pixops (gdk-pixbuf/pixops/pixops.c), for RGB without alpha
// and PIXOPS_INTERP_BILINEAR only. Floating-point steps are written with
// explicit float64 conversions so that no architecture fuses them (Go may
// fuse x*y+z otherwise, C on x86-64 does not).

const (
	subsampleBits = 4
	subsample     = 1 << subsampleBits
	subsampleMask = subsample - 1
	scaleShift    = 16
)

type filterDim struct {
	n       int
	offset  float64
	weights []float64
}

// bilinearWeights is bilinear_magnify_make_weights.
func bilinearWeights(scale float64) filterDim {
	var d filterDim
	if scale > 1.0 {
		d.n = 2
		d.offset = 0.5 * float64(1/scale-1)
	} else {
		d.n = int(math.Ceil(1.0 + 1.0/scale))
	}
	d.weights = make([]float64, 0, subsample*d.n)
	for offset := 0; offset < subsample; offset++ {
		x := float64(offset) / subsample
		if scale > 1.0 {
			for i := 0; i < d.n; i++ {
				v := x
				if i == 0 {
					v = 1 - x
				}
				d.weights = append(d.weights, float64(v/scale)*scale)
			}
			continue
		}
		a := x + 1/scale
		for i := 0; i < d.n; i++ {
			fi := float64(i)
			var w float64
			if fi < x {
				if fi+1 > x {
					w = float64(math.Min(fi+1, a)-x) * scale
				}
			} else if a > fi {
				w = float64(math.Min(fi+1, a)-fi) * scale
			}
			d.weights = append(d.weights, w)
		}
	}
	return d
}

// correctTotal is correct_total with an overall alpha of 1.
func correctTotal(weights []int32, total int32) {
	correction := int32(65536) - total // (int)(0.5 + 65536 * 1.0) - total
	if correction == 0 {
		return
	}
	remaining := correction
	for d, c := int32(1), correction; c != 0 && remaining != 0; d, c = d+1, correction/(d+1) {
		for i := len(weights) - 1; i >= 0 && c != 0 && remaining != 0; i-- {
			if weights[i]+c >= 0 {
				weights[i] += c
				remaining -= c
				if (0 < remaining && remaining < c) || (0 > remaining && remaining > c) {
					c = remaining
				}
			}
		}
	}
}

// filterTable is make_filter_table.
func filterTable(x, y filterDim) []int32 {
	nxy := x.n * y.n
	weights := make([]int32, subsample*subsample*nxy)
	for io := 0; io < subsample; io++ {
		for jo := 0; jo < subsample; jo++ {
			pw := weights[(io*subsample+jo)*nxy : (io*subsample+jo+1)*nxy]
			total := int32(0)
			for i := 0; i < y.n; i++ {
				for j := 0; j < x.n; j++ {
					w := float64(float64(float64(x.weights[jo*x.n+j]*y.weights[io*y.n+i])*1.0)*65536) + 0.5
					total += int32(w)
					pw[x.n*i+j] = int32(w)
				}
			}
			correctTotal(pw, total)
		}
	}
	return weights
}

// processPixel is process_pixel with scale_pixel, for RGB.
func processPixel(weights []int32, nx, ny int, dest []byte, src [][]byte, xStart, srcWidth int) {
	var r, g, b uint32
	for i := 0; i < ny; i++ {
		line := weights[nx*i:]
		for j := 0; j < nx; j++ {
			var q []byte
			switch {
			case xStart+j < 0:
				q = src[i]
			case xStart+j < srcWidth:
				q = src[i][(xStart+j)*3:]
			default:
				q = src[i][(srcWidth-1)*3:]
			}
			ta := 0xff * uint32(line[j])
			r += ta * uint32(q[0])
			g += ta * uint32(q[1])
			b += ta * uint32(q[2])
		}
	}
	dest[0] = byte((r + 0xffffff) >> 24)
	dest[1] = byte((g + 0xffffff) >> 24)
	dest[2] = byte((b + 0xffffff) >> 24)
}

// scaleLine is scale_line for RGB; it returns the pixels written.
func scaleLine(weights []int32, nx, ny int, dest []byte, count int, src [][]byte, xInit, xStep int64) int {
	x := xInit
	nxy := int64(nx * ny)
	for k := 0; k < count; k++ {
		xs := int(x >> scaleShift)
		pw := weights[((x>>(scaleShift-subsampleBits))&subsampleMask)*nxy:]
		var r, g, b uint32
		for i := 0; i < ny; i++ {
			q := src[i][xs*3:]
			line := pw[nx*i:]
			for j := 0; j < nx; j++ {
				ta := uint32(line[j])
				r += ta * uint32(q[3*j])
				g += ta * uint32(q[3*j+1])
				b += ta * uint32(q[3*j+2])
			}
		}
		d := dest[3*k:]
		d[0] = byte((r + 0xffff) >> 16)
		d[1] = byte((g + 0xffff) >> 16)
		d[2] = byte((b + 0xffff) >> 16)
		x += xStep
	}
	return count
}

// scaleLine22 is scale_line_22_33 (its x is a C int).
func scaleLine22(weights []int32, dest []byte, count int, src [][]byte, xInit, xStep int64) int {
	x := int32(xInit)
	for k := 0; k < count; k++ {
		xs := int(x >> scaleShift)
		q0, q1 := src[0][xs*3:], src[1][xs*3:]
		pw := weights[((x>>(scaleShift-subsampleBits))&subsampleMask)*4:]
		w1, w2, w3, w4 := uint32(pw[0]), uint32(pw[1]), uint32(pw[2]), uint32(pw[3])
		r := w1*uint32(q0[0]) + w2*uint32(q0[3]) + w3*uint32(q1[0]) + w4*uint32(q1[3])
		g := w1*uint32(q0[1]) + w2*uint32(q0[4]) + w3*uint32(q1[1]) + w4*uint32(q1[4])
		b := w1*uint32(q0[2]) + w2*uint32(q0[5]) + w3*uint32(q1[2]) + w4*uint32(q1[5])
		d := dest[3*k:]
		d[0] = byte((r + 0x8000) >> 16)
		d[1] = byte((g + 0x8000) >> 16)
		d[2] = byte((b + 0x8000) >> 16)
		x += int32(xStep)
	}
	return count
}

func myDiv(a, b int64) int64 {
	if a > 0 {
		return a / b
	}
	return (a - b + 1) / b
}

// process is pixops_process for the whole destination.
func process(dest *Image, src *Image, scaleX, scaleY float64, fx, fy filterDim) {
	xStep := int64(float64(1<<scaleShift) / scaleX)
	yStep := int64(float64(1<<scaleShift) / scaleY)
	if xStep == 0 || yStep == 0 {
		return
	}
	weights := filterTable(fx, fy)
	lines := make([][]byte, fy.n)
	scaledXOffset := int64(math.Floor(float64(fx.offset * (1 << scaleShift))))
	renderX1 := int64(dest.Width)
	runEndX := ((int64(src.Width) - int64(fx.n) + 1) << scaleShift) - scaledXOffset
	runEndIndex := min(myDiv(runEndX+xStep-1, xStep), renderX1)
	twoByTwo := fx.n == 2 && fy.n == 2
	nxy := int64(fx.n * fy.n)

	y := int64(0)*yStep + int64(math.Floor(float64(fy.offset*(1<<scaleShift))))
	for i := 0; i < dest.Height; i++ {
		yStart := int(y >> scaleShift)
		run := weights[((y>>(scaleShift-subsampleBits))&subsampleMask)*nxy*subsample:]
		out := dest.Pix[i*dest.Stride:]
		outEnd := 3 * dest.Width
		for j := 0; j < fy.n; j++ {
			switch {
			case yStart < 0:
				lines[j] = src.Pix
			case yStart < src.Height:
				lines[j] = src.Pix[src.Stride*yStart:]
			default:
				lines[j] = src.Pix[src.Stride*(src.Height-1):]
			}
			yStart++
		}
		destX := int64(0)
		x := scaledXOffset
		xStart := x >> scaleShift
		pos := 0
		for xStart < 0 && pos < outEnd {
			processPixel(run[((x>>(scaleShift-subsampleBits))&subsampleMask)*nxy:], fx.n, fy.n, out[pos:], lines,
				int(x>>scaleShift), src.Width)
			x += xStep
			xStart = x >> scaleShift
			destX++
			pos += 3
		}
		count := int(runEndIndex*3-int64(pos)) / 3
		if count < 0 {
			count = 0
		}
		if twoByTwo {
			count = scaleLine22(run, out[pos:], count, lines, x, xStep)
		} else {
			count = scaleLine(run, fx.n, fy.n, out[pos:], count, lines, x, xStep)
		}
		destX += int64(count)
		x = destX*xStep + scaledXOffset
		pos += 3 * count
		for pos < outEnd {
			processPixel(run[((x>>(scaleShift-subsampleBits))&subsampleMask)*nxy:], fx.n, fy.n, out[pos:], lines,
				int(x>>scaleShift), src.Width)
			x += xStep
			destX++
			pos += 3
		}
		y += yStep
	}
}

// scaleReal is _pixops_scale_real with PIXOPS_INTERP_BILINEAR.
func scaleReal(dest, src *Image, scaleX, scaleY float64) {
	if scaleX == 0 || scaleY == 0 {
		return
	}
	nx := int(math.Ceil(1/scaleX + 1))
	ny := int(math.Ceil(1/scaleY + 1))
	if nx*ny > 1000 {
		// prescale: the whole image to sqrt of the scale first.
		px, py := math.Sqrt(scaleX), math.Sqrt(scaleY)
		tmp := New(int(math.RoundToEven(float64(src.Width)*px)), int(math.RoundToEven(float64(src.Height)*py)))
		scaleReal(tmp, src, px, py)
		src, scaleX, scaleY = tmp, scaleX/px, scaleY/py
	}
	process(dest, src, scaleX, scaleY, bilinearWeights(scaleX), bilinearWeights(scaleY))
}

// Scale is gdk_pixbuf_scale_simple(IMG, WIDTH, HEIGHT, GDK_INTERP_BILINEAR).
func (img *Image) Scale(width, height int) *Image {
	if width == img.Width && height == img.Height {
		out := &Image{img.Width, img.Height, img.Stride, append([]byte(nil), img.Pix...)}
		return out
	}
	dest := New(width, height)
	scaleReal(dest, img, float64(width)/float64(img.Width), float64(height)/float64(img.Height))
	return dest
}
