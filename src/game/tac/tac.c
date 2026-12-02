/* TAC.EXE: breaking into a building. main(), the equipment, the way in,
 * the guards' places. */
#include "tac_int.h"
#include <stdio.h>
#include <stdlib.h>
#include "../../core/crc32.h"
#include "../../core/fileio.h"
#include "../../formats/exepack.h"

#define TAC_IMAGE_CRC 0xdaba5af1u   /* unpacked TAC.EXE */
#define TAC_IMAGE_LEN 0x19c00u
#define TAC_DGROUP    0x10e30u      /* image offset of DGROUP (paragraph 0x10E3) */

void tac_exit(void) { longjmp(P->exit_jb, 1); }

void tac_todo(const char *what) {
    if (!P->not_ported) fprintf(stderr, "TAC: not ported yet: %s\n", what);
    P->not_ported = true;
    longjmp(P->exit_jb, 1);
}

/* 10E8:0662 - a sound, when sound is on (SND#1 n, DS:CBB2, DS:CBB6) */
s16 c_0662_sound(s16 n) {
    if (B(FLAGS) & 4) machine_snd3(P->mc, 1, n, W(0xcbb2), W(0xcbb6));
    return 0;
}

/* NumLock (0040:0017 bit 5): TAC turns it on for its movement (the keypad
 * walks, Shift+keypad jumps) and off for its dialogs */
void tac_numlock(bool on) { machine_numlock(P->mc, on); }

/* 10E8:063D - NumLock off again; quitting: no next program */
void c_063d_leave(s16 quit) {
    tac_numlock(false);
    if (quit) ENV[ENV_STATE] = 0xff;
}

/* 10E8:34C0 - a dialog (FUN_BAE6 = FINAL's 8F74, plus NumLock off before
 * Alt-Q's exit), then the screen's background colour 1 */
s16 c_34c0_dialog(u16 text, s16 x, s16 y) {
    s16 r = f_8f74_dialog(text, x, y);
    SCREEN_VIEW->bg = 1;
    return r;
}

/* 10E8:06F6 - palette block n (DS:1BCE + 0x11 n) */
void c_06f6_palette(s16 n) {
    mgr_26_apply_block(G, F->ds + (u16)(n * 0x11 + 0x1bce));
}

/* 10E8:5B2D - the sprites: faces (FINAL's 7E77), sprites(f).pic (the
 * guards recoloured for the city: DS:C998), 8 x 20 + 6 + 8 + 1 */
void c_5b2d_sprites(void) {
    mgr_17_pool_init(G);
    if (W(0xbb66) != 0) f_7e77_grab_faces();
    f_c42a_load_pic((B(FLAGS) & 2) ? 0x2007 : 0x2014, 2);   /* "spritesf.pic" / "sprites.pic" */
    s16 r = (s16)(W(ORGNO) % 3);
    if (r == 0) SW(0xc998, 0xe);
    else if (r == 1) SW(0xc998, 0xb);
    else if (r == 2) SW(0xc998, 0xf);
    if (W(CGA) == 0) mgr_03_recolor(G, VIEW_PG2, 0, 0, 0x140, 200, 0xe, (u8)W(0xc998));
    else SW(0xc998, 0xe);
    for (s16 y = 0; y < 8; y++)
        for (s16 x = 0; x < 0x14; x++)
            SW((u16)((y * 0x14 + x) * 2 + 0xbc7c), (s16)mgr_02_grab_sprite(G, 2, (s16)(x * 0x10 + 1), (s16)(y * 0x10 + 1), 0xf, 0xf));
    for (s16 i = 0; i < 6; i++)
        SW((u16)(i * 2 + 0xbdbc), (s16)mgr_02_grab_sprite(G, 2, (s16)(i * 0x10 + 1), 0x81, 0xf, 0xf));
    for (s16 i = 0; i < 8; i++)
        SW((u16)(i * 2 + 0xbdcc), (s16)mgr_02_grab_sprite(G, 2, (s16)(i * 0x10 + 1), 0x91, 0xf, 0xf));
    SW(0xbdc8, (s16)mgr_02_grab_sprite(G, 2, 0x61, 0x81, 0xf, 0xf));
    mgr_07_pool_shrink(G);
}

/* 10E8:7E0C - the film left (36 - DS:A038) */
void c_7e0c_film(void) {
    f1000_0602_fill(SCREEN_VIEW, 0xde, 0x56, 0xf, 9, 0);
    SB(MSGBUF, 0);
    ds_strcat(MSGBUF, f_e190_itoa((s16)(0x24 - W(0xa038)), 0x729a, 10));
    f_c059_text_transparent(STR(MSGBUF), 0xe0, 0x57, 10);
}

/* 10E8:7E72 - the kit on the right: the grenade type chosen (DS:9D76)
 * framed, the items taken, ammunition, bugs, film, the password's letters
 * found */
