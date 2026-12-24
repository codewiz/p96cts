// SPDX-License-Identifier: 0BSD
//
// Everything that goes through Picasso96API.library or cybergraphics.library,
// and nothing outside this file does.
//
// Two systems answer these questions. On AmigaOS the board is driven by P96,
// which is what this suite tests. AROS has no Picasso96API.library at all and
// answers the same questions through its own cybergraphics.library and
// graphics.library.
//
// The two APIs are not interchangeable in general -- P96 exposes board and
// memory details CGX has no notion of -- but everything this suite asks for
// has a counterpart in both. So the choice is made once at open time, and each
// function here branches on which base is set.

#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/Picasso96.h>
#include <proto/cybergraphics.h>
#include <cybergraphx/cybergraphics.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <graphics/rastport.h>
#include <intuition/screens.h>
#include <string.h>

#include "countof.h"
#include "report.h"
#include "rtg.h"

// Either may stay NULL; rtg_open() refuses to return with both unset.
struct Library *P96Base;
struct Library *CyberGfxBase;

// --- libraries --------------------------------------------------------------

bool rtg_open(void) {
    P96Base = OpenLibrary((STRPTR)"Picasso96API.library", 2);
    CyberGfxBase = OpenLibrary((STRPTR)"cybergraphics.library", 40);
    if (!P96Base && !CyberGfxBase) {
        rpt_errorf("failed to open Picasso96API.library 2 or "
                      "cybergraphics.library 40; one of them is needed");
        return false;
    }
    return true;
}

// The RTG stack's lines of the report header. The two API libraries are
// simple, but rtg.library and the .card drivers never pass through
// OpenLibrary() -- P96 loads them privately -- so they are picked off
// exec's library list by name instead. Collected under Forbid() and
// printed after it, since rpt() can Wait().
void rtg_versions(void) {
    struct { char name[32]; UWORD ver, rev; } found[8];
    int n = 0;

    rpt_libver(P96Base);
    rpt_libver(CyberGfxBase);

    Forbid();
    for (struct Node *node = SysBase->LibList.lh_Head; node->ln_Succ;
         node = node->ln_Succ) {
        const char *name = (const char *)node->ln_Name;
        size_t len = name ? strlen(name) : 0;
        struct Library *lib = (struct Library *)node;

        if (n >= (int)countof(found))
            break;
        if (strcmp(name ? name : "", "rtg.library") &&
            (len < 5 || strcmp(name + len - 5, ".card")))
            continue;
        strncpy(found[n].name, name, sizeof found[n].name - 1);
        found[n].name[sizeof found[n].name - 1] = 0;
        found[n].ver = lib->lib_Version;
        found[n].rev = lib->lib_Revision;
        n++;
    }
    Permit();
    for (int i = 0; i < n; i++)
        rptf("%s %u.%u", found[i].name, (unsigned)found[i].ver,
             (unsigned)found[i].rev);
}

void rtg_close(void) {
    if (CyberGfxBase)
        CloseLibrary(CyberGfxBase);
    if (P96Base)
        CloseLibrary(P96Base);
    CyberGfxBase = NULL;
    P96Base = NULL;
}

// Whether a display id belongs to an RTG board.
bool rtg_is_mode(ULONG id) {
    if (P96Base)
        return p96GetModeIDAttr(id, P96IDA_ISP96) != 0;
    return IsCyberModeID(id) != 0;
}

// --- the reference bitmap ---------------------------------------------------

// Wider than any P96 board will accept a bitmap, which is how the reference
// allocation is forced into fast memory. P96Tests uses 4100 for the same
// reason.
#define REFERENCE_WIDTH 4100

// Friended to the screen's bitmap, so pens resolve through the screen's colors
// -- but wider than any board can hold, which is what keeps it in fast memory
// anyway. BMF_USERPRIVATE alone does not: with a friend and a width the board
// can take, P96 puts it on the card and the run is no longer an independent
// reference. The trick, and the width, are from P96Tests/DrawLine.c.
//
// Off the board, rtg.library rasterizes this itself: P96's own software
// implementation of the same primitives, independent of any card driver and of
// the blitter. Only the leftmost part is drawn on and read back; the rest is
// there to make the allocation refuse the card.
// 24 and 32-bit runs render the reference in R8G8B8 no matter the screen's
// channel order: readback canonicalizes to R8G8B8 anyway, so the formats
// compare equal. 15/16-bit screens quantize channels to 5 or 6 bits as they
// render, so their reference must be in the screen's exact format -- rendered
// at the same precision, not converted to it afterwards.
static RGBFTYPE reference_format(struct Screen *scr, int depth) {
    if (depth <= 8)
        return RGBFB_CLUT;
    if (depth <= 16)
        return (RGBFTYPE)rtg_rgbformat(scr->RastPort.BitMap);
    return RGBFB_R8G8B8;
}

