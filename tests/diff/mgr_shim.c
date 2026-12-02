/* Test shim: drives the C port of MGRAPHIC with the same emulated 1 MB
 * memory image the Unicorn harness uses, so tests/diff/test_mgr.py can
 * compare results byte for byte. Not part of the engine. */
#include "../../src/gfx/mgraphic.h"
#include <stdlib.h>
#include <string.h>

#define CALLER_DS 0x1000
static CaMgr *M;
static u8 *MEM;

static void *near_ptr(u16 off) { return MEM + CALLER_DS * 16 + off; }

int shim_init(const u8 *exe, size_t len, const u8 *fonts, size_t flen, u8 *mem) {
    if (M) mgr_destroy(M);
    M = mgr_create(exe, len, fonts, flen);
    if (!M) return 0;
    MEM = mem;
    /* the harness's DOS has 0x2000 paragraphs free at 4000 (the pool) */
    mgr_use_memory(M, MEM, 0x100000, 0x3FFF, 0x6000);
    static const u16 segs[] = {0xA000, 0x6000, 0x7000, 0x8000};
    for (int k = 0; k < 4; k++) mgr_24_set_page(M, (s16)k, segs[k]);
    return 1;
}

/* args: routine-specific words, exactly as pushed (or as registers for the
 * register-convention routines). out[0] = AX, out[1..4] = clip info. */
int shim_call(int r, const u16 *a, u16 *out) {
    out[0] = 0;
    CaView *v;
    switch (r) {
    case 2: out[0] = mgr_02_grab_sprite(M, (s16)a[0], (s16)a[1], (s16)a[2], (s16)a[3], (s16)a[4]); break;
    case 3: mgr_03_recolor(M, near_ptr(a[0]), (s16)a[1], (s16)a[2], (s16)a[3], (s16)a[4], (u8)a[5], (u8)a[6]); break;
    case 4: out[0] = (u16)mgr_04_char_advance(M, (s16)a[0], (s16)a[1]); break;
    case 5: mgr_05_clear_page(M, (s16)a[0], (u8)a[1]); break;
    case 6: {
        CaClip c = mgr_06_sprite_clip(M, near_ptr(a[0]), (s16)a[1], (s16)a[2], a[3]);
        out[1] = (u16)c.x; out[2] = (u16)c.y; out[3] = (u16)c.w; out[4] = (u16)c.h;
        break;
    }
    case 9: mgr_09_dissolve(M, (s16)a[0], -1); break;
    case 10: out[0] = (u16)mgr_10_line_height(M, (s16)a[0]); break;
    case 11: mgr_11_read_row(M, near_ptr(a[0]), (s16)a[1], (s16)a[2], (s16)a[3], (s16)a[4]); break;
    case 12: out[0] = mgr_12_get_pixel(M, (s16)a[0], (s16)a[1], (s16)a[2]); break;
    case 14: mgr_14_cursor_hide(M); break;
    case 16: out[0] = mgr_16_info(M, (s16)a[0]); break;
    case 17: out[0] = mgr_17_pool_init(M); break;
    case 18: mgr_18_write_row(M, near_ptr(a[0]), (s16)a[1], (s16)a[2], (s16)a[3], (s16)a[4]); break;
    case 19: mgr_19_copy_rect(M, near_ptr(a[0]), (s16)a[1], (s16)a[2], (s16)a[3], (s16)a[4],
                              near_ptr(a[5]), (s16)a[6], (s16)a[7]); break;
    case 20: v = near_ptr(a[0]); out[0] = (u16)mgr_20_text(M, v, (s16)a[1], (s16)a[2], near_ptr(a[3])); break;
    case 25: mgr_25_set_dac_std(M, (s16)a[0], (s16)a[1]); break;
    case 26: mgr_26_apply_block(M, near_ptr(a[0])); break;
    case 28: mgr_28_shake_set(M, (u8)a[0]); break;
    case 29: mgr_29_cursor_show(M, (s16)a[0], (s16)a[1], a[2]); break;
    case 30: mgr_30_show_page(M, (s16)a[0]); break;
    case 31: mgr_31_sprite(M, near_ptr(a[0]), (s16)a[1], (s16)a[2], a[3]); break;
    case 32: out[0] = mgr_32_sprite_end(M); break;
    case 33: out[0] = mgr_33_sprite_row(M, near_ptr(a[0])); break;
    case 34: out[0] = mgr_34_sprite_begin(M, (s16)a[0], (s16)a[1]); break;
    case 35: mgr_35_swap_page(M, (s16)a[0]); break;
    /* register convention: a[] = ax, bx, cx, dx, si, di */
    case 37: mgr_37_plot(M, (s16)a[0], (s16)a[1]); break;
    case 38: mgr_38_fill_spans(M, (s16)a[0], (s16)a[2], near_ptr(a[1])); break;
    case 40: mgr_40_set_colour(M, (u8)a[0], (u8)(a[0] >> 8)); break;
    case 41: mgr_41_line(M, (s16)a[0], (s16)a[1], (s16)a[2], (s16)a[3]); break;
    case 47: mgr_47_set_cur_page(M, (s16)a[0]); break;
    case 48: mgr_48_set_cur_view(M, near_ptr(a[1])); break;
    case 49: mgr_49_copy_spans(M, (s16)a[4], (s16)a[5], (s16)a[0], (s16)a[2], near_ptr(a[1])); break;
    case 50: mgr_50_shake_tick(M); out[0] = mgr_crtc_start(M); break;
    default: return 0;
    }
    return 1;
}

void shim_dac(u8 *out768) { memcpy(out768, mgr_dac(M), 768); }