void c_7e72_kit(void) {
    mgr_19_copy_rect(G, PAGE1_VIEW, 0xb0, 0, 0x90, 100, SCREEN_VIEW, 0xb0, 0);
    s16 k = 0;
    while (W((u16)(W(0x9d76) * 2 + 0xb94c)) < 1) {
        if (++k >= 4) break;
        SW(0x9d76, (s16)(W(0x9d76) + 1));
        if (W(0x9d76) == 3) SW(0x9d76, 0);
    }
    if (k < 4) {
        s16 g = W(0x9d76);
        f1000_0602_fill(SCREEN_VIEW, (s16)(W((u16)(g * 4 + 0x2180)) - 1), (s16)(W((u16)(g * 4 + 0x2182)) - 1),
                        (s16)(W((u16)(g * 2 + 0xb94c)) * 6 + 8), 0xf, 9);
    }
    for (s16 i = 7; i >= 0; i--)
        if ((UW(EQUIP) & (1 << i)) && i != 3)
            mgr_31_sprite(G, SCREEN_VIEW, W((u16)(i * 4 + 0x2160)), W((u16)(i * 4 + 0x2162)), UW((u16)(i * 2 + 0xa03c)));
    if (B(EQUIP) & 4) c_7e0c_film();
    for (s16 i = 0; i < W(0x96f6); i++)
        mgr_31_sprite(G, SCREEN_VIEW, (s16)(i * 5 + W(0x218c)), W(0x218e), UW(0xa052));
    for (s16 i = 0; i < W(0x8dd6); i++)
        mgr_31_sprite(G, SCREEN_VIEW, (s16)(i * 0xd + W(0x2190)), W(0x2192), UW(0xa054));
    for (s16 i = 0; i < W(0xbb6e); i++)
        mgr_31_sprite(G, SCREEN_VIEW, (s16)((i & 1) * 9 + W(0x216c)), (s16)((i / 2) * 7 + W(0x216e)), UW(0xa042));
    for (s16 i = 0; i < W(0xcbac); i++)
        mgr_31_sprite(G, SCREEN_VIEW, (s16)(i * 6 + 0x104), (s16)((i & 1) * 10 + i + 0x3f), UW(0xa056));
    for (s16 g = 0; g < 3; g++)
        for (s16 i = 0; i < W((u16)(g * 2 + 0xb94c)); i++)
            mgr_31_sprite(G, SCREEN_VIEW, (s16)(i * 6 + W((u16)(g * 4 + 0x2180))), W((u16)(g * 4 + 0x2182)),
                          UW((u16)(g * 2 + 0xa04c)));
    s16 n = (s16)strlen(STR(PASSWORD));
    for (s16 i = 0;; i++) {
        if (i >= n) return;
        if (B((u16)(PWDOTS + i)) != '.') break;
    }
    f1000_0602_fill(SCREEN_VIEW, 0xf8, 0x58, 0x40, 9, 10);
    f_984c_frame(0xf8, 0x58, 0x40, 9, 2);
    f_c059_text_transparent(STR(PWDOTS), 0xfa, 0x59, 5);
}

/* 10E8:540C - the floor plan at (px, py), 3 pixels a cell: the rooms known
 * (or all, with the plan), the furniture, the marks */
void c_540c_plan(s16 px, s16 py) {
    SCREEN_VIEW->page = 1;
    f_c0f4_fill_xyxy(px, py, (s16)(px + 0x77), (s16)(py + 0x5f), 3);
    if (W(MODE) != 3) {
        f_984c_frame((s16)(px - 1), (s16)(py - 1), 0x79, 0x61, 7);
        for (s16 x = 0; x < 0x28; x++)
            for (s16 y = 0; y < 0x20; y++) {
                u16 c = CELL(x, y);
                if (!((B(ROOM((s8)B(RID + c), 8)) & 2) || (UW(EQUIP) & 0x8000))) continue;
                s16 sx = (s16)(x * 3 + px), sy = (s16)(y * 3 + py);
                u16 t = (u16)(s16)(s8)B(TILE + c);
                if (t == 0xffff) {
                    f_c0f4_fill_xyxy(sx, sy, (s16)(sx + 2), (s16)(sy + 2), B(RID + c) == 0 ? 0 : 3);
                    if (B(ROOM((s8)B(RID + c), 8)) & 0x10) f_c0f4_fill_xyxy(sx, sy, (s16)(sx + 2), (s16)(sy + 2), 0xc);
                } else {
                    u16 o = (u16)((t & 0x3f) * 0x14);
                    mgr_19_copy_rect(G, VIEW_PG2, (s16)((s16)W((u16)(o + 0x19a)) / 16 * 3),
                                     (s16)((s16)W((u16)(o + 0x19c)) / 16 * 3 + 0x80), 3, 3, SCREEN_VIEW, sx, sy);
                }
            }
    }
    for (s16 i = 0; i < 0x10; i++) {
        u16 r = (u16)(i * 10 + 0x9d78);
        if ((W(r + 8) != -1 && W(r + 6) == -9998) || W(r + 6) == -9999) {
            s16 mx = (s16)((s16)(W(r) * 3) / 16 + px), my = (s16)((s16)(W(r + 2) * 3) / 16 + py);
            f_c018_line((s16)(mx - 1), (s16)(my - 1), (s16)(mx + 1), (s16)(my + 1), 0xf);
            f_c018_line((s16)(mx + 1), (s16)(my - 1), (s16)(mx - 1), (s16)(my + 1), 0xf);
        }
    }
    SCREEN_VIEW->page = 0;
    mgr_19_copy_rect(G, PAGE1_VIEW, (s16)(px - 1), (s16)(py - 1), 0x7a, 0x62, SCREEN_VIEW, (s16)(px - 1), (s16)(py - 1));
}

