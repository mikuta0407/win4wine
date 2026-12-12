package pixbuf

import (
	"bytes"
	"errors"
	"image/color"
	"image/jpeg"
	"os"
)

// LoadJPEG is GdkPixbuf.Pixbuf.new_from_file of a JPEG file.
func LoadJPEG(path string) (*Image, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	return DecodeJPEG(data)
}

// errUnsupported sends a JPEG to image/jpeg.
var errUnsupported = errors.New("unsupported JPEG")

// DecodeJPEG decodes DATA as libjpeg does for GdkPixbuf, or with image/jpeg
// when the JPEG is not a baseline (or extended Huffman sequential) one of
// one or three components.
func DecodeJPEG(data []byte) (*Image, error) {
	img, err := decodeSequential(data)
	if err == nil {
		return img, nil
	}
	decoded, err2 := jpeg.Decode(bytes.NewReader(data))
	if err2 != nil {
		if err != errUnsupported {
			return nil, err
		}
		return nil, err2
	}
	b := decoded.Bounds()
	out := New(b.Dx(), b.Dy())
	for y := 0; y < out.Height; y++ {
		for x := 0; x < out.Width; x++ {
			c := color.RGBAModel.Convert(decoded.At(b.Min.X+x, b.Min.Y+y)).(color.RGBA)
			p := out.Pix[y*out.Stride+3*x:]
			p[0], p[1], p[2] = c.R, c.G, c.B
		}
	}
	return out, nil
}

// zigzag is the natural position of each coefficient in zigzag order.
var zigzag = [64]int{
	0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
	12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
	58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
}

type huffman struct {
	// maxcode[l] is the largest code of length l (-1: none), valptr[l]
	// the index in vals of its first code, mincode[l] its first code.
	mincode, maxcode [18]int32
	valptr           [17]int32
	vals             []byte
	defined          bool
}

func newHuffman(counts [16]byte, vals []byte) *huffman {
	h := &huffman{vals: vals, defined: true}
	code, k := int32(0), int32(0)
	for l := 1; l <= 16; l++ {
		n := int32(counts[l-1])
		if n == 0 {
			h.maxcode[l] = -1
		} else {
			h.valptr[l] = k
			h.mincode[l] = code
			code += n
			k += n
			h.maxcode[l] = code - 1
		}
		code <<= 1
	}
	h.maxcode[17] = 0x7fffffff
	return h
}

type component struct {
	id, h, v, tq int
	quant        [64]int32
	latched      bool
	bw, bh       int     // blocks across and down (whole MCUs)
	coef         []int16 // bw*bh blocks of 64, natural order
	dc, ac       int
	pred         int32
}

type bitReader struct {
	data  []byte
	pos   int
	acc   uint32
	n     uint
	ended bool // a marker was reached: zeros follow, as libjpeg inserts
}

func (r *bitReader) fill() {
	for r.n <= 24 {
		var b byte
		if !r.ended && r.pos < len(r.data) {
			b = r.data[r.pos]
			if b == 0xff {
				next := byte(0)
				if r.pos+1 < len(r.data) {
					next = r.data[r.pos+1]
				}
				if next == 0 {
					r.pos += 2
				} else {
					r.ended = true
					b = 0
				}
			} else {
				r.pos++
			}
		} else {
			r.ended = true
		}
		r.acc |= uint32(b) << (24 - r.n)
		r.n += 8
	}
}

func (r *bitReader) bits(n uint) int32 {
	if n == 0 {
		return 0
	}
	r.fill()
	v := int32(r.acc >> (32 - n))
	r.acc <<= n
	r.n -= n
	return v
}

func (r *bitReader) decode(h *huffman) (byte, error) {
	r.fill()
	code := int32(0)
	for l := 1; l <= 16; l++ {
		code = code<<1 | int32(r.acc>>31)
		r.acc <<= 1
		r.n--
		if code <= h.maxcode[l] {
			i := h.valptr[l] + code - h.mincode[l]
			if int(i) >= len(h.vals) {
				return 0, errUnsupported
			}
			return h.vals[i], nil
		}
	}
	return 0, errUnsupported
}

