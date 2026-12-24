// SPDX-License-Identifier: 0BSD
//
// Pictures read through datatypes.library (datatype.c), the DATATYPES
// alternative to pngio.c's libpng for loading the goldens.

#ifndef P96CTS_DATATYPE_H
#define P96CTS_DATATYPE_H

#include <exec/types.h>

UBYTE *dt_read_pic(const char *path, SHORT *w, SHORT *h, int bpp);
void dt_cleanup(void);

#endif
