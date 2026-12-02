/* CHASE.EXE: the car chases. */
#include "chase_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../../core/crc32.h"
#include "../../core/fileio.h"
#include "../../formats/exepack.h"

#define CHASE_IMAGE_CRC 0xada8f954u   /* unpacked CHASE.EXE */
#define CHASE_IMAGE_LEN 0xa4b0u
#define CHASE_DGROUP    0x6630u       /* image offset of DGROUP (paragraph 0x663) */

/* the data segment (CHASE offsets; docs/CHASE_PORT.md) */
#define MODE      0x16f4   /* 0 follow (states 3, 14), 1 state 5, 2 shake off pursuers (state 6) */
#define SPEED     0x16f6   /* game speed 0 slow .. 2 fast (block +4E bits 10-11; keys s d f) */
#define LEVEL     0x4288   /* difficulty 0..3 */
#define NIGHT     0x4286   /* before 8:00 or after 19:59: the cars are seen from 64 pixels only */
#define SUSPICION 0x3e80   /* block +48 */
#define GLETTER   0x67fe   /* graphics letter */
#define CGA       0x4560
#define FLAGS     0x455e   /* option flags (sound 4, practice 0x20) */
#define TICK      0x50de   /* frames so far (a frame is a second on the clock) */
#define DONE      0x66ce   /* 1 over, 2 the suspect noticed */
#define RESULT    0x50dc   /* block +9: 0 lost / got away, 1 followed home / caught, 2 arrested */
#define CUR       0x17da   /* the car the player drives (1, 2; 0 when shaking off pursuers) */
#define FRAME     0x50c8   /* the driver's view: street.pic frame 0..7 */
#define CLOSE     0x50cc   /* the cars are face to face */
#define ARREST    0x5c62   /* the suspect is home: frames left to watch him */
#define SCALE     0x6846   /* how much attention the suspect stands */
#define ATTENTION 0x6842   /* block +10 / 25 */
#define SNDARG    0x5bfa   /* the gear, for the engine sound */
#define FROMDATA  0x5bfc   /* sites from the block (always 1) */
#define CITYNO      0x6844   /* block +20 */
#define DEST      0x69d2   /* block +22: the suspect's destination */
#define START     0x5c02   /* the suspect's start (site index) */
#define TARGET    0x428c   /* the destination (site index) */
#define DESTX     0x69ce
#define DESTY     0x69d0
#define CLOCK     0x428e   /* minutes (block +30) */
#define MSGBUF    0x3e86
#define NUMBUF    0x626c
#define SHOWALL   0x626a   /* never set */
#define AHEAD     0x3e84   /* FUN_1CEB: the suspect is ahead */
#define AIMX      0x42ac   /* where the suspect was seen going (car 1's last-seen slots) */
#define AIMY      0x42ae
#define SITEX(i)  ((u16)(0x6802 + 2 * (i)))
#define SITEY(i)  ((u16)(0x6822 + 2 * (i)))
#define MAP(x, y) ((u16)(0x4788 + (x) * 0x18 + (y)))   /* 24x24 blocks: low bits roads, high nibble the tile */
#define DXT(d)    W((u16)(0x17a0 + 2 * (d)))
#define DYT(d)    W((u16)(0x17a8 + 2 * (d)))
#define SPRITE(i) UW((u16)(0x5c12 + 2 * (i)))           /* 16 sizes of the car ahead (chase.pic) */
#define VIEW_PG3  VIEWP(0x17ee)   /* page 3: chase.pic */
#define VIEW_PG2  VIEWP(0x1802)   /* page 2: street.pic */
#define VIEW_WIN  VIEWP(0x1816)   /* the windscreen on the screen */

/* the cars: 0 the suspect's (the player's when shaking off pursuers), 1 and 2 the others */
#define CAR(i, f) ((u16)(0x4290 + (i) * 0x14 + (f)))
#define CX    0x0
#define CY    0x2
#define CDIR  0x4    /* 0 north, 1 east, 2 south, 3 west */
#define CF6   0x6    /* suspect: seen this frame; player: on autopilot (F10); pursuer: has seen you */
#define CLX   0x8    /* last seen at */
#define CLY   0xa
#define CTURN 0xc    /* next turn (-1 none); the suspect: direction last seen */
#define CHEAT 0xe    /* attention drawn */
#define CGEAR 0x10   /* 0..4 */
#define CTYPE 0x12   /* the car: bits 0-1 speed, 2 tracker, 3 handling, 4-5 conspicuousness */
#define CW(i, f)     W(CAR(i, f))
#define CSW(i, f, v) SW(CAR(i, f), (s16)(v))

static void chase_exit(void) { longjmp(P->exit_jb, 1); }

/* 10DF:0467 - a sound (the engine's ones take the gear), when sound is on */
static void c_0467_sound(s16 n) {
    if (B(FLAGS) & 4) machine_snd3(P->mc, 1, n, W(SNDARG), 0);
}

/* 10DF:044E - quitting: no next program */
static void c_044e_quit(s16 quit) {
    if (quit) ENV[ENV_STATE] = 0xff;
}

/* 10DF:06AE (FINAL's A684) - the next part of the state, from COVERT.EXE's
 * memory after the shared block */
static void c_06ae_read(u16 dst, u16 n) {
    u16 at = UW(0x23b6);
    SW(0x23b2, (s16)(0x4c0 + at));                     /* far pointer DS:23B2 */
    if ((size_t)at + n <= ENV_SIZE) memcpy(F->ds + dst, ENV + at, n);
    SW(0x23b6, (s16)(at + n));
}

/* 10DF:04A4 - the state GAME (or FINAL) left in "env.sve": the fields,
 * then the people, events, cities and organisations */
static void c_04a4_load(void) {
    static const u16 fields[][2] = {
        {0x20, 0x6844}, {0x22, 0x69d2}, {0x24, 0x455e}, {0x26, 0x5c06}, {0x28, 0x5c0a}, {0x2a, 0x5c0e},
        {0x2c, 0x5bee}, {0x2e, 0x5bf0}, {0x30, 0x428e}, {0x32, 0x4786}, {0x34, 0x5be6}, {0x36, 0x5be8},
        {0x38, 0x684c}, {0x3a, 0x4288}, {0x3c, 0x5be4}, {0x3e, 0x5c66}, {0x40, 0x5bfe}, {0x42, 0x684a},
        {0x44, 0x5bea}, {0x46, 0x5be0}, {0x4a, 0x5c64}, {0x4c, 0x6848}, {0x4e, 0x647e},
    };
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++) SW(fields[i][1], ENVW(fields[i][0]));
    SW(0x23b6, 0x400);
    c_06ae_read(0x42ce, 0x28e);
    c_06ae_read(0x5c6a, (u16)(W(0x5c66) * 0x30));
    c_06ae_read(0x673e, (u16)(W(0x5c66) * 6));
    c_06ae_read(0x50e0, (u16)(W(0x5bfe) * 0x2c));
    c_06ae_read(0x4562, 0x220);                         /* cities */
    c_06ae_read(0x648a, 0x240);                         /* organisations */
}

/* 10DF:42C0 - seed rand() from the clock (DS:455C) */
static void c_42c0_seed(void) {
    u16 seed = prog_seed();
    SW(0x455c, (s16)seed);
    msc_srand(seed);
}