// extend is HUFF_EXTEND.
func extend(v int32, s uint) int32 {
	if s > 0 && v < 1<<(s-1) {
		return v - (1 << s) + 1
	}
	return v
}

// restart drops the bits before a restart marker and the marker.
func (r *bitReader) restart() {
	r.acc, r.n = 0, 0
	for r.pos+1 < len(r.data) {
		if r.data[r.pos] == 0xff && r.data[r.pos+1] >= 0xd0 && r.data[r.pos+1] <= 0xd7 {
			r.pos += 2
			break
		}
		if r.data[r.pos] == 0xff && r.data[r.pos+1] != 0 && r.data[r.pos+1] != 0xff {
			break // another marker: libjpeg resyncs; carry on with zeros
		}
		r.pos++
	}
	r.ended = false
}

func decodeSequential(data []byte) (*Image, error) {
	if len(data) < 4 || data[0] != 0xff || data[1] != 0xd8 {
		return nil, errUnsupported
	}
	var (
		qt                 [4][64]int32
		dcTables, acTables [4]*huffman
		comps              []*component
		width, height      int
		hmax, vmax         = 1, 1
		restartInterval    int
		sawJFIF, sawAdobe  bool
		adobeTransform     byte
		frame              bool
		mcusx, mcusy       int
	)
	pos := 2
	for {
		for pos < len(data) && data[pos] != 0xff {
			pos++
		}
		for pos < len(data) && data[pos] == 0xff {
			pos++
		}
		if pos >= len(data) {
			return nil, errUnsupported
		}
		marker := data[pos]
		pos++
		if marker == 0xd9 {
			break
		}
		if marker >= 0xd0 && marker <= 0xd7 || marker == 0x01 {
			continue
		}
		if pos+2 > len(data) {
			return nil, errUnsupported
		}
		length := int(data[pos])<<8 | int(data[pos+1])
		if length < 2 || pos+length > len(data) {
			return nil, errUnsupported
		}
		seg := data[pos+2 : pos+length]
		pos += length
		switch marker {
		case 0xc0, 0xc1:
			if frame || len(seg) < 6 || seg[0] != 8 {
				return nil, errUnsupported
			}
			frame = true
			height = int(seg[1])<<8 | int(seg[2])
			width = int(seg[3])<<8 | int(seg[4])
			n := int(seg[5])
			if (n != 1 && n != 3) || len(seg) < 6+3*n || width == 0 || height == 0 {
				return nil, errUnsupported
			}
			for i := 0; i < n; i++ {
				c := &component{id: int(seg[6+3*i]), h: int(seg[7+3*i] >> 4), v: int(seg[7+3*i] & 15),
					tq: int(seg[8+3*i] & 3)}
				if c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4 {
					return nil, errUnsupported
				}
				hmax, vmax = max(hmax, c.h), max(vmax, c.v)
				comps = append(comps, c)
			}
			mcusx = (width + 8*hmax - 1) / (8 * hmax)
			mcusy = (height + 8*vmax - 1) / (8 * vmax)
			for _, c := range comps {
				c.bw, c.bh = mcusx*c.h, mcusy*c.v
				c.coef = make([]int16, c.bw*c.bh*64)
			}
		case 0xc2, 0xc3, 0xc5, 0xc6, 0xc7, 0xc9, 0xca, 0xcb, 0xcd, 0xce, 0xcf:
			return nil, errUnsupported
		case 0xc4:
			for len(seg) > 0 {
				if len(seg) < 17 {
					return nil, errUnsupported
				}
				class, id := seg[0]>>4, seg[0]&15
				var counts [16]byte
				copy(counts[:], seg[1:17])
				total := 0
				for _, c := range counts {
					total += int(c)
				}
				if class > 1 || id > 3 || len(seg) < 17+total || total > 256 {
					return nil, errUnsupported
				}
				h := newHuffman(counts, append([]byte(nil), seg[17:17+total]...))
				if class == 0 {
					dcTables[id] = h
				} else {
					acTables[id] = h
				}
				seg = seg[17+total:]
			}
		case 0xdb:
			for len(seg) > 0 {
				p, id := seg[0]>>4, seg[0]&15
				if id > 3 || p > 1 {
					return nil, errUnsupported
				}
				size := 64 * (1 + int(p))
				if len(seg) < 1+size {
					return nil, errUnsupported
				}
				for i := 0; i < 64; i++ {
					if p == 0 {
						qt[id][zigzag[i]] = int32(seg[1+i])
					} else {
						qt[id][zigzag[i]] = int32(seg[1+2*i])<<8 | int32(seg[2+2*i])
					}
				}
				seg = seg[1+size:]
			}
		case 0xdd:
			if len(seg) < 2 {
				return nil, errUnsupported
			}
			restartInterval = int(seg[0])<<8 | int(seg[1])
		case 0xe0:
			if len(seg) >= 5 && string(seg[:5]) == "JFIF\x00" {
				sawJFIF = true
			}
		case 0xee:
			if len(seg) >= 12 && string(seg[:5]) == "Adobe" {
				sawAdobe = true
				adobeTransform = seg[11]
			}
		case 0xda:
			if !frame || len(seg) < 1 {
				return nil, errUnsupported
			}
			n := int(seg[0])
			if n < 1 || len(seg) < 1+2*n+3 {
				return nil, errUnsupported
			}
			var scan []*component
			for i := 0; i < n; i++ {
				var c *component
				for _, k := range comps {
					if k.id == int(seg[1+2*i]) {
						c = k
					}
				}
				if c == nil {
					return nil, errUnsupported
				}
				c.dc, c.ac = int(seg[2+2*i]>>4), int(seg[2+2*i]&15)
				if c.dc > 3 || c.ac > 3 || dcTables[c.dc] == nil || acTables[c.ac] == nil {
					return nil, errUnsupported
				}
				if !c.latched {
					c.quant, c.latched = qt[c.tq], true
				}
				scan = append(scan, c)
			}
			ss, se := seg[1+2*n], seg[2+2*n]
			if ss != 0 || se != 63 {
				return nil, errUnsupported
			}
			end, err := decodeScan(data, pos, scan, width, height, hmax, vmax, mcusx, mcusy,
				restartInterval, &dcTables, &acTables)
			if err != nil {
				return nil, err
			}
			pos = end
		}
	}
	if !frame {
		return nil, errUnsupported
	}
	// libjpeg's default_decompress_parms: JFIF is YCbCr; Adobe's transform
	// 0 is RGB; without either, component IDs R, G, B are RGB.
	rgb := false
	if len(comps) == 3 && !sawJFIF {
		if sawAdobe {
			rgb = adobeTransform == 0
		} else {
			rgb = comps[0].id == 'R' && comps[1].id == 'G' && comps[2].id == 'B'
		}
	}
	return reconstruct(comps, width, height, hmax, vmax, rgb)
}

