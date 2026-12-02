/* TAC.EXE: the room on the screen - the people, shots, grenades and traps
 * (10E8:1B32, 225D, 26B0, 2553). */
#include "tac_int.h"

#define SPX(a)  ((u16)(0x42e6 + 2 * (a)))   /* person a's sprite on the screen (-1 none) */
#define SPY(a)  ((u16)(0x42f8 + 2 * (a)))
#define DOTX(a) ((u16)(0x42c2 + 2 * (a)))   /* his dot on the floor plan */
#define DOTY(a) ((u16)(0x42d4 + 2 * (a)))
#define PANEL   VIEWP(0x6e8)                /* the player's pictures (page 2, rows A0-C7) */

/* 10E8:2553 - a grenade of type 0-2 (+0x80 the guards') thrown from (x, y)
 * towards dir, flying range x 10 frames; range -1 a trap (the dialog:
 * remote control, set off with F8, or booby trap, by a guard near it) */
void c_2553_throw(s16 x, s16 y, s16 dir, s16 range, s16 type) {
    for (s16 k = 0; k < 0x10; k++) {
        if (W(MIS(k, 8)) != -1) continue;
        if (!(type & 0x80) && range != -1) {           /* from his right hand */
            s16 d = (s16)(((dir + 2) & 7) + 1);
            x = (s16)(x + PDX(d));
            y = (s16)(y + PDY(d));
        }
        SW(MIS(k, 0), x);
        SW(MIS(k, 2), y);
        SW(MIS(k, 4), dir);
        SW(MIS(k, 8), type);
        if (range == -1) {
            c_44a1_save_screen();
            tac_numlock(false);
            ds_strcpy(MSGBUF, 0x1c91);                 /* "Set trap\n Cancel\n Remote Control\n Booby Trap\n" */
            s16 r = c_34c0_dialog(MSGBUF, 0x1e, 0x32);
            tac_numlock(true);
            if (r > 0) {
                c_0662_sound(0xb);
                SW((u16)(type * 2 + 0xb94c), (s16)(W((u16)(type * 2 + 0xb94c)) - 1));
            }
            if (r == 0) SW(MIS(k, 8), -1);
            else if (r == 1) SW(MIS(k, 6), -9999);
            else if (r == 2) SW(MIS(k, 6), -9998);
            c_44c2_restore_screen();
            if (r == 1 || r == 2) c_540c_plan(0xb4, 100);
        } else {
            SW(MIS(k, 6), (s16)(range * 10));
            c_0662_sound(0xc);
        }
        break;
    }
    if (!(type & 0x80)) c_7e72_kit();
}

/* 10E8:225D - a shot. i 0: the player at the nearest guard in front of him;
 * i > 0: guard i at the player. fire 0 only shows the chance (the sight at
 * the top left); 1 fires: a hit marks the target (+0 bit 2) */
