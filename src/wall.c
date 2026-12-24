// SPDX-License-Identifier: 0BSD
//
// The screen is bigger than the scene, and a testcase's drawing is not clipped
// to the scene: the RastPort has either no Layer at all or one from the scene's
// top left corner to the bitmap's bottom right. The rest of the screen is
// walled off the way MungWall fences a heap allocation: painted before a
// testcase runs, checked after, and any change to it is the testcase writing
// where it must not.
//
// Split out of main.c, which is left with argument parsing and the run loop.

#include <proto/exec.h>
#include <graphics/rastport.h>
#include <string.h>

#include "gfx.h"
#include "report.h"
#include "rtg.h"
#include "wall.h"

// Bricks rather than one flat fill: a stray write is invisible against a wall
// painted the value it happens to write, but against alternating shades it has
// to match the brick it landed in. The shade is a function of position, so
// checking is a recomputation rather than a stored copy, and painting needs
// only RectFill -- never the primitive the testcase might be breaking.
#define WALL_CELL 32

// Odd courses start half a brick in, so the wall runs in bond like brickwork.
// Besides looking the part, it stops the vertical joints lining up, so an
// axis-aligned stray fill crosses more bricks than it would on a plain grid.
static SHORT wall_bond(SHORT y) {
    return (SHORT)(((y / WALL_CELL) & 1) * (WALL_CELL / 2));
}

// Four dark shades of brick, taken from the 3-3-2 cube in palette.c so a
// palette run and a truecolor run look the same. They share a green gun and no
// blue, varying only in red, which keeps them a single dark brown-to-brick-red
// family: the wall frames a scene and should not compete with it for attention.
//
// Detection needs colors a testcase would not write, not many colors -- a stray
// fill in one shade still shows up against the other three. None is pen 0, so
// cleared memory does not read as an intact wall.
static const struct {
    UBYTE pen;
    ULONG rgb;
} WALL_SHADE[4] = {
    {9, 0x00242400UL},  // darkest
    {10, 0x00482400UL}, // dark brown
    {11, 0x006C2400UL}, // brown
    {12, 0x00902400UL}, // brick red
};

// Stepping the course by two keeps every brick a different shade from the one
// beside it and from either brick it overlaps in the course below, so no two
// touching bricks ever merge: the bond shifts the brick index by 0 or 1 between
// courses, and neither leaves the shade unchanged.
static int wall_shade(SHORT x, SHORT y) {
    const SHORT course = (SHORT)(y / WALL_CELL);
    const SHORT brick = (SHORT)((x + wall_bond(y)) / WALL_CELL);

    return (brick + 2 * course) & 3;
}

// Check one wall row: row holds the w pixels read back from x0,y. Returns the
// offset of the first pixel that is not its brick's shade, or -1. Goes a brick
// at a time, since the shade only changes at a joint.
static SHORT wall_row_broken(const struct Wall *wall, const UBYTE *row, SHORT x0, SHORT y,
                             SHORT w) {
    const SHORT bond = wall_bond(y);

    for (SHORT x = 0; x < w;) {
        SHORT end = (SHORT)(((x0 + x + bond) / WALL_CELL + 1) * WALL_CELL - bond - x0);
        const int s = wall_shade((SHORT)(x0 + x), y);

        if (end > w)
            end = w;
        if (wall->bpp == 3) {
            const UBYTE *e = wall->shade_expect[s];

            for (; x < end; x++) {
                const UBYTE *q = row + (ULONG)x * 3;

                if (q[0] != e[0] || q[1] != e[1] || q[2] != e[2])
                    return x;
            }
        } else {
            const UBYTE pen = WALL_SHADE[s].pen;

            for (; x < end; x++)
                if (row[x] != pen)
                    return x;
        }
    }
    return -1;
}

static void build_wall(struct RastPort *rp, SHORT bx, SHORT by, SHORT bw,
                       SHORT bh) {
    SHORT y = by;

    // Bricks sit on an absolute grid, so the first course or column of a wall
    // that does not start on a boundary is partial.
    while (y < by + bh) {
        SHORT y2 = (SHORT)((y / WALL_CELL + 1) * WALL_CELL - 1);
        const SHORT bond = wall_bond(y);
        SHORT x = bx;

        if (y2 > by + bh - 1)
            y2 = (SHORT)(by + bh - 1);
        while (x < bx + bw) {
            SHORT x2 =
                (SHORT)(((x + bond) / WALL_CELL + 1) * WALL_CELL - bond - 1);
            const int s = wall_shade(x, y);

            if (x2 > bx + bw - 1)
                x2 = (SHORT)(bx + bw - 1);
            gfx_fill(rp, x, y, x2, y2,
                     gfx_color(WALL_SHADE[s].pen, WALL_SHADE[s].rgb));
            x = (SHORT)(x2 + 1);
        }
        y = (SHORT)(y2 + 1);
    }
}

