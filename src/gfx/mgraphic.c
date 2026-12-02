/* C port of MGRAPHIC.EXE (Covert Action MCGA/VGA driver, 02-20-89).
 * Variable names carry the driver offsets they model: cs_XXXX for the
 * code-segment variables, ds_XXXX for the data segment (paragraph 0x124).
 * Pages are 64 KB host buffers and all offsets wrap at 16 bits, as the
 * original's segment arithmetic does. */
#include "mgraphic.h"
#include <stdlib.h>
#include <string.h>

#define SEG_VRAM   0xA000
#define SEG_FAR    0xB000      /* caller memory registered with mgr_register_far */
#define MEM_LEN    0x110000    /* 1 MB, and the 64 KB a segment near the top reaches past it */
#define COVERT_PSP 0x0192      /* COVERT.EXE's PSP in DOSBox: the owner until a program runs */
#define FIRST_MCB  0x198C      /* the first free MCB after COVERT.EXE and its drivers (MCGA, AdLib) */
#define MEM_TOP    0x9FFF

typedef struct { u16 seg; u32 paras; u8 *ptr; } Region;   /* caller memory with a segment */

struct CaMgr {
    /* page table, CS:17F0 (8 entries) */
    u16 page_seg[8];
    /* line/pixel/span state, CS:1800.. */
    u16 cs_1800_cur_seg;
    s16 cs_1802_org_x, cs_1804_org_y, cs_1806_clip_x1;
    u8 cs_1808_colour, cs_1809_rop, cs_180a_opcode;
    /* sprite pool, CS:0782.. */
    u16 cs_0782_off, cs_0784_seg, cs_0786_start, cs_0788_end, cs_078a_limit;
    u16 cs_078c_lead, cs_078e_trail, cs_0790_count, cs_0792_h, cs_0794_w;
    /* sprite clipping, CS:0796.. */
    s16 cs_0796_rows, cs_0798_right, cs_079e_w, cs_07a0_h;
    s16 cs_07a6_x, cs_07a8_y, cs_07aa_w, cs_07ac_h;
    s16 cs_07ae_top, cs_07b0_left, cs_07b2_bottom, cs_07b4_right;
    /* dissolve calibration CS:05D6, shake CS:0F76/0F78 */
    u16 cs_05d6_delay;
    u16 dissolve_lfsr, dissolve_left;   /* progress of a stepped dissolve */
    u16 cs_0f76_rand;
    u8 cs_0f78_count;
    u16 crtc_start;
    /* info table CS:1656 */
    u8 cs_1656_info[10];
    /* data segment: standard colours, DAC, cursor, text */
    u8 std[128][3];
    u8 dac[256][3];
    u8 overscan;
    bool screen_on;
    u16 ds_0200_cur_seg; s16 ds_0202_x, ds_0204_y, ds_0206_w, ds_0208_h;
    s16 ds_020a_sx, ds_020c_sy, ds_020e_sw, ds_0210_sh, ds_0212_visible, ds_0214_page;
    u8 ds_0216_save[0x200];
    /* fonts: copy of FONTS.CV as loaded at DS:0630 (writable: routine 15) */
    u8 fonts[0x8000];
    /* memory: 1 MB as the original sees it (VRAM at A000), DOS's blocks in it,
     * and caller memory given segments of its own (mgr_register_far, mgr_map_seg) */
    u8 *mem;
    size_t mem_len;
    bool own_mem;
    u8 *vram;
    CaDosMem dos;
    Region reg[64];
    int nreg;
    u16 next_far_seg;
    u8 image[0x1900];      /* driver load image (CS:0000..), for reads past the row table */
    u16 ds_0600_line[5];   /* DS:0600..0609 line x0,y0,x1,y1, minor step (live) */
};

/* ------------------------------------------------------------ memory */

static Region *find_region(CaMgr *m, u16 seg) {
    for (int i = m->nreg - 1; i >= 0; i--)          /* newest mapping wins */
        if (seg >= m->reg[i].seg && (u32)(seg - m->reg[i].seg) < m->reg[i].paras) return &m->reg[i];
    return NULL;
}

u8 *mgr_seg(CaMgr *m, u16 seg) {
    Region *r = find_region(m, seg);
    if (r) return r->ptr + (size_t)(seg - r->seg) * 16;
    return (size_t)seg * 16 + 0x10000 <= m->mem_len ? m->mem + (size_t)seg * 16 : NULL;
}

u16 mgr_seg_of(CaMgr *m, const void *p) {
    const u8 *q = p;
    for (int i = 0; i < m->nreg; i++) {
        Region *r = &m->reg[i];
        if (q >= r->ptr && q < r->ptr + (size_t)r->paras * 16 && (size_t)(q - r->ptr) % 16 == 0)
            return (u16)(r->seg + (q - r->ptr) / 16);
    }
    if (q >= m->mem && q < m->mem + 0x100000 && (size_t)(q - m->mem) % 16 == 0) return (u16)((q - m->mem) / 16);
    return 0;
}

static u16 add_region(CaMgr *m, u16 seg, u32 paras, u8 *ptr) {
    if (m->nreg >= (int)CA_ARRAY_LEN(m->reg)) return 0;
    m->reg[m->nreg++] = (Region){seg, paras, ptr};
    return seg;
}

void mgr_map_seg(CaMgr *m, u16 seg, void *p, u32 paras) { add_region(m, seg, paras, p); }

u16 mgr_register_far(CaMgr *m, void *p, size_t len) {
    u16 seg = m->next_far_seg;
    u32 paras = (u32)((len + 15) / 16);
    m->next_far_seg = (u16)(seg + paras + 1);
    return add_region(m, seg, paras, p);
}

