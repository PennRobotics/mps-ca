/* PIC images (formats 0x07 and 0x0F) and the shared image format that is
 * embedded in CAT archives and PAN animations. */
#ifndef CA_PIC_H
#define CA_PIC_H
#include "../core/types.h"

typedef struct {
    int w, h;
    u8 *pixels;          /* w*h colour indices 0..15 */
    bool has_cga_map;    /* format 0x0F */
    u8 cga_map[16];      /* per-colour CGA dither pair (lo nibble, hi nibble) */
    int format;          /* 0x07 or 0x0F */
} CaImage;

/* Parse one shared-format image at src. *used receives bytes consumed
 * (header + LZW bytes fetched). Returns false on error. */
bool ca_image_parse(const u8 *src, size_t len, CaImage *out, size_t *used);
/* Raw image (PAN image format 0): flag, w, h, then h rows of w bytes. */
bool ca_image_parse_raw(const u8 *src, size_t len, CaImage *out, size_t *used);
bool ca_pic_load(const char *dosname, CaImage *out);
void ca_image_free(CaImage *img);

#endif