void c_225d_shot(s16 i, s16 fire) {
    s16 t, d = 0, chance = 0;
    if (i != 0) {
        t = c_757f_sees(i) ? 0 : -1;
    } else {
        if (W(0x96f6) == 0) return;                    /* the clip is empty */
        if (fire) {
            SW(0x96f6, (s16)(W(0x96f6) - 1));
            c_7e72_kit();
            SW(0xcf44, 1);
        }
        t = -1;
        s16 best = 9999;
        for (s16 g = 1; g <= 8; g++) {
            if (!(B(MAN(g, 0)) & 0x80) || W(MAN(g, 0x12)) != W(0xbdde) || W(MAN(g, 0x1a)) > 999) continue;
            s16 dx = (s16)(W(MAN(g, 2)) - W(0xbb72)), dy = (s16)(W(MAN(g, 4)) - W(0xbb7c));
            s16 s = c_78b2_sector(dx, dy);
            if (s != W(0x1c42) && (s16)(((W(0x1c42) - 2) & 7) + 1) != s) continue;
            if (!c_757f_sees(g)) continue;
            d = c_5ab6_distance(dx, dy);
            if (d < best) { t = g; best = d; }
        }
    }
    if (t == -1) {
        if (fire) c_0662_sound(0x22);
    } else {
        d = c_5ab6_distance((s16)(W(MAN(i, 2)) - W(MAN(t, 2))), (s16)(W(MAN(i, 4)) - W(MAN(t, 4))));
        if (t == 0) {
            SW(0xcbb8, (s16)(W(0xcbb8) + 1));
            c_6cb1_alarm(W(0xbdde), 0xf0);
            chance = (s16)(W(MAN(i, 0x16)) / (5 - W(LEVEL)));
            if (W(0xb90e) != 1) chance++;
            if (W(LEVEL) == 0) chance = 1;
        } else {
            chance = (s16)(W(MAN(t, 0x18)) / 2);
            if (B(EQUIP) & 2) chance++;                /* the UZI */
            if (fire) SW(MAN(t, 0x18), 0);
        }
        chance = (s16)(chance + (1 - d / 0x30));
        if (fire) {
            if (t == 0) SW(MAN(i, 0x16), 0);
            if (f_c169_random(4) >= chance) {          /* missed */
                c_0662_sound(t == 0 ? 0x21 : (B(EQUIP) & 2) ? 6 : 0x22);
                c_6cb1_alarm(W(0xbdde), 0xf0);
                SW(0xa03a, (s16)(W(0xbb72) / 16));
                SW(0xa05c, (s16)(W(0xbb7c) / 16));
            } else {
                SB(MAN(t, 0), (u8)(B(MAN(t, 0)) | 2));
                c_0662_sound(t == 0 ? 3 : (B(EQUIP) & 2) ? 6 : 4);
            }
        }
    }
    if (fire) {                                        /* the flash */
        c_06f6_palette(3);
        f_c082_delay(1);
        c_06f6_palette(0);
    } else if (chance != 0) {
        u8 c = B((u16)(0x1c8c + f_c182_clamp(chance, 0, 4)));
        mgr_31_sprite(G, SCREEN_VIEW, 4, 1, UW(0xa058));
        mgr_03_recolor(G, SCREEN_VIEW, 4, 1, 0x10, 0x10, 1, c);
    }
}

/* 10E8:26B0 - the grenades: flying (a dot in the room and on the plan,
 * back off walls and shut doors), going off (boom: 0 only moves them):
 * 0 hurts, 1 gas in the room, 2 stuns (all of it in one go) */