/* a 64 KB view of a segment, wrapping offsets the way 16-bit code does */
typedef struct { u8 *p; } Seg;
static Seg seg_at(CaMgr *m, u16 seg) {
    Seg s = {mgr_seg(m, seg)};
    return s;
}
static inline u8 rb(Seg s, u16 o) { return s.p ? s.p[o] : 0; }
static inline void wb(Seg s, u16 o, u8 v) { if (s.p) s.p[o] = v; }
static inline u16 rw(Seg s, u16 o) { return (u16)(rb(s, o) | rb(s, (u16)(o + 1)) << 8); }
static inline void ww(Seg s, u16 o, u16 v) { wb(s, o, (u8)v); wb(s, (u16)(o + 1), (u8)(v >> 8)); }
/* The row table: 200 words y*320 at CS:1660 (= DS:0420). Rows outside 0..199
 * read whatever follows or precedes it in the driver, exactly as the
 * original does: the page table, the line/pixel variables, then strings. */
static CaMgr *g_row_m;
static u16 row_word(CaMgr *m, u16 off) {
    if (off >= 0x17f0 && off < 0x1800) return m->page_seg[(off - 0x17f0) / 2];
    switch (off) {
    case 0x1800: return m->cs_1800_cur_seg;
    case 0x1802: return (u16)m->cs_1802_org_x;
    case 0x1804: return (u16)m->cs_1804_org_y;
    case 0x1806: return (u16)m->cs_1806_clip_x1;
    case 0x1808: return (u16)(m->cs_1808_colour | m->cs_1809_rop << 8);
    }
    if (off == 0x180a) return (u16)(m->cs_180a_opcode | m->image[0x180b] << 8);
    if (off >= 0x1840 && off < 0x184a) return m->ds_0600_line[(off - 0x1840) / 2];   /* DS:0600 */
    if (off >= 0x1870) return (u16)(m->fonts[(off - 0x1870) & 0x7FFF] | m->fonts[(off - 0x1870 + 1) & 0x7FFF] << 8);
    if ((u32)off + 1 < sizeof m->image) return rd16(m->image + off);
    return 0;
}
static inline u16 row(s16 y) {
    if ((u16)y < 200) return (u16)((u16)y * 320u);
    return row_word(g_row_m, (u16)(0x1660 + 2 * (u16)y));
}

static Seg page_s(CaMgr *m, s16 page) { return seg_at(m, m->page_seg[(u16)page & 7]); }

u8 *mgr_page(CaMgr *m, int index) { return mgr_seg(m, m->page_seg[index & 7]); }
const u8 (*mgr_dac(const CaMgr *m))[3] { return (const u8 (*)[3])m->dac; }
u8 mgr_overscan(const CaMgr *m) { return m->overscan; }
bool mgr_screen_enabled(const CaMgr *m) { return m->screen_on; }
u16 mgr_crtc_start(const CaMgr *m) { return m->crtc_start; }

/* ------------------------------------------------------------- setup */

CaMgr *mgr_create(const u8 *exe, size_t len, const u8 *fonts_cv, size_t flen) {
    if (len < 0x20 || exe[0] != 'M' || exe[1] != 'Z') return NULL;
    size_t hdr = (size_t)rd16(exe + 8) * 16;
    if (len < hdr + 0x1240 + 0x80 + 384 || memcmp(exe + hdr + 0x10, "MGRAPHIC.EXE02-20-89", 20)) return NULL;
    const u8 *img = exe + hdr;
    CaMgr *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->mem = calloc(1, MEM_LEN);
    if (!m->mem) { free(m); return NULL; }
    m->mem_len = MEM_LEN;
    m->own_mem = true;
    m->vram = m->mem + (size_t)SEG_VRAM * 16;
    dos_init(&m->dos, m->mem, m->mem_len, FIRST_MCB, MEM_TOP);
    m->dos.psp = COVERT_PSP;
    g_row_m = m;
    memcpy(m->image, img, len - hdr < sizeof m->image ? len - hdr : sizeof m->image);
    for (int i = 0; i < 5; i++) m->ds_0600_line[i] = rd16(m->image + 0x1840 + 2 * i);
    for (int i = 0; i < 8; i++) m->page_seg[i] = SEG_VRAM;
    m->cs_1800_cur_seg = SEG_VRAM;
    m->cs_1806_clip_x1 = (s16)rd16(img + 0x1806);
    m->cs_1808_colour = img[0x1808];
    m->cs_1809_rop = img[0x1809];
    m->cs_180a_opcode = img[0x180a];
    m->cs_0f76_rand = rd16(img + 0xf76);
    m->cs_0f78_count = img[0xf78];
    memcpy(m->cs_1656_info, img + 0x1656, sizeof m->cs_1656_info);
    memcpy(m->std, img + 0x1240 + 0x80, sizeof m->std);
    memcpy(m->fonts, fonts_cv, flen < sizeof m->fonts ? flen : sizeof m->fonts);
    m->screen_on = true;
    m->next_far_seg = SEG_FAR;
    return m;
}

CaDosMem *mgr_dos(CaMgr *m) { return &m->dos; }

void mgr_use_memory(CaMgr *m, u8 *mem, size_t len, u16 first_mcb, u16 top) {
    if (m->own_mem) free(m->mem);
    m->mem = mem;
    m->mem_len = len;
    m->own_mem = false;
    m->vram = mem + (size_t)SEG_VRAM * 16;
    dos_init(&m->dos, NULL, 0, first_mcb, top);  /* (the test harness's DOS writes no headers) */
    m->dos.psp = COVERT_PSP;
}

void mgr_destroy(CaMgr *m) {
    if (!m) return;
    if (m->own_mem) free(m->mem);
    free(m);
}

