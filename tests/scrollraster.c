// SPDX-License-Identifier: 0BSD
//
// ScrollRaster() and ScrollRasterBF() testcases.
//
// ScrollRaster() copies the part of the rectangle that stays visible and fills
// the vacated strip with RectFill(). Unlike in the other groups, the pen and
// draw mode of that fill are chosen by graphics.library, not by the scene. A
// regression in RectFill()'s draw mode handling once broke the fill in
// ScrollRaster() while every RectFill and blit scene still passed.
//
// Positive dx and dy move the contents towards (0,0): a positive dy scrolls up
// and vacates a strip at the bottom.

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

// Pens with their bits spread across the byte, so a wrong pen differs from the
// right one in several bits.
#define FG 0x5A
#define BG 0xA5
#define VACATED 0xC6

// --- directions -------------------------------------------------------------

// Scroll a quadrant inset by a margin. The untouched border shows any
// displacement, and catches a scroll that writes outside its rectangle.
static void scroll_quadrant(struct RastPort *rp, SHORT qx, SHORT qy, SHORT qw,
                            SHORT qh, SHORT dx, SHORT dy) {
    SHORT m = 6;

    ScrollRaster(rp, dx, dy, qx + m, qy + m, qx + qw - 1 - m, qy + qh - 1 - m);
}

// One quadrant per direction, over the backdrop. An overlapping copy done in
// the wrong direction smears a row or column instead of moving the picture:
// the failure ClipBlit-overlap looks for, here through graphics.library's own
// blit.
//
// The distances are odd and distinct. The backdrop is dithered in 4x4 cells,
// so a multiple of 4 would leave the dither unchanged and could hide a smear.
static void t_directions(struct RastPort *rp, SHORT w, SHORT h) {
    SHORT qw = w / 2, qh = h / 2;

    backdrop(rp, w, h);

    // JAM2, so the vacated strip gets BgPen whichever way graphics.library
    // fills it. The other draw modes are t_drawmodes' subject.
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

// Scroll distance per column: all distinct, so one scroll of the whole grid
// cannot pass for eight; none a multiple of 4, the dither period; and some
// beyond 16, a whole word.
static const SHORT BANDS[COLS] = {5, 9, 13, 17, 21, 25, 29, 33};
#define BAND_MAX 33

// Scroll one tile up by band pixels. The strip it vacates is first filled with
// VACATED, a pen used nowhere else: COMPLEMENT inverts it, and a mode that
// fills nothing leaves it unchanged, so both are recognizable.
static void mode_tile(struct RastPort *rp, SHORT x, SHORT y, SHORT tw, SHORT th,
                      SHORT band, UBYTE mode, bool bf) {
    SHORT top = th - band;

    gfx_fill(rp, x, y + top, x + tw - 1, y + th - 1, gfx_pen(VACATED));

    // After the fill: gfx_fill() changes the pens and the draw mode.
    SetABPenDrMd(rp, gfx_pen(FG), gfx_pen(BG), mode);
    if (bf)
        ScrollRasterBF(rp, 0, band, x, y, x + tw - 1, y + th - 1);
    else
        ScrollRaster(rp, 0, band, x, y, x + tw - 1, y + th - 1);
}

// One tile per draw mode, so the vacated strips show how graphics.library
// fills them in each mode. The tiles scroll the backdrop rather than flat
// color, so a column scrolled by the wrong amount breaks the horizon against
// its neighbours.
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
// headers lack it. Bounds is the rectangle to fill in bitmap coordinates,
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
// run at a time, through a copy of the RastPort with Layer NULL, as the
// InstallLayerHook() autodoc asks: the RastPort passed in can be the layer's
// own, which would move Bounds by the layer's position a second time.
static ULONG stripe_hook(struct Hook *hook __asm("a0"),
                         struct RastPort *layer_rp __asm("a2"),
                         struct BackFillMessage *m __asm("a1")) {
    const LONG ox = m->OffsetX - m->Bounds.MinX;
    const LONG oy = m->OffsetY - m->Bounds.MinY;
    struct RastPort bare = *layer_rp, *rp = &bare;

    (void)hook;
    bare.Layer = NULL;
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

// Origin of the scene's hook layer, from the scene's own: odd and different on
// each axis, so layer and bitmap coordinates differ, and so do the X and Y
// offsets.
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
        const SHORT ox = gfx_origin_x(rp), oy = gfx_origin_y(rp);

        l = CreateUpfrontHookLayer(li, rp->BitMap, ox + HOOK_LAYER_X, oy + HOOK_LAYER_Y,
                                   ox + w - 1, oy + h - 1, LAYERSIMPLE, LAYERS_NOBACKFILL, NULL);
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

// Distances: zero, one each way, 15 and -17 on either side of a 16-pixel word,
// and two that move everything out. OVER_EXTENT is one more than the scrolled
// extent, resolved per axis because the tiles are not square; 4096 is far
// beyond it. The last two show whether a scroll past the extent is ignored or
// clears the whole rectangle, and whether both distances agree.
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

    // Horizontal scrolls on the top row, vertical on the bottom, so each axis
    // is checked on its own.
    for (int i = 0; i < n; i++) {
        SHORT x = i * tw;
        SHORT dx = AMOUNTS[i] == OVER_EXTENT ? rectw + 1 : AMOUNTS[i];
        SHORT dy = AMOUNTS[i] == OVER_EXTENT ? recth + 1 : AMOUNTS[i];

        ScrollRaster(rp, dx, 0, x + 2, 2, x + tw - 3, th - 3);
        ScrollRaster(rp, 0, dy, x + 2, th + 2, x + tw - 3, h - 3);
    }
}

static const struct P96Test TESTS[] = {
    // no_clip: in a simple-refresh layer, scrolling a source the clip layers
    // obscure leaves damage that nothing repaints.
    {.name = "directions", .fn = t_directions, .no_clip = true},
    {.name = "drawmodes", .fn = t_drawmodes, .no_clip = true},
    // backfill also because its own layer would cover the clip layers.
    {.name = "backfill", .fn = t_backfill, .no_clip = true},
    {.name = "amounts", .fn = t_amounts, .no_clip = true},
};

const struct P96TestGroup ScrollRasterGroup = {
    "ScrollRaster", TESTS, (int)countof(TESTS)
};
