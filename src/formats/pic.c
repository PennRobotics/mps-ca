#include "pic.h"
#include "lzw.h"
#include "../core/fileio.h"
#include <stdlib.h>
#include <string.h>

bool ca_image_parse(const u8 *src, size_t len, CaImage *out, size_t *used) {
    memset(out, 0, sizeof *out);
    if (len < 7) { ca_set_error("image header truncated"); return false; }
    int fmt = rd16(src);
    size_t p = 6;
    out->format = fmt;
    out->w = rd16(src + 2);
    out->h = rd16(src + 4);
    if (fmt == 0x0F) {
        if (len < 23) { ca_set_error("image header truncated"); return false; }
        out->has_cga_map = true;
        memcpy(out->cga_map, src + 6, 16);
        p = 22;
    } else if (fmt != 0x07) {
        ca_set_error("unsupported image format flag 0x%X", fmt);
        return false;
    }
    int maxbits = src[p++];
    if (out->w <= 0 || out->h <= 0 || out->w > 4096 || out->h > 4096) {
        ca_set_error("bad image size %dx%d", out->w, out->h);
        return false;
    }
    out->pixels = malloc((size_t)out->w * out->h);
    if (!out->pixels) return false;
    size_t consumed = 0;
    bool ok = ca_lzw_decode_image(src + p, len - p, maxbits, out->pixels,
                                  out->w, out->h, &consumed);
    if (used) *used = p + consumed;
    if (!ok) ca_set_error("image data truncated");
    return ok;
}

bool ca_image_parse_raw(const u8 *src, size_t len, CaImage *out, size_t *used) {
    memset(out, 0, sizeof *out);
    if (len < 6) return false;
    out->w = rd16(src + 2);
    out->h = rd16(src + 4);
    size_t n = (size_t)out->w * out->h;
    if (len < 6 + n) { ca_set_error("raw image truncated"); return false; }
    out->pixels = malloc(n ? n : 1);
    memcpy(out->pixels, src + 6, n);
    if (used) *used = 6 + n;
    return true;
}

bool ca_pic_load(const char *dosname, CaImage *out) {
    size_t len;
    u8 *buf = ca_load(dosname, &len);
    if (!buf) return false;
    bool ok = ca_image_parse(buf, len, out, NULL);
    free(buf);
    return ok;
}

void ca_image_free(CaImage *img) {
    free(img->pixels);
    img->pixels = NULL;
}