/* font block helpers: FONTS.CV header word = count, then offsets */
static int font_base(CaMgr *m, s16 font) {   /* -> offset of glyph data in m->fonts, or -1 */
    u16 f = (u16)font;
    if (f > rd16(m->fonts)) return -1;           /* ja */
    if (f == 0) return -1;                       /* shl; je */
    return (u16)(rd16(m->fonts + 2 * f) + 0) ;   /* + 0x630 in the driver's data segment */
}
static u8 fb(CaMgr *m, int off) { return m->fonts[(u16)off & 0x7FFF]; }

/* ------------------------------------------------------ simple routines */

u16 mgr_00_alloc_page(CaMgr *m, s16 which) {
    if (which == 0) return m->page_seg[0];
    u16 seg;
    return dos_alloc(&m->dos, 0xFA0, &seg) ? seg : 0;    /* INT 21h AH=48h BX=0FA0h */
}

u16 mgr_01_mem_avail(CaMgr *m) { return dos_largest(&m->dos); }   /* AH=48h BX=FFFFh */

void mgr_03_recolor(CaMgr *m, const CaView *v, s16 x, s16 y, s16 w, s16 h, u8 from, u8 to) {
    u16 di = (u16)(row((s16)(y + v->y0)) + x + v->x0);
    Seg s = page_s(m, v->page);
    u16 bp = (u16)h;
    do {
        u16 cx = (u16)w;
        do {
            if (rb(s, di) == from) wb(s, di, to);
            di++;
        } while (--cx);
        di = (u16)(di + 320 - (u16)w);
    } while (--bp);
}

s16 mgr_04_char_advance(CaMgr *m, s16 font, s16 ch) {
    s8 c = (s8)ch;
    if (c < 0) return 0;
    int b = font_base(m, font);
    if (b < 0) return 0;
    u8 first = fb(m, b - 8), last = fb(m, b - 7);
    if ((u8)c < first || (u8)c > last) return 0;
    u8 hpad = fb(m, b - 3), fixed = fb(m, b - 5);
    u8 w = fixed ? fixed : fb(m, b - 9 - (last - (u8)c));
    return (s16)(s8)(u8)(w + hpad);              /* add al, ah; cwde */
}

void mgr_05_clear_page(CaMgr *m, s16 page, u8 colour) {
    Seg s = page_s(m, page);
    if (s.p) memset(s.p, colour, 64000);
}

u16 mgr_07_pool_shrink(CaMgr *m) {
    u16 start = m->cs_0786_start;
    if (!start) return 0;
    u16 used = (u16)(m->cs_0784_seg - start);    /* the sprites ended so far */
    bool ok = used ? dos_resize(&m->dos, start, used, NULL) : dos_free(&m->dos, start);
    return ok ? start : 0;
}

void mgr_free_block(CaMgr *m, u16 seg) { dos_free(&m->dos, seg); }   /* INT 21h AH=49h */

void mgr_08_free_page(CaMgr *m, s16 page) {
    if (page == 0) return;
    dos_free(&m->dos, m->page_seg[(u16)page & 7]);   /* the page table keeps the segment */
}

s16 mgr_10_line_height(CaMgr *m, s16 font) {
    int b = font_base(m, font);
    if (b < 0) return 0;
    return (s16)(u8)(fb(m, b - 4) + fb(m, b - 2));     /* al only, ah = 0 */
}

void mgr_11_read_row(CaMgr *m, u8 *dst, s16 page, s16 y, s16 x, s16 n) {
    Seg s = page_s(m, page);
    u16 si = (u16)(row(y) + x);
    for (u16 i = 0; i < (u16)n; i++) dst[i] = rb(s, (u16)(si + i));
}

u8 mgr_12_get_pixel(CaMgr *m, s16 page, s16 x, s16 y) {
    return rb(page_s(m, page), (u16)(row(y) + x));
}

void mgr_15_font_replace(CaMgr *m, s16 font, const u8 *src) {
    /* src points at the new font's glyph data; header and widths precede it */
    int b = font_base(m, font);
    if (b < 0) return;
    u8 cnt = (u8)(src[-7] - src[-8] + 1);
    u8 ah = (u8)(src[-4] + src[-2]);
    u16 ax = (u16)(src[-6] * ah);
    ax = (u16)((ax & 0xFF) * cnt);               /* second MUL uses AL only */
    u16 cx = (u16)(cnt + 8);
    ax = (u16)(ax + cx);
    const u8 *s = src - cx;
    int d = b - cx;
    for (u16 i = 0; i < (u16)(ax >> 1) * 2; i++) m->fonts[(u16)(d + i) & 0x7FFF] = s[i];
}

u16 mgr_16_info(CaMgr *m, s16 off) {
    u16 o = (u16)off;
    if (o + 1u >= sizeof m->cs_1656_info) return 0;
    return rd16(m->cs_1656_info + o);
}

u16 mgr_17_pool_init(CaMgr *m) {
    /* all the memory DOS has left in one block (the largest), as far as the
     * sprites go; GFX#7 gives back the rest */
    u16 paras = mgr_01_mem_avail(m), seg = 0;
    if (!paras || !dos_alloc(&m->dos, paras, &seg)) seg = paras = 0;
    m->cs_0782_off = 0;
    m->cs_0784_seg = seg;
    m->cs_0786_start = seg;
    m->cs_0788_end = (u16)(seg + paras);
    return seg;
}

void mgr_18_write_row(CaMgr *m, const u8 *src, s16 page, s16 y, s16 x, s16 n) {
    Seg s = page_s(m, page);
    u16 di = (u16)(row(y) + x);
    u16 words = (u16)((u16)(n + 1) >> 1);        /* copies an even byte count */
    for (u32 i = 0; i < (u32)words * 2; i++) wb(s, (u16)(di + i), src[i]);
}