/* an item's box on the equipment screen (DS:220C: x0 y0 x1 y1) */
#define BOX(i, f) W((u16)((i) * 8 + 0x220c + (f)))
static void box_copy(const CaView *src, s16 i) {
    mgr_19_copy_rect(G, src, BOX(i, 0), BOX(i, 2), (s16)(BOX(i, 4) - BOX(i, 0) + 1), (s16)(BOX(i, 6) - BOX(i, 2) + 1),
                     SCREEN_VIEW, BOX(i, 0), BOX(i, 2));
}

/* 10E8:79EA - the equipment (equip2.pic): pick five things with the arrow
 * keys and space (Esc when done); choose 0 only sets up the sprites */
void c_79ea_equipment(s16 choose) {
    mgr_17_pool_init(G);
    f_c42a_load_pic(0x20d5, 3);                         /* "equip2.pic" */
    for (s16 i = 0; i < 0xf; i++) {
        u16 r = (u16)(i * 8);
        SW((u16)(i * 2 + 0xa03c),
           (s16)mgr_02_grab_sprite(G, 3, W(0x2194 + r), W(0x2196 + r), (s16)(W(0x2198 + r) - W(0x2194 + r) + 1),
                                   (s16)(W(0x219a + r) - W(0x2196 + r) + 1)));
    }
    mgr_07_pool_shrink(G);
    /* GFX#27(0x1BA8, 0x1BA8): EGA palette, nothing on MCGA */
    for (s16 i = 0; i < 0xd; i++) SW((u16)(i * 4 + 0x2160), (s16)(W((u16)(i * 4 + 0x2160)) + 6));
    SW(0x96f6, 6);
    SW(0x8dd6, 3);
    SB(ROOM(0, 8), (u8)(B(ROOM(0, 8)) | 2));
    c_540c_plan(0xb4, 100);
    if (choose == 0) {
        f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 200, 5);
        return;
    }
    c_0662_sound(0x27);
    s16 left = 5;
    SW(EQUIP, 1);
    s16 sel = 1;
    c_7e72_kit();
    for (;;) {
        mgr_03_recolor(G, SCREEN_VIEW, BOX(sel, 0), BOX(sel, 2), (s16)(BOX(sel, 4) - BOX(sel, 0) + 1),
                       (s16)(BOX(sel, 6) - BOX(sel, 2) + 1), 1, 0xb);
        f_c082_delay(0xf);
        s16 key;
        do {
            key = -1;
            if ((B(FLAGS) & 0x10) && !machine_key_typed(P->mc)) {   /* the joystick */
                s16 jx, jy;
                key = f_9bc2_direction(&jx, &jy);       /* (C734) */
                if (f_9c3e_button(0)) key = 0x20;
                if (f_9c3e_button(1)) key = 0x1b;
            } else {
                key = f_99b8_get_key();
            }
        } while (key == -1);
        s16 prev = sel;
#define NB(s, k) W((u16)((s) * 8 + 0x2100 + 2 * (k)))   /* the neighbours: up, down, left, right */
        switch ((u16)key) {
        case 1: case 0x4800: sel = NB(sel, 0); break;
        case 2: case 0x4900: sel = NB(sel, 3); sel = NB(sel, 0); break;
        case 3: case 0x4d00: sel = NB(sel, 3); break;
        case 4: case 0x5100: sel = NB(sel, 1); sel = NB(sel, 3); break;
        case 5: case 0x5000: sel = NB(sel, 1); break;
        case 6: case 0x4f00: sel = NB(sel, 2); sel = NB(sel, 1); break;
        case 7: case 0x4b00: sel = NB(sel, 2); break;
        case 8: case 0x4700: sel = NB(sel, 0); sel = NB(sel, 2); break;
        case 0x1b: left = -1; break;
        case 0xd: case 0x20: {
            u16 bit = (u16)(1u << (sel & 0x1f));
            if (UW(EQUIP) & bit) {
                SW(EQUIP, (s16)(UW(EQUIP) & ~bit));
                box_copy(PAGE1_VIEW, sel);
                left++;
            } else if (left != 0) {
                SW(EQUIP, (s16)(UW(EQUIP) | bit));
                box_copy(VIEW_PG3, sel);
                left--;
            }
            u16 e = UW(EQUIP);
            SW(EQUIP, (s16)((e & 0x7ffe) + ((e & 2) == 0)));   /* the pistol unless the UZI */
            SW(0xbb6e, (B(EQUIP) & 8) ? 10 : 0);              /* bugs */
            for (s16 i = 0; i < 3; i++) SW((u16)(i * 2 + 0xb94c), 0);
            if (UW(EQUIP) & 0x800) { SW(0xb94c, 2); SW(0xb94e, 2); SW(0xb950, 2); }
            for (s16 i = 0; i < 3; i++)
                if (UW(EQUIP) & (0x100 << i)) SW((u16)(i * 2 + 0xb94c), 8);
            c_7e72_kit();
            break;
        }
        default: break;
        }
#undef NB
        box_copy((UW(EQUIP) & (1u << (prev & 0x1f))) ? VIEW_PG3 : PAGE1_VIEW, prev);
        if (left == -1) break;
    }
    c_0662_sound(1);
}

