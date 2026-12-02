/* Port of FINAL.EXE 447.01, front end. See final.h for the data model.
 * Function names carry the original addresses (segment 1100 unless noted,
 * "f1000_" for the low code segment). DS offsets are written as hex
 * literals with a comment on first use. */
#include "final_int.h"
#include "../../core/crc32.h"
#include "../../core/fileio.h"
#include "../../formats/exepack.h"
#include "../../formats/pic.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <time.h>

#define FINAL_IMAGE_CRC 0x85118776u   /* unpacked FINAL.EXE, 447.01 */
#define FINAL_DGROUP    0x10D80u      /* image offset of DGROUP (paragraph 0x10D8) */


/* ------------------------------------------------- C runtime (MSC 5.1) */
/* rand/srand keep their state in DGROUP at DS:5A1E (long), like MSC */
void msc_srand(u16 s) { u32 v = s; memcpy(F->ds + K(0x5a1e), &v, 4); }
s16 msc_rand(void) {
    u32 v;
    memcpy(&v, F->ds + K(0x5a1e), 4);
    v = v * 214013u + 2531011u;
    memcpy(F->ds + K(0x5a1e), &v, 4);
    return (s16)((v >> 16) & 0x7FFF);
}
void ds_sprintf(u16 dst, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(STR(dst), 0x10000u - dst, fmt, ap);
    va_end(ap);
}
void ds_strcat(u16 dst, u16 src) {          /* 1100:E01C strcat */
    size_t a = strlen(STR(dst)), b = strlen(STR(src));
    if ((size_t)dst + a + b + 1 > 0x10000u) return;
    memmove(F->ds + dst + a, F->ds + src, b + 1);
}
s16 f_e8b2_abs(s16 v) { return v < 0 ? (s16)-v : v; }
s16 f_c182_clamp(s16 v, s16 lo, s16 hi) { if (v < lo) v = lo; if (v > hi) v = hi; return v; }

/* exit(): FINAL returns to the launcher (COVERT.EXE) */
void final_exit(void) { longjmp(P->exit_jb, 1); }
/* the window was closed: leave like Alt-Q, Yes */
void check_quit(void) {
    if (machine_quit(F->mc)) {
        /* (a test stops when its keys run out, as the emulator does: the
         * shared block stays as it is) */
        if (!F->mc->test) F->mc->env[ENV_STATE] = 0xFF;
        final_exit();
    }
}

/* ------------------------------------------------------ overlays */
u16 misc0_no_key(void) {                                   /* MISC#0 */
    check_quit();
    return machine_key_waiting(F->mc) ? 0 : 0xFFFF;
}
u16 misc1_get_key(void) { return machine_key_read(F->mc); }                 /* MISC#1 */

/* 1100:041D - sound effect / music request, if sound is on */
void f_041d_sound(s16 n) {
    if (B(K(0x8090)) & 4) machine_snd(F->mc, 1, n);   /* DS:8090 option flags */
}

/* 1100:C082 - wait for n vertical retraces */
void f_c082_delay(s16 n) { machine_wait_retraces(F->mc, (u16)n); check_quit(); }

/* 1100:C169 - random number 0..n-1 */
s16 f_c169_random(s16 n) { return (s16)(((s32)n * msc_rand()) >> 15); }

/* ----------------------------------------------------------- input */
/* 1100:99B8 - read a key and fold keypad/alternate codes */
s16 f_99b8_get_key(void) {
    u16 k = misc1_get_key();
    switch (k) {
    case 0x4800: case 0x487e: return 0x4800;
    case 0x4838: return 0x4838;
    case 0x4900: return 0x4900;
    case 0x4939: return 0x4939;
    case 0xf400: case 0x4d00: return 0x4d00;
    case 0x4d36: case 0x4d46: return 0x4d36;
    case 0x4700: case 0x475c: return 0x4700;
    case 0x4737: return 0x4737;
    case 0x4b00: case 0x4b7c: return 0x4b00;
    case 0x4b34: case 0x4b43: return 0x4b34;
    case 0x4f00: return 0x4f00;
    case 0x4f31: return 0x4f31;
    case 0x5000: case 0x5060: return 0x5000;
    case 0x5032: return 0x5032;
    case 0x5100: return 0x5100;
    case 0x5133: return 0x5133;
    }
    if (k & 0xFF) k &= 0xFF;          /* ASCII keys: drop the scan code */
    return (s16)k;
}

/* 1100:9C3E - joystick button b (0, 1) pressed: inp(0x201) bit 4 + b clear */
s16 f_9c3e_button(s16 b) {
    u16 ax = machine_joy_port(F->mc);
    return (s16)(((s16)ax >> (u8)(b + 4) & 1) == 0);
}

/* 1100:9BC2 - the joystick's direction (DS:8090 bit 4 set; else -1): MISC#7,
 * each axis -1/0/1 beyond +-60h of 127 (into *x, *y), then DS:4814's table
 * at 3x + y: 1 up, 2 up-right .. 8 up-left, -1 centred */
s16 f_9bc2_direction(s16 *x, s16 *y) {
    if (!(B(K(0x8090)) & 0x10)) return -1;
    u16 ax = machine_misc7(F->mc);
    SW(K(0x79e0), (s16)ax);
    *x = (s8)B(K(0x79e0));
    *y = (s8)B((u16)(K(0x79e0) + 1));
    *x = *x > 0x60 ? 1 : *x < -0x60 ? -1 : 0;
    *y = *y > 0x60 ? 1 : *y < -0x60 ? -1 : 0;
    return W((u16)(K(0x4814) + 2 * (3 * *x + *y)));
}

/* 1100:9B45 - the joystick in a menu: up (directions 1, 2, 8) or down (4-6)
 * as the arrow keys, the first button Enter, the second Esc; -1 none */
s16 f_9b45_joystick_menu(void) {
    s16 r = -1;
    if (!(B(K(0x8090)) & 0x10)) return r;
    s16 x, y;
    s16 d = f_9bc2_direction(&x, &y);
    if (d >= 1 && d <= 2) r = 0x4800;
    else if (d >= 4 && d <= 6) r = 0x5000;
    else if (d == 8) r = 0x4800;
    else r = -1;
    if (f_9c3e_button(0)) r = 0x0d;
    if (f_9c3e_button(1)) r = 0x1b;
    return r;
}

/* 1100:9B12 - drain the keyboard buffer, then wait until no joystick button
 * is pressed (spinning on port 201h; keys typed meanwhile stay) */
void f_9b17_flush(void) {
    /* The port's game controller (machine_pad_smart): the wait below holds
     * the game still for as long as a button is held (Max's turns, the
     * screen), and the program only acts on the press after it - a lag of a
     * press's length. Instead the buttons held now count as let go until
     * they are, so the press is taken at once and only once. */
    bool smart = machine_pad_smart(F->mc);
    if (smart) machine_joy_latch(F->mc);
    while (misc0_no_key() == 0) f_99b8_get_key();
    while (!smart && (B(K(0x8090)) & 0x10) && (f_9c3e_button(0) || f_9c3e_button(1))) {
        if (!F->mc->test) machine_idle(F->mc);     /* (time and the controller go on) */
        check_quit();
    }
}

/* ------------------------------------------------------ primitives */
/* 1000:068A - clear the span rows used by the previous fill */
void f1000_068a_span_reset(void) {
    s16 di = W(K(0x5003));                  /* DS:5003 first span row, DS:5005 last */
    if (di < 0) return;
    u16 cx = (u16)(W(K(0x5005)) + 1 - di);
    for (u16 i = 0; i < cx; i++) SW((u16)(K(0x4c8f) + 2 * (di + i)), -1);   /* DS:4C8F left x */
    SW(K(0x5003), -1);
    for (u16 i = 0; i < cx; i++) SW((u16)(K(0x4e47) + 2 * (di + i)), 0);    /* DS:4E47 right x */
    SW(K(0x5005), 0);
}