void mgr_19_copy_rect(CaMgr *m, const CaView *sv, s16 sx, s16 sy, s16 w, s16 h,
                      const CaView *dv, s16 dx, s16 dy) {
    Seg src = page_s(m, sv->page), dst = page_s(m, dv->page);
    u16 si = (u16)(row((s16)(sv->y0 + sy)) + sv->x0 + sx);
    u16 di = (u16)(row((s16)(dv->y0 + dy)) + dv->x0 + dx);
    if (w == 0 || h == 0) return;
    u16 skip = (u16)(320 - (u16)w);
    u16 rows = (u16)h;
    do {
        for (u16 i = 0; i < (u16)w; i++) { wb(dst, di, rb(src, si)); si++; di++; }
        si = (u16)(si + skip);
        di = (u16)(di + skip);
    } while (--rows);
}

void mgr_22_screen_off(CaMgr *m) { m->screen_on = false; }
void mgr_23_screen_on(CaMgr *m) { m->screen_on = true; }

void mgr_24_set_page(CaMgr *m, s16 page, u16 seg) { m->page_seg[(u16)page & 7] = seg; }

void mgr_25_set_dac_std(CaMgr *m, s16 index, s16 stdcol) {
    u16 i = (u16)stdcol;
    const u8 *c = i < 128 ? m->std[i] : m->std[0];
    memcpy(m->dac[(u8)index], c, 3);
}

void mgr_26_apply_block(CaMgr *m, const u8 block[17]) {
    for (int bx = 15; bx >= 0; bx--) {
        if (block[bx] == block[16]) { m->overscan = (u8)bx; break; }
    }
    for (int c = 0; c < 16; c++) memcpy(m->dac[c], m->std[block[c] & 0x7F], 3);
    mgr_23_screen_on(m);
}

void mgr_28_shake_set(CaMgr *m, u8 count) { m->cs_0f78_count = count; }

void mgr_35_swap_page(CaMgr *m, s16 page) {
    if (page == 0) return;
    Seg a = page_s(m, page), v = seg_at(m, m->page_seg[0]);
    for (u16 i = 0; i < 64000; i++) { u8 t = rb(a, i); wb(a, i, rb(v, i)); wb(v, i, t); }
}

void mgr_36_set_mode(CaMgr *m, s16 flags) {
    if (!(flags & 0x80)) memset(m->vram, 0, 0x10000);
    memset(m->dac, 0, sizeof m->dac);
    memcpy(m->dac, m->std, sizeof m->std);       /* routine 0x171 */
    m->screen_on = true;
}

/* ------------------------------------------------- raster ops / lines */

static inline void rop_store(CaMgr *m, Seg s, u16 di, u8 al) {
    u8 d = rb(s, di);
    switch (m->cs_180a_opcode) {
    case 0x88: d = al; break;            /* mov */
    case 0x20: d &= al; break;           /* and */
    case 0x08: d |= al; break;           /* or */
    case 0x30: d ^= al; break;           /* xor */
    case 0x00: d = (u8)(d + al); break;  /* add: opcode byte before routine 40 ran */
    default: d = al; break;
    }
    wb(s, di, d);
}

void mgr_40_set_colour(CaMgr *m, u8 colour, u8 rop) {
    static const u8 ops[4] = {0x88, 0x20, 0x08, 0x30};   /* CS:018B */
    m->cs_1808_colour = colour;
    m->cs_1809_rop = rop & 3;
    m->cs_180a_opcode = ops[rop & 3];
}

void mgr_47_set_cur_page(CaMgr *m, s16 page) { m->cs_1800_cur_seg = m->page_seg[(u16)page & 7]; }

void mgr_48_set_cur_view(CaMgr *m, const CaView *v) {
    m->cs_1802_org_x = v->x0;
    m->cs_1804_org_y = v->y0;
    m->cs_1806_clip_x1 = v->x1;
    mgr_47_set_cur_page(m, v->page);
}

void mgr_37_plot(CaMgr *m, s16 x, s16 y) {
    Seg s = seg_at(m, m->cs_1800_cur_seg);
    x = (s16)(x + m->cs_1802_org_x);
    y = (s16)(y + m->cs_1804_org_y);
    m->ds_0600_line[0] = (u16)x; m->ds_0600_line[1] = (u16)y;
    rop_store(m, s, (u16)(row(y) + x), m->cs_1808_colour);
}

void mgr_41_line(CaMgr *m, s16 x0, s16 y0, s16 x1, s16 y1) {
    Seg s = seg_at(m, m->cs_1800_cur_seg);
    u16 ax = (u16)(x0 + m->cs_1802_org_x), cx = (u16)(x1 + m->cs_1802_org_x);
    u16 bx = (u16)(y0 + m->cs_1804_org_y), dx = (u16)(y1 + m->cs_1804_org_y);
    if (ax > cx) { u16 t = ax; ax = cx; cx = t; t = bx; bx = dx; dx = t; }
    m->ds_0600_line[0] = ax; m->ds_0600_line[1] = bx; m->ds_0600_line[2] = cx; m->ds_0600_line[3] = dx;
    u8 al = m->cs_1808_colour;
    u16 di = (u16)(row((s16)bx) + ax);
    if (ax == cx && bx == dx) { rop_store(m, s, di, al); return; }
    s16 si = 1, bp = 320;
    u16 major = (u16)(cx - ax);
    s16 minor = (s16)(dx - bx);
    if (minor < 0) { bp = -320; minor = (s16)-minor; }
    s16 step = (s16)(si + bp);
    bool diag = major == (u16)minor;
    if (major < (u16)minor) { s16 t = bp; bp = si; si = t; u16 u = major; major = (u16)minor; minor = (s16)u; }
    if (!diag) {
        if (major == 0) step = bp;
        else if (minor == 0) step = si;
        else {
            s16 minor_step = bp;
            m->ds_0600_line[4] = (u16)bp;
            s16 err = (s16)-(s16)((u16)(major + 1) >> 1);
            u16 count = major;
            for (;;) {
                rop_store(m, s, di, al);
                count--;
                if ((s16)count < 0) break;
                di = (u16)(di + si);
                err = (s16)(err + minor);
                if (err < 0) continue;
                err = (s16)(err - (s16)major);
                di = (u16)(di + minor_step);
            }
            return;
        }
    }
    u16 n = (u16)((major | (u16)minor) + 1);
    do { rop_store(m, s, di, al); di = (u16)(di + step); } while (--n);
}

