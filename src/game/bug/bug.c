/* BUG.EXE: the electronics game (circuit boards). */
#include "bug_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../../core/crc32.h"
#include "../../core/fileio.h"
#include "../../formats/exepack.h"

#define BUG_IMAGE_CRC 0x69bff784u   /* unpacked BUG.EXE */
#define BUG_IMAGE_LEN 0xfb70u
#define BUG_DGROUP    0xa630u       /* image offset of DGROUP (paragraph 0xA63) */

/* the data segment (BUG offsets; docs/BUG_PORT.md) */
#define LEVEL     0x1652   /* the board's level 0..3 (FINAL's difficulty, DS:7DE6) */
#define DIFFICULTY 0x8f96  /* the difficulty before */
#define SECONDS   0x7db4   /* time left */
#define TRACER    0x6056   /* 1: a car tracer (state 12) */
#define FLAGS     0x5c26   /* option flags (sound 4, joystick 0x10, practice 0x20) */
#define CGA       0x5c2c
#define HAND      0x5c30   /* the tile in hand */
#define CUR_COL   0x5c24
#define CUR_ROW   0x5c2e
#define DONE      0x8206
#define RESULT    0x675a   /* phones tapped, handed back */
#define ALARMS    0x747a   /* alarms set off */
#define TAPPED    0x8c0c   /* phones tapped now */
#define BEST      0x5c22   /* most phones tapped so far */
#define TICKS     0x675c
#define MSGBUF    0x5542
#define NUMBUF    0x39fe
#define OUTS      0x760e   /* the ten lines at the right edge */
#define ALARM_AT  0x7622   /* 1: that line goes to an alarm */
#define PAGE2_VIEW VIEWP(0x1650)   /* DS:163E, the sprite page */

#define GRID(x, y)   ((u16)(0x843c + (x) * 0x32 + (y) * 2))   /* 40x25 cells: connections, 0x100 live */
#define TILE(e, r)   ((u16)(0x594c + (e) * 10 + (r) * 2))     /* &0x3F type, 0x80 shown, 0x40 locked */
#define LV(row, i)   ((u16)(0x750a + (row) * 0x14 + (i) * 2)) /* row 2e: column e's inputs, 2e+1 outputs */
#define PERM(e, l)   ((u16)(0x747e + (e) * 0x14 + (l) * 2))   /* where line l goes after column e */
#define DX(k)        W((u16)(0x92 + 2 * (k)))
#define DY(k)        W((u16)(0xa2 + 2 * (k)))

static void bug_exit(void) { longjmp(P->exit_jb, 1); }

static void c_0995_draw_cursor(bool hl);

/* 10E8:020E - a sound, when sound is on */
static void c_020e_sound(s16 n) { f_041d_sound(n); }

/* 10E8:02BC - one of the bugs.pic sprites */
static void c_02bc_sprite(s16 i, s16 x, s16 y) {
    mgr_31_sprite(G, SCREEN_VIEW, x, y, (u16)W((u16)(0x773c + 2 * i)));
}

/* 10E8:186B - palette block n (DS:1654 + 0x11n): the current flowing */
static void c_186b_palette(s16 n) { mgr_26_apply_block(G, P->ds + 0x1654 + 0x11 * n); }

/* 10E8:6FB8 - seed rand() from the clock (DS:5C20) */
static void c_6fb8_seed(void) {
    u16 seed = prog_seed();
    SW(0x5c20, (s16)seed);
    msc_srand(seed);
}

/* 10E8:153E - the clock, bottom right */
static void c_153e_clock(void) {
    s16 t = W(SECONDS);
    s16 h = (s16)(t / 0xe10);
    t = (s16)(t - h * 0xe10);
    s16 m = (s16)(t / 0x3c);
    t = (s16)(t - m * 0x3c);
    SB(0x1760, (u8)(h / 10 + '0'));
    SB(0x1761, (u8)(h % 10 + '0'));
    SB(0x1763, (u8)(m / 10 + '0'));
    SB(0x1764, (u8)(m % 10 + '0'));
    SB(0x1766, (u8)(t / 10 + '0'));
    SB(0x1767, (u8)(t % 10 + '0'));
    f1000_0602_fill(SCREEN_VIEW, 0x100, 0xb8, 0x30, 9, 0);
    SCREEN_VIEW->bg = 0;
    f_c038_text(STR(0x1760), 0x104, 0xb9, 7);         /* "00:00:00" */
}