/* 10E8:6CB1 - the alarm level (DS:91EA, at least t/4 x (skill + 4)) and,
 * for a new room r, each room's distance from it in doors (room +C) */
void c_6cb1_alarm(s16 r, s16 t) {
    if (t != 0) SW(0x91dc, 0);
    s16 lev = W(LEVEL);
    SW(0xc86e, r);
    if (W(MODE) == 2) {
        if (r == -1) SW(0xc86e, W(ENTRY));
        r = W(ENTRY);
    }
    SW(0x91ea, f_c182_clamp(W(0x91ea), (s16)((s16)(t / 4) * (lev + 4)), 9999));
    if (r == W(0x2032)) return;
    for (s16 i = 0; i <= W(NROOMS); i++) SW(ROOM(i, 0xc), -1);
    SW(ROOM(r, 0xc), 0);
    bool done;
    do {
        done = true;
        for (s16 i = 0; i < W(NDOORS); i++) {
            s16 a = (s8)B(DOOR(i, 0)), b = (s8)B(DOOR(i, 1));
            if (a == 0 && b == 0) continue;
            s16 db = W(ROOM(b, 0xc));
            if (db != -1 && (W(ROOM(a, 0xc)) == -1 || db + 1 < W(ROOM(a, 0xc)))) {
                SW(ROOM(a, 0xc), (s16)(W(ROOM(b, 0xc)) + 1));
                done = false;
            }
            s16 da = W(ROOM(a, 0xc));
            if (da != -1 && (W(ROOM(b, 0xc)) == -1 || da + 1 < W(ROOM(b, 0xc)))) {
                SW(ROOM(b, 0xc), (s16)(W(ROOM(a, 0xc)) + 1));
                done = false;
            }
        }
    } while (!done);
    SW(ROOM(0, 0xc), 999);
}


/* 10E8:7155 - guard i's place (none past 3 or 5 + 2 x skill, or when
 * DS:CF88 has run out) */