void mgr_38_fill_spans(CaMgr *m, s16 y0, s16 y1, const s16 *table) {
    if (y0 < 0) return;
    Seg s = seg_at(m, m->cs_1800_cur_seg);
    u8 al = m->cs_1808_colour;
    for (u16 si = (u16)(y0 * 2); si <= (u16)(y1 * 2) && si < 0x1b8; si += 2) {
        s16 left = table[si / 2], right = table[si / 2 + 0x1b8 / 2];
        if ((u16)right < (u16)left) continue;
        if (right == left && (left == 0 || left == m->cs_1806_clip_x1)) continue;
        u16 di = (u16)(row((s16)(si / 2)) + left);
        for (u16 n = (u16)(right - left + 1); n; n--) wb(s, di++, al);
    }
}

void mgr_49_copy_spans(CaMgr *m, s16 src_page, s16 dst_page, s16 y0, s16 y1, const s16 *table) {
    if (y0 < 0) return;
    Seg src = page_s(m, src_page), dst = page_s(m, dst_page);
    for (u16 bx = (u16)(y0 * 2); bx <= (u16)(y1 * 2) && bx < 0x190; bx += 2) {
        s16 left = table[bx / 2], right = table[bx / 2 + 0x190 / 2];
        if ((u16)right < (u16)left) continue;
        u16 di = (u16)(row((s16)(bx / 2)) + left);
        for (u16 n = (u16)(right - left + 1); n; n--, di++) wb(dst, di, rb(src, di));
    }
}

void mgr_50_shake_tick(CaMgr *m) {
    u16 x = m->cs_0f76_rand;
    x = (u16)(x * 5 + 1);
    m->cs_0f76_rand = x;
    if (m->cs_0f78_count == 0) return;
    u8 ah = (u8)((x >> 8) & 3);
    if (--m->cs_0f78_count == 0) ah = 0;
    m->crtc_start = ah;
}

/* --------------------------------------------------------- RLE sprites */

u16 mgr_34_sprite_begin(CaMgr *m, s16 w, s16 h) {
    u16 free_paras = (u16)(m->cs_0788_end - m->cs_0784_seg);
    if (m->cs_0788_end <= m->cs_0784_seg) {     /* sub; jbe */
        m->cs_0782_off = 0;
        m->cs_0784_seg = 0;
        return 0;
    }
    if (free_paras >= 0x1000) free_paras = 0xFFF;
    m->cs_078a_limit = (u16)(free_paras << 4);
    Seg s = seg_at(m, m->cs_0784_seg);
    ww(s, m->cs_0782_off, (u16)w);
    m->cs_0794_w = (u16)w;
    ww(s, (u16)(m->cs_0782_off + 2), (u16)h);
    m->cs_0792_h = (u16)h;
    m->cs_0782_off = (u16)(m->cs_0782_off + 4);
    return m->cs_0784_seg;
}

u16 mgr_33_sprite_row(CaMgr *m, const u8 *src) {
    u16 es = m->cs_0784_seg;
    if (!es) return 0;
    Seg s = seg_at(m, es);
    u16 di = m->cs_0782_off;
    if ((u16)(m->cs_0794_w + 4 + di) > m->cs_078a_limit) {
        ww(s, 2, (u16)(rw(s, 2) - 1));
        m->cs_0788_end = 0;
        return 0;
    }
    m->cs_078c_lead = m->cs_078e_trail = m->cs_0790_count = 0;
    u16 hdr = di;
    di = (u16)(di + 4);
    for (u16 i = 0, n = m->cs_0794_w; n; n--, i++) {
        u8 al = src[i];
        if (al) {
            m->cs_078e_trail = 0;
        } else if (m->cs_0790_count == 0) {
            m->cs_078c_lead++;
            continue;
        } else {
            m->cs_078e_trail++;
        }
        m->cs_0790_count++;
        wb(s, di++, al);
    }
    u16 count = m->cs_0790_count;
    if (m->cs_078e_trail) { count = (u16)(count - m->cs_078e_trail); di = (u16)(di - m->cs_078e_trail); }
    ww(s, hdr, count);
    ww(s, (u16)(hdr + 2), m->cs_078c_lead);
    m->cs_0782_off = di;
    return es;
}

u16 mgr_32_sprite_end(CaMgr *m) {
    u16 used = m->cs_0782_off;
    m->cs_0782_off = 0;
    u16 paras = (u16)((u16)(used + 15) >> 4);
    u16 old = m->cs_0784_seg;
    m->cs_0784_seg = (u16)(paras + old);
    return old;
}

u16 mgr_02_grab_sprite(CaMgr *m, s16 page, s16 x, s16 y, s16 w, s16 h) {
    if (mgr_34_sprite_begin(m, w, h) && m->cs_0792_h && m->cs_0794_w) {
        s16 p = page < 0 ? (s16)-page : page;
        Seg s = page_s(m, p);
        u16 si = (u16)(row(y) + x);
        u8 tmp[1024];
        do {
            u16 n = m->cs_0794_w;
            u8 *buf = n <= sizeof tmp ? tmp : malloc(n);
            for (u16 i = 0; i < n; i++) buf[i] = rb(s, (u16)(si + i));
            mgr_33_sprite_row(m, buf);
            if (buf != tmp) free(buf);
            si = (u16)(si + 320);
        } while (--m->cs_0792_h);
    }
    return mgr_32_sprite_end(m);
}

