// --------------------------------------------------------------------
// Bitmaps
// --------------------------------------------------------------------
/*

	This file is part of the extensible drawing editor Ipe.
	Copyright (c) 1993-2026 Otfried Cheong

	Ipe is free software; you can redistribute it and/or modify it
	under the terms of the GNU General Public License as published by
	the Free Software Foundation; either version 3 of the License, or
	(at your option) any later version.

	As a special exception, you have permission to link Ipe with the
	CGAL library and distribute executables, as long as you follow the
	requirements of the Gnu General Public License in regard to all of
	the software in the executable aside from CGAL.

	Ipe is distributed in the hope that it will be useful, but WITHOUT
	ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
	or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public
	License for more details.

	You should have received a copy of the GNU General Public License
	along with Ipe; if not, you can find it at
	"http://www.gnu.org/copyleft/gpl.html", or write to the Free
	Software Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.

*/

#include "ipebitmap.h"
#include "ipeutils.h"
#include <cstring>
#include <limits>
#include <zlib.h>

using namespace ipe;

extern bool dctDecode(Buffer dctData, Buffer pixelData);

// --------------------------------------------------------------------

/*! \class ipe::Bitmap
  \ingroup base
  \brief A bitmap.

  Bitmaps are explicitely shared using reference-counting.  Copying is
  cheap, so Bitmap objects are meant to be passed by value.

  The bitmap provides a slot for short-term storage of an "object
  number".  The PDF embedder, for instance, sets it to the PDF object
  number when embedding the bitmap, and can reuse it when "drawing"
  the bitmap.
*/

//! Default constructor constructs null bitmap.
Bitmap::Bitmap() { iImp = nullptr; }

//! Create from XML stream.
Bitmap::Bitmap(const XmlAttributes & attr, String pcdata) {
    auto lengths = init(attr);
    int length = lengths.first;
    if (length == 0) length = height() * width() * (isGray() ? 1 : 3);
    int alphaLength = lengths.second;
    // decode data
    iImp->iData = Buffer(length);
    char * p = iImp->iData.data();
    Buffer alpha;
    char * q = nullptr;
    if (alphaLength > 0) {
	alpha = Buffer(alphaLength);
	q = alpha.data();
    }
    if (attr["encoding"] == "base64") {
	Buffer dbuffer(pcdata.data(), pcdata.size());
	BufferSource source(dbuffer);
	Base64Source b64source(source);
	while (length-- > 0) *p++ = b64source.getChar();
	while (alphaLength-- > 0) *q++ = b64source.getChar();
    } else {
	Lex datalex(pcdata);
	while (length-- > 0) *p++ = char(datalex.getHexByte());
	while (alphaLength-- > 0) *q++ = char(datalex.getHexByte());
    }
    unpack(alpha);
    computeChecksum();
    analyze();
}

//! Create from XML using external raw data
Bitmap::Bitmap(const XmlAttributes & attr, Buffer data, Buffer alpha) {
    init(attr);
    iImp->iData = data;
    unpack(alpha);
    computeChecksum();
    analyze();
}

std::pair<int, int> Bitmap::init(const XmlAttributes & attr) {
    iImp = new Imp;
    iImp->iRefCount = 1;
    iImp->iFlags = 0;
    iImp->iColorKey = -1;
    iImp->iPixelsComputed = false;
    iImp->iObjNum = -1;
    iImp->iWidth = Lex(attr["width"]).getInt();
    iImp->iHeight = Lex(attr["height"]).getInt();
    int length = Lex(attr["length"]).getInt();
    int alphaLength = Lex(attr["alphaLength"]).getInt();
    assert(iImp->iWidth > 0 && iImp->iHeight > 0);
    String cs = attr["ColorSpace"];
    if (cs.right(5) == "Alpha") {
	iImp->iFlags |= EAlpha;
	cs = cs.left(cs.size() - 5);
    }
    if (cs.empty() || cs == "DeviceRGB") iImp->iFlags |= ERGB;
    String fi = attr["Filter"];
    if (fi == "DCTDecode")
	iImp->iFlags |= EDCT;
    else if (fi == "FlateDecode")
	iImp->iFlags |= EInflate;
    String cc;
    if (!isJpeg() && attr.has("ColorKey", cc)) iImp->iColorKey = Lex(cc).getHexNumber();
    return std::make_pair(length, alphaLength);
}