static struct BitMap *p96_alloc_reference(struct Screen *scr, int height,
                                          int depth) {
    struct BitMap *bm = p96AllocBitMap(REFERENCE_WIDTH, height, depth,
                                       BMF_CLEAR | BMF_USERPRIVATE,
                                       scr->RastPort.BitMap,
                                       reference_format(scr, depth));

    if (!bm) {
        rpt_errorf("p96AllocBitMap %dx%dx%d failed", REFERENCE_WIDTH, height,
               depth);
        return NULL;
    }
    return bm;
}

// The same through graphics.library alone, which is what AROS offers: the
// CyberGraphX pixel format goes in the top 8 bits of the flags rather than in
// an argument of its own, and BMF_SPECIALFMT says it is there.
//
// No ISONBOARD question to ask: without BMF_DISPLAYABLE, AROS allocates a
// plain RAM bitmap and never considers board memory. The width is kept the
// same anyway, so both paths produce a reference of identical geometry.
static struct BitMap *gfx_alloc_reference(struct Screen *scr, int height,
                                          int depth) {
    ULONG pixfmt = depth > 8 ? PIXFMT_RGB24 : PIXFMT_LUT8;

    // Same reasoning as reference_format(): 15/16-bit references must render
    // in the screen's own quantized format.
    if (depth > 8 && depth <= 16)
        pixfmt = GetCyberMapAttr(scr->RastPort.BitMap, CYBRMATTR_PIXFMT);
    struct BitMap *bm =
        AllocBitMap(REFERENCE_WIDTH, height, depth,
                    BMF_CLEAR | BMF_SPECIALFMT | SHIFT_PIXFMT(pixfmt),
                    scr->RastPort.BitMap);

    if (!bm)
        rpt_errorf("AllocBitMap %dx%dx%d failed", REFERENCE_WIDTH, height,
                      depth);
    return bm;
}

// A 32-bit run gets the same R8G8B8 reference as a 24-bit one.
struct BitMap *rtg_alloc_reference(struct Screen *scr, int height, int depth) {
    if (depth > 24)
        depth = 24;
    if (!P96Base)
        return gfx_alloc_reference(scr, height, depth);

    struct BitMap *bm = p96_alloc_reference(scr, height, depth);

    // On the board, the driver would draw the reference and its output would
    // still look plausible. PrismRTG puts friend bitmaps of any width on the
    // board, but keeps CyberGraphX-format bitmaps in fast memory: retry with
    // one of those.
    if (bm && p96GetBitMapAttr(bm, P96BMA_ISONBOARD)) {
        p96FreeBitMap(bm);
        bm = CyberGfxBase ? gfx_alloc_reference(scr, height, depth) : NULL;
        if (bm && (!p96GetBitMapAttr(bm, P96BMA_ISP96) ||
                   p96GetBitMapAttr(bm, P96BMA_ISONBOARD))) {
            FreeBitMap(bm);
            bm = NULL;
        }
        if (!bm)
            rpt_errorf("reference bitmap landed on the board; it would not "
                       "be an independent reference");
    }
    return bm;
}

// Both take NULL as a no-op, which a driver run always passes, having
// allocated nothing.
void rtg_free_bitmap(struct BitMap *bm) {
    if (P96Base)
        p96FreeBitMap(bm);
    else
        FreeBitMap(bm);
}

// A small bitmap in the same pixel format as `like`, freed with
// rtg_free_friend(). A P96 bitmap needs p96AllocBitMap with its own
// RGBFormat: plain AllocBitMap does not recover a truecolor format from the
// off-board reference bitmap. Off-board friends get off-board copies, so a
// reference run stays driver-independent. Everything else -- planar screens,
// and all of AROS -- is the standard friend-bitmap idiom.
struct BitMap *rtg_alloc_friend(struct BitMap *like, SHORT w, SHORT h) {
    if (P96Base && p96GetBitMapAttr(like, P96BMA_ISP96)) {
        ULONG flags = BMF_CLEAR;

        if (!p96GetBitMapAttr(like, P96BMA_ISONBOARD))
            flags |= BMF_USERPRIVATE;
        return p96AllocBitMap(w, h, p96GetBitMapAttr(like, P96BMA_DEPTH),
                              flags, like,
                              (RGBFTYPE)p96GetBitMapAttr(like,
                                                         P96BMA_RGBFORMAT));
    }
    return AllocBitMap(w, h, GetBitMapAttr(like, BMA_DEPTH), BMF_CLEAR, like);
}