/* CS:0BEA: reset clip state, validate the sprite header */
static bool sprite_reset(CaMgr *m, Seg spr) {
    m->cs_07ae_top = m->cs_07b0_left = m->cs_07b2_bottom = m->cs_07b4_right = 0;
    m->cs_07a6_x = m->cs_07a8_y = m->cs_07aa_w = m->cs_07ac_h = 0;
    if (!spr.p) return false;
    return rw(spr, 0) != 0 && rw(spr, 2) != 0;
}

/* CS:0B4F: clip against the view; false = nothing visible */
static bool sprite_clip(CaMgr *m, const CaView *v, s16 x, s16 y) {
    s16 w = m->cs_079e_w, h = m->cs_07a0_h;
    if (y < 0) {
        u16 t = (u16)-y;
        if (t >= (u16)h) return false;
        m->cs_07ae_top = (s16)t;
    }
    s16 bx = v->y1;
    if (bx < 0 || y > bx) return false;
    s16 ax = (s16)(y + h - 1 - bx);
    if (ax > 0) m->cs_07b2_bottom = ax;
    if (x < 0) {
        u16 t = (u16)-x;
        if (t >= (u16)w) return false;
        m->cs_07b0_left = (s16)t;
    }
    bx = v->x1;
    if (bx < 0 || x > bx) return false;
    ax = (s16)(x + w - 1 - bx);
    if (ax > 0) m->cs_07b4_right = ax;
    m->cs_07a6_x = (s16)(m->cs_07b0_left + x);
    m->cs_07a8_y = (s16)(m->cs_07ae_top + y);
    m->cs_07aa_w = (s16)(w - m->cs_07b0_left - m->cs_07b4_right);
    m->cs_07ac_h = (s16)(h - m->cs_07ae_top - m->cs_07b2_bottom);
    return true;
}

/* CS:0C42: draw an RLE sprite, honouring the clip amounts */
static void sprite_draw(CaMgr *m, const CaView *v, s16 x, s16 y, Seg spr) {
    Seg dst = page_s(m, v->page);
    x = (s16)(x + v->x0);
    y = (s16)(y + v->y0 + m->cs_07ae_top);
    u16 bp = (u16)(row(y) + x);
    u16 si = 0;
    s16 ax = (s16)(rw(spr, si) - m->cs_07b4_right); si += 2;
    if (ax <= 0) return;
    m->cs_0798_right = ax;
    ax = (s16)(rw(spr, si) - m->cs_07ae_top - m->cs_07b2_bottom); si += 2;
    if (ax <= 0) return;
    m->cs_0796_rows = ax;
    for (u16 c = (u16)m->cs_07ae_top; c; c--) si = (u16)(si + rw(spr, si) + 4);
    do {
        u16 cx = rw(spr, si), dx = cx; si += 2;
        u16 skip = rw(spr, si); si += 2;
        if (cx) {
            u16 bxs = skip;
            cx = (u16)(cx + skip);
            u16 d = (u16)(skip - (u16)m->cs_07b0_left);
            if (!(skip > (u16)m->cs_07b0_left)) {        /* ja not taken */
                si = (u16)(si - d); bxs = (u16)(bxs - d); dx = (u16)(dx + d);
            }
            u16 lim = (u16)m->cs_0798_right;
            if (!(lim > cx)) cx = lim;
            if (cx > bxs) {
                cx = (u16)(cx - bxs);
                u16 di = (u16)(bp + bxs);
                dx = (u16)(dx - cx);
                do {
                    u8 al = rb(spr, si++);
                    if (al) wb(dst, di, al);
                    di++;
                } while (--cx);
            }
        }
        bp = (u16)(bp + 320);
        si = (u16)(si + dx);
    } while (--m->cs_0796_rows);
}

CaClip mgr_06_sprite_clip(CaMgr *m, const CaView *v, s16 x, s16 y, u16 sprite_seg) {
    Seg spr = seg_at(m, sprite_seg);
    m->cs_079e_w = (s16)rw(spr, 0);
    m->cs_07a0_h = (s16)rw(spr, 2);
    if (sprite_reset(m, spr) && sprite_clip(m, v, x, y)) sprite_draw(m, v, x, y, spr);
    return (CaClip){m->cs_07a6_x, m->cs_07a8_y, m->cs_07aa_w, m->cs_07ac_h};
}

void mgr_31_sprite(CaMgr *m, const CaView *v, s16 x, s16 y, u16 sprite_seg) {
    Seg spr = seg_at(m, sprite_seg);
    if (sprite_reset(m, spr)) sprite_draw(m, v, x, y, spr);
}

CaClip mgr_21_sprite_scaled(CaMgr *m, const CaView *v, s16 x, s16 y, s16 w, s16 h,
                            u16 sprite_seg, u8 unused) {
    /* TODO: scaled/mirrored blit (driver 0CDA). FINAL.EXE never calls it;
     * draws unscaled so callers still see output. */
    (void)w; (void)h; (void)unused;
    return mgr_06_sprite_clip(m, v, x, y, sprite_seg);
}

/* ---------------------------------------------------------------- text */

typedef struct {
    s16 x, y;           /* DS:061F, DS:0621 */
    u16 cut;            /* DS:0617 index of the char zeroed by the right clip (0 = none) */
    u8 cut_char;        /* DS:0619 */
    u8 left_part;       /* DS:0616 */
    u8 right_part;      /* DS:061A */
    int glyphs;         /* DS:0612 offset into fonts */
    s16 rows;           /* DS:061B */
    u8 hpad;            /* DS:0611 */
    u8 fixed;           /* DS:0615 fixed advance (0 = proportional) */
    u8 first;           /* DS:0610 */
    u8 shift;           /* DS:0614 */
    int widths;         /* DS:060E */
    u16 stride;         /* DS:061D */
    bool valid;
} TextState;

