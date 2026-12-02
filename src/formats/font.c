#include "font.h"
#include "../core/fileio.h"
#include <stdlib.h>
#include <string.h>

bool ca_fonts_load(CaFonts *f) {
    memset(f, 0, sizeof *f);
    f->data = ca_load("FONTS.CV", &f->len);
    if (!f->data) return false;
    if (f->len < 2) goto bad;
    f->count = rd16(f->data);
    if (f->count < 1 || f->count > 8 || 2 + 2 * (size_t)f->count > f->len) goto bad;
    for (int i = 0; i < f->count; i++) {
        size_t o = rd16(f->data + 2 + 2 * i);
        if (o < 8 || o > f->len) goto bad;
        const u8 *h = f->data + o - 8;
        CaFont *ft = &f->font[i];
        ft->first = h[0];
        ft->last = h[1];
        ft->bpr = h[2];
        ft->first_row = h[3];
        ft->last_row = h[4];
        ft->hpad = h[5];
        ft->vpad = h[6];
        ft->height = ft->last_row - ft->first_row + 1;
        int n = ft->last - ft->first + 1;
        if (n <= 0 || o < 8 + (size_t)n) goto bad;
        if (o + (size_t)ft->height * n * ft->bpr > f->len) goto bad;
        for (int c = 0; c < n; c++) ft->width[ft->first + c] = f->data[o - 8 - n + c];
        ft->rows = f->data + o;
    }
    return true;
bad:
    ca_set_error("FONTS.CV: malformed");
    ca_fonts_free(f);
    return false;
}

void ca_fonts_free(CaFonts *f) {
    free(f->data);
    memset(f, 0, sizeof *f);
}

int ca_font_text_width(const CaFont *f, const char *s) {
    int w = 0;
    for (; *s; s++) {
        int c = (u8)*s;
        if (c < f->first || c > f->last) continue;
        w += f->width[c] + f->hpad;
    }
    return w;
}

int ca_font_draw(const CaFont *f, u8 *page, int pw, int ph, int x, int y,
                 const char *s, u8 colour) {
    int n = f->last - f->first + 1;
    for (; *s; s++) {
        int c = (u8)*s;
        if (c < f->first || c > f->last) continue;
        int ci = c - f->first, w = f->width[c];
        for (int r = 0; r < f->height; r++) {
            const u8 *bits = f->rows + ((size_t)r * n + ci) * f->bpr;
            int py = y + r;
            if (py < 0 || py >= ph) continue;
            for (int b = 0; b < w && b < f->bpr * 8; b++) {
                if (!(bits[b >> 3] & (0x80 >> (b & 7)))) continue;
                int px = x + b;
                if (px >= 0 && px < pw) page[py * pw + px] = colour;
            }
        }
        x += w + f->hpad;
    }
    return x;
}
