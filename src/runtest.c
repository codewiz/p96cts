// SPDX-License-Identifier: 0BSD
//
// Run one testcase: poison the scene, render it, and either capture the
// result as the golden or compare it against one, reporting PASS or the
// failure with its first differing pixels and images. main.c owns everything
// around this -- arguments, modes, the screen and the loop over testcases --
// and hands in a struct TestOpts with just what one run needs.

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p96cts.h"
#include "gfx.h"
#include "layer.h"
#include "datatype.h"
#include "pngio.h"
#include "report.h"
#include "runtest.h"
#include "rtg.h"
#include "timer.h"
#include "wall.h"

#define MAX_REPORTED_DIFFS 8

// "<dir>/<name><suffix>", freshly allocated, or NULL. On the heap rather than
// in a buffer on the stack: a Shell gives a command 4K of stack by default,
// and paths get composed underneath libpng, which wants the rest of it.
static char *image_path(const char *dir, const char *name, const char *suffix) {
    char *path = NULL;

    if (asprintf(&path, "%s/%s%s", dir, name, suffix) < 0) {
        rpt_errorf("out of memory composing a path for %s", name);
        return NULL;
    }
    return path;
}

// CreateDir() makes one level, so walk the path creating each component.
// Components that already exist fail harmlessly with ERROR_OBJECT_EXISTS.
static void make_path(const char *path) {
    char *buf = strdup(path);

    if (!buf)
        return;
    for (int i = 0; buf[i]; i++) {
        if (buf[i] != '/')
            continue;
        buf[i] = 0;
        BPTR lock = CreateDir((STRPTR)buf);
        if (lock)
            UnLock(lock);
        buf[i] = '/';
    }
    BPTR lock = CreateDir((STRPTR)buf);
    if (lock)
        UnLock(lock);
    free(buf);
}

// As image_path(), for a file this run is about to write: the directory is
// created here rather than up front, so a run that writes nothing -- every
// scene passing, which is the common case -- leaves no empty output/<monitor>/
// <mode> tree behind.
static char *out_path(const struct TestOpts *o, const char *name,
                      const char *suffix) {
    char *path = image_path(o->dir, name, suffix);

    if (path)
        make_path(o->dir);
    return path;
}

// One channel of a 15/16-bit pixel read back as 8 bits. Nothing specifies how
// the 5 or 6 bits get widened: P96 shifts in zeros, which is what the goldens
// hold, while repeating the channel's top bits is the more exact conversion.
// Both are right, so any value from the first to the second passes.
static bool channel_matches(UBYTE got, UBYTE gold, int bits) {
    return got >= gold && got <= (UBYTE)(gold | (gold >> bits));
}

// Whether the pixel at byte offset p matches the golden.
static bool pixel_matches(const UBYTE *idx, const UBYTE *gold, ULONG p,
                          const struct TestOpts *o) {
    if (o->depth == 15 || o->depth == 16) {
        const int green = o->depth == 16 ? 6 : 5;

        return channel_matches(idx[p], gold[p], 5) &&
               channel_matches(idx[p + 1], gold[p + 1], green) &&
               channel_matches(idx[p + 2], gold[p + 2], 5);
    }
    if (o->bpp == 1)
        return idx[p] == gold[p];
    return idx[p] == gold[p] && idx[p + 1] == gold[p + 1] && idx[p + 2] == gold[p + 2];
}

// The comparison itself: how many pixels differ from the golden. Pixels under
// the obscuring clip layers are excluded -- what a readback returns there is
// not the scene's output -- as they are from the diff listing and diff image.
//
// A scene that matches byte for byte takes one memcmp(). Only CLIP has pixels
// to leave out, so without it the loop skips layer_point_obscured().
static ULONG count_diffs(const UBYTE *idx, const UBYTE *gold,
                         const struct TestOpts *o) {
    const ULONG size = (ULONG)o->w * o->h * o->bpp;
    ULONG bad = 0;

    if (!memcmp(idx, gold, size))
        return 0;
    if (!o->clip) {
        for (ULONG p = 0; p < size; p += o->bpp)
            if (!pixel_matches(idx, gold, p, o))
                bad++;
        return bad;
    }
    for (SHORT y = 0; y < o->h; y++)
        for (SHORT x = 0; x < o->w; x++) {
            ULONG p = ((ULONG)y * o->w + x) * o->bpp;

            if (!layer_point_obscured(x, y) && !pixel_matches(idx, gold, p, o))
                bad++;
        }
    return bad;
}