// Branches on the bitmap itself: the friend it was allocated against may be
// gone by free time.
void rtg_free_friend(struct BitMap *bm) {
    if (bm && P96Base && p96GetBitMapAttr(bm, P96BMA_ISP96))
        p96FreeBitMap(bm);
    else
        FreeBitMap(bm);
}

// Print where the screen bitmap and the scene at x,y in it are, then the
// bitmap's BytesPerRow. On P96 also their VRAM offsets (P96BMA_MEMORY -
// P96BMA_BOARDMEMBASE), to tell whether the scene crosses a 1 MB boundary of
// the board's VRAM; not for a bitmap paged out to Fast RAM. CyberGraphX only
// has CYBRMATTR_DISPADR. A native screen prints its bitplane pointers instead.
void rtg_report_address(struct BitMap *bm, SHORT x, SHORT y, SHORT w, SHORT h) {
    ULONG addr = 0, base = 0, bpr, bpp = 0, rows = 0;
    bool planar = false;

    if (P96Base && p96GetBitMapAttr(bm, P96BMA_ISP96)) {
        addr = p96GetBitMapAttr(bm, P96BMA_MEMORY);
        if (p96GetBitMapAttr(bm, P96BMA_ISONBOARD))
            base = p96GetBitMapAttr(bm, P96BMA_BOARDMEMBASE);
        bpr = p96GetBitMapAttr(bm, P96BMA_BYTESPERROW);
        bpp = p96GetBitMapAttr(bm, P96BMA_BYTESPERPIXEL);
        rows = p96GetBitMapAttr(bm, P96BMA_HEIGHT);
    } else if (!P96Base && GetCyberMapAttr(bm, CYBRMATTR_ISCYBERGFX)) {
        addr = GetCyberMapAttr(bm, CYBRMATTR_DISPADR);
        bpr = GetCyberMapAttr(bm, CYBRMATTR_XMOD);
        bpp = GetCyberMapAttr(bm, CYBRMATTR_BPPIX);
        rows = GetCyberMapAttr(bm, CYBRMATTR_HEIGHT);
    } else {
        planar = true;
        bpr = bm->BytesPerRow;
    }

    if (planar) {
        rpt_planes(bm->Planes, bm->Depth);
    } else {
        rpt_addr("screen bitmap", addr, addr + rows * bpr - 1, base);
        rpt_addr("scene", addr + y * bpr + x * bpp, addr + (y + h - 1) * bpr + (x + w) * bpp - 1,
                 base);
    }
    rptf("%lu bytes per row", (unsigned long)bpr);
    rpt(RPT_INFO, "");
}

// --- pixel format -----------------------------------------------------------

// The bitmap's pixel format, as an RGBFB_ code. A property of the bitmap,
// never derived from its depth: P96 has three 15-bit formats, three 16-bit,
// two 24-bit and four 32-bit, differing in channel order and byte swapping.
ULONG rtg_rgbformat(struct BitMap *bm) {
    // CGX numbers its formats in its own order, so this is a table and not a
    // cast. PIXFMT_BGR15 and PIXFMT_BGR16 have no P96 counterpart -- P96 named
    // only the byte-swapped forms of those two channel orders -- so they map
    // to RGBFB_NONE and get rejected rather than silently misread.
    static const UBYTE FROM_PIXFMT[] = {
        RGBFB_CLUT,     RGBFB_R5G5B5,   RGBFB_NONE,     RGBFB_R5G5B5PC,
        RGBFB_B5G5R5PC, RGBFB_R5G6B5,   RGBFB_NONE,     RGBFB_R5G6B5PC,
        RGBFB_B5G6R5PC, RGBFB_R8G8B8,   RGBFB_B8G8R8,   RGBFB_A8R8G8B8,
        RGBFB_B8G8R8A8, RGBFB_R8G8B8A8,
    };
    if (P96Base)
        return p96GetBitMapAttr(bm, P96BMA_RGBFORMAT);
    // RGBFB_NONE is P96's name for planar, which is what AGA gives. The name
    // is historical; it is not an error.
    if (!GetCyberMapAttr(bm, CYBRMATTR_ISCYBERGFX))
        return RGBFB_NONE;

    const ULONG pixfmt = GetCyberMapAttr(bm, CYBRMATTR_PIXFMT);
    if (pixfmt >= countof(FROM_PIXFMT))
        return RGBFB_NONE;
    return FROM_PIXFMT[pixfmt];
}

