/* TAC.EXE: a turn - the room the player is in, his keys and moves
 * (10E8:0BCB, 0F4C, 5674, 3407). */
#include "tac_int.h"

/* 10E8:44A1 / 44C2 - the screen to page 3 and back (around a dialog) */
void c_44a1_save_screen(void) { mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 0x140, 200, VIEW_PG3, 0, 0); }
void c_44c2_restore_screen(void) { mgr_19_copy_rect(G, VIEW_PG3, 0, 0, 0x140, 200, SCREEN_VIEW, 0, 0); }

/* 10E8:5B0D - sprite n (DS:BC7C) at (x, y) */
void c_5b0d_sprite(s16 n, s16 x, s16 y) { mgr_31_sprite(G, SCREEN_VIEW, x, y, UW((u16)(n * 2 + 0xbc7c))); }

/* 10E8:5AB6 - a distance: the longer side plus half the shorter */
s16 c_5ab6_distance(s16 dx, s16 dy) {
    s16 a = f_e8b2_abs(dx), b = f_e8b2_abs(dy);
    return b < a ? (s16)(b / 2 + a) : (s16)(a / 2 + b);
}

/* 10E8:2C73 - a dot */
void c_2c73_dot(s16 x, s16 y, s16 c) { f_c018_line(x, y, x, y, c); }

/* 10E8:2C8D - guard i is out of it: his dot off the plan, the room marked,
 * DS:CBB8 counts them */
void c_2c8d_down(s16 i) {
    s16 x = (s16)((s16)(W(MAN(i, 2)) * 3) / 16 + 0xb4), y = (s16)((s16)(W(MAN(i, 4)) * 3) / 16 + 100);
    mgr_19_copy_rect(G, PAGE1_VIEW, x, y, 2, 2, SCREEN_VIEW, x, y);
    SW(0x430a, (s16)(W(0x430a) + 1));
    u16 r = ROOM(W(MAN(i, 0x12)), 8);
    SB(r, (u8)(B(r) | 8));
    SW(0xcbb8, (s16)(W(0xcbb8) + 1));
    SW(MAN(i, 0x1a), 9999);
}

/* 10E8:B969 - "hh:mm:ss": the clock (DS:91E8) after t frames */
static u16 c_b969_clock(s16 t) {
    u16 m = (u16)((u16)(t / 60 + W(CLOCK)) % 0x5a0);
    s16 h = (s16)((s16)m / 60), mm = (s16)((s16)m % 60), ss = (s16)(t % 60);
    SB(0x364c, (u8)(h / 10 + '0'));
    SB(0x364d, (u8)(h % 10 + '0'));
    SB(0x364f, (u8)(mm / 10 + '0'));
    SB(0x3650, (u8)(mm % 10 + '0'));
    SB(0x3652, (u8)(ss / 10 + '0'));
    SB(0x3653, (u8)(ss % 10 + '0'));
    return 0x364c;
}

/* 10E8:3407 - the status line: the clock, "Disguise" or "GAS" flashing */
static void c_3407_status(void) {
    f_c0f4_fill_xyxy(0x7b, 2, 0xa8, 9, 1);
    if ((B(0xa8ec) & 4) == 0) {
        if (W(0x91dc) != 0) { f_c059_text_transparent(STR(0x1d8b), 0x7c, 2, 2); return; }   /* "Disguise" */
    } else if (B(ROOM(W(0xbdde), 8)) & 0x10) {
        f_c059_text_transparent(STR(0x1d87), 0x84, 2, 0xc);                           /* "GAS" */
        return;
    }
    f_c059_text_transparent(STR(c_b969_clock(W(0xa8ec))), 0x7c, 2, 0xf);
}

/* 10E8:5674 - room r on the left: the floor, the furniture (+0x10 lines
 * down: open/searched), the frame, a copy on page 1, the room's name, the kit */
