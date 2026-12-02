/* TAC.EXE: the building - rooms, doors and furniture (10E8:44E4 and the
 * functions it calls), the computer's password. */
#include "tac_int.h"
#include <stdlib.h>
#include <time.h>

/* 10E8:D1EC (= GAME's D4D4) - seed rand() from the clock (DS:9B66) */
void c_d1ec_seed(void) {
    u16 seed = prog_seed();
    SW(0x9b66, (s16)seed);
    msc_srand(seed);
}

/* 10E8:534F - a wall on side d of cell (x, y) (and the neighbour's side
 * facing it); both cells' tiles follow their walls (DS:1FF0) */
static void c_534f_wall(s16 x, s16 y, s16 d) {
    u16 c = CELL(x, y);
    SB(WALLS + c, (u8)(B(WALLS + c) | (1 << (d & 0x1f))));
    if (d == 0 && y > 0) SB(WALLS + c - 1, (u8)(B(WALLS + c - 1) | 4));
    if (d == 1 && x < 0x27) SB(WALLS + c + 0x20, (u8)(B(WALLS + c + 0x20) | 8));
    if (d == 2 && y < 0x1f) SB(WALLS + c + 1, (u8)(B(WALLS + c + 1) | 1));
    if (d == 3 && x > 0) SB(WALLS + c - 0x20, (u8)(B(WALLS + c - 0x20) | 2));
    SB(TILE + c, B((u16)(0x1ff0 + (s8)B(WALLS + c))));
    u16 n = (u16)((DXT(d) + x) * 0x20 + DYT(d) + y);
    SB(TILE + n, B((u16)(0x1ff0 + (s8)B(WALLS + n))));
}

/* 10E8:45DA - an empty building with its outer walls (MODE 3: a small one) */
static void c_45da_outline(void) {
    s16 w, h;
    if (W(MODE) == 3) { w = 0xc; h = 0xd; }
    else { w = 0x28; h = 0x20; }
    for (s16 x = 0; x < 0x28; x++)
        for (s16 y = 0; y < 0x20; y++) {
            u16 c = CELL(x, y);
            SB(RID + c, 0);
            SB(WALLS + c, 0);
            SB(TILE + c, 0xff);
        }
    for (s16 i = 1; i < w - 1; i++) {
        c_534f_wall(i, 1, 0);
        c_534f_wall(i, (s16)(h - 2), 2);
        SB(WALLS + CELL(i, 0x1f), 0);
        SB(WALLS + CELL(i, 0), 0);
    }
    for (s16 i = 1; i < h - 1; i++) {
        c_534f_wall(1, i, 3);
        c_534f_wall((s16)(w - 2), i, 1);
        SB(WALLS + CELL(0x27, i), 0);
        SB(WALLS + CELL(0, i), 0);
    }
}

/* 10E8:4838 - the rooms the walls make (DS:A05E); 0 if one is more than
 * 10 cells wide or high */
static s16 c_4838_rooms(void) {
    SW(NROOMS, 0);
    for (s16 y = 1; y < 0x1f; y++) {
        s8 run = 1;
        for (s16 x = 1; x < 0x27; x++) {
            u16 c = CELL(x, y);
            if ((B(WALLS + c) & 8) == 0) {               /* open to the west */
                SB(RID + c, B(RID + c - 0x20));
                run++;
                SB(ROOM((s8)B(RID + c), 2), (u8)run);
            } else {
                run = 1;
                if ((B(WALLS + c) & 1) == 0) {           /* open to the north */
                    SB(RID + c, B(RID + c - 1));
                    u16 r = ROOM((s8)B(RID + c), 3);
                    SB(r, (u8)(B(r) + 1));
                } else {
                    SW(NROOMS, (s16)(W(NROOMS) + 1));
                    SB(RID + c, B(NROOMS));
                    s16 n = W(NROOMS);
                    SB(ROOM(n, 0), (u8)x);
                    SB(ROOM(n, 1), (u8)y);
                    SB(ROOM(n, 3), 1);
                }
            }
        }
    }
    s16 ok = 1;
    for (s16 r = 1; r <= W(NROOMS); r++)
        if ((s8)B(ROOM(r, 2)) > 10 || (s8)B(ROOM(r, 3)) > 10) ok = 0;
    return ok;
}