#define WALL_STRIPS 4

// The wall strips as x, y, width, height: left and right of the scene, the
// whole height of the screen, then above and below it. A strip with no width
// or height is empty.
static void wall_strips(const struct Wall *wall, SHORT rect[WALL_STRIPS][4]) {
    const SHORT x = wall->scene_x, y = wall->scene_y;
    const SHORT x2 = (SHORT)(x + wall->scene_w), y2 = (SHORT)(y + wall->scene_h);
    const SHORT r[WALL_STRIPS][4] = {
        {0, 0, x, wall->screen_h},
        {x2, 0, (SHORT)(wall->screen_w - x2), wall->screen_h},
        {x, 0, wall->scene_w, y},
        {x, y2, wall->scene_w, (SHORT)(wall->screen_h - y2)},
    };

    memcpy(rect, r, sizeof r);
}

// A truecolor screen does not read back the nominal shade values: 15/16-bit
// formats quantize the channels as they render. Rather than predicting each
// format's rounding, sample the first pixel of every shade from the freshly
// painted wall; a shade the wall never shows is one no later check needs.
//
// One row per course, until all four shades are seen: four bricks side by side
// have them all, so a strip at least 128 pixels wide needs its first row only.
// Reading back the whole wall instead took longer than rendering the scenes.
static void calibrate_shades(struct RastPort *rp, struct Wall *wall) {
    SHORT rect[WALL_STRIPS][4];
    int seen = 0;

    wall_strips(wall, rect);
    for (int i = 0; i < WALL_STRIPS && seen != 0xF; i++) {
        const SHORT bx = rect[i][0], by = rect[i][1];
        const SHORT bw = rect[i][2], bh = rect[i][3];

        if (bw <= 0)
            continue;
        for (SHORT y = by; y < by + bh && seen != 0xF; y += WALL_CELL) {
            UBYTE *px = rtg_read_rgb(rp, bx, y, bw, 1);

            if (!px)
                continue;
            for (SHORT x = 0; x < bw; x++) {
                const int s = wall_shade((SHORT)(bx + x), y);

                if (seen & (1 << s))
                    continue;
                const UBYTE *q = px + (ULONG)x * 3;
                wall->shade_expect[s][0] = q[0];
                wall->shade_expect[s][1] = q[1];
                wall->shade_expect[s][2] = q[2];
                seen |= 1 << s;
            }
            FreeVec(px);
        }
    }
}

// rp has no Layer, so the walls also cover the screen left of and above a moved
// scene's layer.
void build_walls(struct RastPort *rp, struct Wall *wall) {
    SHORT rect[WALL_STRIPS][4];

    rp->Mask = 0xFF;
    wall_strips(wall, rect);
    for (int i = 0; i < WALL_STRIPS; i++)
        if (rect[i][2] > 0 && rect[i][3] > 0)
            build_wall(rp, rect[i][0], rect[i][1], rect[i][2], rect[i][3]);
    if (wall->bpp == 3)
        calibrate_shades(rp, wall);
}

// True if a wall was written through, naming the first pixel found.
// `micros` is the scene's render time, passed through to the verdict line.
bool wall_broken(struct RastPort *rp, const struct Wall *wall,
                 const char *name, ULONG micros) {
    SHORT rect[WALL_STRIPS][4];

    wall_strips(wall, rect);

    for (int i = 0; i < WALL_STRIPS; i++) {
        const SHORT bx = rect[i][0], by = rect[i][1];
        const SHORT bw = rect[i][2], bh = rect[i][3];
        UBYTE *px;

        if (bw <= 0 || bh <= 0)
            continue;
        px = wall->bpp == 3 ? rtg_read_rgb(rp, bx, by, bw, bh)
                            : gfx_read_pens(rp, bx, by, bw, bh, wall->depth);
        if (!px)
            continue; // no memory to check with is not evidence of overdraw

        for (SHORT y = 0; y < bh; y++) {
            const SHORT x = wall_row_broken(wall, px + (ULONG)y * bw * wall->bpp, bx,
                                            (SHORT)(by + y), bw);

            if (x < 0)
                continue;
            rpt_failure(name, micros, "drew outside the scene at %d,%d", bx + x, by + y);
            FreeVec(px);
            return true;
        }
        FreeVec(px);
    }
    return false;
}