void c_7155_guard(s16 i) {
    s16 cap = W(0xbb6a) == 0 ? 3 : 5;
    if (!(i <= cap + W(LEVEL) * 2 && W(0xcf88) != 0)) return;
    s16 spread = (s16)((4 - W(LEVEL)) * 0x4b);
    s16 tries = 0;
    if (W(MODE) == 2) {                                 /* at a door to the outside */
        SW(MAN(i, 2), -1);
        do {
            s16 k = f_c169_random(W(NDOORS));
            if ((s8)B(DOOR(k, 0)) == 0 && (s8)B(DOOR(k, 1)) != 0 && W(ENTRY) != (s8)B(DOOR(k, 1))) {
                SW(MAN(i, 0x12), (s8)B(DOOR(k, 1)));
                s16 d2 = (s16)((s8)B(DOOR(k, 4)) * 2);
                SW(MAN(i, 2), (s16)((s8)B(DOOR(k, 2)) + W((u16)(d2 + 0x6ae))));
                SW(MAN(i, 4), (s16)((s8)B(DOOR(k, 3)) + W((u16)(d2 + 0x6b8))));
                SW(MAN(i, 0xc), (s16)(d2 + 1));
            }
            if ((s8)B(DOOR(k, 1)) == 0 && (s8)B(DOOR(k, 0)) != 0 && W(ENTRY) != (s8)B(DOOR(k, 0))) {
                SW(MAN(i, 0x12), (s8)B(DOOR(k, 0)));
                SW(MAN(i, 2), (s8)B(DOOR(k, 2)));
                SW(MAN(i, 4), (s8)B(DOOR(k, 3)));
                SW(MAN(i, 0xc), (s16)((((s8)B(DOOR(k, 4)) + 2) & 3) * 2 + 1));
            }
        } while (W(MAN(i, 2)) == -1 && ++tries < 999);
        SW(MAN(i, 2), (s16)(W(MAN(i, 2)) * 0x10 + 8));
        SW(MAN(i, 4), (s16)(W(MAN(i, 4)) * 0x10 + 8));
    } else if (W(0xbb6a) == 0 || W(MODE) != 0) {        /* anywhere, far enough from the player */
        do {
            SW(MAN(i, 2), (s16)(f_c169_random(0x28) * 0x10 + 8));
            SW(MAN(i, 4), (s16)(f_c169_random(0x20) * 0x10 + 8));
            SW(MAN(i, 0x12), (s8)B(RID + CELL(W(MAN(i, 2)) / 16, W(MAN(i, 4)) / 16)));
            s16 ay = f_e8b2_abs((s16)(W(MAN(i, 4)) - W(0xbb7c)));
            s16 ax = f_e8b2_abs((s16)(W(MAN(i, 2)) - W(0xbb72)));
            s16 rm = W(MAN(i, 0x12));
            if (rm != 0 && (W(0xbdde) != rm || W(MODE) == 3)) {
                if ((s8)B(TILE + CELL(W(MAN(i, 2)) / 16, W(MAN(i, 4)) / 16)) == -1 &&
                    (rm == W(ENTRY) || rm == W(0x96ee) || W(0xa8ec) == 0 || W(ENTRY) < 1)) {
                    bool far = spread <= ax + ay;
                    spread--;
                    if (far) break;
                }
            }
        } while (++tries < 999);
    } else {                                            /* in the room the player came for */
        if (W(0xa8ec) > 0x10 && W(0xbdde) == W(ENTRY)) return;
        do {
            SW(MAN(i, 2), (s16)(f_c169_random(0x28) * 0x10 + 8));
            SW(MAN(i, 4), (s16)(f_c169_random(0x20) * 0x10 + 8));
            SW(MAN(i, 0x12), (s8)B(RID + CELL(W(MAN(i, 2)) / 16, W(MAN(i, 4)) / 16)));
            if (W(MAN(i, 0x12)) == W(ENTRY) && (s8)B(TILE + CELL(W(MAN(i, 2)) / 16, W(MAN(i, 4)) / 16)) == -1) break;
        } while (++tries < 999);
    }
    if (tries < 999) {
        SW(0xcf88, (s16)(W(0xcf88) - 1));
        SW(MAN(i, 0), 0x80);
        SW(MAN(i, 6), -1);
        SW(MAN(i, 0xa), 0);
        SW(MAN(i, 0xc), 1);
        SW(MAN(i, 0x10), 0);
        SW(MAN(i, 0x14), 0);
        SW(MAN(i, 0xe), 0);
        SW(MAN(i, 0x1a), 0);
        SW(MAN(i, 0x18), 0);
        SW(MAN(i, 0x16), 0);
    }
}

/* 10E8:070E - the way in: the equipment, then which door (or, in states
 * 7, 8, 10, the room the player is in), the guards, the player at the door */