//! Create a new image from given image data.
/*! If you already have data in native-endian ARGB32 without premultiplication,
  pass it with flag ENative.
  Otherwise pass a byte stream and set ERGB and EAlpha correctly:
  EAlpha: each pixel starts with one byte of alpha channel,
  ERGB: each pixel has three bytes of R, G, B, in this order,
  otherwise each pixel has one byte of gray value. */
Bitmap::Bitmap(int width, int height, uint32_t flags, Buffer data) {
    iImp = new Imp;
    iImp->iRefCount = 1;
    iImp->iFlags = flags;
    iImp->iColorKey = -1;
    iImp->iObjNum = -1;
    iImp->iWidth = width;
    iImp->iHeight = height;
    iImp->iData = data;
    iImp->iPixelsComputed = false;
    assert(iImp->iWidth > 0 && iImp->iHeight > 0);
    unpack(Buffer());
    computeChecksum();
    analyze();
}

//! Take care of inflating, converting grayscale to rgb, and merging the alpha channel
void Bitmap::unpack(Buffer alphaChannel) {
    if (isJpeg() || iImp->iFlags & ENative) return;
    int npixels = width() * height();
    if (iImp->iFlags & EInflate) {
	// inflate data
	int components = isGray() ? 1 : 3;
	if (hasAlpha() && alphaChannel.size() == 0) components += 1;
	uLongf inflatedSize = npixels * components;
	Buffer inflated(inflatedSize);
	assert(uncompress((Bytef *)inflated.data(), &inflatedSize,
			  (const Bytef *)iImp->iData.data(), iImp->iData.size())
	       == Z_OK);
	iImp->iData = inflated;
	if (alphaChannel.size() > 0) {
	    inflatedSize = npixels;
	    Buffer inflatedAlpha(inflatedSize);
	    assert(uncompress((Bytef *)inflatedAlpha.data(), &inflatedSize,
			      (const Bytef *)alphaChannel.data(), alphaChannel.size())
		   == Z_OK);
	    alphaChannel = inflatedAlpha;
	}
    }
    // convert data to ARGB32 format
    bool alphaInMain = hasAlpha() && alphaChannel.size() == 0;
    Buffer pixels(npixels * sizeof(uint32_t));
    const char * p = iImp->iData.data();
    uint32_t * q = (uint32_t *)pixels.data();
    uint32_t * fin = q + npixels;
    if (!isGray()) {
	while (q < fin) {
	    uint8_t alpha = (alphaInMain ? uint8_t(*p++) : 0xff);
	    uint8_t r = uint8_t(*p++);
	    uint8_t g = uint8_t(*p++);
	    uint8_t b = uint8_t(*p++);
	    uint32_t pixel = (alpha << 24) | (r << 16) | (g << 8) | b;
	    *q++ = pixel;
	}
    } else {
	while (q < fin) {
	    uint8_t alpha = (alphaInMain ? uint8_t(*p++) : 0xff);
	    uint8_t r = uint8_t(*p++);
	    *q++ = (alpha << 24) | (r << 16) | (r << 8) | r;
	}
    }
    // merge separate alpha channel
    if (hasAlpha() && alphaChannel.size() > 0) {
	q = (uint32_t *)pixels.data();
	p = alphaChannel.data();
	uint32_t pixel;
	while (q < fin) {
	    pixel = *q;
	    pixel = (pixel & 0x00ffffff) | (*p++ << 24);
	    *q++ = pixel;
	}
    }
    if (iImp->iColorKey >= 0) {
	uint32_t colorKey = (iImp->iColorKey | 0xff000000);
	q = (uint32_t *)pixels.data();
	while (q < fin) {
	    if (*q == colorKey) *q = iImp->iColorKey;
	    ++q;
	}
    }
    iImp->iData = pixels;
}