/* 1000:0602 - filled rectangle through the span filler */
void f1000_0602_fill(CaView *v, s16 x, s16 y, s16 w, s16 h, s16 colour) {
    f1000_068a_span_reset();
    mgr_47_set_cur_page(G, v->page);
    s16 si = (s16)(y + v->y0);
    SW(K(0x5003), si);
    for (u16 i = 0; i < (u16)h; i++) SW((u16)(K(0x4c8f) + 2 * (si + i)), (s16)(x + v->x0));
    for (u16 i = 0; i < (u16)h; i++) SW((u16)(K(0x4e47) + 2 * (si + i)), (s16)(x + v->x0 + w - 1));
    mgr_40_set_colour(G, (u8)colour, (u8)((u16)colour >> 8));
    SW(K(0x5005), (s16)(si + h - 1));
    mgr_38_fill_spans(G, W(K(0x5003)), W(K(0x5005)), (const s16 *)(F->ds + K(0x4c8f)));
}

void f_c0f4_fill_xyxy(s16 x1, s16 y1, s16 x2, s16 y2, s16 colour) {   /* 1100:C0F4 */
    f1000_0602_fill(SCREEN_VIEW, x1, y1, (s16)(x2 - x1 + 1), (s16)(y2 - y1 + 1), colour);
}

/* 1000:09C4 - clip region code (8 x<0, 1 x>xmax, 4 y<0, 2 y>ymax) */
u8 f1000_09c4_region(s16 x, s16 y) {
    u8 al = 0xF;
    if (x >= 0) al &= 0xF7;
    if (!(x > W(K(0x5015)))) al &= 0xFE;     /* DS:5015 xmax */
    if (y >= 0) al &= 0xFB;
    if (!(y > W(K(0x5017)))) al &= 0xFD;     /* DS:5017 ymax */
    return al;
}

/* signed 32/16 division as IDIV does it; false on a divide fault */
static bool idiv16(s32 n, s16 d, s16 *q, s16 *r) {
    if (d == 0) return false;
    s32 qq = n / d;
    if (qq > 32767 || qq < -32768) return false;
    *q = (s16)qq;
    *r = (s16)(n - qq * d);
    return true;
}

/* 1000:0838 - clip the line in DS:4C87.. to the view and draw it */
void f1000_0838_clip_line(void) {
    s16 cx = W(K(0x4c87)), dx = W(K(0x4c8b)), si = W(K(0x4c89)), di = W(K(0x4c8d));
    u8 c0 = f1000_09c4_region(cx, dx);
    SB(K(0x500c), c0);
    u8 al = f1000_09c4_region(si, di);
    if (al == 0) {
        if (B(K(0x500c)) == 0) goto draw;
        s16 t = si; si = cx; cx = t;
        t = di; di = dx; dx = t;
        u8 tc = B(K(0x500c)); SB(K(0x500c), al); al = tc;
        SW(K(0x4c87), cx); SW(K(0x4c8b), dx);
    }
    if (B(K(0x500c)) & al) return;             /* both outside on the same side */
    s16 bp = dx;
    {
        s32 ddx = (s32)si - cx, ddy;
        if (ddx > 32767 || ddx < -32768) {   /* JO: halve both differences */
            s16 h = (s16)(ddx >> 1);
            SW(K(0x500d), h); SW(K(0x5011), (s16)(h >> 1));
            ddy = (s32)di - bp;
            s16 hy = (ddy > 32767 || ddy < -32768) ? (s16)(ddy >> 1) : (s16)((s16)ddy >> 1);
            SW(K(0x500f), hy); SW(K(0x5013), (s16)(hy >> 1));
        } else {
            SW(K(0x500d), (s16)ddx); SW(K(0x5011), (s16)((s16)ddx >> 1));
            ddy = (s32)di - bp;
            if (ddy > 32767 || ddy < -32768) {
                s16 hy = (s16)(ddy >> 1);
                SW(K(0x500d), (s16)(W(K(0x500d)) >> 1)); SW(K(0x5011), (s16)(W(K(0x5011)) >> 1));
                SW(K(0x500f), hy); SW(K(0x5013), (s16)(hy >> 1));
            } else {
                SW(K(0x500f), (s16)ddy); SW(K(0x5013), (s16)((s16)ddy >> 1));
            }
        }
    }
    for (;;) {
        s16 bx, ax;
        bool have = false;
        if (al & 9) {                        /* clip against a vertical edge */
            bx = si < 0 ? 0 : W(K(0x5015));
            s32 n = (s32)(s16)(bx - cx) * W(K(0x500f));
            s16 q, r;
            if (!idiv16(n, W(K(0x500d)), &q, &r)) return;
            u8 sign = (u8)((u32)n >> 24);
            if ((s8)(sign ^ (u8)((u16)W(K(0x500d)) >> 8)) < 0) { r = (s16)-r; q--; }
            s16 t = (s16)(r - W(K(0x5011)));
            if (!((s8)((u8)((u16)t >> 8) ^ sign) < 0)) q++;
            ax = (s16)(q + bp);
            if (ax >= 0 && !(ax > W(K(0x5017)))) { have = true; }
        }
        if (!have) {                         /* clip against a horizontal edge */
            s16 by = W(K(0x5017));
            if (!(di > by)) by = 0;
            s32 n = (s32)(s16)(by - bp) * W(K(0x500d));
            s16 q, r;
            if (!idiv16(n, W(K(0x500f)), &q, &r)) return;
            u8 sign = (u8)((u32)n >> 24);
            if ((s8)(sign ^ (u8)((u16)W(K(0x500f)) >> 8)) < 0) { r = (s16)-r; q--; }
            s16 t = (s16)(r - W(K(0x5013)));
            if (!((s8)((u8)((u16)t >> 8) ^ sign) < 0)) q++;
            s16 xx = (s16)(q + cx);
            if (xx < 0 || xx > W(K(0x5015))) return;
            bx = xx;
            ax = by;
        }
        if (B(K(0x500c)) == 0) {
            SW(K(0x4c8d), ax); SW(K(0x4c89), bx);
            goto draw;
        }
        SW(K(0x4c8b), ax); SW(K(0x4c87), bx);
        s16 t = si; si = cx; cx = t;
        t = di; di = bp; bp = t;
        al = B(K(0x500c));
        SB(K(0x500c), 0);
    }
draw:
    mgr_41_line(G, W(K(0x4c87)), W(K(0x4c8b)), W(K(0x4c89)), W(K(0x4c8d)));
}

/* 1000:0A06 - line in view coordinates, clipped */
void f1000_0a06_line(CaView *v, s16 x0, s16 y0, s16 x1, s16 y1, s16 colour) {
    SW(K(0x5015), v->x1);
    SW(K(0x5017), v->y1);
    mgr_48_set_cur_view(G, v);
    SW(K(0x4c87), x0); SW(K(0x4c8b), y0); SW(K(0x4c89), x1); SW(K(0x4c8d), y1);
    mgr_40_set_colour(G, (u8)colour, (u8)((u16)colour >> 8));
    f1000_0838_clip_line();
}
void f_c018_line(s16 x0, s16 y0, s16 x1, s16 y1, s16 c) {          /* 1100:C018 */
    f1000_0a06_line(SCREEN_VIEW, x0, y0, x1, y1, c);
}

/* 1100:984C - rectangle outline */
void f_984c_frame(s16 x, s16 y, s16 w, s16 h, s16 c) {
    s16 si = (s16)(x + w), di = (s16)(y + h);
    f_c018_line(x, y, si, y, c);
    f_c018_line(x, di, si, di, c);
    f_c018_line(si, y, si, di, c);
    f_c018_line(x, y, x, di, c);
}