static bool text_setup(CaMgr *m, const CaView *v, s16 x, s16 y, const char *s, TextState *t) {
    memset(t, 0, sizeof *t);
    t->x = x;
    t->y = y;
    if (!s[0]) return false;
    int b = font_base(m, v->font);
    if (b < 0) return false;
    t->glyphs = b;
    u8 al = fb(m, b - 4);
    if (v->mode & 1) al = (u8)(al + fb(m, b - 2));
    t->rows = (s16)(s8)al;
    t->hpad = fb(m, b - 3);
    u8 fx = fb(m, b - 5);
    t->fixed = fx ? (u8)(fx + t->hpad) : 0;
    t->first = fb(m, b - 8);
    u8 span = (u8)(fb(m, b - 7) - t->first);
    t->shift = (u8)(fb(m, b - 6) - 1);
    t->widths = b - 9 - span;
    t->stride = (u16)((u16)(span + 1) << t->shift);
    t->valid = true;
    return true;
}

/* driver 10EE: right clip (fixed-width fonts only) */
static bool text_clip_right(const CaView *v, char *s, TextState *t) {
    if (!t->fixed) return true;
    s16 cx = v->x1;
    if (cx < 0 || t->x > cx) return false;
    s16 dx = (s16)(t->x - 1);
    int i = -1;
    for (;;) {
        i++;
        if ((s8)s[i] < 0) continue;
        if (s[i] == 0) return true;
        dx = (s16)(dx + t->fixed);
        if (dx < cx) continue;
        break;
    }
    t->right_part = (u8)(dx - cx);
    i++;
    t->cut_char = (u8)s[i];
    s[i] = 0;
    t->cut = (u16)(i + 1);       /* 1-based so 0 means none */
    return true;
}

/* driver 10AC: left clip (fixed-width fonts only); advances *sp */
static bool text_clip_left(const CaView *v, const char **sp, TextState *t) {
    if (!t->fixed) return true;
    if (v->x1 < 0) return false;
    if (t->x >= 0) return true;
    u16 ax = (u16)-t->x;
    t->x = 0;
    u8 q = (u8)(ax / t->fixed), r = (u8)(ax % t->fixed);
    t->left_part = r;
    const char *s = *sp;
    for (;;) {
        if (q == 0) break;
        s8 c;
        do { c = (s8)*s++; } while (c < 0);
        if (c == 0) return false;
        q--;
    }
    *sp = s;
    return true;
}

/* driver 113F: vertical clip */
static bool text_clip_vert(const CaView *v, TextState *t) {
    s16 cx = v->y1;
    if (cx < 0) return false;
    if (t->y < 0) {
        u16 ax = (u16)-t->y;
        if ((u16)t->rows <= ax) return false;
        t->rows = (s16)(t->rows - ax);
        t->y = 0;
        t->glyphs += (int)((u32)ax * t->stride);
    }
    if ((u16)t->y > (u16)cx) return false;
    u16 ax = (u16)(t->y + t->rows - 1);
    if (ax > (u16)cx) t->rows = (s16)(t->rows - (ax - (u16)cx));
    return true;
}

/* driver 0E86: the renderer. Returns with v->fg updated. */
static void text_render(CaMgr *m, CaView *v, const char *s, TextState *t) {
    u8 fg = (u8)v->fg, bg = (u8)v->bg, mode = (u8)v->mode;
    Seg dst = page_s(m, v->page);
    u16 di = (u16)(row(t->y) + t->x);
    for (;;) {
        u8 al = (u8)s[0], ah = (u8)s[1];
        s++;
        if (al == 0) break;
        if (al & 0x80) { fg = al & 0x7F; continue; }
        u8 gi = (u8)(al - t->first);
        u8 adv = t->fixed;
        if (!adv) adv = (u8)(fb(m, t->widths + gi) + t->hpad);
        if (ah == 0) adv = (u8)(adv - t->right_part);
        adv = (u8)(adv - t->left_part);
        int g = t->glyphs + ((int)gi << t->shift);
        u8 cl = t->left_part, ch = (u8)t->rows;
        u16 rd = di;
        if (mode == 1) {
            do {
                u16 bits = (u16)(fb(m, g) << 8 | fb(m, g + 1));
                bits = cl < 16 ? (u16)(bits << cl) : 0;
                u16 p = rd;
                u8 n = adv;
                do {
                    wb(dst, p++, (bits & 0x8000) ? fg : bg);
                    bits = (u16)(bits << 1);
                } while (--n);
                rd = (u16)(rd + 320);
                g += t->stride;
            } while (--ch);
        } else {
            u8 cols = ah ? (u8)(adv - t->hpad) : adv;
            do {
                u16 bits = (u16)(fb(m, g) << 8 | fb(m, g + 1));
                bits = cl < 16 ? (u16)(bits << cl) : 0;
                u16 p = rd;
                u8 n = cols;
                do {
                    if (bits & 0x8000) wb(dst, p, fg);
                    bits = (u16)(bits << 1);
                    p++;
                } while (--n);
                rd = (u16)(rd + 320);
                g += t->stride;
            } while (--ch);
        }
        t->left_part = 0;
        di = (u16)(di + adv);
        t->x = (s16)(t->x + adv);
    }
    v->fg = (s16)(u8)fg;
}

