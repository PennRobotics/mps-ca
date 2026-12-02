#include "lzw.h"
#include <string.h>

typedef struct {
    /* bit reader */
    const u8 *src;
    size_t len, pos;
    u32 bitbuf;
    int bitcnt;
    bool eof;
    /* LZW state */
    int maxbits, width;
    u16 mask, next, prev_code;
    u8 prev_first;
    u16 prefix[4096];
    u8 suffix[4096];
    u8 stack[4200];
    int sp;
    /* RLE state */
    u8 rle_last;
    int rle_left;
} Dec;

static void lzw_reset(Dec *d) {
    d->width = 9;
    d->mask = 0x1FF;
    d->next = 0x100;
    d->prev_code = 0;
    d->prev_first = 0;
}

static int read_code(Dec *d) {
    while (d->bitcnt < d->width) {
        if (d->pos >= d->len) { d->eof = true; return -1; }
        d->bitbuf |= (u32)d->src[d->pos++] << d->bitcnt;
        d->bitcnt += 8;
    }
    int code = (int)(d->bitbuf & ((1u << d->width) - 1));
    d->bitbuf >>= d->width;
    d->bitcnt -= d->width;
    return code;
}

/* Next byte out of the LZW stage; -1 at end of input. */
static int lzw_byte(Dec *d) {
    if (d->sp > 0) return d->stack[--d->sp];
    int code = read_code(d);
    if (code < 0) return -1;
    int walk;
    d->sp = 0;
    if (code >= d->next) {           /* KwKwK: string not yet in table */
        code = d->next;
        d->stack[d->sp++] = d->prev_first;
        walk = d->prev_code;
    } else {
        walk = code;
    }
    while (walk >= 0x100) {
        d->stack[d->sp++] = d->suffix[walk];
        walk = d->prefix[walk];
        if (d->sp >= (int)sizeof d->stack - 1) break; /* corrupt data guard */
    }
    d->stack[d->sp++] = (u8)walk;
    u8 first = d->stack[d->sp - 1];
    d->prev_first = first;
    /* The original adds an entry even for the first code after a reset
     * (prefix 0), so entry 0x100 is always junk. Kept for exactness. */
    if (d->next < 4096) {
        d->prefix[d->next] = d->prev_code;
        d->suffix[d->next] = first;
    }
    d->prev_code = (u16)code;
    if (d->next >= d->mask) {
        d->width++;
        d->mask = (u16)((d->mask << 1) | 1);
    }
    d->next++;
    if (d->width > d->maxbits) lzw_reset(d);
    return d->stack[--d->sp];
}

/* Next byte out of the RLE stage. */
static int rle_byte(Dec *d) {
    if (d->rle_left > 0) { d->rle_left--; return d->rle_last; }
    int b = lzw_byte(d);
    if (b < 0) return -1;
    if (b != 0x90) { d->rle_last = (u8)b; return b; }
    int n = lzw_byte(d);
    if (n < 0) return -1;
    if (n == 0) { d->rle_last = 0x90; return 0x90; }
    /* "aa 90 nn": aa appears nn times in total, one of which was already
     * emitted before the escape. */
    if (n < 2) return rle_byte(d);
    d->rle_left = n - 2;
    return d->rle_last;
}

bool ca_lzw_decode_image(const u8 *src, size_t srclen, int maxbits,
                         u8 *pixels, int w, int h, size_t *consumed) {
    static Dec d;                     /* ~13 KB, keep off the stack */
    memset(&d, 0, sizeof d);
    d.src = src;
    d.len = srclen;
    d.maxbits = maxbits > 12 ? 12 : maxbits;
    lzw_reset(&d);
    memset(pixels, 0, (size_t)w * (size_t)h);
    bool ok = true;
    for (int y = 0; y < h && ok; y++) {
        int stride = (y < h - 1 && (w & 1)) ? w + 1 : w;
        for (int x = 0; x < stride; x += 2) {
            int b = rle_byte(&d);
            if (b < 0) { ok = false; break; }
            if (x < w) pixels[y * w + x] = (u8)(b & 0x0F);
            if (x + 1 < w) pixels[y * w + x + 1] = (u8)(b >> 4);
        }
    }
    if (consumed) *consumed = d.pos;
    return ok;
}