void c_5674_room(s16 r) {
    f_c0f4_fill_xyxy(0, 0, 0xac, 200, 1);
    for (s16 y = 0; y < 200; y = (s16)(y + 2)) f_c018_line(0, y, 0xac, y, 5);
    f_c018_line(0xab, 0, 0xab, 199, 0xf);
    f_c018_line(0xac, 0, 0xac, 199, 5);
    s16 w = (s16)((s8)B(ROOM(r, 2)) * 0x10), h = (s16)((s8)B(ROOM(r, 3)) * 0x10);
    SW(0xc5fa, (s16)(0x58 - w / 2));
    SW(0xc602, (s16)(0x6c - h / 2));
    SW(0x9b6a, (s16)(W(0xc5fa) + w - 1));
    SW(0x9b74, (s16)(h + W(0xc602) - 1));
    for (s16 x = 0; x < (s8)B(ROOM(r, 2)); x++)
        for (s16 y = 0; y < (s8)B(ROOM(r, 3)); y++)
            mgr_19_copy_rect(G, VIEW_PG2, 0, 0x70, 0x10, 0x10, SCREEN_VIEW, (s16)(x * 0x10 + W(0xc5fa)), (s16)(y * 0x10 + W(0xc602)));
    SW(0xb910, (s16)((s8)B(ROOM(r, 0)) << 4));
    SW(0xb916, (s16)((s8)B(ROOM(r, 1)) << 4));
    SW(0x9b6a, (s16)((s8)B(ROOM(r, 2)) * 0x10 + W(0xb910) - 1));
    SW(0x9b74, (s16)((s8)B(ROOM(r, 3)) * 0x10 + W(0xb916) - 1));
    for (s16 y = 0; y < (s8)B(ROOM(r, 3)); y++)
        for (s16 x = 0; x < (s8)B(ROOM(r, 2)); x++) {
            u16 t = (u16)(s16)(s8)B(TILE + (u16)(y + ((s8)B(ROOM(r, 0)) + x) * 0x20 + (s8)B(ROOM(r, 1))));
            if (t == 0xffff) continue;
            s16 sy = W(OBJ(t & 0x3f, 2));
            if (t & 0x80) sy = (s16)(sy + 0x10);
            mgr_19_copy_rect(G, VIEW_PG2, W(OBJ(t & 0x3f, 0)), sy, 0x10, 0x10, SCREEN_VIEW,
                             (s16)(x * 0x10 + W(0xc5fa)), (s16)(y * 0x10 + W(0xc602)));
        }
    f_984c_frame((s16)(W(0xc5fa) - 1), (s16)(W(0xc602) - 1), (s16)((s8)B(ROOM(r, 2)) * 0x10 + 1),
                 (s16)((s8)B(ROOM(r, 3)) * 0x10 + 1), 0xb);
    mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 0xac, 200, PAGE1_VIEW, 0, 0);
    f_984c_frame(0x1a, 0, 0x8f, 0x12, 7);
    f1000_0602_fill(SCREEN_VIEW, 0x1b, 1, 0x8d, 0x10, 1);
    u16 name = W(MODE) == 3 ? 0x2000 : (u16)(W(ROOM(W(0xbdde), 0xa)) * 0x16 + 0xb2);   /* "Street" / the room type */
    f_c059_text_transparent(STR(name), 0x20, 2, 0xf);
    c_7e72_kit();
}

/* 10E8:0F4C - the player: his state (hit, gassed), the key, walking (keypad
 * digits) or jumping (arrows, Shift+keypad), turning, the walls, picking up a guard's
 * uniform */
/* The port's game controller (not the original: see machine_pad_smart):
 * the first button does what the thing in front of Max asks for, as the
 * keyboard would (the original fired with it when a guard was in the
 * sights; the controller fires with its top button) - opens what is shut (F1),
 * then takes its photograph (F2, with the camera and film), plants a bug in
 * it (F3, with bugs left, one a room), sits at a terminal searched for its
 * letter of the password (F4); else searches it (F1: shuts what is open,
 * reads its name, the MacGuffin, the local agent). The thing in front as
 * 10E8:2FC9 finds it (furniture of his room, else his own cell), without
 * keeping it. */