void c_070e_enter(void) {
    s16 doors[8] = {0};
    s16 x = 0, y = 0;
    if (W(MODE) == 1 || W(MODE) == 2 || W(MODE) == 3) {
        SW(EQUIP, 0xc1);
        if (W(MODE) == 2 || W(MODE) == 3) {
            SW(0xb94c, 4);
            if (W(MODE) == 2) SW(EQUIP, 0xc2);
            else SB(EQUIP, (u8)(B(EQUIP) & 0x7f));
        }
        c_79ea_equipment(0);
        c_7e72_kit();
    } else {
        c_79ea_equipment(1);
    }
    /* GFX#27(0x1BA8, 0x1BA8) */
    SB(ROOM(0, 8), (u8)(B(ROOM(0, 8)) | 2));
    c_540c_plan(0xb4, 100);
    SCREEN_VIEW->bg = 1;
    SW(0xbb72, 0x148);
    SW(0xbb7c, 0x108);
    if (W(MODE) == 1 || W(MODE) == 2 || W(MODE) == 3) {
        SW(0xbdde, W(ENTRY));
        s16 e = W(ENTRY);
        x = (s16)((s8)B(ROOM(e, 2)) / 2 + (s8)B(ROOM(e, 0)));
        y = (s16)((s8)B(ROOM(e, 3)) / 2 + (s8)B(ROOM(e, 1)));
        if (W(MODE) == 3) {
            y = (s16)((s8)B(ROOM(e, 3)) + (s8)B(ROOM(e, 1)) - 1);
            SW(0xc86e, W(ENTRY));
        }
        if (W(MODE) == 1) SW(ENTRY, -1);
        SW(0x1c42, 1);
        SB(TILE + (u16)(x * 0x20 + (y - (W(MODE) == 3))), 0xe);
        if (W(MODE) == 2)
            for (s16 i = 0; i < W(NDOORS); i++) {
                if ((s8)B(DOOR(i, 0)) == W(ENTRY)) SB(ROOM((s8)B(DOOR(i, 1)), 8), (u8)(B(ROOM((s8)B(DOOR(i, 1)), 8)) | 2));
                if ((s8)B(DOOR(i, 1)) == W(ENTRY)) SB(ROOM((s8)B(DOOR(i, 0)), 8), (u8)(B(ROOM((s8)B(DOOR(i, 0)), 8)) | 2));
            }
    } else {
        SW(0xbdde, -1);
        s16 n = 0;
        for (s16 i = 0; i < W(NDOORS); i++) {
            s8 a = (s8)B(DOOR(i, 0)), b = (s8)B(DOOR(i, 1));
            if ((a == 0 && b != 0) || (b == 0 && a != 0)) {     /* a door to the outside */
                doors[n++] = i;
                ds_strcpy(MSGBUF, 0x1c26);                       /* "" */
                ds_strcat(MSGBUF, f_e190_itoa(n, 0x42b8, 10));
                f_c059_text_transparent(STR(MSGBUF), (s16)((s8)B(DOOR(i, 2)) * 3 + 0xb4), (s16)((s8)B(DOOR(i, 3)) * 3 + 0x62),
                                        W(CGA) == 0 ? 0xf : 4);
            }
        }
        s16 k = doors[0];
        if (n > 1) {
            ds_strcpy(MSGBUF, 0x1c27);                           /* "Which door?" */
            for (s16 i = 0; i < n; i++) {
                ds_strcat(MSGBUF, 0x1c37);                       /* "Door #" */
                ds_strcat(MSGBUF, f_e190_itoa((s16)(i + 1), 0x42b8, 10));
                ds_strcat(MSGBUF, 0x1c3e);
            }
            s16 r = c_34c0_dialog(MSGBUF, 0xb4, 0x40);
            if (r != -1) k = doors[r];
        }
        s8 a = (s8)B(DOOR(k, 0)), b = (s8)B(DOOR(k, 1));
        if (a == 0 && b != 0) {
            SW(0xbdde, b);
            s16 d2 = (s16)((s8)B(DOOR(k, 4)) * 2);
            x = (s16)((s8)B(DOOR(k, 2)) + W((u16)(d2 + 0x6ae)));
            y = (s16)((s8)B(DOOR(k, 3)) + W((u16)(d2 + 0x6b8)));
            SW(0x1c42, (s16)(d2 + 1));
        }
        a = (s8)B(DOOR(k, 0)); b = (s8)B(DOOR(k, 1));
        if (b == 0 && a != 0) {
            SW(0xbdde, a);
            x = (s8)B(DOOR(k, 2));
            y = (s8)B(DOOR(k, 3));
            SW(0x1c42, (s16)((((s8)B(DOOR(k, 4)) + 2) & 3) * 2 + 1));
        }
        SB(TILE + CELL(x, y), (u8)(B(TILE + CELL(x, y)) | 0x80));
        if (W(TSITE) != -1) c_6cb1_alarm(W(ENTRY), 0);
    }
    if (W(MODE) == 2) c_6cb1_alarm(W(ENTRY), 999);
    SW(0x1c44, W(0x1c42));
    for (s16 i = 0; i < 0x10; i++) SW((u16)(i * 10 + 0x9d80), -1);
    for (s16 i = 0; i <= 8; i++) {
        SW((u16)(i * 2 + 0x42d4), 0);
        SW((u16)(i * 2 + 0x42c2), 0);
        SW((u16)(i * 2 + 0x42f8), 0);
        SW((u16)(i * 2 + 0x42e6), 0);
        SW(MAN(i, 0), 0);
    }
    c_7155_guard(0);
    SB(MAN(0, 0), (u8)(B(MAN(0, 0)) | 0x80));
    for (s16 i = 1; i <= W(LEVEL) + 1; i++)
        if (W(MODE) != 2) c_7155_guard(i);
    for (s16 i = 0; i < 0x18; i++) SW((u16)(i * 2 + 0xa1ae), 0);
    SW(0xbb72, (s16)(x * 0x10 + 8));
    SW(0xbb7c, (s16)(y * 0x10 + 8));
    SW(0x430a, 0);
    SW(0xbdde, -1);
    if (W(MODE) == 2 || W(MODE) == 3) {
        SW(0xa03a, (s16)(W(0xbb72) / 16));
        SW(0xa05c, (s16)(W(0xbb7c) / 16));
        if (W(MODE) == 3) {
            c_6cb1_alarm(1, 0xf0);
            SB(TILE + CELL(W(0xa03a), W(0xa05c)), 2);
        }
    }
}

/* 10E8:34E2 - the closing message */
static void c_34e2_closing(void) {
    u16 text;
    if (W(0xbdde) == 0) {
        SW(0xc9e6, W(0xbb58));
        if (W(0xa8ec) < 0x41 || (W(MODE) != 3 && W(MODE) != 2) || W(0xcbbc) != 0) text = 0x1e51;   /* "You quickly slip out..." */
        else text = 0x1e27;                                                                         /* "You have eliminated..." */
    } else {
        SW(0xc9e6, -1);
        if (W(0xc88a) < 0x101) {
            s16 lim = (B(EQUIP) & 0x40) == 0 ? 1 : 3;
            text = lim < W(0xcbac) ? 0x1dbb : 0x1dee;   /* "You slump to the ground..." / "The prisoner is released..." */
        } else {
            text = 0x1d94;                              /* "You are overcome by gas..." */
        }
    }
    ds_strcpy(MSGBUF, text);
    SW(0xc5fe, 1);
    c_34c0_dialog(MSGBUF, 0x20, 100);
    f_c082_delay(0x78);
}

