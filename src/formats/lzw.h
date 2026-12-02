/* MicroProse "PIC" image codec as used by Covert Action (1990):
 *   LZW (9..maxbits bit codes, LSB-first, no clear code; dictionary resets
 *   when the code width would exceed maxbits)  ->  RLE (0x90 escape)
 *   ->  4-bit pixels packed two per byte, low nibble first, odd-width rows
 *   padded to an even pixel count except the last row.
 * Format knowledge: CovertActionTools by Mike Roibu (MIT) and the Covert
 * Action notes by deanolium & Sol_HSA (public domain). */
#ifndef CA_LZW_H
#define CA_LZW_H
#include "../core/types.h"

/* Decode w*h 4-bit pixels (one byte per pixel, values 0..15) from src.
 * *consumed receives the number of source bytes the decoder fetched,
 * which callers use to locate data that follows (PAN image tables).
 * Returns false if the source ran out before the image was complete
 * (the partial image is still written, remaining pixels are 0). */
bool ca_lzw_decode_image(const u8 *src, size_t srclen, int maxbits,
                         u8 *pixels, int w, int h, size_t *consumed);

#endif