/* 1100:97F4 - filled box with a frame */
void f_97f4_box(s16 x, s16 y, s16 w, s16 h, s16 colour) {
    f_c0f4_fill_xyxy(x, y, (s16)(x + w), (s16)(y + h), colour);
    SCREEN_VIEW->bg = colour;
    s16 c = (s16)(colour ^ 8);
    if (c == 0) c = 7;
    if (c == 0xd) c = 7;
    f_984c_frame(x, y, w, h, c);
}

/* 1100:C038 / C059 - text on the screen view, opaque / transparent */
void f_c038_text(const char *s, s16 x, s16 y, s16 colour) {
    CaView *v = SCREEN_VIEW;
    v->fg = colour;
    mgr_20_text(G, v, x, y, s);
}
void f_c059_text_transparent(const char *s, s16 x, s16 y, s16 colour) {
    SCREEN_VIEW->mode = 0;
    f_c038_text(s, x, y, colour);
    SCREEN_VIEW->mode = 1;
}

/* ------------------------------------------------------------ dialogs */
/* 1100:9443 - lay out (first call) and draw a dialog box.
 * text: lines separated by '\n'; lines starting with ' ' are options. */
s16 f_9443_dialog_draw(u16 text, s16 x, s16 y, s16 sel) {
    char *t = STR(text);
    CaView *v = SCREEN_VIEW;
    SW(K(0x5d94), 0);                                   /* DS:5D94 line start table */
    s16 nopt = 0;
    if (W(K(0x9e8e)) == 1) {                            /* DS:9E8E first draw */
        for (int i = 0; i < 0x20; i++) SB((u16)(K(0xabfc) + i), 0);   /* DS:ABFC hotkeys */
        SW(K(0x5dd8), 0);                               /* DS:5DD8 line count */
        s16 w = 0;
        SW(K(0x9e96), 0);                               /* DS:9E96 widest line */
        for (s16 i = 0; i < (s16)strlen(t); i++) {
            if (t[i] == '\n') {
                if (W(K(0x9e96)) < w) SW(K(0x9e96), w);
                w = 0;
                SW(K(0x5dd8), (s16)(W(K(0x5dd8)) + 1));
                SW((u16)(W(K(0x5dd8)) * 2 + K(0x5d94)), (s16)(i + 1));
            } else {
                if (w == 0 && t[i] == ' ') {
                    SB((u16)(nopt + K(0xabfc)), (u8)t[i + 1]);
                    if (W(K(0x96cc)) == -1) SW(K(0x96cc), W(K(0x5dd8)));   /* DS:96CC first option line */
                    nopt++;
                }
                w = (s16)(w + mgr_04_char_advance(G, v->font, (s16)(s8)t[i]));
            }
        }
        SW(K(0x5dd8), f_c182_clamp(W(K(0x5dd8)), 0, (s16)((s16)(0xc0 - y) / 8)));
        SW(K(0xac6a), (s16)(x + W(K(0x9e96)) + 8));        /* DS:AC6A right edge */
        SW(K(0xae2e), (s16)(y + W(K(0x5dd8)) * 8 + 6));    /* DS:AE2E bottom edge */
        size_t len = strlen(t);
        if (len == 0 || t[len - 1] != '\n') nopt--;
        SW(K(0x9e7e), nopt);                            /* DS:9E7E option count */
        SW(K(0x5dd4), 0xf); SW(K(0x5dd6), 7); SW(K(0x5dda), 7); SW(K(0x9e92), 5);   /* colours */
        if ((y & 1) == 0) {
            v->bg = 5;
            f_97f4_box(x, y, (s16)(W(K(0xac6a)) - x), (s16)(W(K(0xae2e)) - y), 5);
            SW(K(0x9e92), 5);
        } else if (W(K(0x98e0)) == 0) {                 /* DS:98E0 talking-head layout */
            f1000_0602_fill(v, (s16)(x + 1), (s16)(y + 1), (s16)(W(K(0xac6a)) - x), (s16)(W(K(0xae2e)) - y), v->bg);
            if (v->bg == 0xf) { SW(K(0x5dd4), 0); SW(K(0x5dda), 8); SW(K(0x5dd6), 7); SW(K(0x9e92), 0xf); }
        } else {                                     /* next to an advisor animation */
            SW(K(0x47c0), f_c182_clamp(W(K(0x5d7e)), (s16)(W(K(0xac6a)) + 5), 999));   /* DS:47C0 its left edge */
            v->bg = 5;
            if (y < 0x90) {
                f1000_0602_fill(v, 0, 0, W(K(0x47c0)), 200, 5);
                if (P->dialog_redraw) P->dialog_redraw();   /* FINAL: FUN_0539 (empty); GAME: the status box */
            }
            else f1000_0602_fill(v, 4, y, 0x138, (s16)(0xc6 - y), 5);
        }
        if (W(K(0x84b4)) != 0) {                        /* DS:84B4 "more" marker */
            f_c038_text(STR(K(0x47e7)), (s16)(W(K(0xac6a)) - 0x11), (s16)(W(K(0xae2e)) - 8), 0xb);
            f_984c_frame((s16)(W(K(0xac6a)) - 0x14), (s16)(W(K(0xae2e)) - 10), 0x14, 10, 0xb);
        }
    }
    s16 k = t[0] == ' ' ? 0 : -1;
    v->fg = W(K(0x5dd4));
    for (s16 line = 0; line < W(K(0x5dd8)); line++) {
        if (W(K(0x9e8e)) != 0 || f_e8b2_abs((s16)(sel - k)) < 2) {
            s16 end = (s16)(W((u16)(line * 2 + K(0x5d96))) - 1);
            s16 start = W((u16)(line * 2 + K(0x5d94)));
            t[end] = 0;
            s16 colour = k < 0 ? W(K(0x5dd4)) : k == sel ? W(K(0x5dda)) : W(K(0x5dd6));
            u16 mask = (k & 0x1f) < 16 ? (u16)(1u << (k & 0x1f)) : 0;
            if (k < 0 || !(UW(K(0x9fa4)) & mask)) {     /* DS:9FA4 disabled options */
                f_c059_text_transparent(t + start, (s16)(x + 5), (s16)(line * 8 + y + 5), colour);
            } else {
                t[start] = '^';
                f_c059_text_transparent(t + start, (s16)(x + 5), (s16)(line * 8 + y + 5), colour);
                t[start] = ' ';
            }
            t[end] = '\n';
        }
        if (t[W((u16)(line * 2 + K(0x5d96)))] == ' ') k++;
    }
    return sel;
}

void highlight(s16 x, s16 y, s16 option, s16 h, s16 from, s16 to) {
    mgr_03_recolor(G, SCREEN_VIEW, (s16)(x + 3), (s16)((option + W(K(0x96cc))) * 8 + y + 4),
                   (s16)(W(K(0x9e96)) + 3), h, (u8)from, (u8)to);
}