/* 10E8:14E8 - a tile square (highlighted: the cursor), its tile if t != -1 */
static void c_14e8_tile(s16 t, s16 x, s16 y, bool hl) {
    mgr_19_copy_rect(G, PAGE2_VIEW, hl ? 0x11 : 1, 0x37, 0xe, 0x13, SCREEN_VIEW, (s16)(x + 1), (s16)(y - 1));
    if (t != -1) c_02bc_sprite((s16)((t & 0x3f) + 0x20), x, y);
}

/* 10E8:0FF1 - draw a grid cell: its wires, lit when current flows (the
 * one it came in by brighter) */
static void c_0ff1_cell(s16 x, s16 y, s16 dir) {
    s16 cell = W(GRID(x, y));
    for (s16 k = 0; k < 8; k++) {
        if (!(cell & (1 << k))) continue;
        s16 sprite = k;
        if (cell & 0x100) sprite = (s16)((k == ((u8)(dir + 4) & 7) ? 0x10 : 0x18) + k);
        c_02bc_sprite(sprite, (s16)(x * 8), (s16)(y * 8));
    }
}

static void c_1077_tick(s16 n);

/* 10E8:0EFD - send a value down a wire from (x, y), heading dir: each
 * cell is marked and drawn, branches are followed first */
static void c_0efd_trace(s16 x, s16 y, s16 dir, s16 value) {
    for (;;) {
        u16 at = GRID(x, y);
        s16 cell = W(at);
        if (cell == 0 || dir == -1) return;
        SW(at, (s16)((cell & 0xff) + (value ? 0x100 : 0)));
        c_0ff1_cell(x, y, dir);
        s16 next = -1;
        for (s16 k = 0; k < 8; k++) {
            if (k == ((u8)(dir + 4) & 7)) continue;
            if (!(cell & (1 << k))) continue;
            if (next == -1) next = k;
            else c_0efd_trace((s16)(x + DX(k)), (s16)(y + DY(k)), k, value);
        }
        dir = next;                                   /* -1 reads DS:0090 / DS:00A0 */
        x = (s16)(x + DX(next));
        y = (s16)(y + DY(next));
        if (W(TICKS) != 0 && W(SECONDS) > 1) {
            c_1077_tick(1);
            f_c082_delay(1);
        }
    }
}

/* 10E8:1613 - GAME's clue code has a clue to show (its FUN_03EA): the
 * camera with the face (or the second sprite), a frame round the text, or
 * for a rumour a square-wave trace */
static void c_1613_camera(void) {
    CaView *v = SCREEN_VIEW;
    s16 x = f_c182_clamp(0x1f, (s16)(W(0x5944) - 0x92), W(0x5944));
    s16 y = f_c182_clamp(0x31, (s16)(W(0x5948) - 0x66), W(0x5948));
    mgr_31_sprite(G, v, x, y, (u16)W(0x5c28));
    if (W(0x6758) > -1) f_7c67_face_card((u16)W(0x6758), (s16)(x + 0x3a), (s16)(y + 0x18));
    if (W(0x6758) == -2) mgr_31_sprite(G, v, (s16)(x + 0x3e), (s16)(y + 0xa), (u16)W(0x5c2a));
    v->bg = 0xb;
    f_80e4_text(0xe, (s16)(x + 0x14), (s16)(y + 0x43), 3);
    f_80e4_text(0xe, (s16)(x + 0x13), (s16)(y + 0x43), 5);
    if (W(0x675e) != 1) {                             /* the rumour flag (GAME's DS:83C4) */
        f_984c_frame((s16)(x + 0xd), (s16)(y + 0xa), 0x78, 0x4e, 0xf);
        return;
    }
    s16 k = 0x10, top = (s16)(y + 0x30), base = (s16)(y + 0x40);
    do {
        s16 n = (s16)(f_c169_random(0x10) + 2);
        s16 at = (s16)(x + k);
        f_c018_line(at, base, (s16)(n + at), base, 0xf);
        k = (s16)(k + n);
        at = (s16)(x + k);
        f_c018_line(at, base, at, top, 0xf);
        f_c018_line(at, top, (s16)(at + 4), top, 0xf);
        k = (s16)(k + 4);
        at = (s16)(x + k);
        f_c018_line(at, base, at, top, 0xf);
    } while (k < 0x72);
    f_c018_line((s16)(x + k), base, (s16)(x + 0x82), base, 0xf);
}

