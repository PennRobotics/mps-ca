/* DOS conventional memory as DOSBox 0.74-3 manages it: a chain of memory
 * control blocks (MCBs), first-fit allocation, free neighbours joined when
 * memory is allocated or resized (not when it is freed), a block that cannot
 * grow enough grown as far as it can. The game's programs and its graphics
 * driver get their pages, sprite pools and animation code from it, and run
 * out of it exactly where the original does (an animation the dialogs never
 * free, the pools a program keeps). The MCB headers are written into the
 * flat memory as DOS writes them (type, owner, size; the owner's name for a
 * block split off a larger one). */
#ifndef CA_DOSMEM_H
#define CA_DOSMEM_H
#include "types.h"

#define CA_DOS_MAX_MCB 512

typedef struct { u16 mcb, size, owner; } CaMcb;   /* owner 0 = free */

typedef struct {
    CaMcb b[CA_DOS_MAX_MCB];
    int n;
    u16 psp;            /* the running program: owner of what it allocates */
    u8 *mem;            /* flat memory (segment * 16), for the headers; may be NULL */
    size_t mem_len;
} CaDosMem;

/* one free block from first_mcb up to top (exclusive: DOSBox's chain ends at 9FFF) */
void dos_init(CaDosMem *d, u8 *mem, size_t mem_len, u16 first_mcb, u16 top);
bool dos_alloc(CaDosMem *d, u16 paras, u16 *seg);             /* AH=48h */
u16  dos_largest(CaDosMem *d);                                /* AH=48h BX=FFFF: BX */
bool dos_free(CaDosMem *d, u16 seg);                          /* AH=49h */
bool dos_resize(CaDosMem *d, u16 seg, u16 paras, u16 *max);   /* AH=4Ah */
void dos_set_owner(CaDosMem *d, u16 seg, u16 owner);
void dos_set_name(CaDosMem *d, u16 seg, const char *name);    /* the MCB's 8-byte name */
void dos_free_owner(CaDosMem *d, u16 owner);                  /* a program's exit */
u16  dos_block_size(const CaDosMem *d, u16 seg);              /* 0 if seg starts no block */

#endif