const char *rtg_format_name(ULONG fmt) {
    static const char *const NAMES[] = {
        "planar",   "clut",     "r8g8b8",   "b8g8r8",   "r5g6b5pc",
        "r5g5b5pc", "a8r8g8b8", "a8b8g8r8", "r8g8b8a8", "b8g8r8a8",
        "r5g6b5",   "r5g5b5",   "b5g6r5pc", "b5g5r5pc", "yuv422cgx",
        "yuv411",   "yuv411pc", "yuv422",   "yuv422pc", "yuv422pa",
        "yuv422papc",
    };
    if (fmt >= countof(NAMES))
        return "unknown";
    return NAMES[fmt];
}

// Whether a format is addressed by pen: chunky CLUT on an RTG board, or the
// planar bitmaps AGA gives. ReadPixelArray8 reads either.
bool rtg_format_by_pen(ULONG fmt) {
    return fmt == RGBFB_CLUT || fmt == RGBFB_NONE;
}

// --- formats with bits that carry no color ----------------------------------
//
// libraries/Picasso96.h documents the four-byte formats as "A unused alpha
// channel" and writes the 15-bit layouts with a literal 0 in the spare bit
// (0rrrrrgggggbbbbb). Unused means unused: nothing says what a driver leaves
// there, so the scenes assert only that those bits do not reach the visible
// color. Formats without spare bits -- CLUT, the 16-bit 5-6-5 layouts, packed
// 24-bit -- have nothing to test and are skipped.

// Bytes per pixel, or 0 for a format rtg_compose_pixel() cannot write.
int rtg_format_bytes(ULONG fmt) {
    switch (fmt) {
    case RGBFB_A8R8G8B8:
    case RGBFB_A8B8G8R8:
    case RGBFB_R8G8B8A8:
    case RGBFB_B8G8R8A8:
        return 4;
    case RGBFB_R5G5B5:
    case RGBFB_R5G5B5PC:
        return 2;
    default:
        return 0;
    }
}

bool rtg_format_has_unused(ULONG fmt) {
    return rtg_format_bytes(fmt) != 0;
}

// One pixel of `fmt` into `out`, in memory order so no endianness has to be
// guessed, with every bit the format does not use set to `spare`. Returns the
// bytes written, or 0 if the format has no spare bits to set.
int rtg_compose_pixel(UBYTE *out, ULONG fmt, UBYTE r, UBYTE g, UBYTE b,
                      bool spare) {
    const UBYTE a = spare ? 0xff : 0x00;
    // The 15-bit layouts carry one spare bit, the top bit of the 16-bit value.
    const UWORD v = (UWORD)((spare ? 0x8000 : 0) | ((r >> 3) << 10) |
                            ((g >> 3) << 5) | (b >> 3));

    switch (fmt) {
    case RGBFB_A8R8G8B8:
        out[0] = a; out[1] = r; out[2] = g; out[3] = b;
        return 4;
    case RGBFB_A8B8G8R8:
        out[0] = a; out[1] = b; out[2] = g; out[3] = r;
        return 4;
    case RGBFB_R8G8B8A8:
        out[0] = r; out[1] = g; out[2] = b; out[3] = a;
        return 4;
    case RGBFB_B8G8R8A8:
        out[0] = b; out[1] = g; out[2] = r; out[3] = a;
        return 4;
    // R5G5B5 is the value big-endian; the PC variant is the same value with
    // the two bytes swapped, which is what moves the spare bit to 0x0080.
    case RGBFB_R5G5B5:
        out[0] = (UBYTE)(v >> 8); out[1] = (UBYTE)v;
        return 2;
    case RGBFB_R5G5B5PC:
        out[0] = (UBYTE)v; out[1] = (UBYTE)(v >> 8);
        return 2;
    default:
        return 0;
    }
}