/* 10E8:17BB - a phone tapped (effort 8) or all of them (the difficulty
 * << 4): GAME's clue code gives what the tap overheard, at the difficulty
 * (not the board's level) */
static void c_17bb_reward(s16 effort) {
    mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 0x140, 200, PAGE1_VIEW, 0, 0);
    c_186b_palette(4);
    SW(0x5944, 0xa0);
    SW(0x5948, 0x64);
    s16 level = W(LEVEL);
    SW(LEVEL, W(DIFFICULTY));
    /* GFX#27(0x157C, 0x158C): EGA palette, nothing on MCGA */
    g_3fa6_clue(W(0x8fd8), W(0x8c0e), effort, 1, 0);
    /* GFX#27(0x159C, 0x159C) */
    SW(LEVEL, level);
    c_186b_palette((s16)(W(TICKS) & 3));
    mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0x140, 200, SCREEN_VIEW, 0, 0);
}

/* 10E8:09CC - work the board out: every tile's two outputs from its
 * inputs, routed to the next column; with anim, changed lines are traced
 * and the phones and alarms at the right drawn; then the end checks */
static void c_09cc_evaluate(s16 anim) {
    CaView *v = SCREEN_VIEW;
    f1000_0602_fill(v, 0x9a, 0xb1, 0xc, 0x10, 8);
    c_02bc_sprite((s16)((W(HAND) & 0x3f) + 0x20), 0x98, 0xb1);     /* the tile in hand */
    if (anim && W(TICKS) == 0) c_0efd_trace(7, 0x14, 0, 1);        /* the supply */
    for (s16 e = 0; e < 7; e++) {
        for (s16 r = 0; r < 5; r++) {
            u16 type = (u16)((W(TILE(e, r)) & 0x3f) << 4);
            u16 idx = (u16)(((u16)W(LV(2 * e, 2 * r + 1)) * 2 + (u16)W(LV(2 * e, 2 * r))) * 4);
            s16 old = W(LV(2 * e + 1, 2 * r));
            SW(LV(2 * e + 1, 2 * r), W((u16)(0xb2 + type + idx)));
            if (anim && W(LV(2 * e + 1, 2 * r)) != old)
                c_0efd_trace((s16)(e * 4 + 7), (s16)(r * 4 + 1), 2, W(LV(2 * e + 1, 2 * r)));
            if (e < 6) SW(LV(2 * e + 2, W(PERM(e, 2 * r))), W(LV(2 * e + 1, 2 * r)));
            type = (u16)((W(TILE(e, r)) & 0x3f) << 4);
            idx = (u16)(((u16)W(LV(2 * e, 2 * r + 1)) * 2 + (u16)W(LV(2 * e, 2 * r))) * 4);
            old = W(LV(2 * e + 1, 2 * r + 1));
            SW(LV(2 * e + 1, 2 * r + 1), W((u16)(0xb4 + type + idx)));
            if (anim && W(LV(2 * e + 1, 2 * r + 1)) != old)
                c_0efd_trace((s16)(e * 4 + 7), (s16)(r * 4 + 2), 2, W(LV(2 * e + 1, 2 * r + 1)));
            if (e < 6) SW(LV(2 * e + 2, W(PERM(e, 2 * r + 1))), W(LV(2 * e + 1, 2 * r + 1)));
        }
    }
    if (anim) {
        SW(TAPPED, 0);
        for (s16 i = 0; i < 10; i++) {
            s16 x = (s16)(((i & 1) ? 0x18 : 0) + 0x108 + 2), y = (s16)(i << 4);
            s16 val = W((u16)(OUTS + 2 * i));
            if (W((u16)(ALARM_AT + 2 * i))) {
                mgr_19_copy_rect(G, PAGE2_VIEW, val ? 0x12 : 2, 0x20, 0xc, 0x10, v, x, y);
                if (val) SW(ALARMS, (s16)(W(ALARMS) + 1));
                continue;
            }
            if (W(TAPPED) == W(BEST) && val == 0) c_020e_sound(0x1d);
            if (W(TRACER) == 0) {
                mgr_19_copy_rect(G, PAGE2_VIEW, val ? 0x22 : 0x32, 0x20, 0xc, 0x10, v, x, y);
                if (val == 0) {
                    SW(TAPPED, (s16)(W(TAPPED) + 1));
                    if (W(TAPPED) > W(BEST)) {
                        SW(BEST, W(TAPPED));
                        if (!(B(FLAGS) & 0x20)) c_17bb_reward(8);
                    }
                }
            }
            if (W(TRACER) == 1) {
                mgr_19_copy_rect(G, PAGE2_VIEW, val ? 0x42 : 0x52, 0x20, 0xc, 0x10, v, x, y);
                if (val == 0) {
                    SW(TAPPED, (s16)(W(TAPPED) + 1));
                    if (W(TAPPED) > W(BEST)) {
                        SW(BEST, W(TAPPED));
                        /* the progress message is built but never shown */
                        mgr_19_copy_rect(G, v, 0, 0, 0x140, 200, PAGE1_VIEW, 0, 0);
                        ds_strcpy(MSGBUF, 0x16b2);            /* "Car tracer " */
                        ds_strcat(MSGBUF, f_e190_itoa((s16)(0x14 * W(TAPPED)), NUMBUF, 10));
                        ds_strcat(MSGBUF, 0x16be);            /* "% complete\n" */
                        mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0x140, 200, v, 0, 0);
                    }
                }
            }
        }
    }
    v->bg = 1;
    if (W(ALARMS) != 0) {
        c_186b_palette(0);
        c_020e_sound(0x1e);
        ds_strcpy(MSGBUF, 0x16ca);                            /* "Alarm!!!\n" */
        f_8f74_dialog(MSGBUF, 100, 0x51);
        SW(RESULT, 0);
        SW(DONE, 1);
    }
    s16 goal = W(TRACER) == 0 ? (s16)(6 - W(LEVEL) / 2) : 5;
    if (goal > W(TAPPED) && W(SECONDS) != 0) return;
    if (W(SECONDS) != 0) {
        if (W(TRACER) == 0) {
            if (!(B(FLAGS) & 0x20)) c_17bb_reward((s16)(W(DIFFICULTY) << 4));
            ds_strcpy(MSGBUF, 0x16d4);                        /* "Phone taps completed.\n" */
        } else {
            ds_strcpy(MSGBUF, 0x16eb);                        /* "Car tracer installed.\n" */
        }
        c_020e_sound(0x2e);
    } else {
        ds_strcpy(MSGBUF, 0x1702);                            /* "Time expired.\n" */
        if (W(TRACER) == 0) {
            ds_strcat(MSGBUF, f_e190_itoa(W(TAPPED), NUMBUF, 10));
            ds_strcat(MSGBUF, 0x1711);                        /* " phones tapped.\n" */
        }
    }
    ds_strcat(MSGBUF, W(ALARMS) ? f_e190_itoa(W(ALARMS), NUMBUF, 10) : 0x1722);   /* "No" */
    ds_strcat(MSGBUF, 0x1725);                                /* " Alarms\n" */
    v->bg = 0xf;
    f_8f74_dialog(MSGBUF, 100, 0x51);
    SW(RESULT, W(TAPPED));
    SW(DONE, 1);
}