static s16 c_pad_action(void) {
    s16 f = W(0x1c42);
    s16 x = (s16)((s16)(PDX(f) * 3 + W(0xbb72)) / 16), y = (s16)((s16)(PDY(f) * 3 + W(0xbb7c)) / 16);
    s16 t = (s8)B((u16)(TILE + x * 0x20 + y));
    u16 r = ROOM(W(0xbdde), 0);
    if (!(t != -1 && (t & 0x3f) > 7 && x >= (s8)B(r) && x < (s8)B(r + 2) + (s8)B(r) &&
          y >= (s8)B(r + 1) && y < (s8)B(r + 3) + (s8)B(r + 1)))
        t = (s8)B((u16)(TILE + W(0xb3fc) * 0x20 + W(0xb408)));
    if (t == -1) return 0x3b00;
    u16 o = UW(OBJ(t & 0x3f, 4));
    if ((o & 2) && !(t & 0x80)) return 0x3b00;                              /* shut: open it */
    if ((o & 8) && !(t & 0x40) && (B(EQUIP) & 4) && W(0xa038) < 0x24) return 0x3c00;
    if ((o & 4) && W(0xbb6e) > 0 && !(B(ROOM(W(0xbdde), 8)) & 4)) return 0x3d00;
    if ((o & 0x200) && (t & 0x40)) return 0x3e00;
    return 0x3b00;
}

