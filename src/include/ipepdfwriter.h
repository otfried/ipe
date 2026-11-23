// -*- C++ -*-
// --------------------------------------------------------------------
// Creating PDF output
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

#ifndef IPEPDFWRITER_H
#define IPEPDFWRITER_H

#include "ipebase.h"
#include "ipedoc.h"
#include "ipeimage.h"
#include "ipepage.h"

#include <list>
#include <map>
#include <unordered_map>

// --------------------------------------------------------------------

namespace ipe {

class PdfResources;
class PdfDict;

class PdfPainter : public Painter {
public:
    PdfPainter(const Cascade * style, Stream & stream);
    virtual ~PdfPainter() {}

    static void drawColor(Stream & stream, Color color, const char * gray,
			  const char * rgb);

    //! A shading pattern needed by the content stream, named /GP<index>.
    struct GradientUse {
	int gradient; //!< Attribute index of the gradient
	Matrix matrix;
	bool alpha; //!< Some stop has opacity < 1, needs soft mask /SM<index>
    };
    const std::vector<GradientUse> & gradientUses() const { return iGradientUses; }

protected:
    virtual void doPush();
    virtual void doPop();
    virtual void doNewPath();
    virtual void doMoveTo(const Vector & v);
    virtual void doLineTo(const Vector & v);
    virtual void doCurveTo(const Vector & v1, const Vector & v2, const Vector & v3);
    virtual void doClosePath();
    virtual void doDrawPath(TPathMode mode);
    virtual void doDrawBitmap(Bitmap bitmap);
    virtual void doDrawText(const Text * text);
    virtual void doAddClipPath();
    virtual void doDrawSymbol(Attribute symbol);

protected:
    void drawAttributes();
    void drawOpacity(bool withStroke);
    int gradientPattern(Attribute grad, const Matrix & m);

protected:
    Stream & iStream;
    std::vector<GradientUse> iGradientUses;
    // path construction operators are collected here until the path is painted
    String iPathString;
    StringStream iPathStream;
    // index into iGradientUses of the current fill/stroke gradient, or -1
    int iFillUse = -1;
    int iStrokeUse = -1;
    // iActiveState records the attribute settings that have been
    // recorded in the PDF output, to avoid repeating them
    // over and over again.
    std::list<State> iActiveState;
};

// --------------------------------------------------------------------

class PdfWriter {
public:
    PdfWriter(TellStream & stream, const Document * doc, const PdfResources * resources,
	      uint32_t flags, int fromPage, int toPage, int compression,
	      Attribute variant, String imageFolder);
    ~PdfWriter();

    void createPages();
    void createPageView(int page, int view);
    void createBookmarks();
    void createNamedDests();
    void createXmlStream(String xmldata, bool preCompressed);
    void createTrailer();

private:
    //! PDF objects for one use of a gradient: shading pattern and soft-mask ExtGState.
    struct GradientObjs {
	int pattern;
	int smask; //!< -1 if the gradient has no per-stop opacity
    };

    int startObject(int objnum = -1);
    int pageObjectNumber(int page);
    void createStream(const char * data, int size, bool preCompressed);
    void writeString(String text);
    void embedBitmap(Bitmap bitmap);
    std::vector<PdfPainter::GradientUse> paintView(Stream & stream, int pno, int view);
    void embedBitmaps(const BitmapFinder & bm);
    void createResources(const BitmapFinder & bm,
			 const std::vector<GradientObjs> & gradObjs);
    std::vector<GradientObjs>
    embedGradientPatterns(const std::vector<PdfPainter::GradientUse> & uses);
    int embedShading(const Gradient * g, bool alpha);
    void embedResources();
    void embedResource(String kind);
    void embedIpeXForm(const PdfDict * d);
    void embedXFormResource(const PdfDict * d);
    void embedLatexResource(int num, String kind);
    bool hasResource(String kind) const noexcept;

private:
    TellStream & iStream;
    const Document * iDoc;
    const PdfResources * iResources;
    //! SaveFlag's
    uint32_t iSaveFlags;
    //! Obj id of XML stream.
    int iXmlStreamNum;
    //! Obj id of outline dictionary.
    int iBookmarks;
    //! Obj id of named destinations.
    int iDests;
    //! Compression level (0..9).
    int iCompressLevel;
    //! Entries of the /ExtGState resource for opacities.
    String iOpacityStates;
    //! Object numbers of tiling patterns, indexed by attribute name
    std::map<int, int> iTilings;
    // Export only those pages
    int iFromPage;
    int iToPage;
    // Variant to write
    Attribute iVariant;

    // Map object number in resources to object number in output.
    std::unordered_map<int, int> iResourceNumber;

    std::vector<Bitmap> iBitmaps;
    BitmapCache iBitmapCache;

    //! Next unused PDF object number.
    int iObjNum;

    //! Object numbers of gradients, indexed by attribute name
    std::map<int, int> iGradients;
    //! Object numbers of gray shadings for stop opacities, indexed by attribute name
    std::map<int, int> iAlphaGradients;
    //! Object numbers of symbols, indexed by attribute name
    std::map<int, int> iSymbols;
    struct PON {
	int page;
	int view;
	int objNum;
    };
    //! List of pages, expressed as Pdf object numbers.
    std::vector<PON> iPageObjectNumbers;
    //! List of file locations, in object number order (starting with 0).
    std::map<int, long> iXref;
};

} // namespace ipe

// --------------------------------------------------------------------
#endif
