/* C port of MGRAPHIC.EXE, the MCGA/VGA graphics driver of Covert Action
 * (signature "MGRAPHIC.EXE02-20-89"). The original is an overlay with a
 * table of 51 routines that every program reaches through its thunk slots
 * 0..50. Routine numbers below are those slot numbers. Behaviour follows
 * the original routine by routine and is checked against the real driver
 * code running under an emulator (tests/diff).
 *
 * Memory model: the original addresses pages by segment through a table
 * at CS:17F0 (page 0 = VRAM, A000). Here a segment is one of 1 MB of flat
 * memory (VRAM at A000): the pages and sprite pools the driver allocates
 * are DOS blocks in it (src/core/dosmem.c, laid out as DOSBox has them), so
 * memory runs out where the original's does. Caller memory can be given a
 * segment of its own (mgr_register_far, mgr_map_seg). */
#ifndef CA_MGRAPHIC_H
#define CA_MGRAPHIC_H
#include "../core/types.h"
#include "../core/dosmem.h"

#define MGR_W 320
#define MGR_H 200
#define MGR_PAGE_BYTES 64000
#define MGR_NPAGES 16

/* Caller-side view ("port") structure, 24 bytes in the program's DGROUP. */
typedef struct {
    s16 page;       /* +00 index into the page table */
    s16 x0, y0;     /* +02 +04 origin on the page */
    s16 x1, y1;     /* +06 +08 clip limits relative to the origin (w-1, h-1) */
    s16 mode;       /* +0A text: 1 = opaque; bit 0 also draws the vpad rows */
    s16 fg;         /* +0C text colour (updated by colour codes in strings) */
    s16 bg;         /* +0E opaque-text background */
    s16 font;       /* +10 font number, 1-based (0 = none) */
    s16 self;       /* +12 DGROUP offset of this struct in the original */
    s16 w14, w16;   /* +14 +16 used by game code */
} CaView;

/* Clip result returned by routine 6 (CS:07A6). */
typedef struct { s16 x, y, w, h; } CaClip;

typedef struct CaMgr CaMgr;

CaMgr *mgr_create(const u8 *mgraphic_exe, size_t len, const u8 *fonts_cv, size_t flen);
void   mgr_destroy(CaMgr *m);

/* host access */
u8  *mgr_page(CaMgr *m, int index);           /* buffer of a page-table entry */
u8  *mgr_seg(CaMgr *m, u16 seg);              /* segment -> host pointer */
u16  mgr_seg_of(CaMgr *m, const void *p);     /* host pointer -> segment (0 if unknown) */
u16  mgr_register_far(CaMgr *m, void *p, size_t len);  /* give caller memory a segment */
void mgr_map_seg(CaMgr *m, u16 seg, void *p, u32 paras); /* map a fixed segment (tests, game buffers) */
CaDosMem *mgr_dos(CaMgr *m);                  /* DOS's memory blocks (the machine runs programs in it) */
/* use the caller's 1 MB (tests): DOS has one free block from first_mcb to top */
void mgr_use_memory(CaMgr *m, u8 *mem, size_t len, u16 first_mcb, u16 top);
void mgr_free_block(CaMgr *m, u16 seg);       /* DOS free (INT 21h/49h) of memory the driver allocated */
const u8 (*mgr_dac(const CaMgr *m))[3];       /* current DAC, 6-bit */
u8   mgr_overscan(const CaMgr *m);
bool mgr_screen_enabled(const CaMgr *m);
u16  mgr_crtc_start(const CaMgr *m);          /* screen shake offset (routine 50) */