void c_26b0_missiles(s16 boom) {
    for (s16 k = 0; k < 0x10; k++) {
        if (W(MIS(k, 8)) == -1) continue;
        s16 sx = (s16)(W(MIS(k, 0)) - (s8)B(ROOM(W(0xbdde), 0)) * 16 + W(0xc5fa));
        s16 sy = (s16)(W(MIS(k, 2)) - (s8)B(ROOM(W(0xbdde), 1)) * 16 + W(0xc602));
        s16 type = (s16)(W(MIS(k, 8)) & 0x7f);
        s16 room = (s8)B((u16)(RID + (W(MIS(k, 0)) / 16) * 0x20 + W(MIS(k, 2)) / 16));
        s16 vis = room == W(0xbdde) && W(MIS(k, 6)) >= -0x3f;
        if (W(0xa8e8) != 0 && !(B(MIS(k, 8)) & 0x80)) vis = 0;
        s16 t = W(MIS(k, 6));
        if (t < 0 && t > -9998 && boom) {
            do {
                if (vis) {
                    c_5b0d_sprite((s16)((W(MIS(k, 6)) & 7) + 0xa8), (s16)(sx - 8), (s16)(sy - 8));
                    if (type == 0) c_5b0d_sprite((s16)((W(MIS(k, 6)) & 3) + 0xa0), (s16)(sx - 8), (s16)(sy - 8));
                    if (type == 2 || W(MIS(k, 6)) == -0x3f) {
                        c_06f6_palette(2);
                        c_06f6_palette(1);
                        SW(0x8dd8, 1);
                    }
                }
                if (W(MIS(k, 6)) == -0x3f) {           /* the bang */
                    SW(MIS(k, 6), W(MIS(k, 8)) == 1 ? -16 : -8);
                    c_540c_plan(0xb4, 100);
                    if (type != 1) c_0662_sound(room == W(0xbdde) ? 7 : 8);
                    if (type != 1 && !(B(MIS(k, 8)) & 0x80)) {
                        c_6cb1_alarm(room, 0xf0);
                        SW(0xcbb8, (s16)(W(0xcbb8) + 1));
                    }
                    if (room != W(0xbdde)) {
                        c_06f6_palette(4);
                        c_06f6_palette(1);
                        SW(0x8dd8, 1);
                    }
                    for (s16 j = 0; j <= 8; j++) {
                        if (W(MAN(j, 0x12)) != room || !(B(MAN(j, 0)) & 0x80)) continue;
                        s16 d = c_5ab6_distance((s16)(W(MAN(j, 2)) - W(MIS(k, 0))), (s16)(W(MAN(j, 4)) - W(MIS(k, 2))));
                        if (j == 0) d = (s16)((s16)(d * 4) / (W(LEVEL) + 2));
                        else d = (s16)((s16)(d * (W(LEVEL) + 2)) / 4);
                        s16 cover = (B(MAN(j, 0)) & 4) ? 2 : 1;
                        cover = (s16)(cover + 2 - c_7615_line(W(MIS(k, 0)), W(MIS(k, 2)), W(MAN(j, 2)), W(MAN(j, 4))));
                        if (type == 0 && 0x28 / cover > d) {
                            if (j != 0) c_2c8d_down(j);
                            else {
                                SW(0xcbac, (s16)(W(0xcbac) + 1));
                                c_7e72_kit();
                            }
                        }
                        if (type == 2) SW(MAN(j, 0x1a), f_c182_clamp(W(MAN(j, 0x1a)), (s16)((0xa0 - d) / cover), 999));
                    }
                }
                SW(MIS(k, 6), (s16)(W(MIS(k, 6)) + 1));
                if (W(MIS(k, 6)) == 0) {               /* over */
                    if (vis) mgr_19_copy_rect(G, PAGE1_VIEW, (s16)(sx - 8), (s16)(sy - 8), 0xf, 0xf, SCREEN_VIEW, (s16)(sx - 8), (s16)(sy - 8));
                    if (type == 1) {
                        SB(ROOM(room, 8), (u8)(B(ROOM(room, 8)) | 0x10));
                        c_540c_plan(0xb4, 100);
                    }
                    SW(MIS(k, 8), -1);
                }
            } while (W(MIS(k, 8)) == 2 && W(MIS(k, 6)) > -0x3f);
        }
        if (W(MIS(k, 6)) > 0) {                        /* flying */
            if (vis) mgr_19_copy_rect(G, PAGE1_VIEW, sx, sy, 1, 1, SCREEN_VIEW, sx, sy);
            s16 px = (s16)((s16)(W(MIS(k, 0)) * 3) / 16 + 0xb4), py = (s16)((s16)(W(MIS(k, 2)) * 3) / 16 + 100);
            mgr_19_copy_rect(G, PAGE1_VIEW, px, py, 1, 1, SCREEN_VIEW, px, py);
            s16 f = W(MIS(k, 4));
            s16 nx = (s16)(PDX(f) + W(MIS(k, 0))), ny = (s16)(PDY(f) + W(MIS(k, 2)));
            s16 gx = (s16)(nx / 16), gy = (s16)(ny / 16);
            u8 tl = B((u16)(TILE + gx * 0x20 + gy));
            s16 door = (tl & 0x80) && (B(OBJ(tl & 0x3f, 4)) & 0x10);
            if ((s8)B((u16)(RID + gx * 0x20 + gy)) != room && !door) {
                SW(MIS(k, 6), 1);                      /* hit a wall: drops back */
                SW(MIS(k, 0), (s16)(W(MIS(k, 0)) - PDX(f) * 2));
                SW(MIS(k, 2), (s16)(W(MIS(k, 2)) - PDY(f) * 2));
            } else {
                SW(MIS(k, 0), nx);
                SW(MIS(k, 2), ny);
            }
            if (vis) {
                sx = (s16)(W(MIS(k, 0)) - (s8)B(ROOM(W(0xbdde), 0)) * 16 + W(0xc5fa));
                sy = (s16)(W(MIS(k, 2)) - (s8)B(ROOM(W(0xbdde), 1)) * 16 + W(0xc602));
                c_2c73_dot(sx, sy, 10);
            }
            px = (s16)((s16)(W(MIS(k, 0)) * 3) / 16 + 0xb4);
            py = (s16)((s16)(W(MIS(k, 2)) * 3) / 16 + 100);
            c_2c73_dot(px, py, 10);
            SW(MIS(k, 6), (s16)(W(MIS(k, 6)) - 1));
            if (W(MIS(k, 6)) == 0) SW(MIS(k, 6), -0x3f);
        }
    }
}

/* 10E8:1B32 - the people in the room: the old sprites off, the player
 * (first and, on top, last), the guards (shooting, down, out cold, out of
 * sight), his picture and the sight on the panel, the gas/jump bar, the
 * plan's dots (near ones, more with the motion detector), the hit ones
 * blinking, then the grenades and the shot of the turn */