/* 10E8:46CB - twenty inner walls, each from an outer one across to the
 * next wall */
static void c_46cb_partitions(void) {
    for (s16 i = 0; i < 0x14; i++) {
        s16 tries = 0, x, y;
        u16 d;
        bool ok;
        do {
            x = (s16)(f_c169_random(0x26) + 1);
            y = (s16)(f_c169_random(0x1e) + 1);
            d = 0xffff;
            u8 w = B(WALLS + CELL(x, y));
            if (w == 1) d = 2;
            if (w == 2) d = 3;
            if (w == 4) d = 0;
            if (w == 8) d = 1;
            ok = true;
            for (s16 e = -4; e < 5; e++) {
                u8 m = (d & 1) == 0 ? 10 : 5;
                u16 c = (u16)(y + (W((u16)(d * 2 + 0x6b0)) * e + x) * 0x20 + W((u16)(d * 2 + 0x6ba)) * e);
                if (m & B(WALLS + c)) ok = false;
            }
        } while ((d == 0xffff || !ok) && ++tries < 999);
        if (tries > 0x3e6) return;
        s16 k = -1;
        do {
            if (B(WALLS + CELL(x, y)) != 0) k++;
            c_534f_wall(x, y, (s16)((d + 1) & 3));
            x = (s16)(x + DXT(d));
            y = (s16)(y + DYT(d));
        } while (k == 0 && x > -1 && y > -1 && x < 0x28 && y < 0x28);
    }
}

/* 10E8:4931 - doors: from a random room, a door to a neighbour it does not
 * open on yet, then on from there, until all rooms are reached (0: no
 * place for one in 999 tries, or 0x60 doors) */
static s16 c_4931_doors(void) {
    for (s16 i = 0; i < 0x18; i++) {
        SW(ROOMDOORS(i), 0);
        SW(ROOM(i, 6), 0);
        SW(ROOM(i, 4), 0);
    }
    SW(NDOORS, 0);
    s16 tries = 0;
    s16 r = (s16)(f_c169_random(W(NROOMS)) + 1);
    s16 reached = 1;
    s16 x = 0, y = 0, other;
    u16 d = 0;
    u8 ob = 0;
    do {
        bool ok;
        do {
            s16 k = f_c169_random(4);
            s16 x0 = (s8)B(ROOM(r, 0)), y0 = (s8)B(ROOM(r, 1)), w = (s8)B(ROOM(r, 2)), h = (s8)B(ROOM(r, 3));
            if (k == 0) { x = (s16)(w / 2 + x0); y = y0; d = 0; }
            else if (k == 1) { x = (s16)(w / 2 + x0); y = (s16)(y0 + h - 1); d = 2; }
            else if (k == 2) { y = (s16)(h / 2 + y0); x = x0; d = 3; }
            else if (k == 3) { y = (s16)(h / 2 + y0); x = (s16)(x0 + w - 1); d = 1; }
            ok = true;
            ob = B(RID + (u16)(y + (DXT(d) + x) * 0x20 + DYT(d)));
            u16 bit = (u16)(1u << (ob & 0x1f));
            u16 hi = (u16)((s16)bit >> 15);
            if (((UW(ROOM(r, 6)) & hi) | (UW(ROOM(r, 4)) & bit)) == 0) {
                for (s16 e = -1; e < 2; e++) {
                    u8 m = (d & 1) == 0 ? 10 : 5;
                    s16 px = W((u16)(d * 2 + 0x6b0)), py = W((u16)(d * 2 + 0x6ba));
                    if (m & B(WALLS + (u16)(y + (px * e + x) * 0x20 + py * e))) ok = false;
                    if (m & B(WALLS + (u16)(y + (px * e + DXT(d) + x) * 0x20 + py * e + DYT(d)))) ok = false;
                }
            }
            if ((s8)ob == 0) ok = false;
            tries++;
        } while (tries < 999 && !ok);
        other = (s8)ob;
        u16 bit = (u16)(1u << (ob & 0x1f));
        u16 hi = (u16)((s16)bit >> 15);
        if (((UW(ROOM(r, 6)) & hi) | (UW(ROOM(r, 4)) & bit)) == 0 && tries < 999) {
            u16 c = CELL(x, y);
            SB(WALLS + c, (u8)(B(WALLS + c) & (u8)(15 - (1 << (d & 0x1f)))));
            u16 n = (u16)(y + (DXT(d) + x) * 0x20 + DYT(d));
            SB(WALLS + n, (u8)(B(WALLS + n) & (u8)(15 - (1 << ((d + 2) & 3)))));
            SW(ROOMDOORS(r), (s16)(W(ROOMDOORS(r)) + 1));
            SW(ROOMDOORS(other), (s16)(W(ROOMDOORS(other)) + 1));
            tries = 0;
            if ((UW(ROOM(other, 4)) | UW(ROOM(other, 6))) == 0) reached++;
            SW(ROOM(r, 4), (s16)(UW(ROOM(r, 4)) | bit));
            SW(ROOM(r, 6), (s16)(UW(ROOM(r, 6)) | hi));
            u16 rb = (u16)(1u << (r & 0x1f));
            SW(ROOM(other, 4), (s16)(UW(ROOM(other, 4)) | rb));
            SW(ROOM(other, 6), (s16)(UW(ROOM(other, 6)) | (u16)((s16)rb >> 15)));
            SB(TILE + c, (u8)(d + 8));
            SB(TILE + n, (u8)(((d + 2) & 3) + 8));
            s16 i = W(NDOORS);
            SB(DOOR(i, 0), (u8)r);
            SB(DOOR(i, 1), ob);
            SB(DOOR(i, 2), (u8)x);
            SB(DOOR(i, 3), (u8)y);
            SB(DOOR(i, 4), (u8)d);
            SW(NDOORS, (s16)(i + 1));
        }
        if (!(reached < W(NROOMS) && tries < 999)) break;
        r = other;
    } while (W(NDOORS) < 0x60);
    return tries < 999 && W(NDOORS) < 0x60 ? 1 : 0;
}