//! Determine if bitmap has alpha channel, colorkey, rgb values (does nothing for JPG).
void Bitmap::analyze() {
    iImp->iColorKey = -1;
    iImp->iFlags &= EDCT | ERGB; // clear all other flags, we recompute them
    if (isJpeg()) return;
    iImp->iFlags &= EDCT; // ERGB will also be recomputed
    const uint32_t * q = (const uint32_t *)iImp->iData.data();
    const uint32_t * fin = q + width() * height();
    uint32_t pixel, gray;
    while (q < fin) {
	pixel = *q++ & 0x00ffffff;
	gray = (pixel & 0xff);
	gray |= (gray << 8) | (gray << 16);
	if (pixel != gray) {
	    iImp->iFlags |= ERGB;
	    break;
	}
    }
    int candidate = -1, color;
    uint32_t alpha;
    q = (const uint32_t *)iImp->iData.data();
    while (q < fin) {
	pixel = *q++;
	alpha = pixel & 0xff000000;
	color = pixel & 0x00ffffff;
	if (alpha != 0 && alpha != 0xff000000) {
	    iImp->iFlags |= EAlpha;
	    return;
	}
	if (alpha == 0) { // transparent color found
	    if (candidate < 0)
		candidate = color;
	    else if (candidate != color) { // two different transparent colors
		iImp->iFlags |= EAlpha;
		return;
	    }
	} else if (color == candidate) { // opaque copy of candidate found
	    iImp->iFlags |= EAlpha;
	    return;
	}
    }
    iImp->iColorKey = candidate;
}

//! Copy constructor.
/*! Since Bitmaps are reference counted, this is very fast. */
Bitmap::Bitmap(const Bitmap & rhs) {
    iImp = rhs.iImp;
    if (iImp) iImp->iRefCount++;
}

//! Destructor.
Bitmap::~Bitmap() {
    if (iImp && --iImp->iRefCount == 0) { delete iImp; }
}

//! Assignment operator (takes care of reference counting).
/*! Very fast. */
Bitmap & Bitmap::operator=(const Bitmap & rhs) {
    if (this != &rhs) {
	if (iImp && --iImp->iRefCount == 0) delete iImp;
	iImp = rhs.iImp;
	if (iImp) iImp->iRefCount++;
    }
    return *this;
}

//! Save bitmap in XML stream.
void Bitmap::saveAsXml(Stream & stream, String id, int pdfObjNum) const {
    assert(iImp);
    stream << "<bitmap" << " id=\"";
    stream.putXmlString(id);
    stream << "\"" << " width=\"" << width() << "\"" << " height=\"" << height() << "\""
	   << " ColorSpace=\"Device";
    if (isGray())
	stream << "Gray";
    else
	stream << "RGB";
    if (hasAlpha()) stream << "Alpha";
    stream << "\"";
    if (isJpeg())
	stream << " Filter=\"DCTDecode\"";
    else
	stream << " Filter=\"FlateDecode\"";

    if (colorKey() >= 0) {
	char buf[10];
	snprintf(buf, sizeof(buf), "%x", colorKey());
	stream << " ColorKey=\"" << buf << "\"";
    }

    if (pdfObjNum >= 0) {
	stream << " pdfObject=\"" << pdfObjNum;
	if (hasAlpha()) stream << " " << pdfObjNum - 1;
	stream << "\"/>\n";
    } else {
	// save data
	auto data = embed();
	stream << " length=\"" << data.first.size() << "\"";
	if (hasAlpha()) stream << " alphaLength=\"" << data.second.size() << "\"";
	stream << " encoding=\"base64\">\n";
	Base64Stream b64(stream);
	for (const auto & buffer : {data.first, data.second}) {
	    const char * p = buffer.data();
	    const char * fin = p + buffer.size();
	    while (p != fin) b64.putChar(*p++);
	}
	b64.close();
	stream << "</bitmap>\n";
    }
}

bool Bitmap::equal(Bitmap rhs) const {
    if (iImp == rhs.iImp) return true;
    if (!iImp || !rhs.iImp) return false;

    if (iImp->iFlags != rhs.iImp->iFlags || iImp->iWidth != rhs.iImp->iWidth
	|| iImp->iHeight != rhs.iImp->iHeight || iImp->iChecksum != rhs.iImp->iChecksum
	|| iImp->iData.size() != rhs.iImp->iData.size())
	return false;
    // check actual data
    int len = iImp->iData.size();
    char * p = iImp->iData.data();
    char * q = rhs.iImp->iData.data();
    while (len--) {
	if (*p++ != *q++) return false;
    }
    return true;
}

