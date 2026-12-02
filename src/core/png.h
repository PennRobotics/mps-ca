/* Minimal indexed-colour PNG writer (stored deflate blocks, no zlib). */
#ifndef CA_PNG_H
#define CA_PNG_H
#include "types.h"
bool ca_png_write_indexed(const char *path, const u8 *pixels, int w, int h,
                          const u8 (*pal_rgb8)[3], int ncolors);
#endif