/* 10E8:4EAD - room p is left out (DS:BDDE: the last one with doors) */
static void c_4ead_drop(s16 p) {
    SB(ROOM(p, 8), (u8)(B(ROOM(p, 8)) | 1));
    for (s16 x = (s8)B(ROOM(p, 0)); x < (s8)B(ROOM(p, 0)) + (s8)B(ROOM(p, 2)); x++)
        for (s16 y = (s8)B(ROOM(p, 1)); y < (s8)B(ROOM(p, 1)) + (s8)B(ROOM(p, 3)); y++) {
            u16 c = CELL(x, y);
            SB(RID + c, 0);
            SB(WALLS + c, 0);
            if ((B(TILE + c) & 0xfc) != 8) SB(TILE + c, 0xff);
        }
    if (W(ROOMDOORS(p)) != 0) SW(0xbdde, p);
    for (s16 i = 0; i < W(NDOORS); i++) {
        if ((s8)B(DOOR(i, 0)) == p) SB(DOOR(i, 0), 0);
        if ((s8)B(DOOR(i, 1)) == p) SB(DOOR(i, 1), 0);
    }
}

/* 10E8:4D3A - rooms without doors go, so does one room on the outside
 * (the way in); the entry (DS:B912: the largest inner room) and the exit
 * (DS:96EE) are chosen. Returns how many went. */
