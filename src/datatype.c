// SPDX-License-Identifier: 0BSD
//
// Pictures read through datatypes.library, for DATATYPES: the goldens loaded
// by whichever PNG datatype is installed, to compare its speed with libpng's.
// Reading only; the goldens are always written with libpng (pngio.c).

#include <clib/alib_protos.h>
#include <datatypes/pictureclass.h>
#include <exec/memory.h>
#include <proto/datatypes.h>
#include <proto/exec.h>

#include <limits.h>

#include "datatype.h"
#include "report.h"

// Not static: the proto header declares it extern. Opened by the first
// dt_read_pic(), closed by dt_cleanup().
struct Library *DataTypesBase;

// Read the picture at path through its datatype, as one pen per pixel when bpp
// is 1 or R8G8B8 when it is 3, not remapped to any screen. A palette picture
// must come back with its own pens, and a truecolor one at 24 bits, or the
// comparison would be on converted bytes.
//
// Returns a buffer of *w by *h pixels, rows packed, which the caller frees with
// FreeVec(). On failure it prints an error and returns NULL.
UBYTE *dt_read_pic(const char *path, SHORT *w, SHORT *h, int bpp) {
    struct BitMapHeader *bmh = NULL;
    UBYTE *px = NULL;

    if (!DataTypesBase && !(DataTypesBase = OpenLibrary((STRPTR)"datatypes.library", 43))) {
        rpt_errorf("DATATYPES needs datatypes.library 43");
        return NULL;
    }
    Object *o = NewDTObject((APTR)path, DTA_GroupID, GID_PICTURE, PDTA_DestMode, PMODE_V43,
                            PDTA_Remap, FALSE, TAG_DONE);
    if (!o) {
        rpt_errorf("datatypes.library cannot load %s", path);
        return NULL;
    }
    GetDTAttrs(o, PDTA_BitMapHeader, (ULONG)&bmh, TAG_DONE);
    if (!bmh || (bpp == 3 ? bmh->bmh_Depth != 24 : bmh->bmh_Depth > 8)) {
        rpt_errorf("%s is not an 8-bit %s picture to its datatype (depth %d)", path,
                   bpp == 3 ? "RGB" : "palette", bmh ? bmh->bmh_Depth : 0);
        DisposeDTObject(o);
        return NULL;
    }

    const UWORD pw = bmh->bmh_Width, ph = bmh->bmh_Height;
    struct pdtBlitPixelArray read = {
        .MethodID = PDTM_READPIXELARRAY,
        .pbpa_PixelFormat = bpp == 3 ? PBPAFMT_RGB : PBPAFMT_LUT8,
        .pbpa_PixelArrayMod = (ULONG)pw * bpp,
        .pbpa_Width = pw,
        .pbpa_Height = ph,
    };

    if (pw && ph && pw <= SHRT_MAX && ph <= SHRT_MAX &&
        (px = (UBYTE *)AllocVec((ULONG)pw * ph * bpp, MEMF_ANY))) {
        read.pbpa_PixelData = px;
        // DoMethodA(), not DoDTMethodA(): with no window, DoDTMethodA() never
        // returns from this method.
        DoMethodA(o, (Msg)&read);
        *w = (SHORT)pw;
        *h = (SHORT)ph;
    } else {
        rpt_errorf("no memory for %s", path);
    }
    DisposeDTObject(o);
    return px;
}

// Close datatypes.library if dt_read_pic() opened it.
void dt_cleanup(void) {
    if (DataTypesBase)
        CloseLibrary(DataTypesBase);
    DataTypesBase = NULL;
}