/* ---- routines, by slot number ------------------------------------------ */
u16  mgr_00_alloc_page(CaMgr *m, s16 which);            /* 0 -> VRAM seg, else new page */
u16  mgr_01_mem_avail(CaMgr *m);
u16  mgr_02_grab_sprite(CaMgr *m, s16 page, s16 x, s16 y, s16 w, s16 h);
void mgr_03_recolor(CaMgr *m, const CaView *v, s16 x, s16 y, s16 w, s16 h, u8 from, u8 to);
s16  mgr_04_char_advance(CaMgr *m, s16 font, s16 ch);
void mgr_05_clear_page(CaMgr *m, s16 page, u8 colour);
CaClip mgr_06_sprite_clip(CaMgr *m, const CaView *v, s16 x, s16 y, u16 sprite_seg);
u16  mgr_07_pool_shrink(CaMgr *m);
void mgr_08_free_page(CaMgr *m, s16 page);
void mgr_09_dissolve(CaMgr *m, s16 page, int pixels);   /* step N pixels, -1 = finish */
bool mgr_dissolve_active(const CaMgr *m);
#define MGR_DISSOLVE_PER_FRAME 533                       /* calibrated rate, per 70 Hz frame */
s16  mgr_10_line_height(CaMgr *m, s16 font);
void mgr_11_read_row(CaMgr *m, u8 *dst, s16 page, s16 y, s16 x, s16 n);
u8   mgr_12_get_pixel(CaMgr *m, s16 page, s16 x, s16 y);
void mgr_14_cursor_hide(CaMgr *m);
void mgr_15_font_replace(CaMgr *m, s16 font, const u8 *src);
u16  mgr_16_info(CaMgr *m, s16 byte_offset);
u16  mgr_17_pool_init(CaMgr *m);                        /* the pool's segment, 0 = no memory */
void mgr_18_write_row(CaMgr *m, const u8 *src, s16 page, s16 y, s16 x, s16 n);
void mgr_19_copy_rect(CaMgr *m, const CaView *src, s16 sx, s16 sy, s16 w, s16 h,
                      const CaView *dst, s16 dx, s16 dy);
s16  mgr_20_text(CaMgr *m, CaView *v, s16 x, s16 y, const char *s);
void mgr_31_sprite(CaMgr *m, const CaView *v, s16 x, s16 y, u16 sprite_seg);  /* no clipping */
CaClip mgr_21_sprite_scaled(CaMgr *m, const CaView *v, s16 x, s16 y, s16 w, s16 h,
                            u16 sprite_seg, u8 unused);
void mgr_22_screen_off(CaMgr *m);
void mgr_23_screen_on(CaMgr *m);
void mgr_24_set_page(CaMgr *m, s16 page, u16 seg);
void mgr_25_set_dac_std(CaMgr *m, s16 index, s16 stdcol);
void mgr_26_apply_block(CaMgr *m, const u8 block[17]);
void mgr_28_shake_set(CaMgr *m, u8 count);
void mgr_29_cursor_show(CaMgr *m, s16 x, s16 y, u16 sprite_seg);
void mgr_30_show_page(CaMgr *m, s16 page);
u16  mgr_32_sprite_end(CaMgr *m);
u16  mgr_33_sprite_row(CaMgr *m, const u8 *src);
u16  mgr_34_sprite_begin(CaMgr *m, s16 w, s16 h);
void mgr_35_swap_page(CaMgr *m, s16 page);
void mgr_36_set_mode(CaMgr *m, s16 flags);
void mgr_37_plot(CaMgr *m, s16 x, s16 y);
void mgr_38_fill_spans(CaMgr *m, s16 y0, s16 y1, const s16 *table);
void mgr_40_set_colour(CaMgr *m, u8 colour, u8 rop);
void mgr_41_line(CaMgr *m, s16 x0, s16 y0, s16 x1, s16 y1);
/* text with a chosen subset of clipping steps (routines 42-46) */
enum { MGR_CLIP_LEFT = 1, MGR_CLIP_RIGHT = 2, MGR_CLIP_VERT = 4, MGR_CLIP_ALL = 7 };
s16  mgr_text_clip(CaMgr *m, CaView *v, s16 x, s16 y, char *s, int clip);
void mgr_47_set_cur_page(CaMgr *m, s16 page);
void mgr_48_set_cur_view(CaMgr *m, const CaView *v);
void mgr_49_copy_spans(CaMgr *m, s16 src_page, s16 dst_page, s16 y0, s16 y1, const s16 *table);
void mgr_50_shake_tick(CaMgr *m);

#endif