static s16 c_4d3a_prune(void) {
    s16 best = 0, gone = 0, worst = -999;
    bool outer_gone = false;
    for (s16 c = 1; c <= W(NROOMS); c++) {
        if (W(ROOMDOORS(c)) == 0) {
            c_4ead_drop(c);
            gone++;
            continue;
        }
        s16 edges = (s8)B(ROOM(c, 0)) == 1;
        if ((s8)B(ROOM(c, 1)) == 1) edges++;
        if ((s8)B(ROOM(c, 0)) + (s8)B(ROOM(c, 2)) == 0x27) edges++;
        if ((s8)B(ROOM(c, 1)) + (s8)B(ROOM(c, 3)) == 0x1f) edges++;
        s16 area = (s16)((s8)B(ROOM(c, 2)) * (s8)B(ROOM(c, 3)));
        if (edges == 0) {
            if (best < area) { SW(ENTRY, c); best = area; }
        } else if (W(ROOMDOORS(c)) < 2) {
            c_4ead_drop(c);
            gone++;
            outer_gone = true;
        } else {
            s16 v = (s16)((edges - W(ROOMDOORS(c))) * 0x32 + area);
            if (worst < v) { SW(0x96ee, c); worst = v; }
        }
    }
    if (!outer_gone) {
        s16 c = 0;
        do {
            c++;
            if (c != W(0x96ee) && c != W(ENTRY)) {
                c_4ead_drop(c);
                gone++;
            }
        } while (W(ROOMDOORS(c)) == 0 || c == W(0x96ee) || c == W(ENTRY));
    }
    return gone;
}

/* 10E8:4F8D - room p's type (DS:00B2 records) and its furniture; the room
 * the player comes for gets the MacGuffin (0x3C) and its guard (0x3D) */
static void c_4f8d_furnish(s16 p) {
    if (B(ROOM(p, 8)) & 1) return;
    s16 area = (s16)((s8)B(ROOM(p, 2)) * (s8)B(ROOM(p, 3)));
    u16 size = 1;
    if (area > 0x28) size = 2;
    if (area > 0x48) size = 4;
    s16 type = -1;
    do {
        for (s16 e = 0; e < 10; e++)
            if ((UW((u16)(e * 0x16 + 0xc4)) & size) && (UW((u16)(e * 0x16 + 0xc6)) & UW(0x1bca)) &&
                f_c169_random(2) != 0) {
                type = e;
                break;
            }
    } while (type == -1);
    if (W(MODE) == 3) type = 0;
    SW(ROOM(p, 0xa), type);
    for (s16 e = 0; e < area / 6; e++) {
        s16 tries = 0, x, y;
        u16 obj;
        do {
            x = (s16)((s8)B(ROOM(p, 0)) + f_c169_random((s8)B(ROOM(p, 2))));
            y = (s16)((s8)B(ROOM(p, 1)) + f_c169_random((s8)B(ROOM(p, 3))));
            obj = 0xffff;
            s8 t = (s8)B(TILE + CELL(x, y));
            if (t == -1) {                               /* free: not next to a wall or furniture */
                bool ok = true;
                for (s16 k = 0; k < 4; k++)
                    if ((s8)B(TILE + (u16)(y + (DXT(k) + x) * 0x20 + DYT(k))) > 4) ok = false;
                if (ok) {
                    s16 dx = (s16)(x - (s8)B(ROOM(p, 0))), dy = (s16)(y - (s8)B(ROOM(p, 1)));
                    s16 side;
                    if (dy < dx) side = (s8)B(ROOM(p, 2)) / 2 < dx ? 1 : 3;
                    else side = (s8)B(ROOM(p, 3)) / 2 < dy ? 2 : 0;
                    do obj = (u16)(f_c169_random(0x10) * 4 + side + 0xc); while ((s16)obj > 0x3c);
                    if (UW(OBJ(obj, 4)) & 0x100) obj = 0xffff;   /* those stand against a wall */
                }
            } else if (t < 4) {                          /* against a wall */
                do obj = (u16)((B(TILE + CELL(x, y)) & 3) + f_c169_random(0x10) * 4 + 0xc); while ((s16)obj > 0x3c);
                if ((UW(OBJ(obj, 4)) & 0x100) == 0) obj = 0xffff;
            }
        } while ((obj == 0xffff || (UW(OBJ(obj, 6)) & (u16)(1u << (type & 0x1f))) == 0) && ++tries < 99);
        if (tries < 99) {
            u16 c = CELL(x, y);
            SB(TILE + c, (u8)obj);
            if (B(OBJ(obj, 4)) & 0x40) {                 /* two cells wide */
                if ((obj & 1) == 0) SB(TILE + c + 0x20, (u8)(obj + 1));
                else SB(TILE + c - 0x20, (u8)(obj - 1));
            }
        }
    }
    if (p == W(ENTRY) && ((W(TSITE) != -1 && W(MODE) != 1) || W(MODE) == 2)) {
        s16 cx = (s16)((s8)B(ROOM(p, 2)) / 2 + (s8)B(ROOM(p, 0)));
        s16 cy = (s16)((s8)B(ROOM(p, 3)) / 2 + (s8)B(ROOM(p, 1)));
        for (s16 e = 0; e < 4; e++) {
            u16 rec = (u16)(e * 0x12 + 0xc99e);
            if ((s8)B(rec + 0x11) == W(TSITE) && W(TSITE) != -1) {
                SB(TILE + CELL(cx, cy), 0x3c);
                SW(0x64a, (s16)(W(0x64a) + (s8)B(rec + 0x10) * 0x10));
                u8 save = B(rec + 0xb);
                SB(rec + 0xb, 0);
                ds_strcpy(0x63e, rec);
                SB(rec + 0xb, save);
                SW(0xbb6a, 1);
            }
        }
        SB(TILE + CELL(cx, cy) - 1, 0x3d);
        if ((B((u16)(W(TSITE) * 0x10 + 0x700)) & 1) == 0) SW(0x65e, (s16)(W(0x65e) + 0x10));
    }
}

