// SPDX-License-Identifier: 0BSD
//
// ScrollRaster() and ScrollRasterBF() testcases.
//
// ScrollRaster is the only call the suite covers that pairs an overlapping blit
// with a fill: the scroll is a copy of the region that stays on screen, and the
// strip it vacates is a RectFill. Both reach the driver, but unlike every other
// group here the fill's pen and draw mode are chosen by graphics.library rather
// than by the scene. That is a blind spot worth closing on its own -- a change
// to RectFill's draw mode handling once stopped scrolling clearing anything at
// all, while every direct RectFill and blit scene here still passed.
//
// dx and dy are the distance the contents move towards (0,0), so a positive dy
// scrolls the picture up and vacates a strip along the bottom edge.

#include <graphics/clip.h>
#include <graphics/gfxmacros.h>
#include <graphics/layers.h>
#include <graphics/rastport.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <utility/hooks.h>

#include "p96cts.h"
#include "countof.h"
#include "gfx.h"
#include "backdrop.h"

extern struct Library *LayersBase;

// Pens with their bits spread across the byte, so a wrong one is not a near
// miss of a right one.
#define FG 0x5A
#define BG 0xA5
#define VACATED 0xC6

// --- directions -------------------------------------------------------------

// Scroll a quadrant, inset by a margin so undisturbed pixels are left on all
// four sides: that is what a displacement is read against, and it also catches
// a scroll that writes outside the rectangle it was given.
static void scroll_quadrant(struct RastPort *rp, SHORT qx, SHORT qy, SHORT qw,
                            SHORT qh, SHORT dx, SHORT dy) {
    SHORT m = 6;

    ScrollRaster(rp, dx, dy, qx + m, qy + m, qx + qw - 1 - m, qy + qh - 1 - m);
}

// All four directions at once, a quadrant each, over the backdrop. A scroll
// that walks its copy the wrong way smears one row or column through the
// picture rather than moving it, which is the same failure ClipBlit-overlap
// looks for but reached through graphics.library's own blit call.
//
// The distances are odd and unequal so no two quadrants can agree by accident.
// Odd matters for its own reason too: the backdrop is dithered on a 4x4 cell,
// so a multiple of 4 would leave the pattern looking untouched and hide a smear
// inside what reads as flat color.
static void t_directions(struct RastPort *rp, SHORT w, SHORT h) {
    SHORT qw = w / 2, qh = h / 2;

    backdrop(rp, w, h);

    // JAM2 with a background pen, so the vacated strip lands on one definite
    // color however graphics.library asks for it. Which pen each draw mode
    // produces is t_drawmodes' subject, not this one's.
    SetABPenDrMd(rp, gfx_pen(FG), gfx_pen(BG), JAM2);

    scroll_quadrant(rp, 0, 0, qw, qh, 0, 17);   // up
    scroll_quadrant(rp, qw, 0, qw, qh, 0, -21); // down
    scroll_quadrant(rp, 0, qh, qw, qh, 7, 0);   // left
    scroll_quadrant(rp, qw, qh, qw, qh, -9, 0); // right
}

// --- drawmodes --------------------------------------------------------------

#define COLS 8

// The eight mode combinations, in the order the RectFill and BltPattern grids
// render them.
static const UBYTE MODES[COLS] = {
    JAM1,
    JAM1 | INVERSVID,
    JAM1 | COMPLEMENT,
    JAM1 | INVERSVID | COMPLEMENT,
    JAM2,
    JAM2 | INVERSVID,
    JAM2 | COMPLEMENT,
    JAM2 | INVERSVID | COMPLEMENT,
};

// How far each column scrolls. All distinct, so one scroll of the whole grid
// cannot pass for eight scrolls of a tile; none a multiple of 4, to stay off
// the backdrop's dither phase; and spanning 16, since a scroll can go wrong
// only past a word.
static const SHORT BANDS[COLS] = {5, 9, 13, 17, 21, 25, 29, 33};
#define BAND_MAX 33

