/* Basic fixed-width types and little-endian readers.
 * The original is 16-bit Microsoft C 5.1 code: game logic ported from it
 * should use s16/u16 so overflow and sign behaviour match. */
#ifndef CA_TYPES_H
#define CA_TYPES_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef uint8_t  u8;
typedef int8_t   s8;
typedef uint16_t u16;
typedef int16_t  s16;
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint64_t u64;
typedef int64_t  s64;

static inline u16 rd16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }
static inline s16 rds16(const u8 *p) { return (s16)rd16(p); }
static inline u32 rd32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

#define CA_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

#endif