void Bitmap::computeChecksum() { iImp->iChecksum = iImp->iData.checksum(); }

//! Create the data to be embedded in an XML or PDF file.
/*! For Jpeg images, this is simply the bitmap data.  For other
  images, rgb/grayscale data and alpha channel are split and deflated
  separately. */
std::pair<Buffer, Buffer> Bitmap::embed() const {
    if (isJpeg()) return std::make_pair(iImp->iData, Buffer());
    int npixels = width() * height();
    uint32_t * src = (uint32_t *)iImp->iData.data();
    uint32_t * fin = src + npixels;
    uint32_t pixel;
    Buffer rgb(npixels * (isGray() ? 1 : 3));
    char * p = rgb.data();
    while (src < fin) {
	pixel = *src++;
	if (isGray()) {
	    *p++ = pixel & 0xff;
	} else {
	    *p++ = (pixel & 0xff0000) >> 16;
	    *p++ = (pixel & 0x00ff00) >> 8;
	    *p++ = (pixel & 0x0000ff);
	}
    }
    int deflatedSize;
    Buffer deflated = DeflateStream::deflate(rgb.data(), rgb.size(), deflatedSize, 9);
    rgb = Buffer(deflated.data(), deflatedSize);
    Buffer alpha;
    if (hasAlpha()) {
	alpha = Buffer(npixels);
	src = (uint32_t *)iImp->iData.data();
	p = alpha.data();
	while (src < fin) *p++ = (*src++ & 0xff000000) >> 24;
	deflated = DeflateStream::deflate(alpha.data(), alpha.size(), deflatedSize, 9);
	alpha = Buffer(deflated.data(), deflatedSize);
    }
    return std::make_pair(rgb, alpha);
}

String Bitmap::checksumId(int suffix) const {
    String out;
    StringStream ss(out);
    uint32_t cs = iImp->iChecksum;
    ss.putHexByte(cs >> 24);
    ss.putHexByte((cs >> 16) & 0xff);
    ss.putHexByte((cs >> 8) & 0xff);
    ss.putHexByte(cs & 0xff);
    if (suffix > 0) ss << "-" << suffix;
    return out;
}

void Bitmap::saveBitmaps(Stream & stream, std::vector<Bitmap> & bitmaps) {
    if (bitmaps.empty()) return;
    // equal checksums form blocks, equal imp's smaller blocks
    std::sort(bitmaps.begin(), bitmaps.end());
    Bitmap prev;
    for (std::vector<Bitmap>::iterator it = bitmaps.begin(); it != bitmaps.end(); ++it) {
	// check if the bitmaps are bitwise equal
	if (!it->equal(prev)) {
	    // they are not, consider checksum conflict
	    if (!prev.isNull() && it->checksumId() == prev.checksumId())
		it->setObjNum(prev.objNum() + 1);
	    else
		it->setObjNum(0);
	    it->saveAsXml(stream, it->checksumId(it->objNum()));
	} else
	    // they are bitwise equal, simply embed same reference
	    it->setObjNum(prev.objNum()); // noop if prev == it
	prev = *it;
    }
}

//! Less operator, to be able to sort bitmaps.
/*! The checksum is used. When checksums are equal, compares the actual contents.
  After sorting, bitmaps with equal checksum form contiguous blocks.
  Identical bitmaps form smaller blocks within those blocks,
  and bitmaps with shared implementation form even smaller blocks within those.
*/
bool Bitmap::operator<(const Bitmap & rhs) const {
    if (iImp->iChecksum != rhs.iImp->iChecksum)
	return iImp->iChecksum < rhs.iImp->iChecksum;
    // when checksums are equal, most likely it's the same object
    if (iImp == rhs.iImp) return false;
    if (iImp->iWidth != rhs.iImp->iWidth) return iImp->iWidth < rhs.iImp->iWidth;
    if (iImp->iHeight != rhs.iImp->iHeight) return iImp->iHeight < rhs.iImp->iHeight;
    if (iImp->iFlags != rhs.iImp->iFlags) return iImp->iFlags < rhs.iImp->iFlags;
    if (iImp->iColorKey != rhs.iImp->iColorKey)
	return iImp->iColorKey < rhs.iImp->iColorKey;
    if (iImp->iData.size() != rhs.iImp->iData.size())
	return iImp->iData.size() < rhs.iImp->iData.size();
    return memcmp(iImp->iData.data(), rhs.iImp->iData.data(), iImp->iData.size()) < 0;
}