func decodeScan(data []byte, pos int, scan []*component, width, height, hmax, vmax, mcusx, mcusy,
	restartInterval int, dcTables, acTables *[4]*huffman) (int, error) {
	r := &bitReader{data: data, pos: pos}
	for _, c := range scan {
		c.pred = 0
	}
	block := func(c *component, bx, by int) error {
		dc, ac := dcTables[c.dc], acTables[c.ac]
		coef := c.coef[(by*c.bw+bx)*64:]
		s, err := r.decode(dc)
		if err != nil {
			return err
		}
		if s > 16 {
			return errUnsupported
		}
		diff := extend(r.bits(uint(s)), uint(s))
		c.pred += diff
		coef[0] = int16(c.pred)
		for k := 1; k < 64; {
			rs, err := r.decode(ac)
			if err != nil {
				return err
			}
			run, size := int(rs>>4), uint(rs&15)
			if size == 0 {
				if run != 15 {
					break
				}
				k += 16
				continue
			}
			k += run
			if k > 63 {
				return errUnsupported
			}
			coef[zigzag[k]] = int16(extend(r.bits(size), size))
			k++
		}
		return nil
	}
	count := 0
	if len(scan) == 1 {
		c := scan[0]
		cw := (width*c.h + hmax - 1) / hmax
		ch := (height*c.v + vmax - 1) / vmax
		bx, by := (cw+7)/8, (ch+7)/8
		for y := 0; y < by; y++ {
			for x := 0; x < bx; x++ {
				if restartInterval > 0 && count > 0 && count%restartInterval == 0 {
					r.restart()
					c.pred = 0
				}
				if err := block(c, x, y); err != nil {
					return 0, err
				}
				count++
			}
		}
	} else {
		for my := 0; my < mcusy; my++ {
			for mx := 0; mx < mcusx; mx++ {
				if restartInterval > 0 && count > 0 && count%restartInterval == 0 {
					r.restart()
					for _, c := range scan {
						c.pred = 0
					}
				}
				for _, c := range scan {
					for v := 0; v < c.v; v++ {
						for h := 0; h < c.h; h++ {
							if err := block(c, mx*c.h+h, my*c.v+v); err != nil {
								return 0, err
							}
						}
					}
				}
				count++
			}
		}
	}
	// The next marker.
	end := r.pos
	for end+1 < len(data) && !(data[end] == 0xff && data[end+1] != 0 && !(data[end+1] >= 0xd0 && data[end+1] <= 0xd7)) {
		end++
	}
	return end, nil
}