/* 10E8:1077 - time passes: every 8th tick a second; at 0 the board is
 * worked out a last time (the original passes its loop counter, left on
 * the stack, as 09CC's argument) */
static void c_1077_tick(s16 n) {
    for (s16 i = 0; i < n; i++) {
        SW(TICKS, (s16)(W(TICKS) + 1));
        if ((B(TICKS) & 7) == 0) {
            SW(SECONDS, (s16)(W(SECONDS) - 1));
            c_153e_clock();
            if (W(SECONDS) == 0) c_09cc_evaluate(i);
        }
        c_186b_palette((s16)(W(TICKS) & 3));
    }
}

/* the line values before any tile: all unknown, the inputs on, off, off, on */
static void reset_lines(void) {
    for (s16 i = 0; i < 10; i++) {
        for (s16 row = 0; row < 0xe; row++) SW(LV(row, i), -1);
        SW(LV(0, i), (s16)(((i & 3) == 0 || (i & 3) == 3) ? 1 : 0));
    }
}

/* 10E8:0395 - a new board: the wiring from board.pic, crossings between
 * the columns, random tiles until enough phones and alarms result, some
 * tiles shown, some locked (from level 1) */
static void c_0395_setup(void) {
    SW(LEVEL, W(LEVEL));
    SW(0x8274, f_c182_clamp((s16)(W(LEVEL) * 2 + 6), 0, 0xb));
    for (s16 x = 0; x < 0x28; x++) {                 /* the wires drawn on the board */
        for (s16 y = 0; y < 0x19; y++) {
            s16 px = (s16)(x * 8 + 4), py = (s16)(y * 8 + 4), bits = 0;
            for (s16 k = 0; k < 8; k++) {
                u8 c = mgr_12_get_pixel(G, 0, (s16)(DX(k) * 2 + px), (s16)(DY(k) * 2 + py));
                if (c == (W(CGA) ? 3 : 10)) bits = (s16)(bits + (1 << k));
            }
            SW(GRID(x, y), bits);
        }
    }
    s16 count;
    do {                                              /* straight, crossed or swapped pairs */
        count = 0;
        for (s16 e = 0; e < 6; e++) {
            bool flag = false;
            for (s16 r = 0; r < 5; r++) {
                s16 x = (s16)(e * 4 + 7), y = (s16)(r * 4 + 1);
                s16 k = f_c169_random(3);
                if (k < 0) continue;
                if (k <= 1) {
                    SW(GRID(x, y), 0x44);
                    SW(GRID(x + 1, y), 0x44);
                    SW(GRID(x, y + 1), 0x44);
                    SW(GRID(x + 1, y + 1), 0x44);
                    SW(PERM(e, 2 * r), (s16)(2 * r));
                    SW(PERM(e, 2 * r + 1), (s16)(2 * r + 1));
                    if (flag) {                       /* cross over to the pair above */
                        count++;
                        SW(GRID(x, y), 0x41);
                        SW(GRID(x + 1, y), 5);
                        SW(GRID(x, y - 1), 0x12);
                        SW(GRID(x + 1, y - 1), 0x90);
                        SW(GRID(x, y - 2), 9);
                        SW(GRID(x + 1, y - 2), 0x21);
                        SW(GRID(x, y - 3), 0x50);
                        SW(GRID(x + 1, y - 3), 0x14);
                        SW(PERM(e, 2 * r), (s16)(2 * r - 1));
                        SW(PERM(e, 2 * r - 1), (s16)(2 * r));
                    }
                    flag = true;
                } else if (k == 2) {
                    SW(GRID(x, y), 0x48);
                    SW(GRID(x + 1, y), 0x24);
                    SW(GRID(x, y + 1), 0x42);
                    SW(GRID(x + 1, y + 1), 0x84);
                    SW(PERM(e, 2 * r), (s16)(2 * r + 1));
                    SW(PERM(e, 2 * r + 1), (s16)(2 * r));
                    flag = false;
                }
            }
        }
    } while (count < W(LEVEL) * 4 || count > W(LEVEL) * 4 + 4);
    reset_lines();
    for (s16 e = 1; e < 6; e++) {                     /* the supply line under the columns */
        s16 x = (s16)(e * 4 + 7);
        SB(GRID(x, 0x12), B(GRID(x, 0x12)) | 0x10);
        SB(GRID(x + 1, 0x12), B(GRID(x + 1, 0x12)) | 0x10);
    }
    for (;;) {                                        /* tiles until the board works */
        for (s16 e = 0; e < 7; e++)
            for (s16 r = 0; r < 5; r++) {
                s16 t;
                do {
                    t = f_c182_clamp((s16)(f_c169_random((s16)(W(LEVEL) + 6)) + W(LEVEL)), 0, 0xb);
                    SW(TILE(e, r), t);
                } while (e == 6 && t < 4);
            }
        c_09cc_evaluate(0);
        s16 sum = 0, pairs = 0;
        for (s16 i = 0; i < 10; i++) {
            s16 val = W((u16)(OUTS + 2 * i));
            sum = (s16)(sum + val);
            SW((u16)(ALARM_AT + 2 * i), val == 0);
            u16 p = (u16)(OUTS + 2 * (i & 0xe));
            if (W(p) != 0 && W((u16)(p + 2)) != 0) pairs++;
        }
        if (6 - W(LEVEL) / 2 != sum) continue;
        if (pairs != 0 && pairs / 2 > 4 - W(LEVEL)) continue;
        break;
    }
    for (s16 e = 0; e < 7; e++)                       /* the tiles shown */
        for (s16 r = 0; r < 5; r++)
            if (f_c169_random(3) + 1 >= W(LEVEL) || e == 6) SB(TILE(e, r), B(TILE(e, r)) | 0x80);
    for (s16 n = 0; n < W(LEVEL) * 2;) {              /* the tiles locked */
        s16 e = f_c169_random(6), r = f_c169_random(5);
        s16 t = W(TILE(e, r));
        if (t <= 3 || (t & 0x40)) continue;
        if (e == 5 && W(LEVEL) != 4) continue;
        SB(TILE(e, r), B(TILE(e, r)) | 0x40);
        if (W(LEVEL) != 4) SB(TILE(e, r), B(TILE(e, r)) | 0x80);
        n++;
    }
    for (s16 e = 0; e < 7; e++)
        for (s16 r = 0; r < 5; r++) {
            s16 t = W(TILE(e, r));
            if (t & 0x40) {                           /* locked: greyed, barred */
                s16 x = (s16)(e * 32), y = (s16)(r * 32);
                mgr_03_recolor(G, SCREEN_VIEW, (s16)(x + 0x27), (s16)(y + 5), 0x12, 0x17, 2, 8);
                mgr_03_recolor(G, SCREEN_VIEW, (s16)(x + 0x27), (s16)(y + 5), 0x12, 0x17, 3, 8);
                f_c018_line((s16)(x + 0x28), (s16)(y + 5), (s16)(x + 0x28), (s16)(y + 0x18), 8);
                f_c018_line((s16)(x + 0x37), (s16)(y + 5), (s16)(x + 0x37), (s16)(y + 0x18), 8);
            }
            t = W(TILE(e, r));
            if (t & 0x80) c_14e8_tile(t, (s16)(e * 32 + 0x28), (s16)(r * 32 + 8), false);
        }
    SW(HAND, f_c182_clamp((s16)(f_c169_random((s16)(W(LEVEL) + 6)) + W(LEVEL)), 0, 0xb));
    reset_lines();
    c_09cc_evaluate(1);
    SW(CUR_COL, 3);
    SW(CUR_ROW, 2);
    c_0995_draw_cursor(true);
}