/* 1100:8F74 - modal menu/dialog; returns the chosen option or -1 */
s16 f_8f74_dialog(u16 text, s16 x, s16 y) {
    s16 prev = -1;
    s16 sel;
    sel = W(K(0xac1c));                                 /* DS:AC1C initial selection */
    if (W(K(0x9bec)) != 0 || W(K(0xa7b0)) != 0) sel = -1;
    SW(K(0x96cc), -1);
    SW(K(0x9e8e), 1);
    s16 rowh = 8;
    bool done = false, advisor = false;
    if (W(K(0x98e0)) != 0 && W(K(0xa7b0)) == 0 && ((B(K(0x8090)) & 8) || W(K(0x8bb8)) != -1)) {
        mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 320, 200, PAGE1_VIEW, 0, 0);
        if (W(K(0x47be)) == -1) SW(K(0x47be), 3);          /* FUN_EA18 _dos_getdrive: C: */
        if (W(K(0x47be)) <= 2 && UW(K(0x5d7e)) <= 200)     /* from a floppy */
            f_c038_text(STR(K(0x4778)), (s16)(W(K(0x5d7e)) + 2), 1, 7);   /* "One moment please..." */
        f_ac84_start(K(0x5d76));
        advisor = true;
        SW(K(0x47bc), -1);
        mgr_26_apply_block(G, F->ds + K(0x47c4));
        f_aaa0_disk_check(W(K(0x1664)), 1);
        if (W(K(0x8bb8)) != -1) {                       /* DS:8BB8 a face to show */
            if (((W(K(0x8bb8)) >> 2) & 3) == 3) mgr_26_apply_block(G, F->ds + K(0x47d6));
            SCREEN_VIEW->page = 2;
            f_7afe_face(W(K(0x8bb8)), W(K(0xa7ae)), W(K(0xa7bc)));
            SCREEN_VIEW->page = 0;
        }
        for (int k = 0; k < 2; k++) f_add0_step();
    }
    SW(K(0x8bb8), -1);
    /* GFX#27(K(0x1592), K(0x15a2)): EGA palette, no-op in MCGA */
    f_9443_dialog_draw(text, x, y, sel);
    if (W(K(0x96cc)) != -1 && W(K(0xa7b0)) == 0 && W(K(0x9bec)) == 0) {
        highlight(x, y, W(K(0xac1c)), (s16)(rowh + 1), W(K(0x9e92)), 0xe);
        prev = W(K(0xac1c));
    }
    if (W(K(0x98e0)) != 0) f_9966_keep_dialog();
    f_9b17_flush();
    if (W(K(0xa7b0)) == 0) {
        do {
            SW(K(0x9e8e), 0);
            s16 flags_before = W(K(0x8090));
            s16 joy = -1;
            while (misc0_no_key() != 0 && joy == -1) {
                if (W(K(0x98e0)) != 0 && f_add0_step() != 0) {   /* the advisor talks */
                    /* Fix: the animation is over (its end, or a key stopped it), but the
                     * original never ends it here (FUN_AD42), so its memory stays taken:
                     * after a few (the building's in each visit to a building), loads
                     * fail and the binoculars show nothing or the old animation */
                    if (F->mc->fixes) f_ad42_end();
                    SW(K(0x98e0), 0);
                }
                joy = f_9b45_joystick_menu();
            }
            if (misc0_no_key() == 0 || joy != -1) {
                s16 key = joy != -1 ? joy : f_99b8_get_key();
                bool toggled = true;
                switch ((u16)key) {
                case 0x1e00: SB(K(0x8090), B(K(0x8090)) ^ 8); break;      /* Alt-A */
                case 0x1f00: SB(K(0x8090), B(K(0x8090)) ^ 4); break;      /* Alt-S */
                case 0x2400:                                         /* Alt-J */
                    SB(K(0x8090), B(K(0x8090)) ^ 0x10);
                    if (B(K(0x8090)) & 0x10) machine_misc6(F->mc);      /* MISC#6: here is the centre */
                    break;
                case 0x0d: case 0x20: case 0x3b00: done = true; toggled = false; break;
                case 0x1b: sel = -1; done = true; toggled = false; break;
                case 0x1000: {                                       /* Alt-Q */
                    s16 adv = W(K(0x98e0));
                    SW(K(0x9bec), 0); SW(K(0x98e0), 0);
                    mgr_30_show_page(G, 0);
                    if (f_8f74_dialog(K(0x478d), x, (s16)(y & 0xfe)) == 1) {   /* "Are you sure..." */
                        SW(K(0xabf8), -1);
                        if (adv) f_ad42_end();
                        F->mc->env[ENV_STATE] = B(K(0xabf8));
                        final_exit();                                /* FUN_0538 (empty), exit() */
                    }
                    SW(K(0x98e0), adv);
                    sel = -1;                                        /* "No" acts like Esc */
                    done = true; toggled = false;
                    break;
                }
                case 0x4800: if (sel > 0) sel--; toggled = false; break;
                case 0x5000: if (sel < W(K(0x9e7e)) - 1) sel++; toggled = false; break;
                default: toggled = false; break;
                }
                if (toggled) f_041d_sound(flags_before < W(K(0x8090)) ? 0x14 : 0x13);
            }
            if (sel < 0 || sel >= W(K(0x9e7e)) || W(K(0x84b4)) != 0 || W(K(0x9bec)) != 0) sel = -1;
            if (sel != prev) {
                if (prev != -1) highlight(x, y, prev, (s16)(rowh + 1), 0xe, W(K(0x9e92)));
                if (sel != -1) highlight(x, y, sel, (s16)(rowh + 1), W(K(0x9e92)), 0xe);
                prev = sel;
                if (joy != -1) f_c082_delay(0xf);
            }
            if (W(K(0x98e0)) != 0) f_9966_keep_dialog();
        } while (!done);
        if (sel != -1) {
            highlight(x, y, sel, (s16)(rowh + 1), 0xe, 0xf);    /* confirm flash */
            if (W(K(0x98e0)) != 0) f_9966_keep_dialog();
            f_c082_delay(0x14);
        }
        if (W(K(0x98e0)) != 0) { f_ad42_end(); SW(K(0x98e0), 0); }
        if (advisor) { SCREEN_VIEW->page = 0; mgr_30_show_page(G, 0); }
        SW(K(0xac1c), 0); SW(K(0x9fa4), 0); SW(K(0x84b4), 0); SW(K(0x9bec), 0);
    } else {
        SW(K(0xa7b0), 0);
        sel = -1;
    }
    return sel;
}

s16 final_dialog(Final *fin, u16 text_off, s16 x, s16 y) {      /* 1100:2C80 */
    Final *save = F;
    F = fin;
    s16 r = f_8f74_dialog(text_off, x, y);
    F = save;
    return r;
}

/* --------------------------------------------------------- pictures */
/* 1100:C31A - decode a PIC onto a page, row by row through GFX#18 */
void f_c31a_load_pic(s16 page, u16 name) {
    CaImage img;
    int idx = F->have_cat ? ca_cat_find(&F->cat, STR(name)) : -1;   /* FUN_C1A0 / C62E */
    if (!(idx >= 0 ? ca_cat_image(&F->cat, idx, &img) : ca_pic_load(STR(name), &img))) return;
    SW(K(0x779a), (s16)img.w);                          /* DS:779A width, DS:779C height */
    SW(K(0x779c), (s16)img.h);
    for (s16 y = 0; y < W(K(0x779c)); y++) {
        memcpy(F->ds + K(0xb080), img.pixels + (size_t)y * img.w, (size_t)img.w);   /* DS:B080 row */
        mgr_18_write_row(G, F->ds + K(0xb080), page, y, 0, W(K(0x779a)));
    }
    ca_image_free(&img);
}
void f_c42a_load_pic(u16 name, s16 page) { f_c31a_load_pic(page, name); }

/* 1100:7E77 - cut face and portrait parts from FACESF.PIC / FACES.PIC */
void f_7e77_grab_faces(void) {
    f_c31a_load_pic(2, K(0x3fc6));                      /* "facesf.pic" */
    for (s16 i = 0; i < 0x28; i++)
        SW((u16)(K(0x9e9c) + 2 * i), (s16)mgr_02_grab_sprite(G, 2, (s16)((i % 8) * 32 + 1), (s16)((i / 8) * 0x23 + 1), 0x1e, 0x21));
    for (s16 i = 0; i < 4; i++)
        SW((u16)(K(0x9f7c) + 2 * i), (s16)mgr_02_grab_sprite(G, 2, 0x101, (s16)(0x14 * i), 0x2c, 0x12));
    f_c31a_load_pic(2, K(0x3fd1));                      /* "faces.pic" */
    for (s16 i = 0; i < 0x28; i++)
        SW((u16)(K(0x9eec) + 2 * i), (s16)mgr_02_grab_sprite(G, 2, (s16)((i % 8) * 32 + 1), (s16)((i / 8) * 0x23 + 1), 0x1e, 0x21));
    for (s16 i = 0; i < 7; i++)
        SW((u16)(K(0x9f5c) + 2 * i), (s16)mgr_02_grab_sprite(G, 2, (s16)(i * 32 + 0x60), 0xae, 0x20, 0x1a));
    for (s16 i = 0; i < 4; i++)
        SW((u16)(K(0x9f6c) + 2 * i), (s16)mgr_02_grab_sprite(G, 2, 0x101, (s16)(0x14 * i), 0x2c, 0x12));
    SW(K(0x9f74), (s16)mgr_02_grab_sprite(G, 2, 0x49, 0xaf, 0x15, 0x16));
    SW(K(0x9f76), (s16)mgr_02_grab_sprite(G, 2, 0x133, 0, 0xb, 8));
    SW(K(0x9f78), (s16)mgr_02_grab_sprite(G, 2, 0x133, 9, 0xc, 8));
    SW(K(0x9f7a), (s16)mgr_02_grab_sprite(G, 2, 0x101, 0xa0, 0x1a, 0xe));
}