// --------------------------------------------------------------------

void Bitmap::savePixels(const char * fname) {
    FILE * file = Platform::fopen(fname, "wb");
    if (!file) return;
    if (isJpeg()) {
	fwrite(iImp->iData.data(), 1, iImp->iData.size(), file);
    } else {
	fprintf(file, "PyRGBA\n%d %d\n255\n", width(), height());
	Buffer pixels = Buffer(iImp->iData.size());
	uint32_t * p = (uint32_t *)iImp->iData.data();
	uint8_t * q = (uint8_t *)pixels.data();
	uint32_t * fin = p + width() * height();
	while (p < fin) {
	    uint32_t pixel = *p++;
	    *q++ = (pixel & 0x00ff0000) >> 16;
	    *q++ = (pixel & 0x0000ff00) >> 8;
	    *q++ = (pixel & 0x000000ff);
	    *q++ = (pixel & 0xff000000) >> 24;
	}
	fwrite(pixels.data(), 1, iImp->iData.size(), file);
    }
    fclose(file);
}

// --------------------------------------------------------------------

//! Return pixels for rendering.
/*! Returns empty buffer if it cannot decode the bitmap information.
  Otherwise, returns a buffer of size width() * height() uint32_t's.
  The data is in cairo ARGB32 format, that is native-endian uint32_t's
  with premultiplied alpha.
*/
Buffer Bitmap::pixelData() {
    if (!iImp->iPixelsComputed) {
	iImp->iPixelsComputed = true;
	if (isJpeg()) {
	    Buffer stream = iImp->iData;
	    Buffer pixels;
	    pixels = Buffer(4 * width() * height());
	    if (!dctDecode(stream, pixels)) return Buffer();
	    iImp->iPixelData = pixels;
	} else {
	    if (hasAlpha() || colorKey() >= 0) {
		// premultiply RGB data
		iImp->iPixelData = Buffer(iImp->iData.size());
		uint32_t * p = (uint32_t *)iImp->iData.data();
		uint32_t * q = (uint32_t *)iImp->iPixelData.data();
		uint32_t * fin = p + width() * height();
		uint32_t pixel, alpha, alphaM, r, g, b;
		while (p < fin) {
		    pixel = *p++;
		    alpha = (pixel & 0xff000000);
		    alphaM = alpha >> 24;
		    r = alphaM * (pixel & 0xff0000) / 255;
		    g = alphaM * (pixel & 0x00ff00) / 255;
		    b = alphaM * (pixel & 0x0000ff) / 255;
		    *q++ = alpha | (r & 0xff0000) | (g & 0x00ff00) | (b & 0x0000ff);
		}
	    } else
		iImp->iPixelData = iImp->iData;
	}
    }
    return iImp->iPixelData;
}

// --------------------------------------------------------------------

/*
 JPG reading code
 Copyright (c) 1996-2002 Han The Thanh, <thanh@pdftex.org>

 This code is part of pdfTeX.

 pdfTeX is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 2 of the License, or
 (at your option) any later version.
*/

#define JPG_GRAY 1 /* Gray color space, use /DeviceGray  */
#define JPG_RGB 3  /* RGB color space, use /DeviceRGB    */
#define JPG_CMYK 4 /* CMYK color space, use /DeviceCMYK  */

enum JPEG_MARKER {                /* JPEG marker codes                    */
		   M_SOF0 = 0xc0, /* baseline DCT                         */
		   M_SOF1 = 0xc1, /* extended sequential DCT              */
		   M_SOF2 = 0xc2, /* progressive DCT                      */
		   M_SOF3 = 0xc3, /* lossless (sequential)                */

		   M_SOF5 = 0xc5, /* differential sequential DCT          */
		   M_SOF6 = 0xc6, /* differential progressive DCT         */
		   M_SOF7 = 0xc7, /* differential lossless                */

		   M_JPG = 0xc8,   /* JPEG extensions                      */
		   M_SOF9 = 0xc9,  /* extended sequential DCT              */
		   M_SOF10 = 0xca, /* progressive DCT                      */
		   M_SOF11 = 0xcb, /* lossless (sequential)                */

