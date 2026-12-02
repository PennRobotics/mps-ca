#ifndef CA_CRC32_H
#define CA_CRC32_H
#include "types.h"
/* zlib-compatible CRC-32 (start with crc = 0, chain by passing the result) */
u32 ca_crc32(u32 crc, const void *data, size_t len);
#endif