/* 1100:7A8E - build the sprite pool */
void f_7a8e_init_sprites(void) {
    mgr_17_pool_init(G);
    f_7e77_grab_faces();
    for (s16 i = 0; i < 0x10; i++)
        SW((u16)(K(0x9f3c) + 2 * i), (s16)mgr_02_grab_sprite(G, 2, (s16)((i % 8) * 9), (s16)((i / 8) * 9 + 0xaf), 8, 8));
    mgr_07_pool_shrink(G);
    SW(K(0x8bb8), -1);
}

/* ------------------------------------------------------- animations */
/* FINAL's PAN player. The byte-code engine is src/formats/pan.c (checked
 * frame by frame against this program); the code below reproduces how
 * FINAL drives it on MCGA: the animation is drawn on page 1 through the
 * view at DS:4AD8, its background lives on page 2 (view DS:4AEA), and
 * after every frame page 1 is copied to the screen.
 * Animations that use the previous background therefore start from
 * whatever page 2 holds. The first frame takes its background from page
 * 2's top left corner, wherever the animation plays (see f_ac84_start). */
#define ANIM_VIEW    VIEWP(K(0x4afc)) /* DS:4AFC -> DS:4AD8 */
#define ANIM_BG_VIEW VIEWP(K(0x4afe)) /* DS:4AFE -> DS:4AEA */

/* 1100:AE96 - frame pacer, called twice a frame. The phase flag DS:4B3E
 * starts at 1, so each frame sets its deadline, draws, then waits. */
void f_ae96_pace(void) {
    if (W(K(0x4b3e)) != 0) {
        u32 t = machine_ticks(F->mc) + (u32)(s32)W(K(0x96d4));   /* DS:96D4 frame delay */
        memcpy(F->ds + K(0x5e40), &t, 4);                        /* DS:5E40 deadline (long) */
    } else {
        u32 t;
        memcpy(&t, F->ds + K(0x5e40), 4);
        while ((s32)(machine_ticks(F->mc) - t) < 0) { machine_idle(F->mc); check_quit(); }
    }
    SB(K(0x4b3e), B(K(0x4b3e)) ^ 1);
}

/* 1100:AC20 - stop on a key (or button) once three frames have run;
 * the key stays in the buffer */
bool f_ac20_should_stop(void) {
    bool input = misc0_no_key() == 0 || ((B(K(0x8090)) & 0x10) && f_9c3e_button(0));
    if (!input || (u16)W(K(0x5e2e)) < 3) return false;   /* DS:5E2E frames played */
    if (W(K(0xae30)) != 0) { SW(K(0xae30), 0); SW(K(0xb31a), -1); return false; }
    return true;
}

/* 1100:BB3A..BC17 - the parts of a file every load gets through: colours,
 * view and frame delay, background. */
static void anim_header_parts(const CaPan *pan) {
    const u8 *f = pan->file;
    SB(K(0x96de), f[6]);                                   /* BB3A: one byte into the word */
    if (W(K(0x96de)) != 0) {
        SB(K(0xb30a), f[7]);
        if (W(K(0xb30a)) == 0) memcpy(F->ds + K(0x98e2), pan->colour_block, 17);
        else if (W(K(0xb30a)) == 2) memcpy(F->ds + K(0x98e2), pan->palette_block, 0x306);
    }
    CaView *dv = ANIM_VIEW, *bv = ANIM_BG_VIEW;            /* BB90: the view, delay, copied */
    dv->page = 1;
    dv->x0 = (s16)pan->pos_x; dv->y0 = (s16)pan->pos_y;
    dv->x1 = (s16)(pan->width - 1); dv->y1 = (s16)(pan->height - 1);
    SW(K(0x96d4), (s16)pan->frame_delay);
    memcpy(bv, dv, 18);
    bv->page = 2;
    /* BC17: the background. The image (FUN_BD49) goes to page 2 at 0,0
     * (see f_ac84_start); a colour fills page 2 (GFX#5). */
    if (pan->bg_type == CA_PAN_BG_COLOUR) mgr_05_clear_page(G, 2, (u8)pan->clear_colour);
}

/* 1100:BDC4 - one image into the sprite pool: begin (GFX#34, unchecked), a row at a
 * time (GFX#33: 0 when the pool is full), end (GFX#32: the image's segment) */
static u16 anim_sprite(const CaImage *img) {
    mgr_34_sprite_begin(G, (s16)img->w, (s16)img->h);
    for (int y = 0; y < img->h; y++)
        if (!mgr_33_sprite_row(G, img->pixels + (size_t)y * img->w)) return 0;
    return mgr_32_sprite_end(G);
}

/* the images the handle table stands for: entries this load filled in
 * (the first n present ids) */
static void anim_images(const CaPan *pan, int filled) {
    memset(F->spr_img, 0, sizeof F->spr_img);
    for (int id = 0, k = 0; id < CA_PAN_MAX_IMAGES && k < filled; id++) {
        const CaImage *img = ca_pan_image(pan, id);
        if (img) { F->spr_img[id] = img; k++; }
    }
}

/* 1100:BA76 - load an animation file part by part (BAD6 header, BB3A colours,
 * BB90 view, BC17 background, BC68 images into a sprite pool, BCD3 byte code
 * into a DOS block). 1 = loaded; 0 = a part failed (DS:9F9E says which: 1 not a
 * PAN file, 2 another version, 0 out of memory), leaving what the parts before
 * it did. *out gets the file once it is past the header. */
static bool f_ba76_load(u16 name, CaPan **out) {
    *out = NULL;
    SW(K(0xabf4), (s16)name);
    size_t len;
    u8 *f = ca_load(STR(name), &len);
    bool pani = f && len >= 7 && !memcmp(f, "PANI", 4);
    for (int i = 0; i < 4; i++) SB((u16)(K(0x5e4e) + i), f && len > (size_t)i ? f[i] : 0);
    SB(K(0x5e52), 0);
    SW(K(0x5e4a), f && len > 4 ? f[4] : 0);
    SW(K(0x5e4c), f && len > 5 ? f[5] : 0);
    if (!pani) { free(f); SW(K(0x9f9e), 1); return false; }
    if (f[4] != 3) { free(f); SW(K(0x9f9e), 2); return false; }
    CaPan *pan = calloc(1, sizeof *pan);
    if (!pan || !ca_pan_parse(f, len, pan)) { free(pan); return false; }   /* (parse frees f) */
    *out = pan;
    anim_header_parts(pan);
    /* BC68: the file's table, then each present image into a new pool */
    const u8 *tab = pan->file + pan->table_pos;
    for (int id = 0; id < CA_PAN_MAX_IMAGES; id++) SW((u16)(K(0xa9fe) + 2 * id), (s16)rd16(tab + 2 * id));
    memset(F->spr_img, 0, sizeof F->spr_img);
    if (!mgr_17_pool_init(G)) return false;
    int filled = 0;
    bool ok = true;
    for (int id = 0; id < CA_PAN_MAX_IMAGES; id++) {
        if (!W((u16)(K(0xa9fe) + 2 * id))) continue;
        u16 h = anim_sprite(ca_pan_image(pan, id));
        SW((u16)(K(0xa9fe) + 2 * id), (s16)h);
        if (!h) { SW(K(0x9f9e), 0); ok = false; break; }
        filled++;
    }
    mgr_07_pool_shrink(G);
    anim_images(pan, filled);
    if (!ok) return false;
    /* BCD3: the byte code, if DOS has the room */
    u16 n = pan->data_paras, seg = 0;
    if (mgr_01_mem_avail(G) < n) { SW(K(0x9f9e), 0); return false; }
    if (dos_alloc(mgr_dos(G), n, &seg)) {                  /* FUN_E92E: _dos_allocmem */
        SW(K(0x9e80), (s16)seg);
        u8 *dst = mgr_seg(G, seg);
        if (dst) {
            size_t want = (size_t)n * 16, have = pan->data_len < want ? pan->data_len : want;
            memcpy(dst, pan->data, have);
            memset(dst + have, 0, want - have);
        }
    }
    return n != 0;                                         /* (0 paragraphs: the loop's 0) */
}

