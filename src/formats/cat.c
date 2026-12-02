#define _DEFAULT_SOURCE
#include "cat.h"
#include "../core/fileio.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

bool ca_cat_open(const char *dosname, CaCat *cat) {
    memset(cat, 0, sizeof *cat);
    cat->data = ca_load(dosname, &cat->len);
    if (!cat->data) return false;
    if (cat->len < 2) goto bad;
    cat->count = rd16(cat->data);
    if (2 + (size_t)cat->count * 24 > cat->len) goto bad;
    cat->entries = calloc((size_t)cat->count, sizeof *cat->entries);
    for (int i = 0; i < cat->count; i++) {
        const u8 *r = cat->data + 2 + i * 24;
        CaCatEntry *e = &cat->entries[i];
        memcpy(e->name, r, 12);
        e->name[12] = 0;
        e->checksum = rd32(r + 12);
        e->length = rd32(r + 16);
        e->offset = rd32(r + 20);
        if ((size_t)e->offset + e->length > cat->len) goto bad;
    }
    return true;
bad:
    ca_set_error("%s: malformed CAT archive", dosname);
    ca_cat_close(cat);
    return false;
}

int ca_cat_find(const CaCat *cat, const char *name) {
    for (int i = 0; i < cat->count; i++)
        if (strcasecmp(cat->entries[i].name, name) == 0) return i;
    return -1;
}

bool ca_cat_image(const CaCat *cat, int index, CaImage *out) {
    if (index < 0 || index >= cat->count) return false;
    const CaCatEntry *e = &cat->entries[index];
    return ca_image_parse(cat->data + e->offset, e->length, out, NULL);
}

void ca_cat_close(CaCat *cat) {
    free(cat->data);
    free(cat->entries);
    memset(cat, 0, sizeof *cat);
}