		   M_SOF13 = 0xcd, /* differential sequential DCT          */
		   M_SOF14 = 0xce, /* differential progressive DCT         */
		   M_SOF15 = 0xcf, /* differential lossless                */

		   M_DHT = 0xc4, /* define Huffman tables                */

		   M_DAC = 0xcc, /* define arithmetic conditioning table */

		   M_RST0 = 0xd0, /* restart                              */
		   M_RST1 = 0xd1, /* restart                              */
		   M_RST2 = 0xd2, /* restart                              */
		   M_RST3 = 0xd3, /* restart                              */
		   M_RST4 = 0xd4, /* restart                              */
		   M_RST5 = 0xd5, /* restart                              */
		   M_RST6 = 0xd6, /* restart                              */
		   M_RST7 = 0xd7, /* restart                              */

		   M_SOI = 0xd8, /* start of image                       */
		   M_EOI = 0xd9, /* end of image                         */
		   M_SOS = 0xda, /* start of scan                        */
		   M_DQT = 0xdb, /* define quantization tables           */
		   M_DNL = 0xdc, /* define number of lines               */
		   M_DRI = 0xdd, /* define restart interval              */
		   M_DHP = 0xde, /* define hierarchical progression      */
		   M_EXP = 0xdf, /* expand reference image(s)            */

		   M_APP0 = 0xe0,  /* application marker, used for JFIF    */
		   M_APP1 = 0xe1,  /* application marker                   */
		   M_APP2 = 0xe2,  /* application marker                   */
		   M_APP3 = 0xe3,  /* application marker                   */
		   M_APP4 = 0xe4,  /* application marker                   */
		   M_APP5 = 0xe5,  /* application marker                   */
		   M_APP6 = 0xe6,  /* application marker                   */
		   M_APP7 = 0xe7,  /* application marker                   */
		   M_APP8 = 0xe8,  /* application marker                   */
		   M_APP9 = 0xe9,  /* application marker                   */
		   M_APP10 = 0xea, /* application marker                   */
		   M_APP11 = 0xeb, /* application marker                   */
		   M_APP12 = 0xec, /* application marker                   */
		   M_APP13 = 0xed, /* application marker                   */
		   M_APP14 = 0xee, /* application marker, used by Adobe    */
		   M_APP15 = 0xef, /* application marker                   */

		   M_JPG0 = 0xf0,  /* reserved for JPEG extensions         */
		   M_JPG13 = 0xfd, /* reserved for JPEG extensions         */
		   M_COM = 0xfe,   /* comment                              */

		   M_TEM = 0x01, /* temporary use                        */
};

inline int read2bytes(FILE * f) {
    uint8_t c1 = fgetc(f);
    uint8_t c2 = fgetc(f);
    return (c1 << 8) + c2;
}

// --------------------------------------------------------------------

//! Read information about JPEG image from file.
/*! Returns NULL on success, an error message otherwise.  Sets flags
  to EDCT and possibly ERGB. */