// One tile of the grid, scrolled up over whatever the grid drew underneath.
//
// Prime the strip the scroll will vacate in a tone of its own, since the scroll
// leaves it holding its old contents before the fill runs: COMPLEMENT then
// shows this tone inverted, and a mode that fills nothing shows it untouched.
// Both stay distinguishable from every other pen in the scene.
static void mode_tile(struct RastPort *rp, SHORT x, SHORT y, SHORT tw, SHORT th,
                      SHORT band, UBYTE mode, bool bf) {
    SHORT top = th - band;

    gfx_fill(rp, x, y + top, x + tw - 1, y + th - 1, gfx_pen(VACATED));

    // After the fills, because gfx_fill() sets the pen and the draw mode.
    SetABPenDrMd(rp, gfx_pen(FG), gfx_pen(BG), mode);
    if (bf)
        ScrollRasterBF(rp, 0, band, x, y, x + tw - 1, y + th - 1);
    else
        ScrollRaster(rp, 0, band, x, y, x + tw - 1, y + th - 1);
}

// The eight draw modes across, one tile each. Only the mode varies between
// tiles, so the strips read out how graphics.library asks for the vacated area
// to be filled -- the one thing about ScrollRaster a caller cannot see any
// other way.
//
// Scrolling the backdrop is what makes it readable. A column that moved by the
// wrong amount breaks the horizon against its neighbours, where flat bands
// would look alike however far they slid.
static void t_drawmodes(struct RastPort *rp, SHORT w, SHORT h) {
    SHORT tw = w / COLS;
    SHORT th = h - 16;

    backdrop(rp, w, h);
    if (tw < 8 || th < BAND_MAX * 2)
        return;

    for (SHORT c = 0; c < COLS; c++)
        mode_tile(rp, c * tw, 8, tw, th, BANDS[c], MODES[c], false);
}

// --- backfill ---------------------------------------------------------------

// The backfill hook message, from the InstallLayerHook() autodoc; the NDK
// headers lack it. Bounds is the rectangle to fill in RastPort coordinates,
// OffsetX/OffsetY its top left corner in layer coordinates.
struct BackFillMessage {
    struct Layer *Layer;
    struct Rectangle Bounds;
    LONG OffsetX;
    LONG OffsetY;
};

#define STRIPE_A 0x3C
#define STRIPE_B 0xC3

// Stripe phase of the pixel at layer coordinates (lx, ly). 2x + y rather than
// x + y, so swapped X and Y offsets also shift the stripes.
static LONG stripe(LONG lx, LONG ly) {
    return ((2 * lx + ly) >> 2) & 1;
}

// Backfill hook drawing diagonal stripes in layer coordinates, so the pattern
// does not depend on how the area is split into rectangles. Fills each row one
// run at a time.
static ULONG stripe_hook(struct Hook *hook __asm("a0"),
                         struct RastPort *rp __asm("a2"),
                         struct BackFillMessage *m __asm("a1")) {
    const LONG ox = m->OffsetX - m->Bounds.MinX;
    const LONG oy = m->OffsetY - m->Bounds.MinY;

    (void)hook;
    for (LONG y = m->Bounds.MinY; y <= m->Bounds.MaxY; y++) {
        for (LONG x = m->Bounds.MinX; x <= m->Bounds.MaxX;) {
            const LONG s = stripe(ox + x, oy + y);
            LONG end = x;

            while (end < m->Bounds.MaxX && stripe(ox + end + 1, oy + y) == s)
                end++;
            gfx_fill(rp, (SHORT)x, (SHORT)y, (SHORT)end, (SHORT)y,
                     gfx_pen(s ? STRIPE_A : STRIPE_B));
            x = end + 1;
        }
    }
    return 0;
}

// Origin of the scene's layer: odd and different on each axis, so layer and
// bitmap coordinates differ, and so do the X and Y offsets.
#define HOOK_LAYER_X 3
#define HOOK_LAYER_Y 5