static void c_0f4c_player(void) {
    s16 lim = (B(EQUIP) & 0x40) == 0 ? 1 : 3;           /* the vest takes more hits */
    if (lim < W(0xcbac)) SW(0xc86c, 1);
    if ((B(ROOM(W(0xbdde), 8)) & 0x10) && (B(EQUIP) & 0x20) == 0) SW(0xc88a, (s16)(W(0xc88a) + 2));   /* gas, no mask */
    if (W(0xc88a) != 0) {
        SW(0xc88a, (s16)(W(0xc88a) - 1));
        if (W(0xc88a) > 0x40) {                         /* out cold */
            SW(0xc886, 0);
            SB(MAN(0, 0), (u8)(B(MAN(0, 0)) | 4));
            SW(0xbb60, 1);
            while (misc0_no_key() == 0) f_99b8_get_key();
            if (W(0xc88a) > 0x100) SW(0xc86c, 1);
            return;
        }
    }
    SW(0xcf44, 0);
    if (W(0x96f6) == 0 && W(0x8dd6) != 0) {             /* a new clip */
        SW(0x96f6, 6);
        SW(0x8dd6, (s16)(W(0x8dd6) - 1));
        c_7e72_kit();
    }
    s16 joy = -1;
    if ((B(FLAGS) & 0x10) && misc0_no_key() != 0) {    /* the joystick */
        s16 jx, jy;
        joy = f_9bc2_direction(&jx, &jy);               /* (C734): its direction, -1 centred */
        if (f_9c3e_button(0)) {                         /* fire near a guard, else search */
            if (machine_pad_smart(P->mc)) { joy = c_pad_action(); f_9b17_flush(); }   /* (fire: X) */
            else if (W(0xb402) != 0) joy = 0x20;
            else { joy = 0x3b00; f_9b17_flush(); }
        }
        if (f_9c3e_button(1)) {                         /* sneak, or jump that way */
            joy = joy == -1 ? 0x35 : (s16)(W((u16)(0x1c78 + 2 * joy)) + 0x80);
            f_9b17_flush();
        }
    }
    if ((misc0_no_key() == 0 || joy != -1) && W(0x91ec) == 0 && W(0xa8e8) == 0) {
        s16 key;
        if (joy == -1) {
            key = f_99b8_get_key();
            SW(0x4310, key == W(0x4312) ? 0 : 4);
        } else {
            key = joy;
        }
        SW(0x4312, key);
        s16 face = -1, walk = -1;                       /* DS:1C44 facing to be, DS:B90E 1 walk 4 jump */
        switch ((u16)key) {
        case 0: SW(0xb90e, 0); SW(0x1c44, W(0x1c42)); break;
        /* walking: joystick 1-8, the keypad's digits ('5' sneaks) */
        case 1: case 0x38: case 0x4838: face = 1; walk = 1; break;
        case 2: case 0x39: case 0x4939: face = 2; walk = 1; break;
        case 3: case 0x36: case 0x4d36: face = 3; walk = 1; break;
        case 4: case 0x33: case 0x5133: face = 4; walk = 1; break;
        case 5: case 0x32: case 0x5032: face = 5; walk = 1; break;
        case 6: case 0x31: case 0x4f31: face = 6; walk = 1; break;
        case 7: case 0x34: case 0x4b34: face = 7; walk = 1; break;
        case 8: case 0x37: case 0x4737: face = 8; walk = 1; break;
        /* jumping (the manual's word): the arrow keys, Shift+keypad, the joystick's codes + 0x80 */
        case 0xc8: case 0x4800: face = 1; walk = 4; break;
        case 0xc9: case 0x4900: face = 2; walk = 4; break;
        case 0xcd: case 0x4d00: face = 3; walk = 4; break;
        case 0xd1: case 0x5100: face = 4; walk = 4; break;
        case 0xd0: case 0x5000: face = 5; walk = 4; break;
        case 0xcf: case 0x4f00: face = 6; walk = 4; break;
        case 0xcb: case 0x4b00: face = 7; walk = 4; break;
        case 0xc7: case 0x4700: face = 8; walk = 4; break;
        case 0x35:                                      /* '5': sneak on/off */
            SW(0xb90e, 0);
            SB(0xbb60, (u8)(B(0xbb60) ^ 1));
            SB(MAN(0, 0), (u8)(B(MAN(0, 0)) & 0xfb));
            SW(MAN(0, 0), (s16)(UW(MAN(0, 0)) | (u16)(W(0xbb60) << 2)));
            break;
        case 0x64: SW(SPEED, 1); break;                 /* s d f */
        case 0x66: SW(SPEED, 2); break;
        case 0x73: SW(SPEED, 0); break;
        case 0xd: case 0x3b00:                          /* Enter, F1: search */
            if (W(MODE) != 3) {
                c_2d10_search();
                SW(0xb90e, 2);
                SW(0xbb60, 0);
            }
            break;
        case 0x20:                                      /* space: fire */
            if (W(0xbdde) == W(ENTRY) && W(TSITE) != -1 && (B(0xbb7a) & 2) == 0) SW(0xcf44, 1);
            if (W(0x96f4) < 4 && (joy == -1 || W(0x96f4) == 0)) SW(0x96f4, (s16)(W(0x96f4) + 4));
            if (W(0xb90e) != 3) SW(0xb90e, 0);
            break;
        case 0x3c00:                                    /* F2: photograph */
            SW(0xcf44, 1);
            if (B(EQUIP) & 4) c_3081_photo();
            break;
        case 0x3d00: SW(0xcf44, 1); c_32e6_bug(); break;       /* F3: a bug */
        case 0x3e00: SW(0xcf44, 1); c_33ca_computer(); break;  /* F4: the computer */
        case 0x3f00: case 0x4000: case 0x4100: {        /* F5-F7: throw a grenade, near .. far */
            SW(0xcf44, 1);
            u16 g = (u16)(W(0x9d76) * 2 + 0xb94c);
            s16 n = W(g);
            SW(g, (s16)(n - 1));
            if (n > 0) {
                c_2553_throw(W(0xbb72), W(0xbb7c), W(0x1c42), (s16)(((u16)key >> 8) - 0x3e), W(0x9d76));
                SW(0xa8e8, 3);
            }
            break;
        }
        case 0x4200:                                    /* F8 */
            for (s16 i = 0; i < 0x10; i++)
                if (W((u16)(i * 10 + 0x9d7e)) == -9999) SW((u16)(i * 10 + 0x9d7e), -0x3f);
            break;
        case 0x4300:                                    /* F9: a trap */
            SW(0xcf44, 1);
            if (W((u16)(W(0x9d76) * 2 + 0xb94c)) > 0) c_2553_throw(W(0xbb72), W(0xbb7c), W(0x1c42), -1, W(0x9d76));
            break;
        case 0x4400:                                    /* F10: the next grenade type */
            SW(0x9d76, (s16)(W(0x9d76) + 1));
            if (W(0x9d76) > 2) SW(0x9d76, 0);
            c_7e72_kit();
            break;
        case 0x1f00:                                    /* Alt-S */
            if (B(FLAGS) & 4) c_0662_sound(0);
            SB(FLAGS, (u8)(B(FLAGS) ^ 4));
            break;
        case 0x2400:                                    /* Alt-J */
            SB(FLAGS, (u8)(B(FLAGS) ^ 0x10));
            if (B(FLAGS) & 0x10) machine_misc6(P->mc);  /* MISC#6: here is the centre */
            break;
        case 0x1900:                                    /* Alt-P */
            c_44a1_save_screen();
            c_0662_sound(0x25);
            SW(0xc5fe, 1);
            c_34c0_dialog(0x1c46, 0x50, 0x60);          /* "PAUSED" */
            f_5f98_wait_key();
            c_0662_sound(0x26);
            c_44c2_restore_screen();
            break;
        case 0x1000:                                    /* Alt-Q */
            c_44a1_save_screen();
            if (c_34c0_dialog(0x1c4e, 0x50, 0x50) == 1) {   /* "Are you sure you want to Quit?" */
                c_063d_leave(1);
                tac_exit();
            }
            c_44c2_restore_screen();
            break;
        default: break;
        }
        if (face != -1) SW(0x1c44, face);
        if (walk != -1) SW(0xb90e, walk);
        if (W(MODE) == 1 && (W(0xb90e) == 1 || W(0xb90e) == 4)) {   /* found out */
            c_6cb1_alarm(W(0xbdde), 0xf0);
            SW(MODE, 0);
        }
        if (W(0xb90e) == 4) {                           /* a jump: how far it is clear (over furniture) */
            SW(0xcf44, 1);
            SW(0x91ec, 0);
            for (s16 e = 3; e <= 9; e++) {
                s16 cx = (s16)((s16)(PDX(W(0x1c44)) * e + W(0xbb72)) / 16);
                s16 cy = (s16)((s16)(PDY(W(0x1c44)) * e + W(0xbb7c)) / 16);
                u16 c = CELL(cx, cy);
                if ((s8)B(RID + c) != W(0xbdde)) { SW(0x91ec, (s16)(e / 2 + 4)); break; }
                s16 t = (s8)B(TILE + c);
                if (t != -1) {
                    t &= 0x3f;
                    if (B(OBJ(t, 4)) & 0x20) break;
                    if (B(OBJ(t, 4)) & 1) continue;
                }
                SW(0x91ec, (s16)(e / 2 + 6));
                SW(0x1c42, W(0x1c44));
            }
            if (W(0x91ec) == 0) SW(0xb90e, 0);
            else SW(0xbb60, 1);
        }
    } else {
        SW(0x4312, -1);
    }
    SW(0x4310, (s16)(W(0x4310) - 1));
    if (!(B(FLAGS) & 0x10) || f_9c3e_button(0) == 0) f_9b17_flush();
    if (W(0x1c44) != W(0x1c42)) {                       /* turn one step */
        if ((u8)((B(0x1c44) - B(0x1c42)) & 7) < 4) SW(0x1c42, (s16)(W(0x1c42) + 1));
        else SW(0x1c42, (s16)(W(0x1c42) - 1));
        SW(0x1c42, (s16)(((W(0x1c42) - 1) & 7) + 1));
    }
    if (W(0xb90e) == 1) {                               /* the walls and furniture in the way */
        s16 f = W(0x1c42);
        s16 nx = (s16)((s16)(PDX(f) * 2 + W(0xbb72)) / 16), ny = (s16)((s16)(PDY(f) * 2 + W(0xbb7c)) / 16);
        u16 here = TILE + CELL(W(0xb3fc), W(0xb408));
        s16 door = (B(here) & 0x80) && (B(OBJ(B(here) & 0x3f, 4)) & 0x10) ? 1 : 0;
        if (!door && ((W(0xbb72) < W(0xb910) + 8 && PDX(f) < 0) || (W(0x9b6a) - 8 < W(0xbb72) && PDX(W(0x1c42)) > 0)))
            SW(0xb90e, 0);
        if (nx != W(0xb3fc)) {
            u16 t = B(TILE + CELL(nx, W(0xb408))) & 0x3f;
            if (t != 0x3f && (B(OBJ(t, 4)) & 1)) SW(0xb90e, 0);
        }
        if (!door && ((W(0xbb7c) < W(0xb916) + 8 && PDY(W(0x1c42)) < 0) || (W(0x9b74) - 8 < W(0xbb7c) && PDY(W(0x1c42)) > 0)))
            SW(0xb90e, 0);
        if (ny != W(0xb408)) {
            u16 t = B(TILE + CELL(W(0xb3fc), ny)) & 0x3f;
            if (t != 0x3f && (B(OBJ(t, 4)) & 1)) SW(0xb90e, 0);
        }
        if (nx != W(0xb3fc) && ny != W(0xb408)) {
            u16 t = B(TILE + CELL(nx, ny)) & 0x3f;
            if (t != 0x3f && (B(OBJ(t, 4)) & 1)) SW(0xb90e, 0);
        }
    }
    SW(0xbb56, 0);
    s16 st = W(0xb90e);
    if (st == 1) {
        SW(0xbb56, 1);
        if (W(0x1c44) == W(0x1c42)) {
            s16 f = W(0x1c42);
            if (W(0xbb60) == 0 || W(0x91ec) != 0) {
                SW(0xbb72, (s16)(W(0xbb72) + PDX(f)));
                SW(0xbb7c, (s16)(W(0xbb7c) + PDY(f)));
            } else {                                    /* sneaking */
                SW(0xbb72, (s16)(W(0xbb72) + W((u16)(0x68a + 2 * f))));
                SW(0xbb7c, (s16)(W(0xbb7c) + W((u16)(0x69c + 2 * f))));
                SW(0x96f2, (s16)(W(0x96f2) + 1));
            }
            if (W(0x4310) < 1 && W(0x91ec) == 0) SW(0xb90e, 0);
        }
        SW(0xbb64, (s16)((W(0xbb64) + 1) & 3));
    } else if (st == 2) {
        SW(0xbb64, 6);
    } else if (st == 3) {
        SW(0xbb64, 7);
    } else if (st == 4) {
        if (W(0x91ec) > 6) {
            s16 f = W(0x1c42);
            SW(0xbb72, (s16)(W(0xbb72) + PDX(f) * 2));
            SW(0xbb7c, (s16)(W(0xbb7c) + PDY(f) * 2));
        }
        SW(0x91ec, (s16)(W(0x91ec) - 1));
        if (W(0x91ec) == 0) SW(0xb90e, 0);
    } else {
        SW(0xbb64, 0);
        if (W(0xb3f4) != 0 && W(MODE) != 1 && W(0x91dc) == 0) SW(0xbb64, 4);
    }
    if (W(0xbb60) != 0) SW(0xbb64, 7);
    SW(MAN(0, 2), W(0xbb72));
    SW(MAN(0, 4), W(0xbb7c));
    SW(MAN(0, 0xc), W(0x1c42));
    SW(MAN(0, 0x10), W(0x96f4));
    SW(MAN(0, 0xe), W(0xb90e));
    SW(MAN(0, 0xa), W(0xbb64));
    SW(MAN(0, 0x12), W(0xbdde));
    SB(MAN(0, 0), (u8)(B(MAN(0, 0)) & 0xfb));
    SW(MAN(0, 0), (s16)(W(MAN(0, 0)) + W(0xbb60) * 4));
    if (W(0x96f4) != 0) SW(0x96f4, (s16)(W(0x96f4) - 1));
    s16 g = (s16)(W(0xa8ec) % 8 + 1);                   /* touching guard g (one a frame) */
    if (g != 0 && (B(MAN(g, 0)) & 0x80)) {
        s16 d = (s16)(f_e8b2_abs((s16)(W(0xbb72) - W(MAN(g, 2)))) + f_e8b2_abs((s16)(W(0xbb7c) - W(MAN(g, 4)))));
        if (d < 10 && (W(MAN(g, 0x1a)) > 0x18 || W(0x91dc) == 0)) {
            if (W(0x91dc) == 0 && W(MAN(g, 0x1a)) == 0) SW(0xcbac, (s16)(W(0xcbac) + 1));
            if (W(MAN(g, 0x1a)) > 999) {
                SW(0x430a, (s16)(W(0x430a) - 1));
                if (W(0x430a) == 0) SB(ROOM(W(0xbdde), 8), (u8)(B(ROOM(W(0xbdde), 8)) & 0xf7));
            }
            SW(MAN(g, 0x1a), 0);
            SW(MAN(g, 0), 0);
            SW(0x91dc, 1);                              /* his uniform */
            u16 k = (u16)(f_c169_random(3) * 2 + 0xb94c);
            SW(k, f_c182_clamp((s16)(W(k) + 2), 2, 8));
            c_7e72_kit();
        }
    }
    if (W(0xa8ec) < 0x41) return;
    if (W(MODE) != 3 && W(MODE) != 2) return;
    if (W(0xcbbc) != 0 && W(0xa8ec) < 0xe11) return;
    SW(0xbdde, 0);
    SW(0xc86c, 1);
}