/* 10DF:2BB3 */
static s16 c_2bb3_sign(s16 v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

/* 10DF:1EDE - can a car leave block (x, y) going d? */
static s16 c_1ede_road(s16 x, s16 y, s16 d) {
    if ((x == 0 && d != 1) || (y == 0 && d != 2) || (x == 0x17 && d != 3) || (y == 0x17 && d != 0)) return 0;
    switch (d) {
    case 0: return B((u16)(MAP(x, y) - 1)) & 8;
    case 1: return B(MAP(x, y)) & 1;
    case 2: return B(MAP(x, y)) & 8;
    case 3: return B((u16)(MAP(x, y) - 0x18)) & 1;
    default: return d;
    }
}

/* 10DF:1FF8 / 1F80 - a dot / a car's 2x2 dot on the street map */
static void c_1ff8_dot(s16 x, s16 y, s16 c) { f_c018_line(x, y, x, y, c); }
static void c_1f80_mark(s16 x, s16 y, s16 c) {
    s16 px = (s16)((s16)(x << 3) / 32), py = (s16)((s16)(y << 3) / 32);
    c_1ff8_dot(px, py, c);
    c_1ff8_dot((s16)(px + 1), py, c);
    c_1ff8_dot(px, (s16)(py + 1), c);
    c_1ff8_dot((s16)(px + 1), (s16)(py + 1), c);
}

/* 10DF:1CEB - can car i see the suspect's car (same street, nothing in
 * between, closer than 0xC0; 0x40 at night)? Returns the distance or 0;
 * DS:3E84: the suspect is ahead along the street */
static s16 c_1ceb_sight(s16 i) {
    s16 dx = (s16)(CW(0, CX) - CW(i, CX));
    s16 dy = (s16)(CW(0, CY) - CW(i, CY));
    s16 ax = f_e8b2_abs(dx), ay = f_e8b2_abs(dy);
    if (W(NIGHT) != 0) {
        if (ax > 0x40) return 0;
        if (ay > 0x40) return 0;
    }
    bool ok = true;
    s16 bx = (s16)((s16)(CW(i, CX) + (CW(i, CDIR) == 3 ? 0x1f : 0)) / 32);
    s16 by = (s16)((s16)(CW(i, CY) + (CW(i, CDIR) == 0 ? 0x1f : 0)) / 32);
    if (ax != 0 || ay > 0xbf || CW(i, CX) % 0x20 != 0) {
        if (ay != 0) return 0;
        if (ax > 0xbf) return 0;
        if (CW(i, CY) % 0x20 != 0) return 0;
        s16 d = dx < 1 ? 3 : 1;
        for (s16 k = 0; k <= ax / 32; k++) {
            if (c_1ede_road(bx, by, d) == 0) { ok = false; break; }
            bx = (s16)(bx + c_2bb3_sign(dx));
        }
        SW(AHEAD, d == 3 ? dx < 0 : dx > 0);
        return ok ? ax : 0;
    }
    s16 d = dy < 1 ? 0 : 2;
    for (s16 k = 0; k <= ay / 32; k++) {
        if (c_1ede_road(bx, by, d) == 0) { ok = false; break; }
        by = (s16)(by + c_2bb3_sign(dy));
    }
    SW(AHEAD, d == 0 ? dy < 0 : dy > 0);
    return ok ? ay : 0;
}

/* 10DF:2BD0 - "h:mm:ss": the clock (DS:428E minutes) after t frames */
static u16 c_2bd0_clock(s16 t) {
    s16 m = (s16)((t / 60 + W(CLOCK)) % 0x5a0);
    s16 mm = (s16)(m % 60);
    SB(0x18c2, (u8)((m / 60) % 10 + '0'));
    SB(0x18c4, (u8)(mm / 10 + '0'));
    SB(0x18c5, (u8)(mm % 10 + '0'));
    SB(0x18c7, (u8)((t % 60) / 10 + '0'));
    SB(0x18c8, (u8)((t % 60) % 10 + '0'));
    return 0x18c2;
}

/* 10DF:2400 - a car on the close-up (page 1): car a's sprite s (0-3 by
 * direction, +4 normal, 0 seen, +8 flashing, +12/24 indicators) */
static void c_2400_car(s16 x, s16 y, s16 a, s16 s) {
    if (W(MODE) == 2) a = a == 0;
    if ((s & 1) == 0)
        mgr_19_copy_rect(G, VIEW_PG3, (s16)(s * 8 + 2), a == 0 ? 1 : 9, 4, 6, PAGE1_VIEW, (s16)(x - 2), (s16)(y - 3));
    else
        mgr_19_copy_rect(G, VIEW_PG3, (s16)(s * 8 + 1), a == 0 ? 2 : 10, 6, 4, PAGE1_VIEW, (s16)(x - 3), (s16)(y - 2));
}

/* 10DF:2012 - the close-up of the map around car i at (sx, sy): scrolls
 * up to 4 pixels a step towards it, the blocks drawn on page 1 */
static void c_2012_closeup(s16 i, s16 sx, s16 sy) {
    s16 cy = CW(i, CY);
    s16 tx = f_c182_clamp((s16)(CW(i, CX) - 0x3c), 0, 0x288);
    s16 ty = f_c182_clamp((s16)(cy - 0x32), 0, 0x29c);
    if (W(0x23ba) == 0) { SW(0x23ba, tx); SW(0x23bc, ty); }
    do {
        SW(0x23ba, (s16)(W(0x23ba) + f_c182_clamp((s16)(tx - W(0x23ba)), -4, 4)));
        SW(0x23bc, (s16)(W(0x23bc) + f_c182_clamp((s16)(ty - W(0x23bc)), -4, 4)));
        s16 gx = (s16)(W(0x23ba) / 32), gy = (s16)(W(0x23bc) / 32);
        if (gx != W(0x23be) || gy != W(0x23c0)) {
            for (s16 a = 0; a < 5; a++)
                for (s16 b = 0; b < 5; b++) {
                    u8 m = B(MAP(gx + a, gy + b));
                    s16 py = 0x11, px = (s16)((m >> 4) << 5);
                    for (; px > 0x13f; px = (s16)(px - 0x140)) py = (s16)(py + 0x20);
                    mgr_19_copy_rect(G, VIEW_PG3, px, py, 0x20, 0x20, PAGE1_VIEW, (s16)(a << 5), (s16)(b << 5));
                    for (s16 k = 0; k < 4; k++)
                        if ((m & (1 << k)) == 0)
                            f1000_0602_fill(PAGE1_VIEW, (s16)(a * 0x20 + W((u16)(0x189c + k * 4))),
                                            (s16)(b * 0x20 + W((u16)(0x18ac + k * 4))),
                                            W((u16)(0x189e + k * 4)), W((u16)(0x18ae + k * 4)), 7);
                }
            SW(0x23be, gx);
            SW(0x23c0, gy);
        }
        mgr_19_copy_rect(G, PAGE1_VIEW, (s16)(W(0x23ba) - gx * 0x20), (s16)(W(0x23bc) - gy * 0x20), 0x78, 100,
                         PAGE1_VIEW, sx, sy);
        for (s16 a = 0; a < 3; a++) {
            if (!(a == 0 || CW(a, CHEAT) <= W(SCALE) * 2 || (B(TICK) & 2) == 0)) continue;
            bool ghost = W(MODE) == 2 ? a > 0 : a == 0;
            s16 lx, ly, s;
            if (ghost) {
                lx = (s16)(CW(a, CLX) - W(0x23ba));
                ly = (s16)(CW(a, CLY) - W(0x23bc));
                s = (s16)((CW(a, CF6) == 0 ? 4 : 0) + CW(a, CTURN));
            } else {
                lx = (s16)(CW(a, CX) - W(0x23ba));
                ly = (s16)(CW(a, CY) - W(0x23bc));
                if (W(SCALE) < CW(a, CHEAT)) s = 0;
                else if (a == W(CUR) && (B(TICK) & 7) == 0) s = 8;
                else s = 4;
                s = (s16)(s + CW(a, CDIR));
                if ((B(TICK) & 4) != 0 && CW(a, CTURN) != -1) {
                    if ((u16)((CW(a, CDIR) + 1) & 3) == (u16)CW(a, CTURN)) s = (s16)(s + 0xc);
                    if ((u16)((CW(a, CDIR) - 1) & 3) == (u16)CW(a, CTURN)) s = (s16)(s + 0x18);
                }
            }
            if (lx > 4 && lx < 0x74 && ly > 4 && ly < 0x60) c_2400_car((s16)(lx + sx), (s16)(ly + sy), a, s);
        }
        SCREEN_VIEW->page = 1;
        s16 r = (s16)(sx + 0x77), btm = (s16)(sy + 99);
        f_c018_line(sx, sy, r, sy, 0xf);
        f_c018_line(r, btm, r, sy, 0xf);
        f_c018_line(r, btm, sx, btm, 0xf);
        f_c018_line(sx, sy, sx, btm, 0xf);
        SCREEN_VIEW->page = 0;
        mgr_19_copy_rect(G, PAGE1_VIEW, sx, sy, 0x78, 100, SCREEN_VIEW, sx, sy);
    } while (tx != W(0x23ba) || ty != W(0x23bc));
}

/* the street ahead: street.pic frame DS:50C8 and the bonnet */
static void street_view(void) {
    s16 f = W(FRAME);
    mgr_19_copy_rect(G, VIEW_PG2, (s16)((f / 4) * 0x7d), (s16)((f % 4) * 0x2f), 0x74, 0x2c, SCREEN_VIEW, 0xc9, 1);
    mgr_19_copy_rect(G, VIEW_PG3, 0xca, 0x91, 0x74, 0x18, SCREEN_VIEW, 0xca, 0x2d);
}

/* 10DF:2496 - the windscreen (the suspect's car when in sight) and the
 * dashboard: speed, clock, attention drawn, autopilot, tracker */
static void c_2496_dashboard(void) {
    if (W(FRAME) > 7) SW(FRAME, 0);
    if (W(FRAME) != W(0x18be)) street_view();
    s16 d = c_1ceb_sight(W(CUR));
    SW(0x23c4, d);
    if (d == 0 || W(AHEAD) == 0) {
        if (W(0x18c0) != -1 && W(FRAME) == W(0x18be)) street_view();
        SW(0x18c0, -1);
    } else {
        SW(0x23c4, (s16)(W(0x23c4) + d / 2));
        SW(0x23ce, f_c182_clamp((s16)(W(0x23c4) / 4 - 2), 0, 0xf));
        s16 v = (s16)(0x3f - f_c182_clamp(W(0x23c4), 0, 0x3f));
        SW(0x23c2, v);
        s16 q = (s16)((s16)((s16)(v * v) >> 2) * 0x14);
        SW(0x23c8, (s16)((q >> 10) + 0x13));
        SW(0x23c6, 0x3d);
        if (CW(W(CUR), CDIR) != CW(0, CDIR)) SW(0x23c6, (s16)(W(0x23c6) - (q >> 7)));
        if (W(0x23c8) != W(0x18c0) || W(FRAME) != W(0x18be)) {
            if (W(FRAME) == W(0x18be)) street_view();
            s16 n = W(0x23ce);
            mgr_06_sprite_clip(G, VIEW_WIN,
                               (s16)(W(0x23c6) - (s16)(W((u16)(0x1710 + n * 8)) - W((u16)(0x170c + n * 8))) / 2),
                               W(0x23c8), SPRITE(n));
        }
        SW(0x18c0, W(0x23c8));
    }
    SW(0x18be, W(FRAME));
    ds_strcpy(MSGBUF, 0x18bc);                          /* "" */
    ds_strcat(MSGBUF, f_e190_itoa((s16)(CW(W(CUR), CGEAR) * 0x14), NUMBUF, 10));
    SCREEN_VIEW->bg = 5;
    f_c038_text(STR(MSGBUF), 0xe6, 0x4b, 7);
    SW(0x23ce, (s16)(f_c182_clamp((s16)((s16)(CW(W(CUR), CHEAT) * 5) / W(SCALE)), 0, 10) * 3));
    if ((B(TICK) & 3) == 0) {
        mgr_19_copy_rect(G, VIEW_PG3, 0x120, 0xba, 0x1e, 2, SCREEN_VIEW, 0x120, 0x55);
        if (W(0x23ce) != 0 && ((B(TICK) & 7) == 0 || W(0x23ce) < 0x1e))
            mgr_03_recolor(G, SCREEN_VIEW, 0x120, 0x54, W(0x23ce), 2, 7, 0xe);
    }
    f_c038_text(STR(c_2bd0_clock(W(TICK))), 0x122, 0x4b, 9);
    if ((B(TICK) & 3) == 0) {
        mgr_19_copy_rect(G, VIEW_PG3, 0x113, 0xb9, 10, 10, SCREEN_VIEW, 0x113, 0x54);
        if ((B(TICK) & 4) == 0 && CW(W(CUR), CF6) == 1)
            mgr_03_recolor(G, SCREEN_VIEW, 0x114, 0x55, 6, 7, 1, W(CGA) == 0 ? 7 : 0xf);
    }
    if ((B(TICK) & 3) == 0) {
        mgr_19_copy_rect(G, VIEW_PG3, 0x111, 0xaf, 0xe, 10, SCREEN_VIEW, 0x111, 0x4a);
        s16 c = W(CUR);
        if (B(CAR(c, CTYPE)) & 4) {                     /* the tracker */
            if ((B(TICK) & 4) == 0) {
                s16 dd = CW(c, CDIR);
                c_1ff8_dot((s16)(DXT(dd) + 0x116), (s16)(DYT(dd) + 0x4e), 9);
            } else {
                SW(0x23ca, (s16)(CW(0, CX) - CW(c, CX)));
                s16 e = (s16)(CW(0, CY) - CW(c, CY));
                SW(0x23cc, e);
                if (W(0x23ca) > -1 && e < 1) mgr_03_recolor(G, SCREEN_VIEW, 0x118, 0x4a, 4, 4, 5, 0xb);
                if (W(0x23ca) > -1 && W(0x23cc) > -1) mgr_03_recolor(G, SCREEN_VIEW, 0x118, 0x4f, 4, 4, 5, 0xb);
                if (W(0x23ca) < 1 && W(0x23cc) < 1) mgr_03_recolor(G, SCREEN_VIEW, 0x111, 0x4a, 4, 4, 5, 0xb);
                if (W(0x23ca) < 1 && W(0x23cc) > -1) mgr_03_recolor(G, SCREEN_VIEW, 0x111, 0x4f, 4, 4, 5, 0xb);
            }
        }
    }
}

/* 10DF:29D8 - turning from direction a to b: the street swings past */
static void c_29d8_turn(s16 a, s16 b) {
    mgr_26_apply_block(G, F->ds + 0x178e);
    if ((u16)((a - 1) & 3) == (u16)b) {
        c_0467_sound(0x17);
        s16 k = 8;
        do {
            s16 f = W(FRAME);
            mgr_19_copy_rect(G, VIEW_PG2, (s16)((f / 4) * 0x7d), (s16)((f % 4) * 0x2f), (s16)(0x74 - k), 0x2c,
                             SCREEN_VIEW, (s16)(k + 0xc9), 1);
            f = W(FRAME);
            mgr_19_copy_rect(G, VIEW_PG2, (s16)((f / 4) * 0x7d - k + 0x74), (s16)((f % 4) * 0x2f), k, 0x2c,
                             SCREEN_VIEW, 0xc9, 1);
            f_c082_delay(2);
            k = (s16)(k + (s16)(0x20 / (s32)(W(SPEED) + 2)));
        } while (k < 0x74);
    }
    if ((u16)((a + 1) & 3) == (u16)b) {
        c_0467_sound(0x17);
        s16 k = 0x6c;
        do {
            s16 f = W(FRAME);
            mgr_19_copy_rect(G, VIEW_PG2, (s16)((f / 4) * 0x7d), (s16)((f % 4) * 0x2f), (s16)(0x74 - k), 0x2c,
                             SCREEN_VIEW, (s16)(k + 0xc9), 1);
            f = W(FRAME);
            mgr_19_copy_rect(G, VIEW_PG2, (s16)((f / 4) * 0x7d - k + 0x74), (s16)((f % 4) * 0x2f), k, 0x2c,
                             SCREEN_VIEW, 0xc9, 1);
            f_c082_delay(2);
            k = (s16)(k - (s16)(0x20 / (s32)(W(SPEED) + 2)));
        } while (k > 8);
    }
    mgr_26_apply_block(G, F->ds + 0x16fa);
}

/* 10DF:2C51 - the city: 24x24 blocks of houses (the same streets for a
 * city every time), some streets closed, the 16 sites and their names */
static void c_2c51_city(void) {
    if (W(FROMDATA) != 0) msc_srand((u16)(W(CITYNO) * 0x7b + (UW(0x5c00) & 0x3fff)));
    s16 road = W(NIGHT) == 0 && W(CGA) == 0 ? 7 : 8;
    f_c0f4_fill_xyxy(0, 0, 199, 199, 1);
    f_c0f4_fill_xyxy(1, 1, 0xc6, 0xc6, road);
    f_c0f4_fill_xyxy(200, 0, 0x13f, 99, 1);
    mgr_19_copy_rect(G, VIEW_PG3, 200, 0x65, 0x78, 100, SCREEN_VIEW, 200, 0);
    f_c018_line(200, 0, 0x13f, 0, 0xf);
    for (s16 x = 0; x < 0x18; x++)
        for (s16 y = 0; y < 0x18; y++) SB(MAP(x, y), (u8)(f_c169_random(0x10) * 0x10 + 0xf));
    for (s16 x = 8; x < 200; x = (s16)(x + 8)) {
        f_c018_line(x, 1, x, 0xc6, 5);
        f_c018_line((s16)(x + 1), 1, (s16)(x + 1), 0xc6, 5);
    }
    for (s16 y = 8; y < 200; y = (s16)(y + 8)) {
        f_c018_line(1, y, 0xc6, y, 5);
        f_c018_line(1, (s16)(y + 1), 0xc6, (s16)(y + 1), 5);
    }
    for (s16 c = 0; c < 0xc0; c++) {
        s16 bx = (s16)(f_c169_random(0x15) + 2);
        s16 by = (s16)(f_c169_random(0x15) + 2);
        s16 d = (s16)(c & 3);
        if ((c & 2) == 0 ||
            ((B(MAP(bx, by)) & 0xf) == 0xf && (B(MAP(DXT(d) + bx, DYT(d) + by)) & 0xf) == 0xf)) {
            u16 p = MAP(bx, by);
            SB(p, (u8)(B(p) & ~(1 << d)));
            SB(p, (u8)((((bx + by) & 1) * 0x10) + (B(p) & 0xf) + 0x80));
            u16 q = MAP(DXT(d) + bx, DYT(d) + by);
            SB(q, (u8)(B(q) & ~(1 << ((c + 2) & 3))));
            u16 k = (u16)(d * 4);
            s16 px = (s16)(bx * 8), py = (s16)(by * 8);
            f_c018_line((s16)(W(0x17ba + k) + px), (s16)(W(0x17ca + k) + py),
                        (s16)(W(0x17bc + k) + px), (s16)(W(0x17cc + k) + py), road);
            s16 o = (s16)(c & 1);
            f_c018_line((s16)(W(0x17ba + k) + o + px), (s16)(W(0x17ca + k) + py - o + 1),
                        (s16)(W(0x17bc + k) + o + px), (s16)(W(0x17cc + k) + py - o + 1), road);
        }
    }
    for (s16 c = 0; c < 0x10; c++) {
        s16 sx, sy;
        bool ok;
        do {
            do {
                if (W(LEVEL) < 2) {
                    sx = (s16)(f_c169_random(0xc) * 0x20 + 0xc0);
                    sy = (s16)(f_c169_random(0xc) * 0x20 + 0xd0);
                } else {
                    sx = (s16)(f_c169_random(0x12) * 0x20 + 0x60);
                    sy = (s16)(f_c169_random(0x12) * 0x20 + 0x70);
                }
            } while (c_1ede_road((s16)(sx / 32), (s16)(sy / 32), 2) == 0);
            ok = true;
            for (s16 k = 1; k < c; k++) {
                s16 ey = f_e8b2_abs((s16)(sy - W(SITEY(k))));
                s16 ex = f_e8b2_abs((s16)(sx - W(SITEX(k))));
                if (ex + ey < W(LEVEL) * 0x20 + 0x40) { ok = false; break; }
            }
        } while (!ok);
        SW(SITEX(c), sx);
        SW(SITEY(c), sy);
        if (c != 0 && (W(FROMDATA) == 0 || (UW((u16)(W(CITYNO) * 0x22 + 0x457e)) & (1 << c)) != 0)) {
            c_1f80_mark((s16)(((c & 1) == 0 ? -8 : 8) + sx), sy, 0xf);
            if (W(FROMDATA) == 0) {
                ds_strcpy(MSGBUF, 0x18ca);                  /* "Loc" */
                ds_strcat(MSGBUF, f_e190_itoa(c, 0x23d0, 10));
            } else {
                ds_strcpy(MSGBUF, (u16)(c * 0x24 + 0x648a)); /* the organisation's name */
            }
            SCREEN_VIEW->mode = 0;
            s16 colour = W(CGA) != 0 ? 0xf : W(NIGHT) == 0 ? 9 : 7;
            f_c038_text(STR(MSGBUF), (s16)((s16)(sx << 3) / 32 + 4), (s16)((s16)(sy << 3) / 32 - 3), colour);
            SCREEN_VIEW->mode = 1;
        }
    }
    SW(START, (s16)(f_c169_random(0xf) + 1));
    s16 t;
    do {
        t = f_c169_random(0xf);
        SW(TARGET, (s16)(t + 1));
    } while (W(START) == t + 1);
    if (W(FROMDATA) != 0) {
        SW(START, (s16)(s8)ENV[9]);
        if (B(FLAGS) & 0x20) {
            do SW(START, f_c169_random(0x10)); while (W(START) == W(DEST));
        }
        SW(TARGET, W(DEST));
    }
}

/* 10DF:0708 - the cars at the start: the suspect leaves his site heading
 * for the destination, the player's two cars behind him */
static void c_0708_start(void) {
    SW(SCALE, (s16)(1000 / (s32)(W(LEVEL) + 3)));
    SW(SCALE, (s16)((s16)((s16)(W(SCALE) * 10) / (s16)(W(SUSPICION) + 100)) * 10));
    SW(RESULT, 0);
    s16 s = W(START);
    CSW(0, CX, W(SITEX(s)));
    s16 y = W(SITEY(s));
    CSW(0, CY, y);
    CSW(0, CDIR, W(SITEY(W(TARGET))) < y ? 0 : 2);
    CSW(0, CLX, CW(0, CX));
    CSW(0, CLY, CW(0, CY));
    CSW(0, CTURN, -1);
    CSW(0, CHEAT, 0);
    CSW(0, CTYPE, 0);
    CSW(0, CGEAR, 2);
    for (s16 i = 1; i < 3; i++) {
        s16 d = CW(0, CDIR);
        CSW(i, CX, CW(0, CX) - (s16)((s16)(DXT(d) << 5) / 4) * i);
        CSW(i, CY, CW(0, CY) - (s16)((s16)(DYT(d) << 5) / 4) * i);
        CSW(i, CDIR, CW(0, CDIR));
        CSW(i, CF6, 1);
        CSW(i, CLX, -1);
        CSW(i, CTURN, -1);
        CSW(i, CHEAT, 0);
        CSW(i, CGEAR, 0);
    }
    s16 t = W(TARGET);
    SW(DESTX, W(SITEX(t)));
    SW(DESTY, W(SITEY(t)));
    if (W(MODE) == 2) SW(CUR, 0);
}

/* the car rows of the selection screen: highlight (MCGA: colour 1 <-> 9;
 * CGA: a frame) */
static void select_mark(s16 row, s16 on) {
    if (W(CGA) == 0) {
        if (on) mgr_03_recolor(G, SCREEN_VIEW, 0, (s16)(row * 0x32), 0x140, 0x32, 1, 9);
        else mgr_03_recolor(G, SCREEN_VIEW, 0, (s16)(row * 0x32), 0x140, 0x32, 9, 1);
    }
}

/* 10DF:0842 - four cars to choose from (as good as the difficulty
 * allows); the player picks his and Max's */
static void c_0842_cars(void) {
    s16 type[4], used[4];
    c_0467_sound(0x27);
    f_c42a_load_pic(0x1818, 1);                         /* "cars.pic" */
    mgr_19_copy_rect(G, PAGE1_VIEW, 0x9a, 0, 0xa6, 200, SCREEN_VIEW, 0x9a, 0);
    for (s16 i = 0; i < 4; i++) used[i] = 0;
    for (s16 i = 0; i < 4; i++) {
        s16 r, v;
        do {
            r = f_c169_random(0x40);
            v = (s16)(r & 3);
            if (r & 4) v = (s16)(v + 2);
            if (r & 8) v++;
            v = (s16)(v - ((r & 0x30) >> 4));
            for (s16 j = 0; j < i; j++)
                if (type[j] == r) v = -1;
        } while (v != 3 - W(LEVEL) || (r & 3) == 3);
        type[i] = r;
        s16 pic = 2;
        if ((r & 0x30) == 0) pic = 3;
        if ((r & 8) && (r & 3)) pic = 1;
        if ((r & 3) == 2) pic = 0;
        s16 row = (s16)(i * 0x32);
        mgr_19_copy_rect(G, PAGE1_VIEW, 0, (s16)(pic * 0x32), 0x9a, 0x32, SCREEN_VIEW, 0, row);
        s16 col = (s16)((r & 0x30) >> 4);
        if (used[col] == 0 && W(CGA) == 0) {            /* a colour no other car has */
            mgr_03_recolor(G, SCREEN_VIEW, 0, row, 0x9a, 0x32, 0xb, (u8)W((u16)(col * 4 + 0x1862)));
            mgr_03_recolor(G, SCREEN_VIEW, 0, row, 0x9a, 0x32, 3, (u8)W((u16)(col * 4 + 0x1864)));
        }
        used[col] = 1;
        s16 y = (s16)(row + 0xb);
        if (r & 4) f_c059_text_transparent(STR(0x1821), 0x100, y, 0xf);   /* "(Tracking)" */
        y = (s16)(y + 9);
        ds_strcpy(MSGBUF, 0x182c);                       /* "" */
        ds_strcat(MSGBUF, f_e190_itoa((s16)((r & 3) * 0x14 + 0x28), NUMBUF, 10));
        ds_strcat(MSGBUF, 0x182d);                       /* " mph" */
        f_c059_text_transparent(STR(MSGBUF), 0x100, y, 0xf);
        y = (s16)(y + 9);
        ds_strcpy(MSGBUF, (r & 8) ? 0x1832 : 0x183c);    /* "Excellent" / "Fair" handling */
        f_c059_text_transparent(STR(MSGBUF), 0x100, y, 0xf);
        y = (s16)(y + 9);
        static const u16 consp[4] = {0x1841, 0x1845, 0x184e, 0x1853};   /* Low Moderate High Extreme */
        ds_strcpy(MSGBUF, consp[(r & 0x30) >> 4]);
        f_c059_text_transparent(STR(MSGBUF), 0x100, y, 0xf);
    }
    f_9b17_flush();
    /* GFX#27(0x16E4, 0x16E4): EGA palette, nothing on MCGA */
    s16 taken = -1;
    for (s16 i = 1; i < 3; i++) {
        s16 e = taken == 0;
        if (W(CGA) == 0) select_mark(e, 1);
        else f_984c_frame(0, (s16)(e * 0x32 + 9), 0x13f, 0x25, 0xf);
        s16 chosen = 0;
        do {
            while (misc0_no_key() != 0) {
                if (W(CGA) == 0) select_mark(e, 0);
                else f_984c_frame(0, (s16)(e * 0x32 + 9), 0x13f, 0x25, 0);
                f_c082_delay(10);
                if (W(CGA) == 0) select_mark(e, 1);
                else f_984c_frame(0, (s16)(e * 0x32 + 9), 0x13f, 0x25, 0xf);
                f_c082_delay(10);
            }
            if (W(CGA) == 0) select_mark(e, 0);
            else f_984c_frame(0, (s16)(e * 0x32 + 9), 0x13f, 0x25, 4);
            s16 key = f_99b8_get_key();
            if (key == 0xd || key == 0x20) chosen = 1;
            else if ((u16)key == 0x4800) { if (e > 0) e--; }
            else if ((u16)key == 0x5000 && e < 3) e++;
            if (e == taken) {
                if (((u16)key == 0x5000 && e < 3) || e == 0) e++;
                else e--;
            }
            if (W(CGA) == 0) select_mark(e, 1);
            else f_984c_frame(0, (s16)(e * 0x32 + 9), 0x13f, 0x25, 0xf);
        } while (!chosen);
        CSW(i, CTYPE, type[e]);
        taken = e;
        ds_strcpy(MSGBUF, 0x185b);                       /* "Car #" */
        ds_strcat(MSGBUF, f_e190_itoa(i, NUMBUF, 10));
        f_c059_text_transparent(STR(MSGBUF), 0x9a, (s16)(e * 0x32 + 9), 0xf);
    }
    c_0467_sound(1);
}

/* 10DF:3190 - is (x, y) at one of the city's sites (in the city's list,
 * DS:457E bits)? The block's +E and DS:69D2 get it. The distance is not
 * set for sites not in the list: the original compares what the stack
 * holds there, the return offset 3C6B of FUN_3C60's last MISC#1 call
 * (it is always called from FUN_0DC6 right after reading a key). */
static s16 c_3190_at_site(s16 x, s16 y) {
    s16 dist = 0x3c6b;
    s16 i;
    for (i = 1;; i++) {
        if (i > 0xf) return 0;
        if (UW((u16)(W(CITYNO) * 0x22 + 0x457e)) & (1 << i)) {
            s16 ey = f_e8b2_abs((s16)(y - W(SITEY(i))));
            dist = (s16)(f_e8b2_abs((s16)(x - W(SITEX(i)))) + ey);
        }
        if (dist < 7) break;
    }
    if (W(FROMDATA) != 0) {
        ENV[0xe] = (u8)i;
        SW(DEST, (s16)(s8)(u8)i);
    }
    return 1;
}

/* a new direction at random, not back if it can be helped */
static s16 random_way(s16 c, s16 gx, s16 gy) {
    s16 a;
    s16 k = 0;
    do {
        do a = f_c169_random(4); while (c_1ede_road(gx, gy, a) == 0);
    } while ((u16)((CW(c, CDIR) + 2) & 3) == (u16)a && ++k < 9);
    return a;
}

/* where the suspect was seen heading: two steps on from him */
static void aim_at_suspect(void) {
    s16 d = CW(0, CDIR);
    SW(AIMX, (s16)(DXT(d) * 2 + CW(0, CX)));
    SW(AIMY, (s16)(DYT(d) * 2 + CW(0, CY)));
}

/* 10DF:0DC6 - a frame: a key, then each car moves; at a crossing the
 * suspect (and the pursuers) choose their way, the player's cars take the
 * turn asked for or follow; then the close-up and the dashboard */
static void c_0dc6_frame(void) {
    if (W(MODE) != 2 && W(TICK) == 0x20) {             /* the player's cars start */
        CSW(2, CGEAR, 2);
        CSW(1, CGEAR, 2);
        c_0467_sound(0x16);
        SW(SNDARG, CW(W(CUR), CGEAR));
        c_0467_sound(0x1b);
        c_0467_sound(0x1a);
        f_9b17_flush();
    }
    if (misc0_no_key() == 0 && W(TICK) >= 0x21) {
        s16 key = f_99b8_get_key();
        s16 c = W(CUR);
        bool engine = false;                            /* the gear changed: the engine sound */
        switch ((u16)key) {
        case 0x73: SW(SPEED, 0); break;                 /* s d f: game speed */
        case 0x64: SW(SPEED, 1); break;
        case 0x66: SW(SPEED, 2); break;
        case 0x3d:                                      /* = : up a gear */
            if (CW(c, CGEAR) == 0) c_0467_sound(0x16);
            else if ((u16)((B(CAR(c, CTYPE)) + 2) & 3) > (u16)CW(c, CGEAR)) c_0467_sound(0x18);
            CSW(c, CGEAR, f_c182_clamp((s16)(CW(c, CGEAR) + 1), 0, (s16)((CW(c, CTYPE) & 3) + 2)));
            if (W(MODE) == 2 && CW(c, CGEAR) > 2) CSW(c, CGEAR, 2);
            engine = true;
            break;
        case 0x2d:                                      /* - : down a gear */
            if (CW(c, CGEAR) != 0) c_0467_sound(0x19);
            CSW(c, CGEAR, f_c182_clamp((s16)(CW(c, CGEAR) - 1), 0, 3));
            engine = true;
            break;
        case 0x20:                                      /* space: the other car */
            if (W(MODE) != 2) {
                SW(CUR, (s16)(W(CUR) + 1));
                if (W(CUR) > 2) SW(CUR, 1);
                SW(FRAME, (s16)((W(FRAME) + 4) & 7));
            }
            engine = true;
            break;
        case 0x1b:                                      /* Esc: give up (not when pursued) */
            if (W(MODE) != 2) { SW(DONE, 1); return; }
            break;
        case 0x61: case 0x3b00:                         /* a, F1: arrest, face to face */
            if (W(CLOSE) != 0) { SW(RESULT, 2); SW(DONE, 1); return; }
            /* fall through */
        case 0x65: case 0x3c00:                         /* e, F2: the suspect at a site */
            if (c_3190_at_site(CW(0, CX), CW(0, CY)) != 0) { SW(DONE, 1); SW(RESULT, 0); }
            break;
        case 0x1000:                                    /* Alt-Q */
            if (f_8f74_dialog(0x1872, 0xca, 4) == 1) {   /* "Are you sure..." */
                c_044e_quit(1);
                chase_exit();                           /* FUN_4A12 exit() */
            }
            break;
        case 0x1900:                                    /* Alt-P: pause */
            c_0467_sound(0x25);
            f_99b8_get_key();
            c_0467_sound(0x26);
            break;
        case 0x1f00:                                    /* Alt-S: sound */
            if (B(FLAGS) & 4) c_0467_sound(0);
            SB(FLAGS, (u8)(B(FLAGS) ^ 4));
            break;
        case 0x4400: CSW(c, CF6, 1); break;             /* F10: autopilot */
        case 0x4800: CSW(c, CTURN, 0); CSW(c, CF6, 0); break;
        case 0x4b00: CSW(c, CTURN, 3); CSW(c, CF6, 0); break;
        case 0x4d00: CSW(c, CTURN, 1); CSW(c, CF6, 0); break;
        case 0x5000: CSW(c, CTURN, 2); CSW(c, CF6, 0); break;
        default: break;
        }
        if (engine) {
            SW(SNDARG, CW(W(CUR), CGEAR));
            c_0467_sound(W(CUR) == 1 ? 0x1a : 0x1b);
        }
        c = W(CUR);
        if ((u16)((CW(c, CDIR) + 2) & 3) == (u16)CW(c, CTURN)) {   /* turning back */
            if (B(CAR(c, CTYPE)) & 8) {                 /* only good handling can */
                c_0467_sound(0x17);
                CSW(c, CDIR, CW(c, CTURN));
            }
            CSW(c, CTURN, -1);
        }
    }
    SW(CLOSE, 0);
    for (s16 c = 0; c < 3; c++) {
        bool ghost = W(MODE) == 2 ? c != 0 : c == 0;    /* known where last seen */
        if (ghost) c_1f80_mark(CW(c, CLX), CW(c, CLY), 5);
        else c_1f80_mark(CW(c, CX), CW(c, CY), 5);
        bool moved = false;
        if (W((u16)(CW(c, CGEAR) * 2 + 0x17b0)) & (1 << (W(TICK) % 6))) {
            s16 d = CW(c, CDIR);
            CSW(c, CX, CW(c, CX) + DXT(d));
            CSW(c, CY, CW(c, CY) + DYT(d));
            moved = true;
            if (!ghost && CW(c, CX) == CW(c, CLX) && CW(c, CY) == CW(c, CLY)) CSW(c, CLX, -1);
            if (c == W(CUR)) SW(FRAME, (s16)((W(FRAME) + 1) & 7));
        }
        if (ghost) {
            SW(ATTENTION, (s16)(CW(c, CHEAT) / W(SCALE)));
            if (CW(c, CF6) != 0 || W(SHOWALL) != 0) {
                CSW(c, CLX, CW(c, CX));
                CSW(c, CLY, CW(c, CY));
                CSW(c, CTURN, CW(c, CDIR));
            }
            if (W(MODE) != 2 || CW(c, CF6) != 0) c_1f80_mark(CW(c, CLX), CW(c, CLY), CW(c, CF6) == 0 ? 7 : 0xd);
            CSW(c, CF6, 0);
            if (W(ARREST) != 0) {
                SW(ARREST, (s16)(W(ARREST) - 1));
                if (W(ARREST) == 0) SW(DONE, 1);
            }
            if (W(MODE) != 2 && CW(c, CX) == W(DESTX) && CW(c, CY) == W(DESTY) && W(ARREST) == 0) {
                CSW(c, CGEAR, 0);                       /* the suspect is home */
                SW(ARREST, (s16)(0x100 - W(LEVEL) * 0x40));
            }
        } else if (c != W(CUR) || (B(TICK) & 2) != 0) {
            c_1f80_mark(CW(c, CX), CW(c, CY), 10);
        }
        s16 seen = c_1ceb_sight(c);
        if (c == 0 || seen == 0) {
            if (c != 0 && CW(c, CHEAT) > 0) CSW(c, CHEAT, CW(c, CHEAT) - 1);
            if (c != 0 && W(MODE) == 2) {               /* the pursuers' speed */
                CSW(c, CGEAR, 3);
                if (W(LEVEL) == 0) CSW(c, CGEAR, (W(TICK) & (0x10 << c)) == 0 ? 3 : 2);
                if (W(LEVEL) == 3) CSW(c, CGEAR, (W(TICK) & (0x10 << c)) == 0 ? 4 : 3);
                s16 ey = f_e8b2_abs((s16)(CW(0, CY) - CW(c, CY)));
                s16 ex = f_e8b2_abs((s16)(CW(0, CX) - CW(c, CX)));
                if (ex + ey <= (s16)((5 - W(LEVEL)) * 0x20) / 2) {
                    CSW(c, CLX, CW(c, CX));
                    CSW(c, CLY, CW(c, CY));
                    CSW(c, CF6, 1);
                }
            }
        } else {
            if (W(MODE) != 2) {
                if (CW(c, CGEAR) != 0) {                /* attention drawn */
                    CSW(c, CHEAT, CW(c, CHEAT) + 1);
                    if (seen < 0x21) CSW(c, CHEAT, CW(c, CHEAT) + 1);
                    if (CW(c, CGEAR) > 2) CSW(c, CHEAT, CW(c, CHEAT) + 1);
                    CSW(c, CHEAT, CW(c, CHEAT) + (((B(CAR(c, CTYPE)) & 0x30) >> 4) - 1));
                }
                CSW(0, CF6, 1);
                if (CW(c, CHEAT) > W(SCALE) * 2) {
                    CSW(0, CHEAT, CW(0, CHEAT) + 1);
                    if (W(SCALE) / 2 < CW(0, CHEAT) && W(ARREST) == 0) CSW(0, CGEAR, 3);
                    if (W(SCALE) < CW(0, CHEAT) && W(ARREST) == 0) CSW(0, CGEAR, 4);
                }
                if (W(ARREST) != 0 && W(MODE) != 2) {
                    SW(RESULT, 1);
                    SW(0x4784, (s16)(W(0x4784) + 1));
                    if (W(0x4784) > 0x10) SW(DONE, 1);
                }
            }
            if (W(MODE) != 2 && W(ARREST) == 0 && CW(0, CGEAR) < CW(c, CGEAR)) CSW(0, CGEAR, CW(c, CGEAR));
            if ((u16)((CW(0, CDIR) + 2) & 3) == (u16)CW(c, CDIR)) {
                s16 ey = f_e8b2_abs((s16)(CW(c, CY) - CW(0, CY)));
                s16 ex = f_e8b2_abs((s16)(CW(c, CX) - CW(0, CX)));
                if (ex + ey < 9) {
                    SW(CLOSE, 1);
                    if (W(MODE) == 2) { SW(DONE, 1); SW(RESULT, 1); }
                }
            }
            if (W(MODE) == 2) {
                CSW(c, CLX, CW(c, CX));
                CSW(c, CLY, CW(c, CY));
                CSW(c, CF6, 1);
                CSW(c, CGEAR, f_c182_clamp((s16)((W(TICK) >> 3) - c), 0, seen < 0x20 ? 2 : 3));
            }
        }
        if (!(moved && CW(c, CX) % 0x20 == 0 && CW(c, CY) % 0x20 == 0)) continue;
        /* at a crossing (FUN_248C: nothing) */
        s16 gx = (s16)(CW(c, CX) / 32), gy = (s16)(CW(c, CY) / 32);
        s16 a;
        if (c == 0) {
            if (W(MODE) == 2) {                         /* the player, pursued */
                if (CW(0, CTURN) != -1 && c_1ede_road(gx, gy, CW(0, CTURN)) != 0) {
                    if (W(CUR) == 0 && CW(0, CDIR) != CW(0, CTURN)) c_29d8_turn(CW(0, CDIR), CW(0, CTURN));
                    CSW(0, CDIR, CW(0, CTURN));
                    CSW(0, CTURN, -1);
                }
                if (c_1ede_road(gx, gy, CW(0, CDIR)) == 0) {
                    a = random_way(0, gx, gy);
                    if (W(CUR) == 0) c_29d8_turn(CW(0, CDIR), a);
                    CSW(0, CDIR, a);
                }
            } else {                                    /* the suspect heads for his destination */
                if (W(ARREST) == 0) CSW(0, CGEAR, 2);
                s16 tx = W(DESTX), x = CW(0, CX), ty = W(DESTY), y = CW(0, CY);
                s16 ddx = (s16)(tx - x), ddy = (s16)(ty - y);
                s16 r = f_c169_random(2);
                if ((r == 0 && ty != y) || tx == x) {
                    a = ddy < 1 ? 0 : 2;
                    if (c_1ede_road(gx, gy, a) == 0) a = ddx < 1 ? 3 : 1;
                } else {
                    a = ddx < 1 ? 3 : 1;
                    if (c_1ede_road(gx, gy, a) == 0) a = ddy < 1 ? 0 : 2;
                }
                if (f_c169_random((s16)(W(SCALE) << 2)) < CW(0, CHEAT)) a = f_c169_random(4);   /* shaking them off */
                s16 k = 0;
                while (c_1ede_road(gx, gy, a) == 0 || ((u16)((CW(0, CDIR) + 2) & 3) == (u16)a && ++k < 9))
                    a = f_c169_random(4);
                CSW(0, CDIR, a);
                for (s16 m = 1; m < 3; m++)
                    if (c_1ceb_sight(m) != 0) aim_at_suspect();
            }
            continue;
        }
        if (W(MODE) == 2) {                             /* a pursuer closes in */
            s16 ex = (s16)(CW(0, CX) - CW(c, CX)), ey = (s16)(CW(0, CY) - CW(c, CY));
            s16 ahead = 0, side = 0;                    /* in the player's frame */
            switch (CW(0, CDIR)) {
            case 0: ahead = (s16)-ey; side = ex; break;
            case 1: ahead = ex; side = ey; break;
            case 2: ahead = ey; side = (s16)-ex; break;
            case 3: ahead = (s16)-ex; side = (s16)-ey; break;
            }
            s16 pd = CW(0, CDIR);
            if (side == 0) {
                u16 t = UW(0x42cc);
                SW(0x42cc, (s16)(t + 1));
                a = (s16)(((t & 1) * 2 + pd - 1) & 3);
                if ((u16)((CW(c, CDIR) + 2) & 3) == (u16)a || c_1ede_road(gx, gy, a) == 0) a = pd;
                if (c_1ede_road((s16)(DXT(a) + gx), (s16)(DYT(a) + gy), pd) == 0) a = pd;
                if (ahead < 0) a = (s16)((pd + 2) & 3);
                if (ahead > 0x20) a = pd;
            } else {
                s16 r = f_e8b2_abs(f_c169_random(side));
                if (-r < ahead) {
                    a = pd;
                    if ((u16)((CW(c, CDIR) + 2) & 3) == (u16)a || c_1ede_road(gx, gy, a) == 0)
                        a = (s16)((side < 1 ? pd - 1 : pd + 1) & 3);
                } else {
                    a = (s16)((side < 1 ? pd - 1 : pd + 1) & 3);
                    if ((u16)((CW(c, CDIR) + 2) & 3) == (u16)a || c_1ede_road(gx, gy, a) == 0) a = pd;
                }
            }
        } else {                                        /* the player's car */
            a = CW(c, CDIR);
            if (CW(c, CTURN) == -1) {
                if (CW(c, CF6) == 1) {                  /* autopilot: after the suspect */
                    s16 fx = (s16)(W(AIMX) - CW(c, CX));
                    s16 fy = (s16)(W(AIMY) - CW(c, CY));
                    if (B(CAR(c, CTYPE)) & 4) {         /* the tracker knows where he is */
                        if (!(c_2bb3_sign((s16)(CW(0, CX) - CW(c, CX))) == c_2bb3_sign(fx) &&
                              c_2bb3_sign((s16)(CW(0, CY) - CW(c, CY))) == c_2bb3_sign(fy))) {
                            fx = (s16)(c_2bb3_sign((s16)(CW(0, CX) - CW(c, CX))) << 2);
                            s16 r = f_c169_random(2);
                            fy = (s16)(c_2bb3_sign((s16)(CW(0, CY) - CW(c, CY))) * 4 - r * 2 + 1);
                        }
                    }
                    if (fx != 0 || fy != 0) {
                        if (f_e8b2_abs(fy) < f_e8b2_abs(fx)) a = fx < 1 ? 3 : 1;
                        else a = fy < 1 ? 0 : 2;
                        if ((u16)((CW(c, CDIR) + 2) & 3) == (u16)a || c_1ede_road(gx, gy, a) == 0) {
                            if (f_e8b2_abs(fy) < f_e8b2_abs(fx)) a = fy < 1 ? 0 : 2;
                            else a = fx < 1 ? 3 : 1;
                        }
                        if ((u16)((CW(c, CDIR) + 2) & 3) == (u16)a) a = CW(c, CDIR);
                    }
                }
            } else if (c_1ede_road(gx, gy, CW(c, CTURN)) != 0) {
                a = CW(c, CTURN);
                CSW(c, CTURN, -1);
            }
            if (c_1ceb_sight(c) != 0) aim_at_suspect();
        }
        if (c_1ede_road(gx, gy, a) == 0 || (u16)((CW(c, CDIR) + 2) & 3) == (u16)a)
            a = random_way(c, gx, gy);
        else if (c == W(CUR))
            c_29d8_turn(CW(c, CDIR), a);
        CSW(c, CDIR, a);
    }
    if (W(MODE) != 2 && CW(0, CF6) == 0 && W(SCALE) * 2 < CW(0, CHEAT) && W(ARREST) == 0)
        SW(DONE, 2);                                    /* he noticed */
    c_2012_closeup(W(CUR), 200, 100);
    c_2496_dashboard();
}

/* 10DF:001C - main */
static void c_001c_main(void) {
    u8 *env = ENV;
    c_04a4_load();                                      /* "env.sve" */
    switch (env[ENV_STATE]) {
    case 3: case 0xe: SW(MODE, 0); break;
    case 5: SW(MODE, 1); break;
    case 6: SW(MODE, 2); break;
    default: break;
    }
    u8 sex = env[10];
    env[ENV_STATE] = 0xff;
    env[0xd] = 1;
    SW(SPEED, (s16)((W(0x647e) >> 10) & 3));
    SW(LEVEL, f_c182_clamp((s16)(W(LEVEL) - ((W(0x647e) >> 2) & 3) + 1), 0, 3));
    SW(SUSPICION, ENVW(0x48));
    u16 hour = (u16)(((u32)UW(CLOCK) / 60) % 24);
    SW(NIGHT, hour < 8 || hour > 0x13);
    SB(GLETTER, env[0x44]);
    SW(CGA, B(GLETTER) == 'C');
    /* FUN_1000_052D x3: the overlays are bound already */
    u16 seg = mgr_00_alloc_page(G, 3);
    SW(0x178c, (s16)seg);
    mgr_24_set_page(G, 3, seg);
    SCREEN_VIEW->font = 1;
    SCREEN_VIEW->bg = 0xf;
    mgr_17_pool_init(G);
    f_c31a_load_pic(3, 0x74);                           /* "chase.pic" */
    for (s16 i = 0; i < 0x10; i++) {
        u16 r = (u16)(i * 8);
        SW((u16)(0x5c12 + 2 * i),
           (s16)mgr_02_grab_sprite(G, 3, W(0x170c + r), W(0x170e + r), (s16)(W(0x1710 + r) - W(0x170c + r) + 1),
                                   (s16)(W(0x1712 + r) - W(0x170e + r) + 1)));
    }
    mgr_07_pool_shrink(G);
    f_c31a_load_pic(2, 0x7e);                           /* "street.pic" */
    SW(FROMDATA, 1);
    c_42c0_seed();
    mgr_26_apply_block(G, F->ds + 0x16fa);
    if (W(MODE) != 2) c_0842_cars();
    SCREEN_VIEW->font = 2;
    /* FUN_2C50: nothing */
    c_2c51_city();
    c_0708_start();
    do {
        c_0dc6_frame();
        SW(TICK, (s16)(W(TICK) + 1));
        f_c082_delay(W(SPEED) == 1 ? 4 : W(SPEED) == 0 ? 8 : 0);
    } while (W(DONE) == 0);
    c_0467_sound(0);
    if (W(RESULT) == 0) {
        if (W(MODE) == 0) {
            if (W(DONE) == 2) {                         /* "He turns the corner and dashes into a crowded restaurant." */
                ds_strcpy(MSGBUF, (sex & 1) ? 0xd5 : 0xd8);
                ds_strcat(MSGBUF, 0xdc);
                ds_strcat(MSGBUF, 0x115);
            } else {
                ds_strcpy(MSGBUF, 0x89);                /* "We've totally lost track of this guy..." */
            }
        }
        if (W(MODE) == 2) ds_strcpy(MSGBUF, 0x146);     /* "You dash into the building..." */
    }
    if (W(RESULT) == 1) {
        if (W(MODE) == 0) {                             /* "He pulls over and walks into a building..." */
            ds_strcpy(MSGBUF, (sex & 1) ? 0x182 : 0x185);
            ds_strcat(MSGBUF, 0x189);
        }
        if (W(MODE) == 2) ds_strcpy(MSGBUF, 0x1cc);     /* "Your pursuers run you off the road!" */
    }
    if (W(RESULT) == 2) {                               /* "You run his car off the road and make the arrest!" */
        ds_strcpy(MSGBUF, 0x1f1);
        ds_strcat(MSGBUF, (sex & 1) ? 0x1fa : 0x1fe);
        ds_strcat(MSGBUF, 0x202);
    }
    mgr_26_apply_block(G, F->ds + 0x178e);
    SCREEN_VIEW->font = 1;
    f_8f74_dialog(MSGBUF, 100, 0x50);
    env[9] = B(RESULT);
    env[10] = (u8)f_c182_clamp((s16)(W(ATTENTION) * 0x19), 0, 100);
    env[ENV_STATE] = (B(FLAGS) & 0x20) ? 0x11 : 0;       /* practice: back to FINAL; else GAME */
    env[0xd] = 1;
    env[0xf] = (u8)(W(TICK) / 60);
    u16 v = (u16)((UW(0x647e) & 0xf7ff) | (u16)(W(SPEED) << 10));
    SW(0x647e, (s16)v);
    ENVSW(0x4e, (s16)v);
    /* FUN_57DA: DOS frees the sprites' memory; FUN_044E(0): nothing */
    mgr_08_free_page(G, 3);
    f_aaa0_disk_check((B(FLAGS) & 0x20) ? 1 : 2, 1);
}

/* ------------------------------------------------------------ running */
static bool chase_load(CaProg *g, CaMachine *mc) {
    memset(g, 0, sizeof *g);
    CaExe exe;
    if (!ca_exe_load("CHASE.EXE", &exe)) return false;
    if (exe.image_len != CHASE_IMAGE_LEN || ca_crc32(0, exe.image, exe.image_len) != CHASE_IMAGE_CRC) {
        ca_set_error("CHASE.EXE is not the build this port supports");
        ca_exe_free(&exe);
        return false;
    }
    g->ds = calloc(1, 0x10000);
    memcpy(g->ds, exe.image + CHASE_DGROUP, exe.image_len - CHASE_DGROUP);
    ca_exe_free(&exe);
    g->name = "CHASE.EXE";
    g->mc = mc;
    g->g = mc->gfx;
    g->map = chase_dsmap;
    g->nmap = chase_ndsmap;
    return true;
}

static void chase_free(CaProg *g) {
    if (g->have_cat) ca_cat_close(&g->cat);
    prog_anim_release(g);
    free(g->ds);
    memset(g, 0, sizeof *g);
}

int chase_run(CaMachine *mc) {
    static CaProg chase;             /* static: survives longjmp unchanged */
    if (!chase_load(&chase, mc)) return -1;
    CaProg *save = P;
    P = &chase;
    mc->dgroup = chase.ds;
    if (setjmp(chase.exit_jb) == 0) c_001c_main();
    mc->dgroup = NULL;
    int next = mc->env[ENV_STATE];
    bool todo = chase.not_ported;
    P = save;
    chase_free(&chase);
    return todo ? -2 : next;
}