/* the cursor square (10E8:0987 / 1238 / 1393): its tile when shown */
static void c_0995_draw_cursor(bool hl) {
    s16 t = W(TILE(W(CUR_COL), W(CUR_ROW)));
    c_14e8_tile((t & 0x80) ? t : -1, (s16)(W(CUR_COL) * 32 + 0x28), (s16)(W(CUR_ROW) * 32 + 8), hl);
}

/* GFX#19: the screen to page 1 and back (around a dialog) */
static void save_screen(void) { mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 0x140, 200, PAGE1_VIEW, 0, 0); }
static void restore_screen(void) { mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0x140, 200, SCREEN_VIEW, 0, 0); }

/* 10E8:10BC - one step: a tick, then a key if there is one. Arrows (and
 * Home/PgUp/End/PgDn, the joystick) move the cursor, Enter or space puts
 * the tile in hand down and takes the one there, Esc gives up. */
static void c_10bc_step(void) {
    c_1077_tick(1);
    s16 key = -1;
    bool joy = false;
    if (B(FLAGS) & 0x10) {
        s16 jx, jy;
        key = f_9bc2_direction(&jx, &jy);             /* (6500) the joystick's direction */
        if (f_9c3e_button(0)) { key = 0xd; f_9b17_flush(); }
        if (key != -1) joy = true;
    }
    if (misc0_no_key() && key == -1) goto out;
    if (key == -1) key = f_99b8_get_key();
    s16 dx = 0, dy = 0;
    switch ((u16)key) {
    case 1: case 0x4800: dx = 0; dy = -1; break;
    case 2: case 0x4900: dx = 1; dy = -1; break;
    case 3: case 0x4d00: dx = 1; dy = 0; break;
    case 4: case 0x5100: dx = 1; dy = 1; break;
    case 5: case 0x5000: dx = 0; dy = 1; break;
    case 6: case 0x4f00: dx = -1; dy = 1; break;
    case 7: case 0x4b00: dx = -1; dy = 0; break;
    case 8: case 0x4700: dx = -1; dy = -1; break;
    case 0xd: case 0x20: {                            /* swap with the tile in hand */
        s16 c = W(CUR_COL), r = W(CUR_ROW);
        if (B(TILE(c, r)) & 0x40) goto out;
        s16 t = W(TILE(c, r));
        if (!(t & 0x80)) {
            c_14e8_tile(t, (s16)(c * 32 + 0x28), (s16)(r * 32 + 8), true);
            c_1077_tick(10);
        }
        s16 old = W(HAND);
        SW(HAND, (s16)(W(TILE(c, r)) & 0x3f));
        SW(TILE(c, r), (s16)(old + 0x80));
        c_14e8_tile(W(TILE(c, r)), (s16)(c * 32 + 0x28), (s16)(r * 32 + 8), true);
        c_020e_sound(0x1c);
        c_09cc_evaluate(1);
        goto out;
    }
    case 0x1b:
        SW(RESULT, W(TAPPED));
        SW(DONE, 1);
        goto out;
    case 0x1000:                                      /* Alt-Q */
        save_screen();
        SCREEN_VIEW->bg = 0xf;
        if (f_8f74_dialog(0x172e, 0x50, 0x51) == 1) {  /* "Are you sure..." */
            /* FUN_020D: nothing */
            P->mc->env[ENV_STATE] = 0xff;
            bug_exit();
        }
        restore_screen();
        goto out;
    case 0x1900:                                      /* Alt-P */
        save_screen();
        f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 200, 0);
        SW(0x7fbc, 1);                                /* the dialog only draws (FINAL's DS:A7B0) */
        f_8f74_dialog(0x1757, 0x80, 0x51);            /* "PAUSED" */
        f_99b8_get_key();
        restore_screen();
        goto out;
    case 0x1f00:                                      /* Alt-S */
        if (B(FLAGS) & 4) c_020e_sound(0);
        SB(FLAGS, B(FLAGS) ^ 4);
        goto out;
    default:
        goto out;
    }
    c_0995_draw_cursor(false);
    SW(CUR_COL, f_c182_clamp((s16)(dx + W(CUR_COL)), 0, 5));
    SW(CUR_ROW, f_c182_clamp((s16)(dy + W(CUR_ROW)), 0, 4));
    c_0995_draw_cursor(true);