const (
	constBits = 13
	pass1Bits = 2
)

func descale(x int64, n uint) int64 { return (x + 1<<(n-1)) >> n }

// rangeLimit is libjpeg's post-IDCT range limit of a masked value.
func rangeLimit(x int64) byte {
	v := int(x & 1023)
	if v >= 512 {
		v -= 1024
	}
	v += 128
	if v < 0 {
		return 0
	}
	if v > 255 {
		return 255
	}
	return byte(v)
}

// idct is jpeg_idct_islow: COEF (natural order) and QUANT to 8x8 samples
// at OUT with STRIDE.
func idct(coef []int16, quant *[64]int32, out []byte, stride int) {
	var ws [64]int64
	for col := 0; col < 8; col++ {
		in := func(row int) int64 { return int64(coef[row*8+col]) * int64(quant[row*8+col]) }
		if coef[8+col] == 0 && coef[16+col] == 0 && coef[24+col] == 0 && coef[32+col] == 0 &&
			coef[40+col] == 0 && coef[48+col] == 0 && coef[56+col] == 0 {
			dc := in(0) << pass1Bits
			for row := 0; row < 8; row++ {
				ws[row*8+col] = int64(int32(dc))
			}
			continue
		}
		z2, z3 := in(2), in(6)
		z1 := (z2 + z3) * 4433
		tmp2 := z1 + z3*-15137
		tmp3 := z1 + z2*6270
		z2, z3 = in(0), in(4)
		tmp0 := (z2 + z3) << constBits
		tmp1 := (z2 - z3) << constBits
		tmp10, tmp13 := tmp0+tmp3, tmp0-tmp3
		tmp11, tmp12 := tmp1+tmp2, tmp1-tmp2
		tmp0, tmp1, tmp2, tmp3 = in(7), in(5), in(3), in(1)
		z1, z2, z3 = tmp0+tmp3, tmp1+tmp2, tmp0+tmp2
		z4 := tmp1 + tmp3
		z5 := (z3 + z4) * 9633
		tmp0 *= 2446
		tmp1 *= 16819
		tmp2 *= 25172
		tmp3 *= 12299
		z1 *= -7373
		z2 *= -20995
		z3 *= -16069
		z4 *= -3196
		z3 += z5
		z4 += z5
		tmp0 += z1 + z3
		tmp1 += z2 + z4
		tmp2 += z2 + z3
		tmp3 += z1 + z4
		const n = constBits - pass1Bits
		ws[0*8+col] = int64(int32(descale(tmp10+tmp3, n)))
		ws[7*8+col] = int64(int32(descale(tmp10-tmp3, n)))
		ws[1*8+col] = int64(int32(descale(tmp11+tmp2, n)))
		ws[6*8+col] = int64(int32(descale(tmp11-tmp2, n)))
		ws[2*8+col] = int64(int32(descale(tmp12+tmp1, n)))
		ws[5*8+col] = int64(int32(descale(tmp12-tmp1, n)))
		ws[3*8+col] = int64(int32(descale(tmp13+tmp0, n)))
		ws[4*8+col] = int64(int32(descale(tmp13-tmp0, n)))
	}
	for row := 0; row < 8; row++ {
		w := ws[row*8 : row*8+8]
		o := out[row*stride : row*stride+8]
		if w[1] == 0 && w[2] == 0 && w[3] == 0 && w[4] == 0 && w[5] == 0 && w[6] == 0 && w[7] == 0 {
			v := rangeLimit(descale(w[0], pass1Bits+3))
			for i := range o {
				o[i] = v
			}
			continue
		}
		z2, z3 := w[2], w[6]
		z1 := (z2 + z3) * 4433
		tmp2 := z1 + z3*-15137
		tmp3 := z1 + z2*6270
		tmp0 := (w[0] + w[4]) << constBits
		tmp1 := (w[0] - w[4]) << constBits
		tmp10, tmp13 := tmp0+tmp3, tmp0-tmp3
		tmp11, tmp12 := tmp1+tmp2, tmp1-tmp2
		tmp0, tmp1, tmp2, tmp3 = w[7], w[5], w[3], w[1]
		z1, z2, z3 = tmp0+tmp3, tmp1+tmp2, tmp0+tmp2
		z4 := tmp1 + tmp3
		z5 := (z3 + z4) * 9633
		tmp0 *= 2446
		tmp1 *= 16819
		tmp2 *= 25172
		tmp3 *= 12299
		z1 *= -7373
		z2 *= -20995
		z3 *= -16069
		z4 *= -3196
		z3 += z5
		z4 += z5
		tmp0 += z1 + z3
		tmp1 += z2 + z4
		tmp2 += z2 + z3
		tmp3 += z1 + z4
		const n = constBits + pass1Bits + 3
		o[0] = rangeLimit(descale(tmp10+tmp3, n))
		o[7] = rangeLimit(descale(tmp10-tmp3, n))
		o[1] = rangeLimit(descale(tmp11+tmp2, n))
		o[6] = rangeLimit(descale(tmp11-tmp2, n))
		o[2] = rangeLimit(descale(tmp12+tmp1, n))
		o[5] = rangeLimit(descale(tmp12-tmp1, n))
		o[3] = rangeLimit(descale(tmp13+tmp0, n))
		o[4] = rangeLimit(descale(tmp13-tmp0, n))
	}
}

