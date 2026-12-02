#include "dosmem.h"
#include <string.h>

static void put_header(CaDosMem *d, int i) {
    const CaMcb *b = &d->b[i];
    size_t a = (size_t)b->mcb * 16;
    if (!d->mem || a + 16 > d->mem_len) return;
    d->mem[a] = i == d->n - 1 ? 0x5A : 0x4D;
    d->mem[a + 1] = (u8)b->owner; d->mem[a + 2] = (u8)(b->owner >> 8);
    d->mem[a + 3] = (u8)b->size; d->mem[a + 4] = (u8)(b->size >> 8);
}

static void put_all(CaDosMem *d) {
    for (int i = 0; i < d->n; i++) put_header(d, i);
}

static void put_name(CaDosMem *d, int i, const char *name) {
    size_t a = (size_t)d->b[i].mcb * 16 + 8;
    if (!d->mem || a + 8 > d->mem_len) return;
    size_t k = 0;
    for (; k < 8 && name[k]; k++) d->mem[a + k] = (u8)name[k];
    for (; k < 8; k++) d->mem[a + k] = 0;
}

static int index_of(const CaDosMem *d, u16 seg) {
    for (int i = 0; i < d->n; i++)
        if ((u16)(d->b[i].mcb + 1) == seg) return i;
    return -1;
}

static void insert(CaDosMem *d, int at, CaMcb b) {
    if (d->n >= CA_DOS_MAX_MCB) return;
    memmove(&d->b[at + 1], &d->b[at], (size_t)(d->n - at) * sizeof d->b[0]);
    d->b[at] = b;
    d->n++;
}

/* DOS_CompressMemory: join free neighbours */
static void compress(CaDosMem *d) {
    int o = 0;
    for (int i = 0; i < d->n; i++) {
        if (o > 0 && d->b[o - 1].owner == 0 && d->b[i].owner == 0)
            d->b[o - 1].size = (u16)(d->b[o - 1].size + d->b[i].size + 1);
        else
            d->b[o++] = d->b[i];
    }
    d->n = o;
    put_all(d);
}

/* the name DOS gives a block split off for the running program: its own MCB's */
static void owner_name(const CaDosMem *d, char out[9]) {
    memset(out, 0, 9);
    int i = index_of(d, d->psp);
    if (i < 0 || !d->mem) return;
    size_t a = (size_t)d->b[i].mcb * 16 + 8;
    if (a + 8 <= d->mem_len) memcpy(out, d->mem + a, 8);
}

void dos_init(CaDosMem *d, u8 *mem, size_t mem_len, u16 first_mcb, u16 top) {
    memset(d, 0, sizeof *d);
    d->mem = mem;
    d->mem_len = mem_len;
    d->b[0] = (CaMcb){first_mcb, (u16)(top - first_mcb - 1), 0};
    d->n = 1;
    put_all(d);
}

bool dos_alloc(CaDosMem *d, u16 paras, u16 *seg) {
    compress(d);
    for (int i = 0; i < d->n; i++) {
        CaMcb *b = &d->b[i];
        if (b->owner || b->size < paras) continue;
        if (b->size > paras) {                       /* first fit: the rest stays free */
            char name[9];
            owner_name(d, name);
            CaMcb rest = {(u16)(b->mcb + paras + 1), (u16)(b->size - paras - 1), 0};
            b->size = paras;
            b->owner = d->psp;
            insert(d, i + 1, rest);
            put_all(d);
            put_name(d, i, name);
        } else {
            b->owner = d->psp;                       /* an exact fit keeps the header's old name */
            put_header(d, i);
        }
        *seg = (u16)(d->b[i].mcb + 1);
        return true;
    }
    return false;
}

u16 dos_largest(CaDosMem *d) {
    compress(d);
    u16 big = 0;
    for (int i = 0; i < d->n; i++)
        if (!d->b[i].owner && d->b[i].size > big) big = d->b[i].size;
    return big;
}

bool dos_free(CaDosMem *d, u16 seg) {
    int i = index_of(d, seg);
    if (i < 0) return false;                         /* DOSBox: no MCB there (error 9) */
    d->b[i].owner = 0;
    put_header(d, i);
    return true;
}

bool dos_resize(CaDosMem *d, u16 seg, u16 paras, u16 *max) {
    if (index_of(d, seg) < 0) { if (max) *max = 0; return false; }
    compress(d);
    int i = index_of(d, seg);
    CaMcb *b = &d->b[i];
    u32 total = b->size;
    if (paras <= total) {                            /* shrink: the rest becomes a free block */
        if (paras < total) {
            CaMcb rest = {(u16)(b->mcb + paras + 1), (u16)(total - paras - 1), 0};
            b->size = paras;
            insert(d, i + 1, rest);
        }
        d->b[i].owner = d->psp;
        put_all(d);
        if (max) *max = paras;
        return true;
    }
    if (i + 1 < d->n && d->b[i + 1].owner == 0) {    /* grow into the free block after it */
        total += (u32)d->b[i + 1].size + 1;
        memmove(&d->b[i + 1], &d->b[i + 2], (size_t)(d->n - i - 2) * sizeof d->b[0]);
        d->n--;
        b = &d->b[i];
    }
    if (paras < total) {
        CaMcb rest = {(u16)(b->mcb + paras + 1), (u16)(total - paras - 1), 0};
        b->size = paras;
        b->owner = d->psp;
        insert(d, i + 1, rest);
        put_all(d);
        if (max) *max = paras;
        return true;
    }
    b->size = (u16)total;                            /* as large as it can get */
    b->owner = d->psp;
    put_all(d);
    if (max) *max = (u16)total;
    return paras == total;
}

void dos_set_owner(CaDosMem *d, u16 seg, u16 owner) {
    int i = index_of(d, seg);
    if (i < 0) return;
    d->b[i].owner = owner;
    put_header(d, i);
}

void dos_set_name(CaDosMem *d, u16 seg, const char *name) {
    int i = index_of(d, seg);
    if (i >= 0) put_name(d, i, name);
}

void dos_free_owner(CaDosMem *d, u16 owner) {
    for (int i = 0; i < d->n; i++)
        if (d->b[i].owner == owner) d->b[i].owner = 0;
    compress(d);
}

u16 dos_block_size(const CaDosMem *d, u16 seg) {
    int i = index_of(d, seg);
    return i < 0 ? 0 : d->b[i].size;
}