void c_1b32_view(void) {
    for (s16 a = 0; a <= 8; a++)
        if (W(SPX(a)) != -1)
            mgr_19_copy_rect(G, PAGE1_VIEW, W(SPX(a)), W(SPY(a)), 0xf, 0xf, SCREEN_VIEW, W(SPX(a)), W(SPY(a)));
    if (W(0x1c8a) != 0)
        mgr_19_copy_rect(G, PAGE1_VIEW, W(0x4316), W(0x4318), 0xf, 0xf, SCREEN_VIEW, W(0x4316), W(0x4318));
    SW(0x1c8a, 0);
    s16 lim = (B(EQUIP) & 0x40) ? 3 : 1;               /* hits he takes (the vest) */
    for (s16 n = 9; n >= 0; n--) {
        s16 a = n == 9 ? 0 : n, frame;
        if (W(MAN(a, 0x12)) != W(0xbdde) || !(B(MAN(a, 0)) & 0x80)) {
            SW(SPX(a), -1);
            continue;
        }
        SW(SPX(a), (s16)(W(MAN(a, 2)) - (s8)B(ROOM(W(0xbdde), 0)) * 16 + W(0xc5fa) - 8));
        SW(SPY(a), (s16)(W(MAN(a, 4)) - (s8)B(ROOM(W(0xbdde), 1)) * 16 + W(0xc602) - 8));
        if (n == 9) {
            if (W(MAN(a, 0x10)) != 0 || lim < W(0xcbac) || W(0xa8e8) != 0) continue;
            frame = W(MAN(a, 0xa));
            if (W(MAN(a, 0x16)) != 0) frame = 4;
            if (B(MAN(a, 0)) & 4) frame = 7;
            c_5b0d_sprite((s16)(((B(0xbb60) & B(0x96f2) & 1) ? 9 : 0) + W(MAN(a, 0xc)) * 0x14 + frame - 0x14),
                          W(SPX(a)), W(SPY(a)));
            continue;
        }
        if (W(MAN(a, 0x10)) == 0) {
            frame = W(MAN(a, 0xa));
            if (W(MAN(a, 0x16)) != 0) frame = 4;
            if (B(MAN(a, 0)) & 4) frame = 7;
        } else {                                       /* shooting */
            if (a == 0) SW(0x96f2, 0);
            s16 old = W(MAN(a, 0x10));
            SW(MAN(a, 0x10), (s16)(old - 1));
            frame = (old & 2) == 2 ? 4 : 5;
            if ((B(MAN(a, 0x10)) & 3) == 1) {
                if (W(0x1c8a) == 0 && !(B(MAN(a, 0)) & 2) && W(MAN(a, 0x1a)) < 0x63) {
                    SW(0x4314, a);
                    SW(0x1c8a, 1);
                    s16 f = W(MAN(a, 0xc));
                    SW(0x4316, (s16)(SDX(f) * 6 + W(SPX(a))));
                    SW(0x4318, (s16)(SDY(f) * 6 + W(SPY(a))));
                    if (W(0x4314) != 0 || W(0x96f6) != 0)
                        c_5b0d_sprite((s16)(W(MAN(a, 0xc)) * 0x14 - 6), W(0x4316), W(0x4318));
                    if (W(0x4314) == 0 && W(0x96f6) == 0) c_0662_sound(5);   /* click */
                } else {
                    SW(MAN(a, 0x10), (s16)(W(MAN(a, 0x10)) + 1));
                }
            }
        }
        if (a == 0) {                                  /* the panel */
            if (W(0xa8e8) == 0) {
                s16 fr = (W(0xbb56) != 0 || frame != 0) ? frame : 9;
                mgr_19_copy_rect(G, PANEL, (s16)((fr + (W(0xbb60) & W(0x96f2) & 1)) * 0x18), 0xa0, 0x19, 0x28,
                                 SCREEN_VIEW, 0, 0);
            } else {                                   /* throwing */
                mgr_19_copy_rect(G, PANEL, (s16)((0xd - W(0xa8e8)) * 0x18), 0xa0, 0x19, 0x28, SCREEN_VIEW, 0, 0);
                SW(0xa8e8, (s16)(W(0xa8e8) - 1));
                frame = (s16)(0x13 - W(0xa8e8));
                SW(0x96f2, 0);
            }
            c_225d_shot(0, 0);
            if (W(0xc88a) >= 0x42 || (W(0x91ec) != 0 && W(0x91ec) < 6)) {
                s16 h = f_c182_clamp((s16)((W(0xc88a) - 0x40) / 2), W(0x91ec), 0x26);
                f1000_0602_fill(SCREEN_VIEW, 1, (s16)(0x27 - h), 0x17, h, 7);
            }
            if (W(0x1c8a) != 0 && W(0x4314) == 0 && W(0x96f6) != 0) c_5b0d_sprite(0x36, 10, 1);
        }
        if (a == 0 && lim < W(0xcbac)) {               /* the player down */
            c_5b0d_sprite(0xa6, W(SPX(a)), W(SPY(a)));
            continue;
        }
        if (a != 0 && W(MAN(a, 0x1a)) > 0x20) {        /* out cold */
            c_5b0d_sprite((s16)((SDY(W(MAN(a, 0xc))) == -1 ? 4 : 5) + 0xa0), W(SPX(a)), W(SPY(a)));
            continue;
        }
        if (B(MAN(a, 0)) & 8) continue;                /* out of sight */
        s16 base = a != 0 ? 8 : ((B(0xbb60) & B(0x96f2) & 1) ? 9 : 0);
        c_5b0d_sprite((s16)(base + W(MAN(a, 0xc)) * 0x14 + frame - 0x14), W(SPX(a)), W(SPY(a)));
    }

    for (s16 a = 8; a >= 0; a--) {                     /* the plan */
        if (!(B(MAN(a, 0)) & 0x80) || W(MAN(a, 0x1a)) >= 999) continue;
        mgr_19_copy_rect(G, PAGE1_VIEW, W(DOTX(a)), W(DOTY(a)), 2, 2, SCREEN_VIEW, W(DOTX(a)), W(DOTY(a)));
        SW(DOTX(a), (s16)((s16)(W(MAN(a, 2)) * 3) / 16 + 0xb4));
        SW(DOTY(a), (s16)((s16)(W(MAN(a, 4)) * 3) / 16 + 100));
        s16 c;
        if (a == 0) {
            if (!(B(0xa8ec) & 1)) continue;            /* blinks */
            c = 0;
        } else {
            s16 d = c_5ab6_distance((s16)(W(MAN(a, 2)) - W(0xbb72)), (s16)(W(MAN(a, 4)) - W(0xbb7c)));
            s16 range = (B(EQUIP) & 0x80) ? 0x100 : 0x60;
            if (!(range > d || (B(ROOM(W(MAN(a, 0x12)), 8)) & 4) || W(MODE) == 2)) continue;
            if ((B(MAN(a, 0)) & 8) && W(LEVEL) != 0) continue;
            c = (B(CGA) & B(0xa8ec) & 1) ? 0 : W(0xc998);
        }
        f_c0f4_fill_xyxy(W(DOTX(a)), W(DOTY(a)), (s16)(W(DOTX(a)) + 1), (s16)(W(DOTY(a)) + 1), c);
    }

    for (s16 a = 8; a >= 0; a--) {                     /* hit */
        if (W(MAN(a, 0x12)) != W(0xbdde) || !(B(MAN(a, 0)) & 0x80) || !(B(MAN(a, 0)) & 2)) continue;
        SB(MAN(a, 0), (u8)(B(MAN(a, 0)) & 0xfd));
        s16 frame;
        if (W(MAN(a, 0x10)) != 0) {
            frame = ((u8)(B(MAN(a, 0x10)) + 1) & 2) == 2 ? 4 : 5;
        } else {
            frame = W(MAN(a, 0xa));
            if (B(MAN(a, 0)) & 4) SW(MAN(a, 0xa), 7);
        }
        for (s16 e = 0; e < 4; e++) {
            mgr_19_copy_rect(G, PAGE1_VIEW, W(SPX(a)), W(SPY(a)), 0xf, 0xf, SCREEN_VIEW, W(SPX(a)), W(SPY(a)));
            c_5b0d_sprite((s16)(e + 0xa0), W(SPX(a)), W(SPY(a)));
            c_5b0d_sprite((s16)(W(MAN(a, 0xc)) * 0x14 + (a == 0 ? 0 : 8) + frame - 0x14), W(SPX(a)), W(SPY(a)));
            f_c082_delay(2);
        }
        if (a != 0) {
            c_2c8d_down(a);
            SW(SPY(a), 0);
            SW(SPX(a), 0);
        } else {
            SW(0xcbac, (s16)(W(0xcbac) + 1));
            c_7e72_kit();
        }
    }
    c_26b0_missiles(1);
    if (W(0x1c8a) != 0) c_225d_shot(W(0x4314), 1);
}