// plane is one component's samples after the IDCT.
type plane struct {
	pix    []byte
	stride int
	w, h   int // downsampled_width and downsampled_height
}

func (p *plane) at(x, y int) int32 {
	x = min(max(x, 0), p.w-1)
	y = min(max(y, 0), p.h-1)
	return int32(p.pix[y*p.stride+x])
}

// upsample is the component's samples at full size (WIDTH x HEIGHT), as
// jdsample.c's methods make them.
func upsample(p *plane, c *component, width, height, hmax, vmax int) []byte {
	out := make([]byte, width*height)
	hx, vx := hmax/c.h, vmax/c.v
	switch {
	case hx == 1 && vx == 1:
		for y := 0; y < height; y++ {
			copy(out[y*width:(y+1)*width], p.pix[y*p.stride:])
		}
	case hx == 2 && vx == 1 && p.w > 2:
		for y := 0; y < height; y++ {
			for x := 0; x < width; x++ {
				k := x / 2
				near := p.at(k, y) * 3
				if x%2 == 0 {
					out[y*width+x] = byte((near + p.at(k-1, y) + 1) >> 2)
				} else {
					out[y*width+x] = byte((near + p.at(k+1, y) + 2) >> 2)
				}
			}
		}
	case hx == 1 && vx == 2:
		for y := 0; y < height; y++ {
			r := y / 2
			far, bias := r-1, int32(1)
			if y%2 == 1 {
				far, bias = r+1, 2
			}
			for x := 0; x < width; x++ {
				out[y*width+x] = byte((p.at(x, r)*3 + p.at(x, far) + bias) >> 2)
			}
		}
	case hx == 2 && vx == 2 && p.w > 2:
		for y := 0; y < height; y++ {
			r := y / 2
			far := r - 1
			if y%2 == 1 {
				far = r + 1
			}
			sum := func(k int) int32 { return p.at(k, r)*3 + p.at(k, far) }
			for x := 0; x < width; x++ {
				k := x / 2
				if x%2 == 0 {
					out[y*width+x] = byte((sum(k)*3 + sum(k-1) + 8) >> 4)
				} else {
					out[y*width+x] = byte((sum(k)*3 + sum(k+1) + 7) >> 4)
				}
			}
		}
	default:
		if hmax%c.h != 0 || vmax%c.v != 0 {
			return nil
		}
		for y := 0; y < height; y++ {
			for x := 0; x < width; x++ {
				out[y*width+x] = p.pix[(y/vx)*p.stride+x/hx]
			}
		}
	}
	return out
}