static void anim_bg_image(const CaPan *pan, u8 *bg) {    /* FUN_BD49 as the player does it */
    if (pan->bg_type != CA_PAN_BG_IMAGE || !pan->has_bg_image) return;
    const CaImage *im = &pan->bg_image;
    for (int y = 0; y < im->h && y < pan->height; y++)
        for (int x = 0; x < im->w && x < pan->width; x++) bg[y * 320 + x] = im->pixels[(size_t)y * im->w + x];
}

/* 1100:AC84 - load an animation (FUN_BA76) and set up views, colours,
 * background and counters. args: DS:5E32 name, 5E38 duration, 5E3A x,
 * 5E3C y, 5E3E delay override (-1 = keep the file's).
 * The original never frees the animation playing before (its pool and byte
 * code stay allocated: the dialogs leak one each time a key stops them or it
 * ends; the port's fix in f_8f74_dialog ends it there), so memory runs out
 * after a few. A load that fails leaves the animation that
 * was playing to play on, with what the failed load changed: the view, the
 * delay, the background and the image table (images that did not fit, and
 * those after them, are not drawn here; the original draws whatever memory
 * their table entries point at). */
bool f_ac84_start(u16 args) {
    SW(K(0x5e26), (s16)args);
    SW(K(0x5e2e), 0);
    CaPan *np = NULL;
    bool ok = f_ba76_load(UW(args), &np);
    CaView *dv = ANIM_VIEW, *bv = ANIM_BG_VIEW;
    if (!ok) {
        machine_hook(F->mc, "load failed");
        if (np) {
            if (F->nkept < (int)CA_ARRAY_LEN(F->kept)) F->kept[F->nkept++] = np;   /* its images are in the table */
            else { ca_pan_free(np); free(np); memset(F->spr_img, 0, sizeof F->spr_img); }
            if (F->have_pl) {                            /* the old byte code goes on in the new view */
                ptrdiff_t old = F->pl.frame - mgr_page(G, 1);
                size_t off = (size_t)dv->y0 * 320 + (size_t)dv->x0;
                int w = dv->x1 + 1 < 320 ? dv->x1 + 1 : 320, h = dv->y1 + 1 < 256 ? dv->y1 + 1 : 256;
                ca_pan_player_move(&F->pl, mgr_page(G, dv->page) + off, mgr_page(G, bv->page) + off,
                                   w < 1 ? 1 : w, h < 1 ? 1 : h,
                                   (int)(old % 320) - dv->x0, (int)(old / 320) - dv->y0);
                if (F->nkept) anim_bg_image(F->kept[F->nkept - 1], mgr_page(G, 2));   /* FUN_BD49: at 0,0 */
            }
        }
        return false;
    }
    prog_anim_release(P);                                /* host memory of the one before */
    F->pan = *np;                                        /* (the struct moves; the images stay) */
    free(np);
    F->have_pan = true;
    CaPan *pan = &F->pan;
    anim_images(pan, CA_PAN_MAX_IMAGES);
    SW(K(0x4b3c), W((u16)(args + 4)));                                 /* FUN_AD37 */
    if (W((u16)(args + 0xc)) != -1) SW(K(0x96d4), W((u16)(args + 0xc)));
    if (W((u16)(args + 8)) != -1) { bv->x0 = dv->x0 = W((u16)(args + 8)); }
    if (W((u16)(args + 10)) != -1) { bv->y0 = dv->y0 = W((u16)(args + 10)); }
    /* the byte-code engine draws on page 1 over the background on page 2,
     * at the views' origin. FUN_BD49 writes the background image at (0,0)
     * of page 2 wherever the animation is, and the first frame (FUN_AF05)
     * copies the animation's rectangle from there (view DS:4B24, page 2 at
     * 0,0) to the animation's view and on to its place on page 2. So what
     * was drawn at page 2's corner before the first frame - a suspect's face
     * - comes up in the animation. */
    {
        size_t off = (size_t)dv->y0 * 320 + (size_t)dv->x0;
        ca_pan_player_init_game(&F->pl, pan, mgr_page(G, dv->page) + off, mgr_page(G, bv->page) + off,
                                mgr_page(G, 2), 320);
        F->pl.regmem = F->ds;                        /* the PAN registers are DS:B30E.. (FUN_AC01 sets them) */
        F->pl.regbase = K(0xb30e);
        F->pl.images = F->spr_img;
        F->have_pl = true;
    }
    if (W((u16)(args + 6)) == -1) SW(K(0x5e20), -1);                   /* DS:5E20 frames left */
    else {
        u16 d = UW(K(0x96d4));
        SW(K(0x5e20), (s16)((u16)((u32)UW((u16)(args + 6)) * (u16)(d + 0x13)) / (d ? d : 1)));
    }
    /* FUN_AEEB: apply the colour block (FUN_1000_00CA -> GFX#26 on MCGA) */
    if (W(K(0x96de)) != 0) {
        SB(K(0x98e2), 0);
        mgr_26_apply_block(G, F->ds + K(0x98e2));
    }
    /* FUN_AE0B: reset the interpreter */
    SW(K(0x5e22), 2); SW(K(0xa5a8), 0); SW(K(0x5e24), 0); SW(K(0x9e84), 0);
    machine_hook(F->mc, "reset");
    dv->page = 1;
    return true;
}

/* 1100:AE33 - run one frame of byte code and show it. Returns 1 when the
 * animation has ended (nothing is drawn then), else 0. */
s16 f_ae33_frame(void) {
    CaPanPlayer *p = &F->pl;
    if (!F->have_pl || !ca_pan_player_frame(p)) return 1;
    SW(K(0x9e84), (s16)(W(K(0x9e84)) + 1));
    machine_hook(F->mc, "frame");
    CaView *dv = ANIM_VIEW;
    /* FUN_AF05: the first frame copies page 2 to page 1 (the player's
     * full_restore), later frames only the spans sprites covered */
    if (W(K(0x5e22)) == 2) SW(K(0x5e22), 1);
    else if (W(K(0x5e22)) == 1) SW(K(0x5e22), 0);
    for (int i = 0; i < p->naudio_out; i++) f_041d_sound(p->audio_out[i]);   /* FUN_AFD2 */
    mgr_30_show_page(G, dv->page);            /* GFX#30: page 1 to the screen */
    f_c082_delay(1);
    /* GFX#16(0) is 0 on MCGA: no page flip */
    return 0;
}