s16 mgr_text_clip(CaMgr *m, CaView *v, s16 x, s16 y, char *s, int clip) {
    TextState t;
    const char *p = s;
    if (text_setup(m, v, x, y, s, &t)) {
        bool ok = true;
        if (ok && (clip & MGR_CLIP_RIGHT)) ok = text_clip_right(v, s, &t);
        if (ok && (clip & MGR_CLIP_LEFT)) ok = text_clip_left(v, &p, &t);
        if (ok && (clip & MGR_CLIP_VERT)) ok = text_clip_vert(v, &t);
        if (ok) {
            t.x = (s16)(t.x + v->x0);
            t.y = (s16)(t.y + v->y0);
            text_render(m, v, p, &t);
        }
    }
    if (t.cut) s[t.cut - 1] = (char)t.cut_char;
    return (s16)(t.x - v->x0);
}

s16 mgr_20_text(CaMgr *m, CaView *v, s16 x, s16 y, const char *s) {
    /* the driver writes into the string while clipping and restores it */
    char buf[1024];
    size_t n = strlen(s);
    if (n >= sizeof buf) n = sizeof buf - 1;
    memcpy(buf, s, n);
    buf[n] = 0;
    buf[n + 1 < sizeof buf ? n + 1 : n] = 0;
    return mgr_text_clip(m, v, x, y, buf, MGR_CLIP_ALL);
}

/* ------------------------------------------------- page flip, cursor */

static void cursor_save_draw(CaMgr *m, s16 page) {          /* driver 030E */
    m->ds_0214_page = page;
    if (!m->ds_0212_visible) return;
    Seg src = page_s(m, page);
    u16 si = (u16)(row(m->ds_020c_sy) + m->ds_020a_sx);
    u16 o = 0;
    for (u16 r = (u16)m->ds_0210_sh; r; r--) {
        for (u16 c = 0; c < (u16)m->ds_020e_sw; c++) m->ds_0216_save[(o++) & 0x1FF] = rb(src, (u16)(si + c));
        si = (u16)(si + 320);
    }
    CaView tv = {page, 0, 0, 319, 199, 0, 0, 0, 0, 0, 0, 0};
    mgr_06_sprite_clip(m, &tv, m->ds_0202_x, m->ds_0204_y, m->ds_0200_cur_seg);
}

void mgr_29_cursor_show(CaMgr *m, s16 x, s16 y, u16 sprite_seg) {
    Seg spr = seg_at(m, sprite_seg);
    m->ds_0200_cur_seg = sprite_seg;
    m->ds_0202_x = x;
    u16 bx = rw(spr, 0), ax = (u16)x, cx;
    m->ds_0206_w = (s16)bx;
    if (bx == 0) goto hide;
    if ((s16)ax < 0) { ax = (u16)-ax; if (bx <= ax) goto hide; bx = (u16)(bx - ax); ax = 0; }
    if (ax >= 320) goto hide;                   /* sub cx, ax; jbe */
    cx = (u16)(320 - ax);
    if (bx > cx) bx = cx;
    m->ds_020e_sw = (s16)bx;
    m->ds_020a_sx = (s16)ax;
    u16 lim = (u16)(0x200 / bx);                /* rows that fit the 512-byte save area */
    ax = (u16)y;
    m->ds_0204_y = y;
    bx = rw(spr, 2);
    m->ds_0208_h = (s16)bx;
    if ((s16)bx <= 0) goto hide;
    if ((s16)ax < 0) { ax = (u16)-ax; if (bx <= ax) goto hide; bx = (u16)(bx - ax); ax = 0; }
    if (ax >= 200) goto hide;
    cx = (u16)(200 - ax);
    if (bx > cx) bx = cx;
    if (bx > lim) bx = lim;
    m->ds_0210_sh = (s16)bx;
    m->ds_020c_sy = (s16)ax;
    m->ds_0212_visible = 1;
    cursor_save_draw(m, 0);
    return;
hide:
    m->ds_0212_visible = 0;
}

void mgr_14_cursor_hide(CaMgr *m) {
    if (m->ds_0212_visible) {
        Seg v = seg_at(m, m->page_seg[0]);
        u16 di = (u16)(row(m->ds_020c_sy) + m->ds_020a_sx), o = 0;
        for (u16 r = (u16)m->ds_0210_sh; r; r--) {
            for (u16 c = 0; c < (u16)m->ds_020e_sw; c++) wb(v, (u16)(di + c), m->ds_0216_save[(o++) & 0x1FF]);
            di = (u16)(di + 320);
        }
    }
    m->ds_0212_visible = 0;
}

void mgr_30_show_page(CaMgr *m, s16 page) {
    if (page == 0) return;
    cursor_save_draw(m, page);
    Seg src = page_s(m, page), v = seg_at(m, m->page_seg[0]);
    for (u16 i = 0; i < 64000; i++) wb(v, i, rb(src, i));
}

/* Dissolve: the driver copies the page to the screen in the order of a
 * 16-bit Galois LFSR (taps 0xB400), skipping values above 64000, with a
 * busy-wait calibrated to ~533 pixels per vertical retrace. Callers step
 * it: pixels < 0 finishes the whole copy at once. State lives in cs_05d6. */
void mgr_09_dissolve(CaMgr *m, s16 page, int pixels) {
    if (page == 0) return;
    Seg src = page_s(m, page), v = seg_at(m, m->page_seg[0]);
    if (m->dissolve_left == 0) { m->dissolve_lfsr = 1; m->dissolve_left = 0xFA00; }
    while (m->dissolve_left && pixels != 0) {
        u16 l = m->dissolve_lfsr;
        do {
            u16 carry = l & 1;
            l >>= 1;
            if (carry) l ^= 0xB400;
        } while (l > 0xFA00);
        m->dissolve_lfsr = l;
        u16 o = (u16)(l - 1);
        wb(v, o, rb(src, o));
        m->dissolve_left--;
        if (pixels > 0) pixels--;
    }
}

bool mgr_dissolve_active(const CaMgr *m) { return m->dissolve_left != 0; }