/* 10E8:0018 - main */
static void c_0018_main(void) {
    u8 *env = ENV;
    if (env[ENV_STATE] == 7) SW(MODE, 1);
    if (env[ENV_STATE] == 8) SW(MODE, 2);
    if (env[ENV_STATE] == 10) SW(MODE, 3);
    if (B(FLAGS) & 0x20) SW(MODE, 0);                   /* (before the state is loaded: never) */
    env[ENV_STATE] = 0xff;
    f_a6dd_load_state(0x6c);                            /* "env.sve" */
    SW(SPEED, (s16)((W(0xc600) >> 8) & 3));
    s16 lev = W(LEVEL);
    SW(DIFF, lev);
    SW(LEVEL, (s16)(lev - (UW(0xc600) & 3) + 1));
    if (W(MODE) == 2) SW(LEVEL, (s16)(W(LEVEL) + 1));
    if (W(MODE) == 0) SW(0x8dd0, ENVW(0x48));
    if (W(DIFF) == 0) SW(LEVEL, 0);
    else SW(LEVEL, (s16)(W(LEVEL) + f_c182_clamp((s16)((s16)(W(0x8dd0) * W(DIFF)) / 0x32), 0, 1)));
    SW(LEVEL, f_c182_clamp(W(LEVEL), 0, 4));
    SW(TSITE, -1);
    if (W(MODE) == 0)
        for (s16 i = 0; i < W(NSITES); i++)
            if (W((u16)(i * 0x10 + 0x6fe)) == W(ORGNO) && W((u16)(i * 0x10 + 0x702)) == W(CITYNO)) SW(TSITE, i);
    s16 v = W((u16)(W(TSITE) * 0x10 + 0x70c));
    if (v < 0 && v != -3) SW(TSITE, -1);
    if (W(MODE) == 2) SW(TSITE, (s16)(s8)env[0xc]);
    u16 hour = (u16)(((u32)UW(CLOCK) / 0x3c) % 0x18);
    SW(HOUR, (s16)hour);
    SW(NIGHT, hour < 8 || hour > 0x13);
    SW(0xbb66, 1);
    SW(0xcf88, (s16)(W(LEVEL) * 4 + 8));
    if (W(MODE) == 2) SW(0xcf88, (s16)(W(DIFF) * 2 + 4));
    if (W(MODE) == 3) SW(0xcf88, (s16)(W(DIFF) * 2 + 2));
    if (W(MODE) == 1) SW(0xcf88, (s16)(W(LEVEL) * 3 + 3));
    /* FUN_1000_05B9 x3: the overlays are bound already */
    msc_srand((u16)((W(CITYNO) + 0xd) * (W(ORGNO) + 7) * 0x17 + (UW(WORLDSEED) & 0x3fff)));
    u16 seg = mgr_00_alloc_page(G, 3);
    SW(0x1c24, (s16)seg);
    mgr_24_set_page(G, 3, seg);
    SCREEN_VIEW->font = 1;
    SCREEN_VIEW->bg = 0xf;
    c_06f6_palette(0);
    mgr_17_pool_init(G);
    f_c42a_load_pic(0x74, 2);                           /* "camera.pic" */
    SW(0x9b6e, (s16)mgr_02_grab_sprite(G, 2, 0, 0, 0xc4, 0x70));
    SW(0x9b70, (s16)mgr_02_grab_sprite(G, 2, 200, 0, 0x48, 0x3d));
    mgr_07_pool_shrink(G);
    c_5b2d_sprites();
    mgr_19_copy_rect(G, VIEW_PG2, 0, 0xa0, 0x140, 0x28, PAGE1_VIEW, 0, 0xa0);
    f_c42a_load_pic(W(MODE) == 3 ? 0x89 : 0x7f, 2);     /* "guys2.pic" / "guys3.pic" */
    mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0xa0, 0x140, 0x28, VIEW_PG2, 0, 0xa0);
    c_44e4_building();
    c_d1ec_seed();
    c_38bb_password();
    if ((B(FLAGS) & 0x20) || W(TSITE) == 0 || (UW(0xbdf0) & (u16)(1u << (B(CITYNO) & 0x1f)))) SW(0xbb6a, 1);
    if (W(TSITE) == 0 && W(LEVEL) < 4) SW(LEVEL, (s16)(W(LEVEL) + 1));
    if (W(0xbb6a) != 0) SW(0xcf88, (s16)(W(0xcf88) + W(LEVEL) * 2));
    s16 b = f_60f5_link(W(ORGNO), W(CITYNO), 0);
    if (b != -1)
        for (s16 i = 0; i <= W(NROOMS); i++) {
            u32 bit = 1ul << (i & 0x1f);
            if ((UW((u16)(b * 0xc + 0xb06)) & (u16)bit) | (UW((u16)(b * 0xc + 0xb08)) & (u16)(bit >> 16)))
                SB(ROOM(i, 8), (u8)(B(ROOM(i, 8)) | 2));
        }
    f_c42a_load_pic((B(FLAGS) & 2) ? 0x93 : 0x9e, 1);   /* "equip1.pic" / "equip1m.pic" */
    if (W(MODE) == 0) mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0x140, 200, SCREEN_VIEW, 0, 0);
    f_9b17_flush();
    c_070e_enter();
    /* GFX#27(0x1BA8, 0x1BA8) */
    tac_numlock(true);
    SB(0x42a9, 3); SB(0x42a8, 5); SB(0x42ab, 0); SB(0x42aa, 8);
    /* int86(0x10, &r, &r) with AX=0305 BX=0008: meant as INT 16h's repeat rate, but INT 10h
     * reads the cursor (CX DX; DS:42A8 is not compared) */
    SW(0x42ac, 0x0607); SW(0x42ae, 0);
    do {
        c_0bcb_turn();
        s16 d = W(SPEED) == 0 ? 6 : W(SPEED) == 1 ? 4 : 2;
        f_c082_delay(d);
        c_26b0_missiles(0);
        f_c082_delay(W(SPEED) == 0 ? 6 : W(SPEED) == 1 ? 4 : 2);
    } while (W(0xc86c) == 0);
    tac_numlock(false);
    c_34e2_closing();
    env[ENV_STATE] = (B(FLAGS) & 0x20) ? 0x11 : 0;
    env[8] = B(0xc9e6);
    env[9] = W(0xcbb8) == 0 ? 0 : (u8)f_c182_clamp((s16)(W(0xcbb8) * 10 + 0x14), 0, (s16)(W(0xcf88) * 10));
    env[10] = B(0xbb7a);
    env[0xb] = B(0xcbac);
    env[0xd] = (B(0xbb7a) & 4) == 0;
    env[0xf] = (u8)(W(0xa8ec) / 0x3c);
    SW(0xc600, (s16)((UW(0xc600) & 0xfcff) | ((u16)B(SPEED) << 8)));
    b = f_60f5_link(W(ORGNO), W(CITYNO), 0);
    if (b != -1)
        for (s16 i = 0; i <= W(NROOMS); i++)
            if (B(ROOM(i, 8)) & 2) {
                u32 bit = 1ul << (i & 0x1f);
                SW((u16)(b * 0xc + 0xb06), (s16)(UW((u16)(b * 0xc + 0xb06)) | (u16)bit));
                SW((u16)(b * 0xc + 0xb08), (s16)(UW((u16)(b * 0xc + 0xb08)) | (u16)(bit >> 16)));
            }
    f_a2f6_save_state(0xaa);                            /* "env.sve" (FUN_C7D2 = GAME's AAD4) */
    c_0662_sound(0);
    c_063d_leave(0);
    mgr_08_free_page(G, 3);
    f_aaa0_disk_check((B(FLAGS) & 0x20) ? 1 : 2, 1);   /* FUN_CF7C (FINAL's AAA0): back to disk 1 or 2 */
}

