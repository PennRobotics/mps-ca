#include "png.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static u32 crc_table[256];
static void crc_init(void) {
    static bool done;
    if (done) return;
    for (u32 n = 0; n < 256; n++) {
        u32 c = n;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
    done = true;
}
static u32 crc_update(u32 crc, const u8 *buf, size_t len) {
    for (size_t i = 0; i < len; i++) crc = crc_table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}
static void put32be(u8 *p, u32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static bool chunk(FILE *f, const char *type, const u8 *data, u32 len) {
    u8 hdr[8];
    put32be(hdr, len);
    memcpy(hdr + 4, type, 4);
    u32 crc = crc_update(0xFFFFFFFFu, (const u8 *)type, 4);
    crc = crc_update(crc, data, len) ^ 0xFFFFFFFFu;
    u8 tail[4];
    put32be(tail, crc);
    return fwrite(hdr, 1, 8, f) == 8 && (len == 0 || fwrite(data, 1, len, f) == len) &&
           fwrite(tail, 1, 4, f) == 4;
}

bool ca_png_write_indexed(const char *path, const u8 *pixels, int w, int h,
                          const u8 (*pal)[3], int ncolors) {
    crc_init();
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    static const u8 sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
    u8 ihdr[13];
    put32be(ihdr, (u32)w);
    put32be(ihdr + 4, (u32)h);
    ihdr[8] = 8; ihdr[9] = 3; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    chunk(f, "IHDR", ihdr, 13);
    u8 plte[768];
    for (int i = 0; i < ncolors; i++) memcpy(plte + i * 3, pal[i], 3);
    chunk(f, "PLTE", plte, (u32)ncolors * 3);
    /* raw scanlines with filter byte 0 */
    size_t rawlen = (size_t)h * (w + 1);
    u8 *raw = malloc(rawlen);
    for (int y = 0; y < h; y++) {
        raw[y * (w + 1)] = 0;
        memcpy(raw + y * (w + 1) + 1, pixels + (size_t)y * w, (size_t)w);
    }
    /* zlib stream with stored blocks */
    size_t nblocks = rawlen / 65535 + 1;
    size_t zlen = 2 + rawlen + nblocks * 5 + 4;
    u8 *z = malloc(zlen), *q = z;
    *q++ = 0x78; *q++ = 0x01;
    u32 a = 1, b = 0;
    size_t off = 0;
    do {
        size_t n = rawlen - off > 65535 ? 65535 : rawlen - off;
        *q++ = (off + n == rawlen) ? 1 : 0;
        *q++ = n & 0xFF; *q++ = n >> 8; *q++ = ~n & 0xFF; *q++ = (~n >> 8) & 0xFF;
        memcpy(q, raw + off, n);
        for (size_t i = 0; i < n; i++) { a = (a + raw[off + i]) % 65521; b = (b + a) % 65521; }
        q += n; off += n;
    } while (off < rawlen);
    put32be(q, (b << 16) | a);
    q += 4;
    chunk(f, "IDAT", z, (u32)(q - z));
    chunk(f, "IEND", NULL, 0);
    free(raw);
    free(z);
    return fclose(f) == 0;
}