out:
    f_c082_delay(joy ? 0x14 : 5);
}

/* 10E8:02DC - the sprites: faces, then bugs.pic's wires and tiles */
static void c_02dc_sprites(void) {
    mgr_17_pool_init(G);
    f_7e77_grab_faces();
    /* GFX#27(0x159C, 0x159C): EGA palette, nothing on MCGA */
    f_c42a_load_pic(0x16a9, 2);                       /* "bugs.pic" */
    for (s16 j = 0; j < 2; j++)
        for (s16 i = 0; i < 0x10; i++)
            SW((u16)(0x773c + 2 * (j * 16 + i)), (s16)mgr_02_grab_sprite(G, 2, (s16)(i * 8), (s16)(j * 8 + 0x10), 8, 8));
    for (s16 i = 0; i < 0xc; i++)
        SW((u16)(0x777c + 2 * i), (s16)mgr_02_grab_sprite(G, 2, (s16)(i * 16), 0, 0x10, 0x10));
    mgr_07_pool_shrink(G);
}

/* 10E8:0018 */
static void c_0018_main(void) {
    u8 *env = ENV;
    SW(0x7636, 1);
    f_a6dd_load_state(0x6c);                          /* "env.sve" */
    SW(DIFFICULTY, W(LEVEL));
    SW(LEVEL, f_c182_clamp((s16)(W(LEVEL) - ((ENVW(0x4e) >> 6) & 3) + 1), 0, 3));
    SW(SECONDS, (s16)(f_c182_clamp((s16)-(ENVW(0x48) / 5 - 10), 2, 10) * 0x3c));
    if (env[ENV_STATE] == 0xc) {                      /* a car tracer: half the time */
        SW(TRACER, 1);
        SW(SECONDS, (s16)(W(SECONDS) / 2));
    }
    env[ENV_STATE] = 0xff;
    /* FUN_1000_052D x3: the overlays are bound already */
    CaView *v = SCREEN_VIEW;
    v->font = 1;
    v->bg = 0xf;
    /* GFX#27(0x159C, 0x159C): EGA palette, nothing on MCGA */
    mgr_17_pool_init(G);
    f_c42a_load_pic(0x74, 2);                         /* "camera.pic" */
    SW(0x5c28, (s16)mgr_02_grab_sprite(G, 2, 0, 0, 0x92, 0x66));
    SW(0x5c2a, (s16)mgr_02_grab_sprite(G, 2, 0xc8, 0, 0x48, 0x3d));
    mgr_07_pool_shrink(G);
    c_02dc_sprites();
    /* GFX#27 */
    f_c42a_load_pic(0x7f, 0);                         /* "board.pic" */
    c_6fb8_seed();
    c_0395_setup();
    f_9b17_flush();
    do c_10bc_step(); while (W(DONE) == 0);
    env[8] = (u8)(5 * W(RESULT));
    env[9] = B(ALARMS);
    env[ENV_STATE] = (B(FLAGS) & 0x20) ? 0x11 : 0;   /* practice: back to FINAL; else GAME */
    f_a2f6_save_state(0x89);                          /* "env.sve" */
    c_020e_sound(0);
    /* FUN_020D: nothing */
    c_186b_palette(4);
    f_aaa0_disk_check((B(FLAGS) & 0x20) ? 1 : 2, 1);
}