const char * Bitmap::readJpegInfo(FILE * file, int & width, int & height,
				  Vector & dotsPerInch, uint32_t & flags) {
    static char jpg_id[] = "JFIF";
    bool app0_seen = false;

    dotsPerInch = Vector(0, 0);
    flags = EDCT;

    if (read2bytes(file) != 0xFFD8) {
	return "The file does not appear to be a JPEG image";
    }

    for (;;) {
	int ch = fgetc(file);
	if (ch != 0xff) return "Reading JPEG image failed";
	do { ch = fgetc(file); } while (ch == 0xff);
	// ipeDebug("JPEG tag %x", ch & 0xff);
	int fpos = ftell(file);
	switch (ch & 0xff) {

	case M_SOF5:
	case M_SOF6:
	case M_SOF7:
	case M_SOF9:
	case M_SOF10:
	case M_SOF11:
	case M_SOF13:
	case M_SOF14:
	case M_SOF15: return "Unsupported type of JPEG compression";

	case M_SOF0:
	case M_SOF1:
	case M_SOF2: // progressive DCT allowed since PDF-1.3
	case M_SOF3:
	    read2bytes(file); /* read segment length  */
	    ch = fgetc(file);
	    if (ch != 8) return "Unsupported bit width of pixels in JPEG image";
	    height = read2bytes(file);
	    width = read2bytes(file);
	    ch = fgetc(file);
	    switch (ch & 0xff) {
	    case JPG_GRAY: break;
	    case JPG_RGB: flags |= ERGB; break;
	    default: return "Unsupported color space in JPEG image";
	    }
	    fseek(file, 0, SEEK_SET);
	    return nullptr; //  success!

	case M_APP0: {
	    int len = read2bytes(file);
	    if (app0_seen) {
		fseek(file, fpos + len, SEEK_SET);
		break;
	    }
	    for (int i = 0; i < 5; i++) {
		ch = fgetc(file);
		if (ch != jpg_id[i]) { return "Reading JPEG image failed"; }
	    }
	    read2bytes(file); // JFIF version
	    char units = fgetc(file);
	    int xres = read2bytes(file);
	    int yres = read2bytes(file);
	    if (xres != 0 && yres != 0) {
		switch (units) {
		case 1: /* pixels per inch */ dotsPerInch = Vector(xres, yres); break;
		case 2: /* pixels per cm */
		    dotsPerInch = Vector(xres * 2.54, yres * 2.54);
		    break;
		default: // 0: aspect ratio only
		    break;
		}
	    }
	    app0_seen = true;
	    fseek(file, fpos + len, SEEK_SET);
	    break;
	}

	case M_SOI: // ignore markers without parameters
	case M_EOI:
	case M_TEM:
	case M_RST0:
	case M_RST1:
	case M_RST2:
	case M_RST3:
	case M_RST4:
	case M_RST5:
	case M_RST6:
	case M_RST7: break;

	default: // skip variable length markers
	    fseek(file, fpos + read2bytes(file), SEEK_SET);
	    break;
	}
    }
}

//! Read JPEG image from file.
/*! Returns the image as a DCT-encoded Bitmap.
  Sets \a dotsPerInch if the image file contains a resolution,
  otherwise sets it to (0,0).
  If reading the file fails, returns a null Bitmap,
  and sets the error message \a errmsg.
*/
Bitmap Bitmap::readJpeg(const char * fname, Vector & dotsPerInch, const char *& errmsg) {
    FILE * file = Platform::fopen(fname, "rb");
    if (!file) {
	errmsg = "Error opening file";
	return Bitmap();
    }

    int width, height;
    uint32_t flags;

    errmsg = Bitmap::readJpegInfo(file, width, height, dotsPerInch, flags);

    fclose(file);
    if (errmsg) return Bitmap();

    String a = Platform::readFile(fname);
    return Bitmap(width, height, flags, Buffer(a.data(), a.size()));
}

Bitmap::Format Bitmap::formatFromFile(const char * fname) {
    FILE * f = Platform::fopen(fname, "rb");
    if (f == nullptr) return Format::None;
    static const unsigned char pngSig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    unsigned char hdr[8];
    size_t n = fread(hdr, 1, 8, f);
    fclose(f);
    if (n >= 2 && hdr[0] == 0xff && hdr[1] == 0xd8) return Format::Jpeg;
    if (n != 8) return Format::None;
    for (int i = 0; i < 8; ++i) {
	if (hdr[i] != pngSig[i]) return Format::None;
    }
    return Format::Png;
}

Bitmap Bitmap::read(const char * fname, Vector & dotsPerInch, const char *& errmsg) {
    Format format = formatFromFile(fname);
    if (format == Format::Png) return readPNG(fname, dotsPerInch, errmsg);
    if (format == Format::Jpeg) return readJpeg(fname, dotsPerInch, errmsg);
    return Bitmap();
}

// --------------------------------------------------------------------

void BitmapCache::setImageFolder(String imageFolder) {
    if (imageFolder != iImageFolder) {
	ipeDebug("Setting image folder '%s'", imageFolder.z());
	iImageFolder = imageFolder;
	iCache.clear();
    }
}