/* 1100:ADD0 - one step of the playback loop: -1 stopped, 1 done, 0 more */
s16 f_add0_step(void) {
    machine_hook(F->mc, "step");
    if (f_ac20_should_stop()) return -1;
    SW(K(0x5e2e), (s16)(W(K(0x5e2e)) + 1));
    f_ae96_pace();
    s16 r = f_ae33_frame();
    f_ae96_pace();
    SW(K(0x5e20), (s16)(W(K(0x5e20)) - 1));
    if (W(K(0x5e20)) == 0) r = 1;
    return r;
}

/* 1100:AD42 - end of playback: page 2 keeps the background (with stamps).
 * DOS gets back the byte code's block and the first image's (the pool). */
void f_ad42_end(void) {
    SW(K(0x4b3c), 0);
    /* GFX#16(0) is 0 on MCGA: no page to copy back */
    mgr_free_block(G, UW(K(0x9e80)));                 /* FUN_EA0A: _dos_freemem */
    for (int i = 0; i < 0xfa; i++) {
        u16 h = UW((u16)(K(0xa9fe) + 2 * i));
        if (h) { mgr_free_block(G, h); break; }
    }
    prog_anim_release(P);
}

/* 1100:ABD2 / AC6C - play an animation to the end or until a key */
void f_abd2_play(u16 name, s16 duration, s16 x, s16 y) {
    SW(K(0x5e32), (s16)name);
    SW(K(0x5e38), duration);
    SW(K(0x5e3a), x);
    SW(K(0x5e3c), y);
    SW(K(0x5e3e), -1);
    if (f_ac84_start(K(0x5e32))) {
        while (f_add0_step() == 0) {}
    }
    f_ad42_end();
}

/* 1100:0434 - play an animation from (x, y), keeping the screen on page 1 */
void f_0434_play_anim(u16 name, s16 x, s16 y) {
    mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 320, 200, PAGE1_VIEW, 0, 0);
    ds_sprintf(0x1666, "%s", STR(name));             /* DS:1666 animation name buffer */
    s16 bg = SCREEN_VIEW->bg;
    f_abd2_play(0x1666, -1, x, y);
    SCREEN_VIEW->bg = bg;
    mgr_26_apply_block(G, F->ds + 0x1652);           /* DS:1652 game colour block */
    mgr_30_show_page(G, 0);
}

/* --------------------------------------------------- not ported yet */
/* Our own notice (not FINAL's) for menu branches that lead into code not
 * ported yet; the screen is put back afterwards. */
void notice_not_ported(const char *what) {
    u8 *save = malloc(64000);
    if (save) memcpy(save, mgr_page(G, 0), 64000);
    ds_sprintf(0xf000, "%s\nis not ported yet.\n Back to the menu\n", what);
    s16 keep = W(0xac1c);
    SW(0xac1c, 0);
    f_8f74_dialog(0xf000, 0x50, 0x88);
    SW(0xac1c, keep);
    if (save) { memcpy(mgr_page(G, 0), save, 64000); free(save); }
}

/* ------------------------------------------------------ practice */
/* 1100:0C40 - difficulty, then skill */
s16 f_0c40_practice(void) {
    ds_sprintf(0x79e2, "%s", STR(0x23c8));           /* "Which difficulty level?..." */
    SW(0x7de6, f_8f74_dialog(0x79e2, 0x50, 0x80));   /* DS:7DE6 difficulty */
    return f_0c70_skills(1);
}

/* 1100:04A7 - hand a practice session to the next program */
/* 1100:795D - append text entry KEYnn, nn random below n (FUN_74F0) */
void f_795d_random_text(u16 file, u16 key, s16 n) {
    s16 r = f_c169_random(n);
    SB((u16)(key + 6), (u8)(r % 10 + '0'));
    SB((u16)(key + 5), (u8)(r / 10 + '0'));
    f_74f0_read_text(file, key);
}

/* 1100:053A - the intercepted message for code-breaking practice: two
 * organisations and two cities fill the text placeholders, then five
 * TEXT.DTA entries in random order; 200h bytes go to block+200h */
void f_053a_practice_message(void) {
    ds_sprintf(UW(0x3eda), "%s", STR(ORG(f_c169_random(0xc) + 4, 6)));   /* organisation 4..15 */
    ds_sprintf(UW(0x3edc), "%s", STR(ORG(f_c169_random(0xc) + 4, 6)));
    ds_sprintf(UW(0x3ede), "%s", STR(CITY(f_c169_random(0x10), 0)));
    ds_sprintf(UW(0x3ee0), "%s", STR(CITY(f_c169_random(0x10), 0)));
    static const struct { u16 file, key; s16 n; } parts[5] = {
        {0x1685, 0x167d, 8},                         /* "*SLOC00" */
        {0x1696, 0x168e, 8},                         /* "*RLOC00" */
        {0x16a7, 0x169f, 8},                         /* "*SORG00" */
        {0x16b8, 0x16b0, 8},                         /* "*RORG00" */
        {0x16c9, 0x16c1, 0xc},                       /* "*FLUF00", all in "text.dta" */
    };
    u16 done = 0;
    SB(0x79e2, 0);
    for (;;) {
        s16 k = f_c169_random(5);
        u16 bit = shl16(1, k & 0x1f);
        if (!(done & bit)) {
            done |= bit;
            if (k >= 0 && k < 5) f_795d_random_text(parts[k].file, parts[k].key, parts[k].n);
        }
        if (done == 0x1f) break;
    }
    memcpy(F->mc->env + 0x200, F->ds + 0x79e2, 0x200);
}

void f_04a7_start_practice(s16 skill) {
    u8 *env = F->mc->env;
    env[ENV_STATE] = (u8)(skill + 0x0d);             /* 13 tac, 14 chase, 15 code, 16 bug */
    env[ENV_SUB] = 1;
    SB(0x8090, B(0x8090) | 0x20);
    SW(0xa7b2, 0x555);
    SW(0xb374, (s16)(f_c169_random(0xc) + 4));
    SW(0xae36, f_c169_random(0x10));
    f_4c2c_load_world(f_c169_random(3));
    if (skill == 2) f_053a_practice_message();
    f_a2f6_save_state(0x1674);                       /* "env.sve" */
}

/* 1100:AAA0 - make sure a program's disk is in the drive (table DS:4AC6:
 * final.exe, game.exe, tac.exe, hq.pan). On a floppy install it asks for
 * the disk; here the files are all present. flag 0: returns 1 if found;
 * otherwise returns flag. */
s16 f_aaa0_disk_check(s16 n, s16 flag) {
    char path[512];
    /* FUN_1000_0002 parses the name into the FCB at DS:47 (INT 21h/29h) */
    {
        const char *nm = STR(UW((u16)(K(0x4ac6) + 2 * n)));
        char fcb[11];
        memset(fcb, ' ', sizeof fcb);
        int i = 0;
        for (; nm[i] && nm[i] != '.' && i < 8; i++) fcb[i] = (char)(nm[i] >= 'a' && nm[i] <= 'z' ? nm[i] - 32 : nm[i]);
        const char *dot = strchr(nm, '.');
        if (dot) for (int k = 0; dot[1 + k] && k < 3; k++) fcb[8 + k] = (char)(dot[1 + k] >= 'a' && dot[1 + k] <= 'z' ? dot[1 + k] - 32 : dot[1 + k]);
        SB(0x47, 0);
        memcpy(F->ds + 0x48, fcb, 11);
    }
    bool found = ca_resolve(STR(UW((u16)(K(0x4ac6) + 2 * n))), path, sizeof path);
    if (!found) fprintf(stderr, "warning: %s is missing from the game directory\n", STR(UW((u16)(K(0x4ac6) + 2 * n))));
    if (flag == 0) return found ? 1 : 0;
    return flag;
}