/* ------------------------------------------------------------ running */
static bool bug_load(CaProg *g, CaMachine *mc) {
    memset(g, 0, sizeof *g);
    CaExe exe;
    if (!ca_exe_load("BUG.EXE", &exe)) return false;
    if (exe.image_len != BUG_IMAGE_LEN || ca_crc32(0, exe.image, exe.image_len) != BUG_IMAGE_CRC) {
        ca_set_error("BUG.EXE is not the build this port supports");
        ca_exe_free(&exe);
        return false;
    }
    g->ds = calloc(1, 0x10000);
    memcpy(g->ds, exe.image + BUG_DGROUP, exe.image_len - BUG_DGROUP);
    ca_exe_free(&exe);
    g->name = "BUG.EXE";
    g->mc = mc;
    g->g = mc->gfx;
    g->map = bug_dsmap;
    g->nmap = bug_ndsmap;
    g->gmap = bug_gmap;
    g->ngmap = bug_ngmap;
    g->clue_shown = c_1613_camera;
    return true;
}

static void bug_free(CaProg *g) {
    if (g->have_cat) ca_cat_close(&g->cat);
    prog_anim_release(g);
    free(g->ds);
    memset(g, 0, sizeof *g);
}

int bug_run(CaMachine *mc) {
    static CaProg bug;               /* static: survives longjmp unchanged */
    if (!bug_load(&bug, mc)) return -1;
    CaProg *save = P;
    P = &bug;
    mc->dgroup = bug.ds;
    if (setjmp(bug.exit_jb) == 0) c_0018_main();
    mc->dgroup = NULL;
    int next = mc->env[ENV_STATE];
    bool todo = bug.not_ported;
    P = save;
    bug_free(&bug);
    return todo ? -2 : next;
}