// ScrollRasterBF() fills the vacated strip with EraseRect() instead of
// RectFill(). The grid has 16 tiles at half the width, each draw mode on an
// even and an odd tile.
//
// Even tiles draw through the scene's RastPort. Bare, EraseRect() clears;
// under LAYER, the layer's default backfill clears too. Every strip must come
// out pen 0, which the backdrop does not use, whatever the draw mode and pens.
// An implementation that fills through ScrollRaster()'s RectFill() path draws
// the drawmodes strips instead.
//
// Odd tiles draw through a simple-refresh layer of the scene's own, with the
// striped backfill hook, which EraseRect() must call. A strip left primed,
// cleared or filled with a pen means it did not; misaligned stripes mean wrong
// bounds or offsets.
//
// The layer is created and deleted without backfill, so the backdrop and the
// tiles survive both, and the scene draws the same bare and under LAYER. Odd
// tiles scroll 2 more than even ones, keeping all 16 distances distinct and
// odd.
static void t_backfill(struct RastPort *rp, SHORT w, SHORT h) {
    struct Library *opened = NULL;
    // Cast through void (*)(void) for -Wcast-function-type: the hook takes
    // register arguments, HOOKFUNC none.
    struct Hook hook = {.h_Entry = (HOOKFUNC)(void (*)(void))stripe_hook};
    const SHORT tw = w / (2 * COLS), th = h - 16;
    struct Layer_Info *li = NULL;
    struct Layer *l = NULL;

    backdrop(rp, w, h);
    if (tw < 8 || th < (BAND_MAX + 2) * 2)
        return;

    if (!LayersBase)
        LayersBase = opened = OpenLibrary((STRPTR)"layers.library", 39);
    if (LayersBase && (li = NewLayerInfo())) {
        InstallLayerInfoHook(li, LAYERS_NOBACKFILL);
        l = CreateUpfrontHookLayer(li, rp->BitMap, HOOK_LAYER_X, HOOK_LAYER_Y,
                                   w - 1, h - 1, LAYERSIMPLE,
                                   LAYERS_NOBACKFILL, NULL);
        if (l)
            InstallLayerHook(l, &hook);
    }

    for (SHORT c = 0; c < 2 * COLS; c++) {
        const SHORT band = BANDS[c / 2] + (c & 1) * 2;

        if (!(c & 1))
            mode_tile(rp, c * tw, 8, tw, th, band, MODES[c / 2], true);
        else if (l)
            mode_tile(l->rp, c * tw - HOOK_LAYER_X, 8 - HOOK_LAYER_Y, tw, th,
                      band, MODES[c / 2], true);
    }
    WaitBlit();

    if (l) {
        InstallLayerHook(l, LAYERS_NOBACKFILL);
        DeleteLayer(0, l);
    }
    if (li)
        DisposeLayerInfo(li);
    if (opened) {
        CloseLibrary(opened);
        LayersBase = NULL;
    }
}

// --- amounts ----------------------------------------------------------------

// Zero, one either way, and a distance that crosses a 16-pixel word. OVER_EXTENT
// stands for one more than the extent being scrolled, resolved per axis below
// because the tiles are not square: it is the smallest distance that moves
// everything off. Together with the 4096 that follows it, it pins down what
// happens once there is nothing left to copy -- whether that is a distance the
// call declines outright or one it treats as vacating the whole rectangle, and
// whether the two answers agree at 4096.
#define OVER_EXTENT 32767
static const short AMOUNTS[] = {0, 1, -1, 15, -17, OVER_EXTENT, 4096};

static void t_amounts(struct RastPort *rp, SHORT w, SHORT h) {
    int n = (int)countof(AMOUNTS);
    SHORT tw = w / n, th = h / 2;
    SHORT rectw = tw - 4, recth = h - 3 - (th + 2) + 1;

    backdrop(rp, w, h);
    SetABPenDrMd(rp, gfx_pen(FG), gfx_pen(BG), JAM2);

    if (tw < 8 || rectw < 4 || recth < 4)
        return;

    // Horizontally on the top row and vertically on the bottom one, so a
    // distance handled correctly in one axis and not the other cannot pass.
    for (int i = 0; i < n; i++) {
        SHORT x = i * tw;
        SHORT dx = AMOUNTS[i] == OVER_EXTENT ? rectw + 1 : AMOUNTS[i];
        SHORT dy = AMOUNTS[i] == OVER_EXTENT ? recth + 1 : AMOUNTS[i];

        ScrollRaster(rp, dx, 0, x + 2, 2, x + tw - 3, th - 3);
        ScrollRaster(rp, 0, dy, x + 2, th + 2, x + tw - 3, h - 3);
    }
}

static const struct P96Test TESTS[] = {
    // no_clip: scrolling copies within the RastPort, and a source the clip
    // layers obscure turns into unrepainted damage at the destination.
    {.name = "directions", .fn = t_directions, .no_clip = true},
    {.name = "drawmodes", .fn = t_drawmodes, .no_clip = true},
    // backfill also because its own layer would cover the clip layers.
    {.name = "backfill", .fn = t_backfill, .no_clip = true},
    {.name = "amounts", .fn = t_amounts, .no_clip = true},
};

const struct P96TestGroup ScrollRasterGroup = {
    "ScrollRaster", TESTS, (int)countof(TESTS)
};