// YCbCr to RGB, as jdcolor.c's tables.
var crR, cbB [256]int32
var crG, cbG [256]int64

func init() {
	fix := func(x float64) int64 { return int64(x*65536 + 0.5) }
	for i := 0; i < 256; i++ {
		x := int64(i - 128)
		crR[i] = int32((fix(1.40200)*x + 1<<15) >> 16)
		cbB[i] = int32((fix(1.77200)*x + 1<<15) >> 16)
		crG[i] = -fix(0.71414) * x
		cbG[i] = -fix(0.34414)*x + 1<<15
	}
}

func clamp(v int32) byte {
	if v < 0 {
		return 0
	}
	if v > 255 {
		return 255
	}
	return byte(v)
}

func reconstruct(comps []*component, width, height, hmax, vmax int, rgb bool) (*Image, error) {
	full := make([][]byte, len(comps))
	for i, c := range comps {
		p := &plane{pix: make([]byte, c.bw*8*c.bh*8), stride: c.bw * 8,
			w: (width*c.h + hmax - 1) / hmax, h: (height*c.v + vmax - 1) / vmax}
		for by := 0; by < c.bh; by++ {
			for bx := 0; bx < c.bw; bx++ {
				idct(c.coef[(by*c.bw+bx)*64:], &c.quant, p.pix[by*8*p.stride+bx*8:], p.stride)
			}
		}
		full[i] = upsample(p, c, width, height, hmax, vmax)
		if full[i] == nil {
			return nil, errUnsupported
		}
	}
	img := New(width, height)
	for y := 0; y < height; y++ {
		for x := 0; x < width; x++ {
			o := img.Pix[y*img.Stride+3*x:]
			i := y*width + x
			switch {
			case len(comps) == 1:
				o[0], o[1], o[2] = full[0][i], full[0][i], full[0][i]
			case rgb:
				o[0], o[1], o[2] = full[0][i], full[1][i], full[2][i]
			default:
				yy, cb, cr := int32(full[0][i]), full[1][i], full[2][i]
				o[0] = clamp(yy + crR[cr])
				o[1] = clamp(yy + int32((cbG[cb]+crG[cr])>>16))
				o[2] = clamp(yy + cbB[cb])
			}
		}
	}
	return img, nil
}