/* 10E8:0BCB - a turn: into another room (or out), the player, the guards,
 * the view, the sounds, the alarm's clock and colours */
void c_0bcb_turn(void) {
    SW(0xb3fc, (s16)(W(0xbb72) / 16));
    SW(0xb408, (s16)(W(0xbb7c) / 16));
    s16 here = (s8)B(RID + CELL(W(0xb3fc), W(0xb408)));
    if (here != W(0xbdde)) {
        if (W(0xbdde) != -1) {                          /* leaving a room */
            u16 f = ROOM(W(0xbdde), 8);
            SB(f, (u8)(B(f) & 0xf7));
            for (s16 i = 1; i < 8; i++)
                if (W(MAN(i, 0)) != 0 && W(MAN(i, 0x1a)) > 999) {
                    SW(MAN(i, 0), 0);
                    SB(f, (u8)(B(f) | 8));
                }
            if (W(0xa1de) > 0 || W(0x430a) != 0) SB(f, (u8)(B(f) | 8));
        }
        SW(0xa1de, 0);
        SW(0xbdde, here);
        SW(0xbb82, 0);
        s16 f = W(0x1c42);
        SW(0xbb72, (s16)(W(0xb3fc) * 0x10 - PDX(f) + 8));
        SW(0xbb7c, (s16)(W(0xb408) * 0x10 - PDY(f) + 8));
        if (W(0xbdde) == 0) {                           /* out */
            SW(0xc86c, 1);
            mgr_19_copy_rect(G, PAGE1_VIEW, W(0x42e6), W(0x42f8), 0xf, 0xf, SCREEN_VIEW, W(0x42e6), W(0x42f8));
            return;
        }
        c_5674_room(W(0xbdde));
        SB(ROOM(W(0xbdde), 8), (u8)(B(ROOM(W(0xbdde), 8)) | 2));
        c_540c_plan(0xb4, 100);
        if (W(0xbdde) == W(ENTRY) && W(TSITE) != -1 && W(0x91dc) == 0) c_6cb1_alarm(W(0xbdde), 0xf0);
        SW(0x430a, (s16)(UW(ROOM(W(0xbdde), 8)) & 8));
    }
    c_0f4c_player();
    if (W(0xc86c) != 0) return;
    for (s16 i = 1; i <= 8; i++) c_5ca6_guard(i);
    c_1b32_view();
    SW(0xcbb2, 1);                                      /* the background sound: quiet .. */
    if (B(0xa8ec) == 0) SW(0xcbb6, (s16)(f_c169_random(3) + 1));
    if (W(0x91ea) < 1) {
        if (W(0x91da) != 0) SW(0xcbb2, W(0x91dc) == 0 ? 2 : 3);
    } else {
        SW(0xcbb2, W(0x91da) == 0 ? 4 : 5);             /* .. the alarm */
    }
    c_0662_sound(0x2c);
    SW(0xa8ec, (s16)(W(0xa8ec) + 1));                   /* the frame count (the clock) */
    if (W(0xa8ec) > 0x1d4c) SW(0xa8ec, (s16)(W(0xa8ec) - 0x100));
    c_3407_status();
    if (W(0x8dd8) != 0) {                               /* a flash is over */
        c_06f6_palette(0);
        SW(0x8dd8, 0);
    }
    if (B(0xbb7a) & 2) SW(0x91dc, 0);
    if (W(0x91ea) != 0) {                               /* the alarm: no disguise; its clock */
        SW(0x91dc, 0);
        SW(0x91ea, (s16)(W(0x91ea) - 1));
        if (W(0x91ea) == 0) c_6cb1_alarm(W(ENTRY), 0);
        if ((B(0xa8ec) & 0xf) == 0 && W(MODE) != 3) {
            c_06f6_palette(2);
            SW(0x8dd8, 1);
            if (W(0x91ea) > 200) {
                c_0662_sound(0x12);
                SW(0xbb6c, 1);
            }
        }
    }
    if ((B(0xa8ec) & 0x1f) == 0) {                      /* NumLock on again, and */
        tac_numlock(true);
        s16 r = f_c169_random(0x18);                    /* the gas leaves a room */
        if (B(ROOM(r, 8)) & 0x10) {
            SB(ROOM(r, 8), (u8)(B(ROOM(r, 8)) & 0xef));
            c_540c_plan(0xb4, 100);
        }
    }
    if (W(0x430c) != W(0x91dc) && W(CGA) == 0) {        /* the uniform on and off: his pictures */
        SW(0x430c, W(0x91dc));
        if (W(0x91dc) != 0) mgr_03_recolor(G, VIEWP(0x6e8), 0, 0xa0, 0x140, 0x28, 0xd, (u8)W(0xc998));
        else mgr_03_recolor(G, VIEWP(0x6e8), 0, 0xa0, 0x140, 0x28, (u8)W(0xc998), 0xd);
    }
    u16 gas = UW(ROOM(W(0xbdde), 8)) & 0x10;            /* gas in his room: the gas mask on */
    if (gas != UW(0x430e)) {
        SW(0x430e, (s16)gas);
        if (gas != 0) mgr_03_recolor(G, VIEWP(0x6e8), 0, 0xa0, 0x140, 0x28, 9, 0xc);
        else mgr_03_recolor(G, VIEWP(0x6e8), 0, 0xa0, 0x140, 0x28, 0xc, 9);
    }
}
