# P96CTS -- P96 driver Conformance Test Suite

![P96CTS](logo/p96cts-logo-medium.png)

Tests the rendering of Amiga RTG drivers and of graphics.library's accelerated
drawing, on [P96](https://wiki.icomp.de/wiki/P96),
[PrismRTG](https://github.com/lainejones/PrismRTG) and
[AROS](https://github.com/aros-development-team/AROS).

Each testcase renders a scene and compares it pixel by pixel with a golden
image from P96's software rasterizer. Runs are non-interactive and the exit
code reflects the result, so the suite works as an automated check, even in
an emulator with no display.

On AROS it falls back to `cybergraphics.library` and `graphics.library`.


## Running

Run all tests for a particular monitor and video mode (WxHxD):

    p96cts Z3660 640x480x8

Output looks like:

    p96cts 1.0.1 (15.10.2026) by Bernie Innocenti
    testing Z3660 640x480x8 clut, scene 320x200
    screen bitmap at $40096000-$400E0FFF, VRAM offset $096000-$0E0FFF
    scene at $40096000-$400B52BF, VRAM offset $096000-$0B52BF
    640 bytes per row

    PASS    1.210ms DrawLine-solid
    PASS    1.874ms DrawLine-pattern
    FAIL    2.012ms DrawLine-complement      4 of 64000 pixels differ
           at 247, 72 golden  89, got 166
           at  73,128 golden 202, got  53
           ... and 2 more
           captured output/Z3660/320x200x8/DrawLine-complement.fail.png
           wrote difference to output/Z3660/320x200x8/DrawLine-complement.diff.png
    ...
    total 1402.335ms rendering, 318.904ms scene setup, 2290.162ms loading PNGs, 61.207ms saving PNGs, 9.871s elapsed

The `screen bitmap` and `scene` lines give the first and last byte of each,
and on P96 their VRAM offsets (`P96BMA_MEMORY` - `P96BMA_BOARDMEMBASE`).
Native screens print their bitplane pointers instead. BytesPerRow follows.

PASS and FAIL lines give the scene's render time, up to the end of
`WaitBlit()`. The `total` line gives their sum; the time spent setting up the
scenes, painting the walls around them and poisoning them before each render;
the time spent loading the golden PNGs, and saving captured and failure PNGs
when there were any; then the mode's wall-clock time, which also has
`OpenScreen()`, readback and comparison. A run of all depths ends with an
`all depths` line for the whole run.

Press Esc or Ctrl-C to stop a run after the current scene. In the Shell window, only Ctrl-C works.

Native AGA screens work too, testing graphics.library's own planar rendering
against the same reference:

    p96cts PAL 320x256x8

Reference images live in `golden/WxHxD/`. A failing test writes two images to
`output/<monitor>/WxHxD/`:
- `<test>.fail.png`, what the run actually rendered, and
- `<test>.diff.png`, the differing pixels in red over the golden dimmed to gray.

To regenerate the golden images for a scene size and depth:

    p96cts softrast 320x200x8 CAPTURE


### Arguments

`MONITOR` and `MODE` are positional. Without `MODE`, `p96cts <monitor>` runs
every depth the monitor offers, each at the smallest mode that contains the
scene, and at least 640x480 on an RTG board: some blitters don't handle
narrower screens. With `MODE` as `WxH`, as in `p96cts CyberVision 800x600`,
it runs every depth the monitor offers at that size.

| Argument | Meaning |
|---|---|
| `MONITOR` | Board to render on; `softrast` for the software rasterizer |
| `MODE` | Screen mode as `WxHxD`, or `WxH` for every supported depth (default: every supported depth) |
| `TEST/K` | One testcase as `<group>-<test>`; all of them by default |
| `CAPTURE/S` | Write the reference instead of comparing against it |
| `LAYERX/K/N`, `LAYERY/K/N` | Draw through a Layer whose top left corner, and the scene's, is at this position (see below) |
| `CLIP/S` | Also lay two layers over the scene, so drawing is really clipped |
| `SCENE/K` | Region rendered and compared, as `WxH` (default `320x200`) |
| `GOLDENDIR/K` | Reference directory (default `golden/<scene>x<depth>`) |
| `OUTDIR/K` | Output directory (default `output/<monitor>/<scene>x<depth>`) |
| `REPORTFILE/K` | Also write the report to this file |
| `LISTMODES/S` | Dump the display database and exit |
| `LISTTESTS/S` | List the testcase names `TEST` accepts and exit |
| `HELP/S` | Print this table and exit; `-h` and `--help` work too |


### Layered rendering

Scenes draw into a bare RastPort by default, but applications draw into
windows, through a Layer. `LAYERX=0` draws through one covering the whole
bitmap, which clips nothing, so the same goldens apply:

    p96cts PAL 320x256x8 LAYERX=0

`ScrollRaster-amounts` fails here on purpose: AmigaOS 3.x graphics.library
handles a scroll past the rectangle's extent differently with and without a
Layer, on AGA and P96 alike. The failure is the reproducer.


### Clipping

`CLIP/S` (implies `LAYERX=0`) also crosses the scene with two thin layers, so
every call reaches the driver split into fragments:

    p96cts UAE CLIP

The comparison excludes the covered pixels, so the same goldens apply. Scenes
that cannot run clipped are skipped.


### Moving the scene

With `LAYERX` or `LAYERY` above 0, the layer runs from that position to the
bottom right corner of the screen bitmap, and the scene sits at its top left
corner. A driver then draws at other VRAM addresses and at x positions that
are not a multiple of 16, with the same goldens:

    p96cts CyberVision 1024x768x16 LAYERX=600 LAYERY=500

The `scene` line shows whether the scene crosses a 1 MB boundary.


## Test Results

These are from emulators. If you have an Amiga with an RTG board, please run
the suite and share your results in an issue.

### Amiberry

| scene | PAL | uaegfx | CyberVision | ZZ9000 | PicassoII |
|---|---|---|---|---|---|
| DrawLine-solid | ✅ | ✅ | [❌](https://github.com/codewiz/p96cts/issues/7) | ✅ | ✅ |
| DrawLine-pattern | ✅ | ✅ | [❌](https://github.com/codewiz/p96cts/issues/7) | ✅ | ✅ |
| DrawLine-jam2 | ✅ | ✅ | [❌](https://github.com/codewiz/p96cts/issues/7) | ✅ | ✅ |
| DrawLine-inversvid | ✅ | ✅ | [❌](https://github.com/codewiz/p96cts/issues/7) | ✅ | ✅ |
| DrawLine-complement | ✅ | ✅ | [❌](https://github.com/codewiz/p96cts/issues/7) | ✅ | ✅ |
| RectFill-drawmodes | ✅ | ✅ | ✅ | ✅ | ✅ |
| RectFill-edges | ✅ | ✅ | ✅ | ✅ | ✅ |
| RectFill-invert | ✅ | ✅ | ✅ | ✅ | ✅ |
| ClipBlit-overlap | ✅ | ✅ | ✅ | ✅ | ✅ |
| ClipBlit-disjoint | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltTemplate-offsets | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltTemplate-sizes | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltTemplate-drawmodes | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltTemplate-masks | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltPattern-drawmodes | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltPattern-mask | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltPattern-phase | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-minterms | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-friend | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-offsets | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-sizes | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-planemask | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-writemask | ✅ | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-stencil | [❌](https://github.com/codewiz/p96cts/issues/6) | [✅](https://github.com/BlitterStudio/amiberry/pull/2791) | ✅ | ✅ | ✅ |
| BltBitMap-shallow | ✅ | ✅ | ✅ | ✅ | ✅ |
| BitMapScale-down | ✅ | [❌](https://github.com/codewiz/p96cts/issues/5) | [❌](https://github.com/codewiz/p96cts/issues/5) | [❌](https://github.com/codewiz/p96cts/issues/5) | [❌](https://github.com/codewiz/p96cts/issues/5) |
| BitMapScale-up | ✅ | ✅ | ✅ | ✅ | ✅ |
| BitMapScale-ratios | ✅ | [❌](https://github.com/codewiz/p96cts/issues/5) | [❌](https://github.com/codewiz/p96cts/issues/5) | [❌](https://github.com/codewiz/p96cts/issues/5) | [❌](https://github.com/codewiz/p96cts/issues/5) |
| ScrollRaster-directions | ✅ | ✅ | ✅ | ✅ | ✅ |
| ScrollRaster-drawmodes | ✅ | ✅ | ✅ | ✅ | ✅ |
| ScrollRaster-backfill | ✅ | ✅ | ✅ | ✅ | ✅ |
| ScrollRaster-amounts | ✅ | ✅ | ✅ | ✅ | ✅ |
| PixelArray-pens8 | ✅ | ✅ | ✅ | ✅ | ✅ |
| PixelArray-lut8 | ✅ | ✅ | ✅ | ✅ | ✅ |
| PixelArray-rgb | - | ✅ | ✅ | ✅ | ✅ |

A ❌ links to the bug it found. A `-` is untested.

- **BltBitMap-stencil** on uaegfx needs an Amiberry with the linked fix. Without
  it, the emulator's blitter, shared with WinUAE, runs some backward blits a few
  bytes off per row at 8 and 16 bits, and P96's masked blits from a friend
  bitmap take that path.


### Copperline

| scene | PAL | Z3660 | PicassoII |
|---|---|---|---|
| DrawLine-solid | ✅ | ✅ | ✅ |
| DrawLine-pattern | ✅ | ✅ | ✅ |
| DrawLine-jam2 | ✅ | ✅ | ✅ |
| DrawLine-inversvid | ✅ | ✅ | ✅ |
| DrawLine-complement | ✅ | ✅ | ✅ |
| RectFill-drawmodes | ✅ | ✅ | ✅ |
| RectFill-edges | ✅ | ✅ | ✅ |
| RectFill-invert | ✅ | ✅ | ✅ |
| ClipBlit-overlap | ✅ | ✅ | ✅ |
| ClipBlit-disjoint | ✅ | ✅ | ✅ |
| BltTemplate-offsets | ✅ | ✅ | ✅ |
| BltTemplate-sizes | ✅ | ✅ | ✅ |
| BltTemplate-drawmodes | ✅ | ✅ | ✅ |
| BltTemplate-masks | ✅ | ✅ | ✅ |
| BltPattern-drawmodes | ✅ | ✅ | ✅ |
| BltPattern-mask | ✅ | ✅ | ✅ |
| BltPattern-phase | ✅ | ✅ | ✅ |
| BltBitMap-minterms | ✅ | ✅ | ✅ |
| BltBitMap-friend | ✅ | ✅ | ✅ |
| BltBitMap-offsets | ✅ | ✅ | ✅ |
| BltBitMap-sizes | ✅ | ✅ | ✅ |
| BltBitMap-planemask | ✅ | ✅ | ✅ |
| BltBitMap-writemask | ✅ | ✅ | ✅ |
| BltBitMap-stencil | ✅ | ✅ | ✅ |
| BltBitMap-shallow | ✅ | ✅ | ✅ |
| BitMapScale-down | ✅ | [❌](https://github.com/codewiz/p96cts/issues/5) | [❌](https://github.com/codewiz/p96cts/issues/5) |
| BitMapScale-up | ✅ | ✅ | ✅ |
| BitMapScale-ratios | ✅ | [❌](https://github.com/codewiz/p96cts/issues/5) | [❌](https://github.com/codewiz/p96cts/issues/5) |
| ScrollRaster-directions | ✅ | ✅ | ✅ |
| ScrollRaster-drawmodes | ✅ | ✅ | ✅ |
| ScrollRaster-backfill | ✅ | ✅ | ✅ |
| ScrollRaster-amounts | ✅ | ✅ | ✅ |
| PixelArray-pens8 | ✅ | ✅ | ✅ |
| PixelArray-lut8 | ✅ | ✅ | ✅ |
| PixelArray-rgb | - | ✅ | ✅ |


### PrismRTG

[PrismRTG](https://github.com/lainejones/PrismRTG) replaces Picasso96 with its
own drivers, `Picasso96API.library` and `cybergraphics.library`, and patches
graphics.library's rendering calls, so a red cell is PrismRTG's own
rendering. Tested from current main on uaegfx and ZZ9000 (Amiberry) and on
Z3660 (Copperline main after 1.3.0, with the 16-bit fix for
[#1016](https://github.com/CopperlineHQ/Copperline/issues/1016)), each at 8, 16
and 32 bits; red if any depth fails. The softrast column is PrismRTG's CPU
rendering into fast-RAM bitmaps, on the uaegfx Workbench.

| scene | uaegfx | ZZ9000 | Z3660 | softrast |
|---|---|---|---|---|
| DrawLine-solid | ✅ | ✅ | ✅ | ✅ |
| DrawLine-pattern | ✅ | ✅ | ✅ | ✅ |
| DrawLine-jam2 | ✅ | ✅ | ✅ | ✅ |
| DrawLine-inversvid | ✅ | ✅ | ✅ | ✅ |
| DrawLine-complement | [✅](https://github.com/lainejones/PrismRTG/pull/38) | [✅](https://github.com/lainejones/PrismRTG/pull/38) | [✅](https://github.com/lainejones/PrismRTG/pull/38) | ✅ |
| RectFill-drawmodes | [✅](https://github.com/lainejones/PrismRTG/pull/39) | [✅](https://github.com/lainejones/PrismRTG/pull/39) | [✅](https://github.com/lainejones/PrismRTG/pull/39) | ✅ |
| RectFill-edges | ✅ | ✅ | ✅ | ✅ |
| RectFill-invert | ✅ | ✅ | ✅ | ✅ |
| ClipBlit-overlap | ✅ | ✅ | ✅ | ✅ |
| ClipBlit-disjoint | ✅ | ✅ | ✅ | ✅ |
| BltTemplate-offsets | ✅ | ✅ | ✅ | ✅ |
| BltTemplate-sizes | ✅ | ✅ | ✅ | ✅ |
| BltTemplate-drawmodes | ✅ | ✅ | ✅ | ✅ |
| BltTemplate-masks | ✅ | ✅ | ✅ | ✅ |
| BltPattern-drawmodes | [✅](https://github.com/lainejones/PrismRTG/pull/39) | [✅](https://github.com/lainejones/PrismRTG/pull/39) | [✅](https://github.com/lainejones/PrismRTG/pull/39) | ✅ |
| BltPattern-mask | ✅ | ✅ | ✅ | ✅ |
| BltPattern-phase | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-minterms | [✅](https://github.com/lainejones/PrismRTG/pull/42) | [✅](https://github.com/lainejones/PrismRTG/pull/42) | [✅](https://github.com/lainejones/PrismRTG/pull/42) | ✅ |
| BltBitMap-friend | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-offsets | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-sizes | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-planemask | [✅](https://github.com/lainejones/PrismRTG/pull/41) | [✅](https://github.com/lainejones/PrismRTG/pull/41) | [✅](https://github.com/lainejones/PrismRTG/pull/41) | ✅ |
| BltBitMap-writemask | ✅ | ✅ | ✅ | ✅ |
| BltBitMap-stencil | ✅ | ✅ | ✅ | ❌ |
| BltBitMap-shallow | ✅ | ✅ | ✅ | ✅ |
| BitMapScale-down | [✅](https://github.com/lainejones/PrismRTG/pull/43) | [✅](https://github.com/lainejones/PrismRTG/pull/43) | [✅](https://github.com/lainejones/PrismRTG/pull/43) | ❌ |
| BitMapScale-up | [✅](https://github.com/lainejones/PrismRTG/pull/43) | [✅](https://github.com/lainejones/PrismRTG/pull/43) | [✅](https://github.com/lainejones/PrismRTG/pull/43) | ❌ |
| BitMapScale-ratios | ✅ | ✅ | ✅ | ❌ |
| ScrollRaster-directions | ✅ | ✅ | ✅ | ✅ |
| ScrollRaster-drawmodes | ✅ | ✅ | ✅ | ✅ |
| ScrollRaster-backfill | [✅](https://github.com/lainejones/PrismRTG/commit/6b101fc) | [✅](https://github.com/lainejones/PrismRTG/commit/6b101fc) | [✅](https://github.com/lainejones/PrismRTG/commit/6b101fc) | ✅ |
| ScrollRaster-amounts | [✅](https://github.com/lainejones/PrismRTG/commit/f115209) | [✅](https://github.com/lainejones/PrismRTG/commit/f115209) | [✅](https://github.com/lainejones/PrismRTG/commit/f115209) | ✅ |
| PixelArray-pens8 | ✅ | ✅ | ✅ | ✅ |
| PixelArray-lut8 | ✅ | ✅ | ✅ | ✅ |
| PixelArray-rgb | ✅ | ✅ | ✅ | ✅ |
| UnusedBits-write | ✅ | ✅ | ✅ | - |
| UnusedBits-blit | ✅ | ✅ | ✅ | - |

A linked ✅ was fixed by that PrismRTG change, which 1.4.1 lacks.

- **BltBitMap-stencil** and **BitMapScale** on softrast: the 32-bit run
  renders into a 24-bit RGB bitmap, and PrismRTG draws neither masked blits
  nor scaled bitmaps there. Both pass at 8 and 16 bits.


### AROS

AROS has no Picasso96API.library, so the suite uses `cybergraphics.library`
and `graphics.library`, and a red cell is a divergence in AROS itself. PAL is
the native planar path; Z3660 (Copperline) and ZZ9000 (Amiberry) are RTG, red
if any depth fails.

| scene | PAL | Z3660 | ZZ9000 |
|---|---|---|---|
| DrawLine-solid | ✅ | ✅ | ✅ |
| DrawLine-pattern | ✅ | ✅ | ✅ |
| DrawLine-jam2 | ✅ | ✅ | ✅ |
| DrawLine-inversvid | ✅ | ✅ | ✅ |
| DrawLine-complement | ✅ | ✅ | ✅ |
| RectFill-drawmodes | ✅ | ✅ | ✅ |
| RectFill-edges | ✅ | ✅ | ✅ |
| RectFill-invert | ✅ | ✅ | ✅ |
| ClipBlit-overlap | ✅ | ✅ | ✅ |
| ClipBlit-disjoint | ✅ | ✅ | ✅ |
| BltTemplate-offsets | ✅ | ✅ | ✅ |
| BltTemplate-sizes | ✅ | ✅ | ✅ |
| BltTemplate-drawmodes | ✅ | ✅ | ✅ |
| BltTemplate-masks | ✅ | ✅ | ✅ |
| BltPattern-drawmodes | ✅ | ✅ | ✅ |
| BltPattern-mask | ✅ | ✅ | ✅ |
| BltPattern-phase | ✅ | ✅ | ✅ |
| BltBitMap-minterms | ✅ | ✅ | ✅ |
| BltBitMap-friend | ✅ | ✅ | ✅ |
| BltBitMap-offsets | ✅ | ✅ | ✅ |
| BltBitMap-sizes | ✅ | ✅ | ✅ |
| BltBitMap-planemask | ✅ | ✅ | ✅ |
| BltBitMap-writemask | ✅ | ✅ | ✅ |
| BltBitMap-stencil | ✅ | ✅ | ✅ |
| BltBitMap-shallow | ✅ | ✅ | ✅ |
| BitMapScale-down | ✅ | ✅ | ✅ |
| BitMapScale-up | ✅ | ✅ | ✅ |
| BitMapScale-ratios | ✅ | ✅ | ✅ |
| ScrollRaster-directions | ✅ | ✅ | ✅ |
| ScrollRaster-drawmodes | ✅ | ✅ | ✅ |
| ScrollRaster-backfill | ✅ | ✅ | ✅ |
| ScrollRaster-amounts | ✅ | ✅ | ✅ |
| PixelArray-pens8 | ✅ | ✅ | ✅ |
| PixelArray-lut8 | ✅ | ✅ | ✅ |
| PixelArray-rgb | - | ✅ | ✅ |

Not in the table: the ZZ9000 16-bit runs fail most scenes (under
investigation; Z3660 16-bit is clean, so it is the ZZ9000 path), and neither
board offers 15-bit modes under AROS.


### Picasso96 2.x

The two free P96 releases almost everyone runs:

- **2.0**, [Aminet `driver/video/Picasso96.lha`](https://aminet.net/driver/video/Picasso96.lha):
  `Picasso96API.library` 2.300 with `rtg.library` 40.3945 (16.11.1999).
- **2.0 with a 2005 `rtg.library`**, 40.3993 (25.4.2005), which the abime.net
  Workbench 3.1 install guide ships and the
  [HstWB Installer package](https://github.com/henrikstengaard/picasso96-package)
  drops in. The API and the rest of the tree are still 2.0.

Three `BltPattern` scenes fail on both through a Layer (`LAYERX=0` and `CLIP`)
and pass on a bare RastPort. The results are identical across machines,
emulators and graphics.library versions, but differ between the two rtg
builds:

| scene | 2.0 (40.3945) | 2.0 + 40.3993 |
|---|---|---|
| BltPattern-drawmodes | ❌ | ❌ identical output |
| BltPattern-mask | ❌ | ✅ |
| BltPattern-phase | ❌ | ❌ differs |
| BitMapScale-down | 💀 | ✅ |

On 40.3945, `BltPattern()` with a mask draws nothing. Without one,
`JAM1 | INVERSVID` fills both pattern phases, opaque where JAM1 must be
transparent; 40.3993 still does that, but honours the mask.

💀: a layered `BitMapScale-down` on 40.3945 wedges the machine. Scaling is
P96's own code, so no card driver can work around it.

Current P96 passes all of these; the analysis is in
[issue #2](https://github.com/codewiz/p96cts/issues/2).


## Coverage

What each group reaches. The P96 hook is what a card driver has to get right;
P96's own `Default` implementation stands in for any hook a driver leaves out.

| group | graphics.library | P96 hook |
|---|---|---|
| DrawLine | `Move()`, `Draw()`, `PolyDraw()` | `DrawLine` |
| RectFill | `RectFill()` | `FillRect`, `InvertRect` |
| ClipBlit | `ClipBlit()` | `BlitRect` |
| BltTemplate | `BltTemplate()` | `BlitTemplate` |
| BltPattern | `BltPattern()` | `BlitPattern` |
| BltBitMap | `BltBitMap()`, `BltBitMapRastPort()`, `BltMaskBitMapRastPort()` | `BlitRectNoMaskComplete` |
| BitMapScale | `BitMapScale()`, `ScalerDiv()` | - |
| ScrollRaster | `ScrollRaster()`, `ScrollRasterBF()` | `BlitRect`, `FillRect` |
| PixelArray | `WritePixelArray8()`, `p96WritePixelArray()` | `WriteTrueColorData`, `WriteTrueColorPixels` |

`BltBitMap` also reaches `BlitPlanar2Chunky` and `BlitPlanar2Direct`: a planar
source goes through the first on a CLUT screen, the second on truecolor.

`BitMapScale` has no driver hook: P96 scales in common code. Each scale also
checks the autodoc rule that the size `BitMapScale()` reports equals
`ScalerDiv()`, painting a red square where they disagree. P96's truecolor
scaler makes every downscale one column wider, sampling one past the source
row, so the 15, 16 and 24-bit `BitMapScale-down` and `-ratios` goldens are not
P96's: they are the 8-bit ones, which P96 gets right, in the truecolor format.
They match PrismRTG's software renderer at 16 bits.

Runs compare pens at depth 8 and R8G8B8 readback at 15, 16, 24 and 32; 32-bit
runs share the 24-bit goldens. A 15/16-bit run renders its reference in the
screen's own format, so both sides lose the same precision. Widening a 5 or
6-bit channel to 8 bits on readback is left open: P96 shifts in zeros
(`0x1f` becomes `0xf8`), PrismRTG repeats the top bits (`0xff`), and any value
from the one to the other passes.

Hooks with no coverage: `WriteYUVRect`, `ScrollPlanar`, `UpdatePlanar`. AROS
calls none of them, so scenes for these would only exercise AmigaOS.


## TODO

- `EraseRect()`: reached only through `ScrollRasterBF()`, bare and with a
  backfill hook; a scene of its own would cover arbitrary rectangles.
- `Text()`: renders through `BlitTemplate`; wants a write-mask sweep.
- `ClearEOL()`, `ClearScreen()`: clear to pen 0, or BPen in JAM2. A golden pins one font's metrics.
- `SetRast()`, `Flood()`, `AreaEnd()`, `DrawCircle()`, `DrawEllipse()`: uncovered.
- A caller-level group needs a font with identical metrics under AmigaOS and AROS.


## Building

With docker, using the batteries-included m68k-amigaos toolchain image:

    make docker-build

With a local toolchain:

    make CC=/path/to/bin/m68k-amigaos-gcc

If it lacks libpng or the P96 headers, point at them:

    make CC=/path/to/bin/m68k-amigaos-gcc \
         P96_CFLAGS=-I/path/to/Picasso96Develop/Include \
         PNG_CFLAGS=-I/path/to/libpng/include \
         PNG_LIBS="/path/to/libpng16.a /path/to/libz.a -lm"


## Adding testcases

A testcase clears and renders a complete scene, and must keep all drawing
inside the bitmap: without a Layer nothing clips it, and drawing outside
corrupts memory.

Build scenes so that a buggy driver cannot pass by accident. Solid lines in
one pen cannot catch a pixel written twice; that takes `COMPLEMENT` and lines
that actually cross.