// --- truecolor primitives ---------------------------------------------------
//
// The pixel buffers below are R8G8B8, three bytes per pixel, whatever the
// screen's own format is. Converting is the RTG library's job, so a BGRA
// screen and an RGB one produce identical buffers and share one golden set.

// Corners are inclusive and must be sorted; the color is 0x00RRGGBB.
void rtg_fill_rgb(struct RastPort *rp, SHORT x1, SHORT y1, SHORT x2, SHORT y2,
                  ULONG rgb) {
    if (P96Base) {
        p96RectFill(rp, x1, y1, x2, y2, rgb);
        return;
    }
    // FillPixelArray takes an origin and a size, hence the +1s.
    FillPixelArray(rp, x1, y1, x2 - x1 + 1, y2 - y1 + 1, rgb);
}

// Into a freshly AllocVec'd buffer the caller FreeVec's, or NULL.
UBYTE *rtg_read_rgb(struct RastPort *rp, SHORT x0, SHORT y0, SHORT w, SHORT h) {
    UBYTE *px = (UBYTE *)AllocVec((ULONG)w * h * 3, MEMF_ANY);

    if (!px)
        return NULL;

    if (P96Base) {
        struct RenderInfo ri;
        ri.Memory = px;
        ri.BytesPerRow = w * 3;
        ri.pad = 0;
        ri.RGBFormat = RGBFB_R8G8B8;
        p96ReadPixelArray(&ri, 0, 0, rp, x0, y0, w, h);
    } else {
        // RECTFMT_RGB is CGX's name for the same layout as RGBFB_R8G8B8.
        ReadPixelArray(px, 0, 0, w * 3, rp, x0, y0, w, h, RECTFMT_RGB);
    }
    return px;
}

// Write w x h pixels into the rectangle at (x0, y0), taking them from (sx, sy)
// within a buffer whose rows are `stride` bytes apart. The source rectangle and
// stride are what let a scene blit a sub-rectangle of a larger image, which is
// the case a driver is most likely to get wrong.
//
// `fmt` picks how px is read: RGBFB_R8G8B8 for three bytes per pixel, or
// RGBFB_CLUT for one pen per byte, which both libraries convert to whatever the
// screen's own format is.
static void write_array(struct RastPort *rp, SHORT x0, SHORT y0, SHORT w,
                        SHORT h, UBYTE *px, SHORT sx, SHORT sy, SHORT stride,
                        ULONG fmt) {
    if (P96Base) {
        struct RenderInfo ri;
        ri.Memory = px;
        ri.BytesPerRow = stride;
        ri.pad = 0;
        ri.RGBFormat = (RGBFTYPE)fmt;
        p96WritePixelArray(&ri, sx, sy, rp, x0, y0, w, h);
        return;
    }
    // CGX names the same two layouts RECTFMT_RGB and RECTFMT_LUT8.
    WritePixelArray(px, sx, sy, stride, rp, x0, y0, w, h,
                    fmt == RGBFB_CLUT ? RECTFMT_LUT8 : RECTFMT_RGB);
}

// This and rtg_write_pens() take the source rectangle as (sx, sy) plus a row
// stride in bytes, so a scene can blit a sub-rectangle of a larger buffer.
void rtg_write_rgb(struct RastPort *rp, SHORT x0, SHORT y0, SHORT w, SHORT h,
                   UBYTE *px, SHORT sx, SHORT sy, SHORT stride) {
    write_array(rp, x0, y0, w, h, px, sx, sy, stride, RGBFB_R8G8B8);
}

// One pen per byte. Defined on truecolor screens too, where the RTG library
// resolves each pen through the screen's palette.
void rtg_write_pens(struct RastPort *rp, SHORT x0, SHORT y0, SHORT w, SHORT h,
                    UBYTE *px, SHORT sx, SHORT sy, SHORT stride) {
    write_array(rp, x0, y0, w, h, px, sx, sy, stride, RGBFB_CLUT);
}

// Pixels already composed in the screen's own format, so they reach the bitmap
// without conversion and the bits rtg_compose_pixel() set survive the trip.
void rtg_write_native(struct RastPort *rp, SHORT x0, SHORT y0, SHORT w, SHORT h,
                      UBYTE *px, SHORT sx, SHORT sy, SHORT stride, ULONG fmt) {
    write_array(rp, x0, y0, w, h, px, sx, sy, stride, fmt);
}