// png_read(), or dt_read_pic() with DATATYPES, adding the time it took to
// times->load_us. Returns what they return: a buffer of *w by *h pixels, rows
// packed, which the caller frees with FreeVec(), or NULL.
static UBYTE *timed_read_pic(const char *path, SHORT *w, SHORT *h, const struct TestOpts *o,
                             struct Times *times) {
    struct EClockVal t0, t1;

    timer_now(&t0);
    UBYTE *px = o->datatypes ? dt_read_pic(path, w, h, o->bpp) : png_read(path, w, h, o->bpp);
    timer_now(&t1);
    times->load_us += eclock_micros(&t0, &t1);
    return px;
}

// png_write(), adding the time it took to times->save_us. Out of line: inlined
// at its three calls, it took run_mode() over the stack limit.
[[gnu::noinline]] static int timed_write_pic(const char *path, const UBYTE *px,
                                             const struct TestOpts *o, struct Times *times) {
    struct EClockVal t0, t1;

    timer_now(&t0);
    const int r = png_write(path, px, o->w, o->h, o->bpp);
    timer_now(&t1);
    times->save_us += eclock_micros(&t0, &t1);
    return r;
}

// Keep what a failing scene rendered, and a picture of where it went wrong:
// <test>.fail.png is the render itself, <test>.diff.png marks the differing
// pixels in red over the golden dimmed to gray -- at full intensity the scene
// buries a few single-pixel diffs. Returns true if an image could not be
// written.
static bool write_failure_images(const char *name, const UBYTE *idx, const UBYTE *gold,
                                 const struct TestOpts *o, struct Times *times) {
    bool failed = false;
    int bpp = o->bpp;

    char *path = out_path(o, name, ".fail.png");
    if (!path || timed_write_pic(path, idx, o, times))
        failed = true;
    else
        rptf("       captured %s", path);
    free(path);

    UBYTE *d = (UBYTE *)AllocVec((ULONG)o->w * o->h * bpp, MEMF_CLEAR);
    if (!d) {
        rpt_errorf("WARNING: failed to allocate diff buffer for %s", name);
        return failed;
    }
    for (SHORT y = 0; y < o->h; y++)
        for (SHORT x = 0; x < o->w; x++) {
            ULONG p = ((ULONG)y * o->w + x) * bpp;
            bool same = layer_point_obscured(x, y) ||
                        pixel_matches(idx, gold, p, o);
            if (bpp != 3) {
                d[p] = !same ? 2 : (gold[p] ? 5 : 0);
            } else if (!same) {
                d[p] = 255;
                d[p + 1] = d[p + 2] = 0;
            } else {
                UBYTE gray = (UBYTE)((gold[p] + gold[p + 1] + gold[p + 2]) / 6);
                d[p] = d[p + 1] = d[p + 2] = gray;
            }
        }

    path = out_path(o, name, ".diff.png");
    if (!path || timed_write_pic(path, d, o, times))
        failed = true;
    else
        rptf("       wrote difference to %s", path);
    free(path);
    FreeVec(d);
    return failed;
}

// Compare a rendered scene against its golden and report the result: PASS, or
// the differing pixel count, the first few differing pixels by coordinate.
// Returns true when the scene fails.
static bool diff_scene(const char *name, ULONG us, const UBYTE *idx, const UBYTE *gold, SHORT gw,
                       SHORT gh, const struct TestOpts *o, struct Times *times) {
    int bpp = o->bpp;
    int shown = 0;

    if (gw != o->w || gh != o->h) {
        rpt_failure(name, us, "golden is %dx%d, scene is %dx%d", gw, gh, o->w,
                    o->h);
        return true;
    }

    ULONG bad = count_diffs(idx, gold, o);
    if (!bad) {
        rpt_success(name, us);
        return false;
    }

    rpt_failure(name, us, "%lu of %lu pixels differ", (unsigned long)bad,
                (unsigned long)((ULONG)o->w * o->h));

    for (SHORT y = 0; y < o->h && shown < MAX_REPORTED_DIFFS; y++)
        for (SHORT x = 0; x < o->w && shown < MAX_REPORTED_DIFFS; x++) {
            ULONG p = ((ULONG)y * o->w + x) * bpp;
            if (layer_point_obscured(x, y) || pixel_matches(idx, gold, p, o))
                continue;
            if (bpp == 3)
                rptf("       at %3d,%3d golden %02X%02X%02X, got %02X%02X%02X",
                     x, y, gold[p], gold[p + 1], gold[p + 2], idx[p],
                     idx[p + 1], idx[p + 2]);
            else
                rptf("       at %3d,%3d golden %3d, got %3d", x, y, gold[p],
                     idx[p]);
            shown++;
        }
    if (bad > (ULONG)shown)
        rptf("       ... and %lu more", (unsigned long)(bad - shown));
    write_failure_images(name, idx, gold, o, times);
    return true;
}