Bitmap BitmapCache::load(String path) {
    auto it = std::find_if(
	iCache.begin(), iCache.end(),
	[&](const std::pair<String, Bitmap> & item) { return item.first == path; });
    if (it != iCache.end()) return it->second;
    String rpath = path;
    if (path.left(2) != "./" && path[0] != '/') rpath = iImageFolder + path;
    ipeDebug("Loading external image '%s' from '%s'", path.z(), rpath.z());
    Bitmap bitmap;
    Vector dotsPerInch;
    const char * errmsg = nullptr;
    if (path.right(5) == ".jpeg" || path.right(4) == ".jpg")
	bitmap = Bitmap::readJpeg(rpath.z(), dotsPerInch, errmsg);
    else
	bitmap = Bitmap::readPNG(rpath.z(), dotsPerInch, errmsg);
    if (errmsg) ipeDebug("Error reading bitmap: %s", errmsg);
    iCache.push_back({path, bitmap});
    return bitmap;
}

// --------------------------------------------------------------------

static void pngUint32(unsigned char * dst, uint32_t value) {
    dst[0] = value >> 24;
    dst[1] = value >> 16;
    dst[2] = value >> 8;
    dst[3] = value;
}

static bool writePngChunk(FILE * file, const char * type, const unsigned char * data,
			  int size) {
    unsigned char length[4], checksum[4];
    pngUint32(length, size);
    uLong crc = crc32(0, reinterpret_cast<const Bytef *>(type), 4);
    if (size > 0) crc = crc32(crc, data, size);
    pngUint32(checksum, crc);
    return fwrite(length, 1, 4, file) == 4 && fwrite(type, 1, 4, file) == 4
	   && (size == 0 || fwrite(data, 1, size, file) == size_t(size))
	   && fwrite(checksum, 1, 4, file) == 4;
}

//! Save as JPEG (without re-encoding) or PNG, preserving straight-alpha pixels.
/*! Returns false if the bitmap is null, encoding fails, or writing fails. */
bool Bitmap::save(const char * fname) const {
    if (isNull()) return false;
    if (isJpeg()) {
	std::FILE * file = Platform::fopen(fname, "wb");
	if (!file) return false;
	size_t written = ::fwrite(iImp->iData.data(), 1, iImp->iData.size(), file);
	int closed = ::fclose(file);
	return written == size_t(iImp->iData.size()) && closed == 0;
    } else {
	uint64_t rowSize = uint64_t(width()) * 4 + 1;
	uint64_t size = rowSize * height();
	if (size > uint64_t(std::numeric_limits<int>::max())) {
	    ipeDebug("Bitmap too large for PNG encoding");
	    return false;
	}
	Buffer pixels{int(size)};
	auto src = reinterpret_cast<const uint32_t *>(iImp->iData.data());
	auto dst = reinterpret_cast<unsigned char *>(pixels.data());
	for (int y = 0; y < height(); ++y) {
	    *dst++ = 0; // PNG filter None
	    for (int x = 0; x < width(); ++x) {
		uint32_t pixel = *src++;
		*dst++ = pixel >> 16;
		*dst++ = pixel >> 8;
		*dst++ = pixel;
		*dst++ = pixel >> 24;
	    }
	}
	uLongf compressedSize = compressBound(pixels.size());
	if (compressedSize > uLongf(std::numeric_limits<int>::max())) {
	    ipeDebug("Bitmap too large for PNG compression");
	    return false;
	}
	Buffer compressed{int(compressedSize)};
	int err =
	    compress2(reinterpret_cast<Bytef *>(compressed.data()), &compressedSize,
		      reinterpret_cast<const Bytef *>(pixels.data()), pixels.size(), 9);
	if (err != Z_OK) {
	    ipeDebug("PNG compression failed: zlib error %d", err);
	    return false;
	}

	unsigned char header[13] = {};
	pngUint32(header, width());
	pngUint32(header + 4, height());
	header[8] = 8; // bits per channel
	header[9] = 6; // RGBA
	std::FILE * file = Platform::fopen(fname, "wb");
	if (!file) return false;
	bool written =
	    ::fwrite("\x89PNG\r\n\x1a\n", 1, 8, file) == 8
	    && writePngChunk(file, "IHDR", header, sizeof(header))
	    && writePngChunk(file, "IDAT",
			     reinterpret_cast<const unsigned char *>(compressed.data()),
			     int(compressedSize))
	    && writePngChunk(file, "IEND", nullptr, 0);
	int closed = ::fclose(file);
	return written && closed == 0;
    }
}

// --------------------------------------------------------------------