/* ------------------------------------------------------------ running */
static bool tac_load(CaProg *g, CaMachine *mc) {
    memset(g, 0, sizeof *g);
    CaExe exe;
    if (!ca_exe_load("TAC.EXE", &exe)) return false;
    if (exe.image_len != TAC_IMAGE_LEN || ca_crc32(0, exe.image, exe.image_len) != TAC_IMAGE_CRC) {
        ca_set_error("TAC.EXE is not the build this port supports");
        ca_exe_free(&exe);
        return false;
    }
    g->ds = calloc(1, 0x10000);
    memcpy(g->ds, exe.image + TAC_DGROUP, exe.image_len - TAC_DGROUP);
    ca_exe_free(&exe);
    g->name = "TAC.EXE";
    g->mc = mc;
    g->g = mc->gfx;
    g->map = tac_dsmap;
    g->nmap = tac_ndsmap;
    g->gmap = tac_gmap;
    g->ngmap = tac_ngmap;
    g->clue_shown = c_4392_show;      /* 10E8:8106 (GAME's 3FA6) calls 4392 where GAME calls 03EA */
    return true;
}

static void tac_free(CaProg *g) {
    if (g->have_cat) ca_cat_close(&g->cat);
    prog_anim_release(g);
    free(g->ds);
    memset(g, 0, sizeof *g);
}

int tac_run(CaMachine *mc) {
    static CaProg tac;               /* static: survives longjmp unchanged */
    if (!tac_load(&tac, mc)) return -1;
    CaProg *save = P;
    P = &tac;
    mc->dgroup = tac.ds;
    if (setjmp(tac.exit_jb) == 0) c_0018_main();
    mc->dgroup = NULL;
    int next = mc->env[ENV_STATE];
    bool todo = tac.not_ported;
    P = save;
    tac_free(&tac);
    return todo ? -2 : next;
}
