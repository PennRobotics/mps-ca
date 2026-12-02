/* TAC.EXE: the guards - what they see, the doors they take, their way
 * through a room, what they do when they get there (10E8:5CA6, 74EE,
 * 757F, 7615, 7821, 6B78, 6C44, 6E34, 6EC9, 792E, 78B2, 5962, 06D9). */
#include "tac_int.h"

/* guard i's distances to where he is going, per cell (BFS from there) */
#define PMAP(i, x, y) ((u16)(0x438e + (i) * 0x500 + (x) * 0x20 + (y)))
#define QX 0x709a                      /* the BFS queue (256 cells) */
#define QY 0x719a
#define DIRT(sx, sy) W((u16)(0x2028 + 6 * (sx) + 2 * (sy)))   /* the direction of a sign pair */

/* 10E8:06D9 */
static s16 sgn(s16 v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

/* 10E8:78B2 - the 45-degree sector (dx, dy) lies in: 1 north to north-east,
 * 2 north-east to east, ... */
s16 c_78b2_sector(s16 dx, s16 dy) {
    s16 h = f_e8b2_abs(dx) > f_e8b2_abs(dy);
    if (dx > 0) return dy > 0 ? (h ? 3 : 4) : (h ? 2 : 1);
    return dy > 0 ? (h ? 6 : 5) : (h ? 7 : 8);
}

/* 10E8:792E - the direction of (dx, dy): 1 north .. 8 north-west */
s16 c_792e_dir(s16 dx, s16 dy) {
    s16 ax = f_e8b2_abs(dx), ay = f_e8b2_abs(dy);
    s16 h = (s16)(ay * 2) < ax, v = (s16)(ax * 2) < ay;
    if (dx > 0) {
        if (dy > 0) return h ? 3 : v ? 5 : 4;
        return h ? 3 : v ? 1 : 2;
    }
    if (dy > 0) return h ? 7 : v ? 5 : 6;
    return h ? 7 : v ? 1 : 8;
}

/* 10E8:7615 - along the line from (x0, y0) to (x1, y1), cell edge by cell
 * edge: 0 a wall in the way, 1 furniture (DS:BB70 bit 0: none in the first
 * half, bit 1: none in the second), 2 clear */
s16 c_7615_line(s16 x0, s16 y0, s16 x1, s16 y1) {
    s16 dx = (s16)(x1 - x0), dy = (s16)(y1 - y0), sx = 1, sy = 1, r = 2;
    SW(0xbb70, 3);
    if (dx < 0) { dx = (s16)-dx; x0 = (s16)(0x27f - x0); x1 = (s16)(0x27f - x1); sx = -1; }
    if (dy < 0) { dy = (s16)-dy; y0 = (s16)(0x1ff - y0); y1 = (s16)(0x1ff - y1); sy = -1; }
    s16 cx = x0, cy = y0, total = (s16)(x1 - x0 + y1 - y0);
    while (dx > 100 || dy > 100) { dx = (s16)(dx / 2); dy = (s16)(dy / 2); }
    for (;;) {
        s16 ax = (s16)((cx & 0xfff0) + 0x10), ay;   /* the next vertical edge */
        if (dx == 0) ax = ay = 999;
        else ay = (s16)((s16)((ax - x0) * dy) / dx + y0);
        s16 by = (s16)((cy & 0xfff0) + 0x10), bx;   /* the next horizontal one */
        if (dy == 0) bx = by = 999;
        else bx = (s16)((s16)((by - y0) * dx) / dy + x0);
        if ((s16)(ax + ay) < (s16)(by + bx)) { cx = ax; cy = ay; }
        else { cx = bx; cy = by; }
        if (cx > x1 || cy > y1) return r;
        s16 gx = (s16)(cx >> 4), gy = (s16)(cy >> 4);
        if (sx < 0) gx = (s16)(0x27 - gx);
        if (sy < 0) gy = (s16)(0x1f - gy);
        u16 t = B((u16)(TILE + gx * 0x20 + gy)) & 0x3f;
        if (t == 0x3f) continue;
        if (B(OBJ(t, 4)) & 0x20) return 0;
        if (B(OBJ(t, 4)) & 1) {
            r = 1;
            s16 d = (s16)(cx - x0 + cy - y0);
            if (d < total / 2 + 4) SB(0xbb70, (u8)(B(0xbb70) & 0xfe));
            if (d > total / 2 - 4) SB(0xbb70, (u8)(B(0xbb70) & 0xfd));
        }
    }
}

/* 10E8:757F - guard i and the player can see each other: furniture between
 * them hides whoever crouches behind it */
s16 c_757f_sees(s16 i) {
    s16 r = c_7615_line(W(MAN(i, 2)), W(MAN(i, 4)), W(0xbb72), W(0xbb7c));
    if (r == 0) return 0;
    if (r == 2) return 1;
    bool gdown = (B(MAN(i, 0)) & 4) != 0, pdown = W(0xbb60) != 0 && W(0x96f4) == 0;
    if (!gdown && !pdown) return 1;
    if (gdown && pdown) return 0;
    return pdown ? (s16)(W(0xbb70) & 2) : (s16)(W(0xbb70) & 1);
}

/* 10E8:74EE - guard i sees the player (DS:B3F8: the line is clear) unless
 * he looks the other way (not while the alarm is on in his room) */
static s16 c_74ee_spots(s16 i) {
    SW(0xb3f8, 0);
    if (W(MAN(i, 0x12)) != W(0xbdde)) return 0;
    SW(0xb3f8, c_757f_sees(i));
    s16 a = (s16)(W(MAN(i, 0xc)) - c_792e_dir((s16)(W(0xbb72) - W(MAN(i, 2))), (s16)(W(0xbb7c) - W(MAN(i, 4)))));
    if ((W(0x91ea) == 0 || W(MAN(i, 0x12)) != W(0xc86e)) && f_e8b2_abs(a) > 2 && f_e8b2_abs(a) < 6) return 0;
    return W(0xb3f8);
}

/* 10E8:7821 - what guard i is about: -1 leaving (one guard too many),
 * 0 the rooms least lately visited, 1 the alarm, 2 his post (at night) */
static s16 c_7821_goal(s16 i) {
    if (W(MODE) == 2) return 1;
    s16 lim = (s16)((W(0xbb6a) != 0 ? 5 : 3) + W(LEVEL) * 2);
    if (lim < i && W(MAN(i, 0x1a)) == 0) {
        SW(0xcf88, (s16)(W(0xcf88) + 1));
        return -1;
    }
    if (W(0x91ea) != 0 && W(0xc86e) > 0) return i >= 3 ? 1 : 0;
    if ((s16)(W(0x8dd0) / 0x19 + 3) > i) return 0;
    if ((s16)(W(0x8dd0) / 0x19 + 5) > i) return 1;
    if (W(NIGHT) != 0 && W(0xbb6a) == 0) return 2;
    return 0;
}

/* 10E8:6C44 - how little room r suits goal g: the time of the last visit
 * (DS:A1AE), or the rooms to the alarm (ROOM +C) or to the post (DS:B91A),
 * times 4 plus 0-6 */
static s16 c_6c44_cost(s16 r, s16 g) {
    if (g == 0 || (g == 1 && W(0xc86e) <= 0)) return W((u16)(0xa1ae + 2 * r));
    if (g == 1 || ((g == -1 || g == 2) && W(0x91ea) != 0)) {
        s16 n = f_c169_random(7);
        return (s16)(W(ROOM(r, 0xc)) * 4 + n);
    }
    if (g == -1 || g == 2) {
        s16 n = f_c169_random(7);
        return (s16)(W((u16)(0xb91a + 2 * r)) * 4 + n);
    }
    return g;
}

/* 10E8:6B78 - the room guard i goes on to from room 'room' */
static s16 c_6b78_door(s16 room, s16 i) {
    s16 best = 9999, g = c_7821_goal(i), r = 0;
    for (s16 d = 0; d < W(NDOORS); d++) {
        s16 a = (s8)B(DOOR(d, 0)), b = (s8)B(DOOR(d, 1));
        if (a == room && c_6c44_cost(b, g) < best && b != 0) {
            r = b;
            best = c_6c44_cost(r, g);
        }
        a = (s8)B(DOOR(d, 0));
        b = (s8)B(DOOR(d, 1));
        if (b == room && c_6c44_cost(a, g) < best && a != 0) {
            r = a;
            best = c_6c44_cost(r, g);
        }
    }
    SW((u16)(0xa1ae + 2 * r), (s16)(W(0xa8ec) + 1));
    return r;
}

/* 10E8:6E34 - the cell of the door from room r1 to r2, on r1's side */
static s16 c_6e34_door_cell(s16 r1, s16 r2, s16 *x, s16 *y) {
    for (s16 d = 0; d < W(NDOORS); d++) {
        s16 a = (s8)B(DOOR(d, 0)), b = (s8)B(DOOR(d, 1));
        if (a == r1 && b == r2) {
            *x = (s8)B(DOOR(d, 2));
            *y = (s8)B(DOOR(d, 3));
            return 1;
        }
        if (a == r2 && b == r1) {
            s16 f = (s8)B(DOOR(d, 4));
            *x = (s16)((s8)B(DOOR(d, 2)) + DXT(f));
            *y = (s16)((s8)B(DOOR(d, 3)) + DYT(f));
            return 1;
        }
    }
    return 0;
}

/* 10E8:6EC9 - guard i's map of room 'room': the steps from (sx, sy) to each
 * cell (1 there, 0 blocked or not reached), until (tx, ty) - where he is -
 * is reached; no corner cutting past furniture */
static s16 c_6ec9_path(s16 i, s16 room, s16 tx, s16 ty, s16 sx, s16 sy) {
    memset(F->ds + PMAP(i, 0, 0), 0, 0x500);
    s16 head = 0, tail = 0, found = 0;
    SB(QX, (u8)sx);
    SB((u16)(QY + tail), (u8)sy);
    tail++;
    u16 t = B((u16)(TILE + sx * 0x20 + sy)) & 0x3f;
    SB(PMAP(i, sx, sy), (u8)((t != 0x3f && (B(OBJ(t, 4)) & 1)) ? 0 : 1));
    do {
        s16 x = B((u16)(QX + head)), y = B((u16)(QY + head));
        s16 cur = (s8)B(PMAP(i, x, y));
        head = (u8)(head + 1);
        s16 ok[10];
        for (s16 f = 1; f <= 8; f++) {
            s16 nx = (s16)(SDX(f) + x), ny = (s16)(SDY(f) + y);
            ok[f] = 1;
            if ((s8)B((u16)(RID + nx * 0x20 + ny)) != room) ok[f] = 0;
            u16 u = B((u16)(TILE + nx * 0x20 + ny)) & 0x3f;
            if (u != 0x3f && (B(OBJ(u, 4)) & 1)) ok[f] = 0;
            if (cur == 0 && (f & 1) == 0) ok[f] = 0;
        }
        ok[0] = ok[8];
        ok[9] = ok[1];
        for (s16 f = 1; f <= 8; f++) {
            s16 nx = (s16)(SDX(f) + x), ny = (s16)(SDY(f) + y);
            if (!ok[f] || ((f & 1) == 0 && (!ok[f - 1] || !ok[f + 1]))) continue;
            u16 p = PMAP(i, nx, ny);
            if (B(p) != 0) continue;
            SB(p, (u8)(cur + 1));
            SB((u16)(QX + tail), (u8)nx);
            SB((u16)(QY + tail), (u8)ny);
            tail = (u8)(tail + 1);
            if (nx == tx && ny == ty) found = 1;
        }
    } while (!found && head != tail);
    if (B(PMAP(i, tx, ty)) == 0)                        /* his cell not reached: a neighbour's */
        for (s16 d = 0; d < 4; d++) {
            u8 v = B(PMAP(i, tx + DXT(d), ty + DYT(d)));
            if (v != 0) SB(PMAP(i, tx, ty), v);
        }
    return found;
}

/* 10E8:5962 - cell (x, y) drawn again (open or shut: +0x10 lines down in the
 * furniture picture) if it is in the player's room; a door's other half
 * follows it */
void c_5962_tile(s16 x, s16 y) {
    s16 t = (s8)B((u16)(TILE + x * 0x20 + y));
    if (t != -1 && (s8)B((u16)(RID + x * 0x20 + y)) == W(0xbdde)) {
        s16 sy = W(OBJ(t & 0x3f, 2));
        if (t & 0x80) sy = (s16)(sy + 0x10);
        t &= 0x3f;
        s16 px = (s16)((x - (s8)B(ROOM(W(0xbdde), 0))) * 16 + W(0xc5fa));
        s16 py = (s16)((y - (s8)B(ROOM(W(0xbdde), 1))) * 16 + W(0xc602));
        mgr_19_copy_rect(G, VIEW_PG2, W(OBJ(t, 0)), sy, 0x10, 0x10, SCREEN_VIEW, px, py);
        mgr_19_copy_rect(G, SCREEN_VIEW, px, py, 0x10, 0x10, PAGE1_VIEW, px, py);
    }
    if (B(OBJ(t & 0x3f, 4)) & 0x10) {
        s16 d = (s16)(t & 3);
        s16 nx = (s16)(DXT(d) + x), ny = (s16)(DYT(d) + y);
        u16 p = (u16)(TILE + nx * 0x20 + ny);
        SB(p, (u8)(B(p) & 0x7f));
        SB(p, (u8)(B(p) + (B((u16)(TILE + x * 0x20 + y)) & 0x80)));
        if ((s8)B((u16)(RID + nx * 0x20 + ny)) == W(0xbdde)) {
            c_0662_sound((B(p) & 0x80) ? 0xd : 0xe);
            c_5962_tile(nx, ny);
        }
    }
}

/* 10E8:5CA6 - guard i's turn (1 also starts the round): coming in, noticing
 * the player, the alarm, gas, picking where to go, walking there, opening
 * what he came to look at, grenades, going through the door */
void c_5ca6_guard(s16 i) {
    if (i == 1) {
        SW(0x91da, W(0x96f0));
        SW(0xb402, 0);
        SW(0xcbbc, 0);
        SW(0xcbaa, 0);
        SW(0xb3f4, 0);
        SW(0x96f0, 0);
        if (W(0xa8ec) == 0) {                          /* the rooms' distances to the post */
            c_6cb1_alarm(W(0x96ee), 0);
            for (s16 r = 0; r < 0x18; r++) SW((u16)(0xb91a + 2 * r), W(ROOM(r, 0xc)));
            c_6cb1_alarm(W(ENTRY), 0);
        }
        if (W(0xcf44) != 0 && W(TSITE) != -1 && W(0xbdde) == W(ENTRY)) c_6cb1_alarm(W(ENTRY), 0xf0);
    }
    if (!(B(MAN(i, 0)) & 0x80) && (B(0xa8ec) & 0xf) == 0) {      /* another guard comes in */
        bool go = false;
        if (W(MODE) != 2 && (f_c169_random((s16)(1000 / (W(LEVEL) + 1))) < W(0x91ea) || W(0xa8ec) == 0)) go = true;
        else if ((W(MODE) == 2 || W(0xbb6a) != 0) && (i & 7) == ((W(0xa8ec) >> 5) & 7)) go = true;
        if (go) c_7155_guard(i);
    }
    if (!(B(MAN(i, 0)) & 0x80)) return;
    if (W(MAN(i, 0x1a)) < 999) SW(0xcbaa, (s16)(W(0xcbaa) + 1));
    if (W(MAN(i, 0x1a)) < 0x18) SW(0xcbbc, (s16)(W(0xcbbc) + 1));
    if (W(MAN(i, 0x12)) == W(0xc86e) && (W(MAN(i, 0x1a)) < 999 || W(LEVEL) < 2)) {
        SW(0x96f0, (s16)(W(0x96f0) + 1));
        if (W(0x96f0) >= 2 && W(0xc86e) != W(0xbdde)) c_6cb1_alarm(-1, 0);
    }
    if (W(MODE) == 2 && W(MAN(i, 0x12)) == W(ENTRY) && W(MAN(i, 0x1a)) < 0x18 && W(0xbdde) != W(ENTRY))
        SW(0xc86c, 1);
    s16 cx = (s16)(W(MAN(i, 2)) / 16), cy = (s16)(W(MAN(i, 4)) / 16);

    /* the player: seen (not in uniform), or in uniform looking at him */
    bool spot = c_74ee_spots(i) != 0 && W(MAN(i, 0x1a)) < 0x18 && W(MODE) != 1;
    if (spot && W(0x91dc) == 0) {
        SW(MAN(i, 0x16), (s16)(W(MAN(i, 0x16)) + 1));
        SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0xfe));
        SW(0xa03a, (s16)(W(0xbb72) / 16));
        SW(0xa05c, (s16)(W(0xbb7c) / 16));
        SW(MAN(i, 0x14), 1);
    } else if (spot) {
        s16 a = c_792e_dir((s16)(W(MAN(i, 2)) - W(MAN(0, 2))), (s16)(W(MAN(i, 4)) - W(MAN(0, 4))));
        a = f_e8b2_abs((s16)(a - W(MAN(0, 0xc))));
        s16 lim = (s16)(0x100 / (W(LEVEL) + 1));
        SW(0xbb82, (s16)(W(0xbb82) + 1));
        if (lim >= W(0xbb82) && a >= 2 && a <= 6) SW(MAN(i, 0x16), 0);
        else SW(MAN(i, 0x16), (s16)(W(MAN(i, 0x16)) + 2));
    } else {
        SW(MAN(i, 0x16), 0);
    }
    if (W(0xb3f8) == 0) {
        SW(MAN(i, 0x18), 0);
    } else {
        if (W(0xcf44) != 0 && W(MAN(i, 0x1a)) < 0x18) {
            SW(0x91dc, 0);
            c_6cb1_alarm(W(0xbdde), 0xf0);
        }
        SW(MAN(i, 0x18), (s16)(W(MAN(i, 0x18)) + 1));
        if (W(MAN(i, 0x18)) > W(0xb3f4) && W(MAN(i, 0x1a)) < 999) SW(0xb3f4, W(MAN(i, 0x18)));
    }
    if (W(MAN(i, 0x12)) == W(0xbdde)) {
        if (W(MAN(i, 0x1a)) < 999) SW(0xb402, 1);
        if (W(0xb3f8) == 0 && W(MAN(i, 0x10)) == 0 && W(0x91ea) != 0 && W(0xc86e) == W(0xbdde)) {
            if ((B(0xa8ec) & 3) == 0) SB(MAN(i, 0), (u8)(B(MAN(i, 0)) | 8));   /* out of sight */
        } else {
            SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0xf7));
        }
    }
    if ((B(ROOM(W(MAN(i, 0x12)), 8)) & 0x10) && (i & 3) != 0) SW(MAN(i, 0x1a), (s16)(W(MAN(i, 0x1a)) + 2));   /* gas */
    if (W(MAN(i, 0x1a)) != 0) {
        SW(MAN(i, 0x1a), (s16)(W(MAN(i, 0x1a)) - 1));
        if (W(MAN(i, 0x1a)) > 0x20) {                  /* out cold */
            SW(MAN(i, 0x16), 0);
            SB(MAN(i, 0), (u8)(B(MAN(i, 0)) | 4));
            return;
        }
    }
    if (W(MAN(i, 0x12)) == W(0xc86e) && W(0xc86e) == W(0xbdde) && W(0x91ea) != 0 && (B(0xa8ec) & 7) == 0) {
        SB(MAN(i, 0), (u8)(B(MAN(i, 0)) | 4));         /* down behind something, if there is something */
        if (W(0xa03a) != 0) {
            s16 r = c_7615_line(W(MAN(i, 2)), W(MAN(i, 4)), (s16)(W(0xa03a) * 16 + 8), (s16)(W(0xa05c) * 16 + 8));
            if (r + (W(0xbb70) & 1) >= 2) SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0xfb));
        }
    }
    if (W(MAN(i, 0x16)) != 0) {                        /* turns to the player; shoots */
        s16 a = c_792e_dir((s16)(W(0xbb72) - W(MAN(i, 2))), (s16)(W(0xbb7c) - W(MAN(i, 4))));
        if (a != 0) SW(MAN(i, 0xc), a);
        if (W(MAN(i, 0x12)) == W(0xbdde) && (s16)((5 - W(LEVEL)) * 7 - 6) < W(MAN(i, 0x16))) {
            c_6cb1_alarm(W(0xbdde), 0xf0);
            SW((u16)(0xa1ae + 2 * W(0xbdde)), 0);
            if (W(MAN(i, 0x10)) == 0) SW(MAN(i, 0x10), (s16)(W(MAN(i, 0x10)) + 4));
            SW(MAN(i, 0x14), 9);
            SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0xfb));
        }
    }
    s16 room = (s8)B(RID + CELL(cx, cy));
    if (room == 0) {                                   /* out of the building */
        SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0x7f));
        SW(0xcf88, (s16)(W(0xcf88) + 1));
        return;
    }
    if (B(ROOM(room, 8)) & 8) {                        /* someone down in here */
        SB(ROOM(room, 8), (u8)(B(ROOM(room, 8)) & 0xf7));
        if (W(0x91ea) == 0) c_6cb1_alarm(room, 0xf0);
        else SW(0x91ea, 0xf0);
    }
    s16 alert = W(MAN(i, 0x12)) == W(0xc86e) && W(0x91ea) != 0;

    /* where to: in the alarm's room a place hidden from the noise, else
     * something to look at, or the door to the next room */
    if (W(MAN(i, 6)) == -1 && W(MAN(i, 0x14)) == 0 && W(MAN(i, 0x10)) == 0) {
        s16 found = 0, tries = 0, bx = -1, by = 0;
        if (alert) {
            s16 best = 999;
            for (;;) {
                s16 tx = (s16)(f_c169_random((s8)B(ROOM(room, 2))) + (s8)B(ROOM(room, 0)));
                s16 ty = (s16)(f_c169_random((s8)B(ROOM(room, 3))) + (s8)B(ROOM(room, 1)));
                s16 t = (s8)B((u16)(TILE + tx * 0x20 + ty));
                s16 d = (s16)(f_e8b2_abs((s16)(ty - W(0xa05c))) + f_e8b2_abs((s16)(tx - W(0xa03a))));
                d = (s16)(d + f_e8b2_abs((s16)(ty - cy)) + f_e8b2_abs((s16)(tx - cx)));
                if (t == -1 && d < best) {
                    s16 r = c_7615_line((s16)(tx * 16 + 8), (s16)(ty * 16 + 8),
                                        (s16)(W(0xa03a) * 16 + 8), (s16)(W(0xa05c) * 16 + 8));
                    if (r + (W(0xbb70) & 1) < 2) { bx = tx; by = ty; best = d; }
                }
                tries++;
                if (tries < 0x10) continue;
                if (tries >= 0x20 || bx != -1) break;
            }
        } else {
            for (;;) {
                bx = (s16)(f_c169_random((s8)B(ROOM(room, 2))) + (s8)B(ROOM(room, 0)));
                by = (s16)(f_c169_random((s8)B(ROOM(room, 3))) + (s8)B(ROOM(room, 1)));
                s16 t = (s8)B((u16)(TILE + bx * 0x20 + by));
                if (t != -1 && (UW(OBJ(t & 0x3f, 4)) & 0x21c)) found = 1;
                if (found) break;
                s16 lim = (s16)(W((u16)(W(ROOM(room, 0xa)) * 0x16 + 0xc2)) - W(0x8dd0) / 16 - W(0xcbb8) * 2);
                tries++;
                if (lim <= tries) break;
            }
            if (!found || (W(0x91ea) != 0 && room != W(0xc86e)) || (B(ROOM(room, 8)) & 0x10)) {
                s16 r = c_6b78_door(room, i);
                c_6e34_door_cell(room, r, &bx, &by);
                SB(MAN(i, 0), (u8)(B(MAN(i, 0)) | 1));  /* through it */
            }
            if (!found && c_7821_goal(i) == 2 && W(MAN(i, 0x12)) == W(0x96ee) && W(0x91ea) == 0) {
                bx = (s16)(f_c169_random((s8)B(ROOM(room, 2))) + (s8)B(ROOM(room, 0)));
                by = (s16)(f_c169_random((s8)B(ROOM(room, 3))) + (s8)B(ROOM(room, 1)));
                SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0xfe));  /* at his post: stays */
            }
        }
        if (bx == -1) { bx = cx; by = cy; }
        c_6ec9_path(i, room, cx, cy, bx, by);
        if (B(PMAP(i, cx, cy)) == 0 && W(MAN(i, 0x12)) != W(0xbdde)) {
            SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0x7f));
            SW(0xcf88, (s16)(W(0xcf88) + 1));
            return;
        }
        SW(MAN(i, 6), bx);
        SW(MAN(i, 8), by);
        SW(MAN(i, 0x12), room);
    }

    if (W(MAN(i, 0x1a)) == 0)                          /* a booby trap near him goes off */
        for (s16 k = 0; k < 0x10; k++) {
            if (W(MIS(k, 8)) == -1 || W(MIS(k, 6)) != -9998) continue;
            if ((s16)(f_e8b2_abs((s16)(W(MIS(k, 2)) - W(MAN(i, 4)))) + f_e8b2_abs((s16)(W(MIS(k, 0)) - W(MAN(i, 2))))) >= 0x18)
                continue;
            if ((s8)B((u16)(RID + (W(MIS(k, 0)) / 16) * 0x20 + W(MIS(k, 2)) / 16)) != W(MAN(i, 0x12))) continue;
            SW(MIS(k, 6), -0x3f);
            break;
        }

    if (W(MAN(i, 0x14)) == 0 && W(MAN(i, 0x10)) == 0) {      /* a step down his map */
        s16 here = (s8)B(PMAP(i, cx, cy)), bestd = 999, bdir = 0;
        for (s16 f = 0; f <= 8; f++) {
            s16 n = (s8)B(PMAP(i, SDX(f) + cx, SDY(f) + cy));
            if (n == 0) continue;
            if (here - 1 != n && !(here == 0 && n < bestd)) continue;
            if (bdir != 0 && (f & 1) == 0) continue;
            bdir = f;
            bestd = n;
        }
        s16 tx = (s16)((SDX(bdir) + cx) * 16 + 8), ty = (s16)((SDY(bdir) + cy) * 16 + 8);
        s16 dx = (s16)((tx - W(MAN(i, 2))) / 2), dy = (s16)((ty - W(MAN(i, 4))) / 2);
        s16 want = DIRT(sgn(dx), sgn(dy));
        if (want != 0) {
            if (W(MAN(i, 0xc)) == want) {
                if (B(MAN(i, 0)) & 4) {                /* crouching: slowly */
                    SW(MAN(i, 2), (s16)(W(MAN(i, 2)) + SDX(want)));
                    SW(MAN(i, 4), (s16)(W(MAN(i, 4)) + SDY(want)));
                } else {
                    SW(MAN(i, 2), (s16)(W(MAN(i, 2)) + PDX(want)));
                    SW(MAN(i, 4), (s16)(W(MAN(i, 4)) + PDY(want)));
                }
            } else {
                if (((u8)((u8)want - B(MAN(i, 0xc))) & 7) < 4) SW(MAN(i, 0xc), (s16)(W(MAN(i, 0xc)) + 1));
                else SW(MAN(i, 0xc), (s16)(W(MAN(i, 0xc)) - 1));
                SW(MAN(i, 0xc), (s16)(((W(MAN(i, 0xc)) - 1) & 7) + 1));
                if (W(MAN(i, 0xc)) != want) SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0xfb));
            }
        }
        SW(MAN(i, 0xa), (s16)((W(MAN(i, 0xa)) + 1) & 3));
        if (f_e8b2_abs(dx) < 2 && f_e8b2_abs(dy) < 2) {      /* there (or stuck) */
            dx = (s16)(W(MAN(i, 6)) - cx);
            dy = (s16)(W(MAN(i, 8)) - cy);
            want = DIRT(sgn(dx), sgn(dy));
            if (want != 0) SW(MAN(i, 0xc), want);
            else SW(MAN(i, 0xc), (s16)(((B(TILE + CELL(cx, cy)) & 3) << 1) + 1));
            if (alert) {                               /* look around; a grenade at the noise */
                SW(MAN(i, 6), -1);
                dx = (s16)(W(0xa03a) * 16 - W(MAN(i, 2)));
                dy = (s16)(W(0xa05c) * 16 - W(MAN(i, 4)));
                want = 0;
                if (f_e8b2_abs(dx) < 0xc || f_e8b2_abs(dy) < 0xc ||
                    f_e8b2_abs((s16)(f_e8b2_abs(dx) - f_e8b2_abs(dy))) < 0xc) {
                    want = c_792e_dir(dx, dy);
                    s16 d = c_5ab6_distance(dx, dy);
                    if (d > 0x20 && d < 0x70 && (s16)(W(0xa8ec) - W(0x708e)) > (s16)((5 - W(LEVEL)) << 3)) {
                        c_2553_throw(W(MAN(i, 2)), W(MAN(i, 4)), want, (s16)((d + 0x10) / 32), 0x80);
                        SW(0x708e, W(0xa8ec));
                    }
                }
                s16 n = f_c169_random(8);
                SW(MAN(i, 0x14), (s16)(n + (4 - W(LEVEL)) * 4));
            } else {                                   /* opens what he came to look at */
                s16 n = f_c169_random(8);
                SW(MAN(i, 0x14), (s16)((4 - W(LEVEL)) * 6 + n));
                SW(MAN(i, 0xa), 0);
                s16 t = (s8)B((u16)(TILE + W(MAN(i, 6)) * 0x20 + W(MAN(i, 8))));
                if (t != -1 && W(MAN(i, 6)) != -1) {
                    u8 fl = B(OBJ(t & 0x3f, 4));
                    if (fl & 2) {
                        if (W(MAN(i, 0x12)) == W(0xbdde) && !(fl & 0x10)) SW(0xa1de, (s16)(W(0xa1de) + 1));
                        u16 p = (u16)(TILE + W(MAN(i, 6)) * 0x20 + W(MAN(i, 8)));
                        SB(p, (u8)(B(p) | 0x80));
                        c_5962_tile(W(MAN(i, 6)), W(MAN(i, 8)));
                        if (!(B(MAN(i, 0)) & 1)) SW(MAN(i, 0x14), (s16)(W(MAN(i, 0x14)) + 0x12));
                    }
                }
            }
            if (B(MAN(i, 0)) & 1) {                    /* at the door: a stun grenade into the alarm */
                if (W(DIFF) > 1 && W(0x91ea) != 0 && W(0x91da) == 0) {
                    s16 f = W(MAN(i, 0xc));
                    if ((s8)B((u16)(RID + (SDX(f) + cx) * 0x20 + SDY(f) + cy)) == W(0xc86e)) {
                        s16 n = f_c169_random(3);
                        SW(MAN(i, 0x14), (s16)(n * 5 + 9));
                        c_2553_throw(W(MAN(i, 2)), W(MAN(i, 4)), W(MAN(i, 0xc)), (s16)(W(MAN(i, 0x14)) / 5), 0x82);
                    }
                }
                SW(MAN(i, 0xc), (s16)(((W(MAN(i, 0xc)) + 3) & 7) + 1));
            }
        }
    }

    if (W(MAN(i, 0x14)) == 0) return;                  /* waiting */
    SW(MAN(i, 0x14), (s16)(W(MAN(i, 0x14)) - 1));
    if (W(MAN(i, 0x14)) != 0) return;
    s16 t = (s8)B((u16)(TILE + W(MAN(i, 6)) * 0x20 + W(MAN(i, 8))));
    if (t != -1 && W(MAN(i, 6)) != -1) {               /* shuts it again */
        u8 fl = B(OBJ(t & 0x3f, 4));
        if (fl & 2) {
            if (W(MAN(i, 0x12)) == W(0xbdde) && !(fl & 0x10)) SW(0xa1de, (s16)(W(0xa1de) - 1));
            u16 p = (u16)(TILE + W(MAN(i, 6)) * 0x20 + W(MAN(i, 8)));
            SB(p, (u8)(B(p) & 0x7f));
            c_5962_tile(W(MAN(i, 6)), W(MAN(i, 8)));
        }
    }
    SW(MAN(i, 6), -1);
    if (B(MAN(i, 0)) & 1) {                            /* through the door */
        for (s16 d = 0; d < 4; d++) {
            s16 nx = (s16)(DXT(d) + cx), ny = (s16)(DYT(d) + cy);
            s16 nr = (s8)B((u16)(RID + nx * 0x20 + ny));
            if (W(MAN(i, 0x12)) == nr) continue;
            SW(MAN(i, 2), (s16)(nx * 16 + 8));
            SW(MAN(i, 4), (s16)(ny * 16 + 8));
            SW(MAN(i, 0x12), nr);
            SW(MAN(i, 0xc), (s16)(d * 2 + 1));
            SW(MAN(i, 0x16), 0xa);
            break;
        }
        SB(MAN(i, 0), (u8)(B(MAN(i, 0)) & 0xfe));
    }
}
