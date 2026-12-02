#include "crc32.h"
u32 ca_crc32(u32 crc, const void *data, size_t len) {
    static u32 table[256];
    if (!table[1])
        for (u32 n = 0; n < 256; n++) {
            u32 c = n;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
    const u8 *p = data;
    crc ^= 0xFFFFFFFFu;
    while (len--) crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}
