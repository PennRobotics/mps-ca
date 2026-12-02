/* CAT archives (CITIES.CAT, FINAL3.CAT, FINAL4.CAT): u16 count, then
 * 24-byte records {char name[12]; u32 checksum; u32 length; u32 offset}. */
#ifndef CA_CAT_H
#define CA_CAT_H
#include "../core/types.h"
#include "pic.h"

typedef struct {
    char name[13];
    u32 checksum, length, offset;
} CaCatEntry;

typedef struct {
    u8 *data;
    size_t len;
    int count;
    CaCatEntry *entries;
} CaCat;

bool ca_cat_open(const char *dosname, CaCat *cat);
int  ca_cat_find(const CaCat *cat, const char *name);   /* case-insensitive */
bool ca_cat_image(const CaCat *cat, int index, CaImage *out);
void ca_cat_close(CaCat *cat);

#endif