/* ------------------------------------------------------------- main */
void final_main(void) {
    u8 *env = F->mc->env;
    CaView *v = SCREEN_VIEW;
    mgr_36_set_mode(G, 0);
    v->font = 1;
    v->bg = 8;
    mgr_26_apply_block(G, F->ds + 0x1652);
    /* GFX#27(0x1572, 0x1582): EGA/CGA palette tables, no-op on MCGA */
    u16 seed = prog_seed();
    SW(0x9e8a, (s16)seed);                           /* DS:9E8A */
    msc_srand(seed);
    SW(0x9bee, -1);
    SW(0x9e86, 1);
    if (env[ENV_STATE] == 11) {
        SW(0xa5a6, 1);                               /* DS:A5A6 entry mode: 1 = first run */
        SB(0xae2c, env[ENV_GFX]);
        SW(0x8092, env[ENV_GFX] == 'C');
    }
    if (env[ENV_STATE] == 17) {                      /* back from a practice mission */
        SW(0xa5a6, -1);
        f_a6dd_load_state(0x76);                     /* "env.sve" */
    }
    env[ENV_STATE] = 0xFF;
    SB(0x8090, B(0x8090) & 0xdf);
    if (W(0xa5a6) == 1) {
        SB(0x8090, B(0x8090) | 0x0c);
        if (env[ENV_SND] == 'N') SB(0x8090, B(0x8090) & 0xfb);
        if (env[ENV_JOY] != 0) {
            machine_misc6(F->mc);                    /* MISC#6: here is the centre */
            SB(0x8090, B(0x8090) | 0x10);
            ds_sprintf(0x79e2, "%s", STR(0x7e));     /* "Move joystick to upper-left corner..." */
            f_8f74_dialog(0x79e2, 0x50, 0x5b);
            f_9b17_flush();
            f_c082_delay(0x3c);
            ds_sprintf(0x79e2, "%s", STR(0xb4));     /* "...lower-right corner..." */
            f_8f74_dialog(0x79e2, 0x50, 0x5b);
            f_9b17_flush();
        }
    }
    if (W(0xa5a6) == 1) {
        f_c42a_load_pic(0xeb, 0);                    /* "labs.pic" */
        if (getenv("CAE_FAST") == NULL) {
            /* The original loads FACES*.PIC, cuts ~100 sprites and loads
             * TITLE2.PAN while the splash is up; on the reference machine
             * (DOSBox 0.74-3, cycles fixed 6000) that keeps it on screen for 96
             * retraces. */
            machine_wait_retraces(F->mc, 96);
        }
    }
    f_7a8e_init_sprites();
    bool after_case = false;
    if (W(0xa5a6) == 0) {                            /* 1100:0205: back from a case (state 9) */
        f_a6dd_load_state(0xf4);                     /* "env.sve" */
        SB(0x8090, B(0x8090) | 8);
        f_175e_after_case();
        if (W(0x196) == -1 || W(0x7df2) == 0) f_0734_first_briefing();   /* 1100:021E */
        after_case = true;
    } else if (W(0xa5a6) == 1) {
        f_041d_sound(2);
        /* GFX#27(0x15e2, 0x15e2): no-op on MCGA */
        f_0434_play_anim(0xfc, 0, 0);                /* "title2.pan" */
        if (misc0_no_key()) f_0434_play_anim(0x107, 0, 0);   /* "credits.pan" */
    }
    while (!after_case) {                            /* 1100:0278 */
        v->bg = 5;
        ds_sprintf(0x79e2, "%s", STR(0x113));        /* main menu */
        s16 sel = f_8f74_dialog(0x79e2, 0x50, 0x50);
        v->bg = 5;
        f_041d_sound(1);
        if (sel == 2) {                              /* Practice a skill */
            s16 r = f_0c40_practice();
            if (r == -1) continue;
            f_04a7_start_practice(r);
            break;                                   /* -> 1100:0393, env[1] != 0 */
        }
        if (sel == 3) {                              /* 1100:02D0 Hall of Fame */
            f_4cd0_load_fame();
            f_4d67_hall_of_fame(-1);
            continue;
        }
        if (sel == 1) {                              /* 1100:02F4 Load a saved game */
            u16 keep = UW(0x8090);
            if (f_9c60_load_menu() == -1) continue;
            SW(0x8090, (s16)((keep & 0x10) | (UW(0x8090) & 0xffef)));   /* the joystick setting stays */
            if (!(B(0x8090) & 0x40)) {               /* in the middle of a case: GAME.EXE resumes */
                env[ENV_STATE] = 0;
                env[ENV_SUB] = 1;
                env[7] = 0;
                env[0x0f] = 0;
                f_a2f6_save_state(0x178);            /* "env.sve" */
                break;
            }
            if (W(0x196) == -1 || W(0x7df2) == 0) f_0734_first_briefing();   /* 1100:021E */
        } else {                                     /* 1100:02CA Create a new character */
            f_067e_new_character();
            f_0734_first_briefing();                 /* 1100:022F */
        }
        f_0906_next_phase();                         /* 1100:036D */
        env[ENV_STATE] = 0;                          /* GAME.EXE */
        env[ENV_SUB] = 0;
        SW(0xae7a, -1);
        break;
    }
    if (after_case) {                                /* 1100:036D */
        f_0906_next_phase();
        env[ENV_STATE] = 0;                          /* GAME.EXE */
        env[ENV_SUB] = 0;
        SW(0xae7a, -1);
    }
    if (env[ENV_SUB] == 0) {                                              /* 1100:0393 */
        f_3f4c_generate();
        if (W(0xb30e) == 1) {
            f_a2f6_save_state(0x180);                                     /* "env.sve" */
        } else {                                                          /* train first */
            SW(0x7de6, 0);
            s16 r = f_0c70_skills(1);
            f_04a7_start_practice(r == -1 ? 0 : r);
        }
    }
    mgr_26_apply_block(G, F->ds + 0x1652);           /* 1100:03DF */
    f_aaa0_disk_check(env[ENV_STATE] == 0x0d ? 3 : 2, 1);
}

/* --------------------------------------------------------------- setup */
bool final_load(Final *fin, CaMachine *mc) {
    memset(fin, 0, sizeof *fin);
    bool dummy_patched = false;
    (void)dummy_patched;
    CaExe exe;
    if (!ca_exe_load("FINAL.EXE", &exe)) return false;
    /* 447.01, with the manual check at 1100:172E either as shipped (JNE)
     * or patched to NOP NOP: the port behaves like whichever it finds */
    bool ok = exe.image_len > FINAL_DGROUP;
    if (ok) {
        u8 *chk = exe.image + 0x272e;
        bool patched = chk[0] == 0x90 && chk[1] == 0x90;
        bool shipped = chk[0] == 0x75 && chk[1] == 0x05;
        u8 save0 = chk[0], save1 = chk[1];
        chk[0] = chk[1] = 0x90;
        ok = (patched || shipped) && ca_crc32(0, exe.image, exe.image_len) == FINAL_IMAGE_CRC;
        chk[0] = save0; chk[1] = save1;
        fin->face_check_patched = patched;
    }
    if (!ok) {
        ca_set_error("FINAL.EXE is not the 447.01 build this port supports");
        ca_exe_free(&exe);
        return false;
    }
    fin->ds = calloc(1, 0x10000);
    memcpy(fin->ds, exe.image + FINAL_DGROUP, exe.image_len - FINAL_DGROUP);
    ca_exe_free(&exe);
    fin->mc = mc;
    fin->g = mc->gfx;
    return true;
}

void final_free(Final *fin) {
    if (fin->have_cat) ca_cat_close(&fin->cat);
    prog_anim_release(fin);
    free(fin->ds);
    memset(fin, 0, sizeof *fin);
}

int final_run(CaMachine *mc) {
    static Final fin;                /* static: survives longjmp unchanged */
    if (!final_load(&fin, mc)) return -1;
    Final *save = F;
    F = &fin;
    mc->dgroup = fin.ds;
    if (setjmp(fin.exit_jb) == 0) final_main();
    mc->dgroup = NULL;
    F = &fin;
    int next = fin.not_ported ? -2 : mc->env[ENV_STATE];
    F = save;
    final_free(&fin);
    return next;
}