/* 10E8:44E4 - the building (rooms, doors, furniture), then the seed from
 * the clock */
void c_44e4_building(void) {
    for (;;) {
        for (s16 i = 0; i < 0x18; i++) SW(ROOM(i, 8), 0);
        SW(NROOMS, 0);
        if (W(MODE) == 3) {
            c_45da_outline();
            c_4838_rooms();
            SW(0x96ee, 1);
            SW(ENTRY, 1);
            break;
        }
        do {
            do {
                c_45da_outline();
                if (W(MODE) != 3) c_46cb_partitions();
            } while (c_4838_rooms() == 0);
        } while (c_4931_doors() == 0);
        s16 n = c_4d3a_prune();
        if (W(NROOMS) - n >= 0xc) break;
    }
    for (s16 i = 1; i <= W(NROOMS); i++) c_4f8d_furnish(i);
    for (s16 i = 0; i < 0x27; i++) {
        u16 a = (u16)(TILE + i * 0x20);
        if ((B(a) & 0xfc) != 8) SB(a, 0xff);
        a = (u16)(TILE + i * 0x20 + 0x1f);
        if ((B(a) & 0xfc) != 8) SB(a, 0xff);
    }
    for (s16 i = 0; i < 0x1f; i++) {
        if ((B((u16)(TILE + i)) & 0xfc) != 8) SB((u16)(TILE + i), 0xff);
        if ((B((u16)(TILE + 0x4e0 + i)) & 0xfc) != 8) SB((u16)(TILE + 0x4e0 + i), 0xff);
    }
    c_d1ec_seed();
}

/* 10E8:38BB - the password: from a random place in text.dta, the next
 * word of 5 to 9 small letters; DS:C98C as many dots */
void c_38bb_password(void) {
    MscFile *f = msc_fopen_rt("text.dta");
    if (!f) { tac_todo("TAC: text.dta missing"); return; }
    msc_fseek(f, (long)f_c169_random(20000), 0);
    char *buf = (char *)(F->ds + PASSWORD);
    msc_fscanf_word(f, buf, 32);
    for (;;) {
        int got = msc_fscanf_word(f, buf, 32);        /* at the end: buf as it was */
        size_t n = strlen(buf);
        bool ok = false;
        if (n > 4 && n < 10) {
            ok = true;
            for (size_t i = 0; i < n; i++)
                if ((s8)buf[i] < 'a' || buf[i] > 'z') { ok = false; break; }
        }
        if (ok) {
            ds_strcpy(PWDOTS, 0x1f5c);                   /* ".........." */
            SB((u16)(PWDOTS + n), 0);
            msc_fclose(f);
            return;
        }
        if (got < 0) { msc_fclose(f); tac_todo("TAC: text.dta ended (the original loops forever)"); return; }
    }
}