// Prepare the shared RastPort for a testcase: lay a loud checkerboard into the
// scene, then reset the render state to a known default.
//
// The poison catches a test that fails to paint every pixel it compares -- it
// shows the leftover and fails against its golden, instead of passing on
// whatever the previous test left there. The state reset (draw mode, pens,
// write mask, line pattern) keeps a test from inheriting anything from whatever
// ran before it, so results cannot depend on the order tests run in.
static void reset_scene(struct RastPort *rp, const struct TestOpts *o) {
    const SHORT cell = 16;
    ULONG color[2] = {
        gfx_color(0xAA, 0xFF00FFUL),
        gfx_color(0x55, 0xFFFF00UL),
    };
    int row = 0;

    rp->Mask = 0xFF; // so the fill reaches every plane
    for (SHORT y = 0; y < o->h; y += cell) {
        SHORT y2 = y + cell - 1 < o->h ? y + cell - 1 : o->h - 1;
        int i = row;

        for (SHORT x = 0; x < o->w; x += cell) {
            SHORT x2 = x + cell - 1 < o->w ? x + cell - 1 : o->w - 1;

            gfx_fill(rp, x, y, x2, y2, color[i]);
            i ^= 1;
        }
        row ^= 1;
    }

    SetABPenDrMd(rp, 1, 0, JAM1);
    SetDrPt(rp, 0xFFFF);
    rp->Mask = 0xFF;
}

// Render one testcase and capture or compare it, adding where its time went to
// *times. Returns true on failure.
//
// `name` is the testcase's full "<group>-<test>" name: the group qualifies it,
// so two groups can both have an "edges" scene and their images cannot
// collide in golden/. The walls are drawn through bitmap_rp, a RastPort on the
// same bitmap with no Layer, so around a moved scene they also cover the screen
// outside its layer.
bool run_test(const struct P96Test *t, const char *name, struct RastPort *rp,
              struct RastPort *bitmap_rp, const struct TestOpts *o, struct Times *times) {
    bool failed = false;
    int bpp = o->bpp;
    SHORT gw, gh;
    struct EClockVal t0, t1;
    struct Wall wall = {
        .scene_x = o->x,
        .scene_y = o->y,
        .scene_w = o->w,
        .scene_h = o->h,
        .screen_w = o->screen_w,
        .screen_h = o->screen_h,
        .bpp = o->bpp,
        .depth = o->depth,
    };
    timer_now(&t0);
    build_walls(bitmap_rp, &wall);
    reset_scene(rp, o);
    timer_now(&t1);
    times->setup_us += eclock_micros(&t0, &t1);

    // The render time is the scene alone, blitter completion included; walls,
    // readback and comparison are harness overhead and stay outside.
    timer_now(&t0);

    t->fn(rp, o->w, o->h);
    // Wait for the blitter before reading the scene back.
    WaitBlit();

    timer_now(&t1);
    const ULONG us = eclock_micros(&t0, &t1);

    times->render_us += us;
    if (wall_broken(bitmap_rp, &wall, name, us))
        return true;
    if (o->clip && layer_clip_broken(name, us))
        return true;
    UBYTE *idx = bpp == 3 ? rtg_read_rgb(rp, 0, 0, o->w, o->h)
                          : gfx_read_pens(rp, 0, 0, o->w, o->h, o->depth);
    if (!idx) {
        rpt_failure(name, us, "memory allocation failed");
        return true;
    }
    if (o->capture) {
        char *path = out_path(o, name, ".png");
        if (!path || timed_write_pic(path, idx, o, times))
            failed = true;
        else
            rptf("captured %s (%lu.%03lums)", path,
                 (unsigned long)(us / 1000), (unsigned long)(us % 1000));
        free(path);
        FreeVec(idx);
        return failed;
    }

    UBYTE *gold = NULL;
    {
        char *path = image_path(o->golden_dir, name, ".png");
        if (path)
            gold = timed_read_pic(path, &gw, &gh, o, times);
        if (!gold) {
            rpt_failure(name, us, "no golden at %s", path ? path : "?");
            free(path);
            FreeVec(idx);
            return true;
        }
        free(path);
    }

    failed = diff_scene(name, us, idx, gold, gw, gh, o, times);
    FreeVec(gold);
    FreeVec(idx);
    return failed;
}
