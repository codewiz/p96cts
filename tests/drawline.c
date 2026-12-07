// SPDX-License-Identifier: 0BSD
//
// DrawLine() testcases.
//
// P96 specifies DrawLine as Bresenham stepping over a 16-bit rotating
// LinePtrn, so the scenes sweep every octant and both major axes and vary the
// draw mode, which is where a driver's line code diverges from the reference.

#include <proto/graphics.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>

#include "p96cts.h"
#include "countof.h"
#include "gfx.h"

// Unit vectors * 1024 at 15-degree steps: every octant and both major axes,
// which is what Bresenham stepping is defined over.
static const short DIRS[24][2] = {
    {1024, 0},    {989, 265},   {887, 512},   {724, 724},   {512, 887},
    {265, 989},   {0, 1024},    {-265, 989},  {-512, 887},  {-724, 724},
    {-887, 512},  {-989, 265},  {-1024, 0},   {-989, -265}, {-887, -512},
    {-724, -724}, {-512, -887}, {-265, -989}, {0, -1024},   {265, -989},
    {512, -887},  {724, -724},  {887, -512},  {989, -265},
};

// Slopes of exactly 2:1 in every octant. Every other step falls halfway
// between two pixels, and a blitter set up with a different initial error term
// than graphics.library's rounds it to the other one.
static const short TIES[8][2] = {
    {2, 1}, {1, 2}, {-1, 2}, {-2, 1}, {-2, -1}, {-1, -2}, {1, -2}, {2, -1},
};

// A star of 32 rays centered in the scene. The radius keeps every ray inside
// the bitmap: a RastPort without a Layer is not clipped by graphics.library,
// so a ray leaving the bitmap would corrupt memory rather than be clipped.
static void star(struct RastPort *rp, SHORT w, SHORT h, UWORD pattern) {
    int cx = w / 2, cy = h / 2;
    int r = ((w < h ? w : h) / 2) - 8;
    int s = r * 458 / 1024; // r / sqrt(5): the rays below are as long as the others

    SetDrPt(rp, pattern);
    for (int k = 0; k < 24; k++) {
        Move(rp, cx, cy);
        Draw(rp, cx + DIRS[k][0] * r / 1024, cy + DIRS[k][1] * r / 1024);
    }
    for (int k = 0; k < 8; k++) {
        Move(rp, cx, cy);
        Draw(rp, cx + TIES[k][0] * s, cy + TIES[k][1] * s);
    }
}

static void t_solid(struct RastPort *rp, SHORT w, SHORT h) {
    gfx_clear(rp, w, h, 0);
    SetABPenDrMd(rp, 1, 0, JAM1);
    star(rp, w, h, 0xFFFF);
}

static void t_pattern(struct RastPort *rp, SHORT w, SHORT h) {
    gfx_clear(rp, w, h, 0);
    SetABPenDrMd(rp, 1, 0, JAM1);
    star(rp, w, h, 0xF0F0);
}

static void t_jam2(struct RastPort *rp, SHORT w, SHORT h) {
    gfx_clear(rp, w, h, 0);
    SetABPenDrMd(rp, 1, 2, JAM2); // pattern gaps get the background pen
    star(rp, w, h, 0xF0F0);
}

static void t_inversvid(struct RastPort *rp, SHORT w, SHORT h) {
    gfx_clear(rp, w, h, 0);
    SetABPenDrMd(rp, 1, 0, JAM1 | INVERSVID); // the pattern is inverted
    star(rp, w, h, 0xF0F0);
}

// Pentagon vertices * 1024, every 72 degrees starting at the top, listed in
// pentagram order: visiting them two apart, back to the start.
static const short PENTA[6][2] = {
    {0, -1024}, {602, 828}, {-974, 316}, {974, -316}, {-602, 828}, {0, -1024},
};

// A closed pentagram: visiting the pentagon's vertices two apart draws five
// lines that cross at five interior points. Those crossings are drawn twice,
// so under COMPLEMENT they inverse twice and must come back to exactly the
// background value -- which is what makes this scene test XOR semantics
// rather than just "some pixels changed".
//
// The five segments go through PolyDraw(), which is specified as Draw() to
// the first array point and then between successive pairs, so this also
// covers PolyDraw() against the same golden a Draw() loop produces.
static void pentagram(struct RastPort *rp, SHORT w, SHORT h) {
    WORD pts[6][2];
    int cx = w / 2, cy = h / 2;
    int r = ((w < h ? w : h) / 2) - 8;

    for (int k = 0; k < 6; k++) {
        pts[k][0] = cx + PENTA[k][0] * r / 1024;
        pts[k][1] = cy + PENTA[k][1] * r / 1024;
    }
    Move(rp, pts[0][0], pts[0][1]);
    PolyDraw(rp, 5, &pts[1][0]);
}

// A diamond whose corners are dx and dy away from the center of the scene.
static void diamond(struct RastPort *rp, SHORT w, SHORT h, int dx, int dy) {
    WORD cx = w / 2, cy = h / 2;
    WORD pts[4][2] = {
        {(WORD)(cx + dx), cy},
        {cx, (WORD)(cy + dy)},
        {(WORD)(cx - dx), cy},
        {cx, (WORD)(cy - dy)},
    };

    Move(rp, cx, cy - dy);
    PolyDraw(rp, 4, &pts[0][0]);
}

// Backgrounds for the COMPLEMENT scene. Deliberately not 0 and 1: inverting
// pen 0 gives 255, which a driver that just writes all-ones would get right by
// accident, and neither pen exercises more than one bit. These two spread
// their bits across the byte and invert to 0xCA and 0x59, so all eight bit
// positions are checked in both directions.
//
// On truecolor what gets inverted is the pixel value these pens resolve to,
// not the pen number, so the two depths invert different things and keep
// separate goldens. Either way the property under test is the same one.
#define COMPLEMENT_BG_LEFT 0x35
#define COMPLEMENT_BG_RIGHT 0xA6

static void t_complement(struct RastPort *rp, SHORT w, SHORT h) {
    int s = ((w < h ? w : h) / 2 - 8) / 2;

    // Two background tones, so the same COMPLEMENT produces two different
    // results in one scene and a driver that ignores the destination cannot
    // pass by writing a constant.
    SetABPenDrMd(rp, COMPLEMENT_BG_LEFT, 0, JAM1);
    RectFill(rp, 0, 0, w - 1, h - 1);
    SetAPen(rp, COMPLEMENT_BG_RIGHT);
    RectFill(rp, w / 2, 0, w - 1, h - 1);

    SetABPenDrMd(rp, 1, 0, COMPLEMENT);
    pentagram(rp, w, h);
    // 2:1 slopes, as in TIES.
    diamond(rp, w, h, 2 * s, s);
    diamond(rp, w, h, s, 2 * s);
}

static const struct P96Test TESTS[] = {
    {.name = "solid", .fn = t_solid},
    {.name = "pattern", .fn = t_pattern},
    {.name = "jam2", .fn = t_jam2},
    {.name = "inversvid", .fn = t_inversvid},
    {.name = "complement", .fn = t_complement},
};

const struct P96TestGroup DrawLineGroup = {
    "DrawLine", TESTS, (int)countof(TESTS)
};
