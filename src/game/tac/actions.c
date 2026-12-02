/* TAC.EXE: what the player does to the furniture in front of him -
 * searching (Enter, F1), photographs (F2), bugs (F3), the computer (F4)
 * (10E8:2FC9, 347C, 39A1, 2D10, 3081, 32E6, 33CA). */
#include "tac_int.h"
#include <stdio.h>

#define NAME(t) ((u16)((t) * 0x14 + 0x18e))         /* furniture t's name (12 bytes before OBJ) */

/* 10E8:2FC9 - the cell in front of the player (DS:B406, B90C) when it holds
 * furniture of his room, else his own */
static void c_2fc9_front(void) {
    s16 f = W(0x1c42);
    s16 x = (s16)((s16)(PDX(f) * 3 + W(0xbb72)) / 16), y = (s16)((s16)(PDY(f) * 3 + W(0xbb7c)) / 16);
    s16 t = (s8)B((u16)(TILE + x * 0x20 + y));
    u16 r = ROOM(W(0xbdde), 0);
    if (t != -1 && (t & 0x3f) > 7 && x >= (s8)B(r) && x < (s8)B(r + 2) + (s8)B(r) &&
        y >= (s8)B(r + 1) && y < (s8)B(r + 3) + (s8)B(r + 1)) {
        SW(0xb406, x);
        SW(0xb90c, y);
    } else {
        SW(0xb406, W(0xb3fc));
        SW(0xb90c, W(0xb408));
    }
}

/* 10E8:347C - a message under the room's name */
static void c_347c_message(u16 text) {
    f_c0f4_fill_xyxy(0x1b, 10, 0xa8, 0x11, 1);
    f_c059_text_transparent(STR(text), (s16)(100 - (s16)strlen(STR(text)) * 3), 10, 0xf);
}

/* 10E8:39A1 - one more letter of the password found */
static void c_39a1_letter(void) {
    for (s16 n = 0; n < 0x63; n++) {
        s16 r = f_c169_random((s16)strlen(STR(PASSWORD)));
        if (B((u16)(PASSWORD + r)) != ' ' && B((u16)(PWDOTS + r)) == '.') {
            SB((u16)(PWDOTS + r), B((u16)(PASSWORD + r)));
            n = 0x63;
        }
    }
    f1000_0602_fill(SCREEN_VIEW, 0xf8, 0x58, 0x40, 9, 10);
    f_984c_frame(0xf8, 0x58, 0x40, 9, 2);
    f_c059_text_transparent(STR(PWDOTS), 0xfa, 0x59, 5);
}

/* 10E8:2D10 - searching: the MacGuffin (0x3C), the local agent (0x3D: an
 * arrest), what can be bugged or photographed there, a letter of the
 * password (the terminals), opening or shutting it (safes need the kit) */
void c_2d10_search(void) {
    c_2fc9_front();
    ds_strcpy(MSGBUF, 0x1cc0);                         /* "" */
    u16 cell = (u16)(TILE + W(0xb406) * 0x20 + W(0xb90c));
    s16 t = (s8)B(cell);
    if (t != -1) {
        t &= 0x3f;
        if (t == 0x3c) {                               /* the MacGuffin */
            if (B(0xbb7a) & 1) return;
            SB(0xbb7a, (u8)(B(0xbb7a) | 1));
            if (W(TSITE) != -1) {
                u16 s = (u16)(W(TSITE) * 16);
                SW((u16)(s + 0x708), (s16)(UW((u16)(s + 0x708)) | UW((u16)(s + 0x706))));
            }
            SB(cell, 0xff);
        }
        if (t == 0x3d) {                               /* the local agent */
            if (W(MODE) == 2) return;
            c_6cb1_alarm(W(0xbdde), 0xf0);
            if (B(0xbb7a) & 2) return;
            c_44a1_save_screen();
            c_06f6_palette(0);
            tac_numlock(false);
            if (W(TSITE) != -1) {
                SB((u16)(W(TSITE) * 16 + 0x704), (u8)(B((u16)(W(TSITE) * 16 + 0x704)) | 1));
                f_6b82_dossier(W(TSITE), 0, 0);
            }
            ds_strcpy(MSGBUF, 0x1cc1);                 /* "Do you want to\narrest " */
            g_08a6_name(W(TSITE));
            ds_strcat(MSGBUF, 0x1cd8);                 /* "?\n Yes\n No\n" */
            s16 r = c_34c0_dialog(MSGBUF, 100, 0x8c);
            /* GFX#27(0x1BA8, 0x1BA8): the EGA palette, nothing on MCGA */
            tac_numlock(true);
            c_44c2_restore_screen();
            if (r != 0) return;
            SB(0xbb7a, (u8)(B(0xbb7a) | 2));
            SB(MSGBUF, 0);
        }
        ds_strcpy(MSGBUF, NAME(t));
        if (B(OBJ(B(cell) & 0x3f, 4)) & 4) ds_strcat(MSGBUF, 0x1ce4);   /* " ... bug" */
        if (B(OBJ(B(cell) & 0x3f, 4)) & 8) ds_strcat(MSGBUF, 0x1ced);   /* " ... photo" */
        if ((UW(OBJ(B(cell) & 0x3f, 4)) & 0x200) && !(B(cell) & 0x40)) {
            SB(cell, (u8)(B(cell) | 0x40));
            c_39a1_letter();
        }
        if ((B(OBJ(t, 4)) & 2) && (((t & 0xfd) != 0x1d && t != 0x1c) || (B(EQUIP) & 0x10))) {
            if (B(cell) & 0x80) {                      /* open: shut it */
                ds_strcpy(MSGBUF, NAME(t));
                ds_strcat(MSGBUF, 0x1cf8);             /* " closed." */
                SW(0xa1de, (s16)(W(0xa1de) - 1));
                c_0662_sound((B(OBJ(t, 4)) & 0x10) ? 0xe : 0x11);
            } else {
                SW(0xa1de, (s16)(W(0xa1de) + 1));
                c_0662_sound((B(OBJ(t, 4)) & 0x10) ? 0xd : 0x10);
            }
            SB(cell, (u8)(B(cell) ^ 0x80));
            c_5962_tile(W(0xb406), W(0xb90c));
        }
    }
    c_347c_message(MSGBUF);
}

/* 10E8:3573 - what the floor safe's papers show, the first of up to nine
 * random tries that finds something: the CIA's man in a city is a double
 * agent, a personnel file or where one of the four is now, a piece of kit,
 * a participant named, or the evidence that turns the site's man */
static void c_3573_safe(void) {
    for (s16 n = 0; n < 9; n++) {
        s16 v;
        switch (f_c169_random(5)) {
        case 4:                                        /* a double agent */
            v = W(CITYNO);
            if (!(UW(0xbdf0) & shl16(1, W(CITYNO) & 0xff))) v = f_c169_random(0x10);
            if (!(UW(0xbdf0) & shl16(1, v & 0xff))) break;
            ds_strcpy(MSGBUF, 0x1e78);                 /* "The CIA agent in\n" */
            ds_strcat(MSGBUF, (u16)(v * 0x22 + 0x9e18));   /* the city */
            ds_strcat(MSGBUF, 0x1e8a);                 /* " is\na double agent!!\n" */
            c_34c0_dialog(MSGBUF, 0x14, 100);
            return;
        case 0: {                                      /* an organisation's file, or where one is */
            if (W(TSITE) != -1 && (UW((u16)(W(TSITE) * 16 + 0x706)) & 0x7fff) && f_c169_random(3) == 0) v = 0;
            else v = W(ORGNO);
            if (!(UW(0xcbfc) & shl16(1, v & 0xff))) {
                g_0978_document(v, 1);
                return;
            }
            v = f_c169_random(4);
            u16 rec = (u16)(v * 0x12 + 0xc99e);
            if ((s8)B((u16)(rec + 0x11)) == -1) break;
            ds_strcpy(MSGBUF, rec);
            ds_strcat(MSGBUF, 0x1ea0);                 /* " now\nin " */
            ds_strcat(MSGBUF, (u16)(W((u16)((s8)B((u16)(rec + 0x11)) * 16 + 0x702)) * 0x22 + 0x9e18));
            ds_strcat(MSGBUF, 0x1ea9);                 /* "!\n" */
            c_34c0_dialog(MSGBUF, 0x14, 100);
            return;
        }
        case 1: {                                      /* a piece of kit (0xF: the floor plan) */
            v = W((u16)(f_c169_random(8) * 2 + 0x1f36));
            u16 bit = shl16(1, v & 0xff);
            if (UW(EQUIP) & bit) break;
            ds_strcpy(MSGBUF, 0x1eac);                 /* "You find\n" */
            ds_strcat(MSGBUF, UW((u16)(v * 2 + 0x20e0)));
            ds_strcat(MSGBUF, 0x1eb6);                 /* "!\n" */
            c_34c0_dialog(MSGBUF, 0x14, 0x50);
            SW(EQUIP, (s16)(UW(EQUIP) | bit));
            if (v == 0xf)
                for (s16 r = 0; r <= W(NROOMS); r++) SB(ROOM(r, 8), (u8)(B(ROOM(r, 8)) | 2));
            if (v == 8) SW(0xb94c, f_c182_clamp((s16)(W(0xb94c) + 2), 0, 8));
            if (v == 9) SW(0xb94e, f_c182_clamp((s16)(W(0xb94e) + 2), 0, 8));
            if (v == 10) SW(0xb950, f_c182_clamp((s16)(W(0xb950) + 2), 0, 8));
            return;
        }
        default: {                                     /* 2, 3: the site's man */
            s16 b = f_c169_random((s16)(W(0xbdf2) - W(DIFF) * 4));
            u16 mask = shl16(1, b & 0xff);
            if (W(TSITE) == -1) break;
            u16 s = (u16)(W(TSITE) * 16);
            if (!(UW((u16)(s + 0x706)) & mask)) break;
            if ((B(0xbb7a) & 4) && (UW((u16)(s + 0x708)) & mask)) break;
            SB(MSGBUF, 0);
            if (!(UW((u16)(s + 0x708)) & mask)) {
                SW((u16)(s + 0x708), (s16)(UW((u16)(s + 0x708)) | mask));
                f_6b82_dossier(W(TSITE), 0, 0);
                ds_strcpy(MSGBUF, 0x1eb9);             /* "" */
                g_08a6_name(W(TSITE));
                ds_strcat(MSGBUF, 0x1eba);             /* " has\nbeen identified as\na participant\nin the plot.\n" */
            } else if (!(B(0xbb7a) & 4) && W(TSITE) != 0) {
                f_6b82_dossier(W(TSITE), 0, 0);
                ds_strcpy(MSGBUF, 0x1eee);             /* "You find incriminating\nevidence which will\nturn " */
                g_08a6_name(W(TSITE));
                ds_strcat(MSGBUF, 0x1f1f);             /* "\ninto a double agent!\n" */
                SB(0xbb7a, (u8)(B(0xbb7a) | 4));
            }
            if (B(MSGBUF) == 0) break;
            c_34c0_dialog(MSGBUF, 0x14, 100);
            return;
        }
        }
    }
}

/* 10E8:3081 - a photograph of what is in front of him (open first, if it
 * opens); in a real case, what it shows: a clue (GAME's 3FA6 = 10E8:8106,
 * files and such 2x, wall safes 3x the room's worth) or the floor safe's
 * secret (3573) */
void c_3081_photo(void) {
    c_2fc9_front();
    u16 cell = (u16)(TILE + W(0xb406) * 0x20 + W(0xb90c));
    s16 t = (s8)B(cell), took = 0, kind = 0;
    ds_strcpy(MSGBUF, 0x1d01);                         /* "Nothing to photograph." */
    if (t != -1 && (B(OBJ(t & 0x3f, 4)) & 8)) {
        if (t & 0x40) {
            ds_strcpy(MSGBUF, 0x1d18);                 /* "Already photographed." */
        } else if (!(t & 0x80) && (B(OBJ(t & 0x3f, 4)) & 2)) {
            ds_strcpy(MSGBUF, 0x1d3d);                 /* "Open " */
            ds_strcat(MSGBUF, NAME(t & 0x3f));
            ds_strcat(MSGBUF, 0x1d43);                 /* " first." */
        } else {
            ds_strcpy(MSGBUF, NAME(t & 0x3f));
            ds_strcat(MSGBUF, 0x1d2e);                 /* " photographed." */
            SB(cell, (u8)(B(cell) | 0x40));
            took = 1;
        }
    }
    if (W(0xa038) >= 0x24) {
        took = 0;
        ds_strcpy(MSGBUF, 0x1d4b);                     /* "Out of film." */
    }
    c_347c_message(MSGBUF);
    if (!took) return;
    SW(0xa038, (s16)(W(0xa038) + 1));
    u16 worth = (u16)(W(ROOM(W(0xbdde), 0xa)) * 0x16 + 0xc2);   /* the room type's worth */
    SW(0x8dd2, (s16)(W(0x8dd2) + W(worth)));
    c_7e0c_film();
    c_06f6_palette(1);                                 /* the flash */
    c_0662_sound(9);
    f_c082_delay(5);
    c_06f6_palette(0);
    t &= 0x3f;
    if (t >= 0x18) kind = 2;                           /* (photographs are all 0x18 and up) */
    if (t >= 0x1d) kind = 3;
    if (t >= 0x20) kind = 2;
    if (t == 0x1c) kind = 4;
    if (W(0xbb66) == 0 || (B(FLAGS) & 0x20)) return;    /* no case: practice */
    u16 r = ROOM(W(0xbdde), 0);
    SW(0x91e2, (s16)((W(0xb406) - (s8)B(r)) * 16 + W(0xc5fa)));
    SW(0x91e6, (s16)((W(0xb90c) - (s8)B(r + 1)) * 16 + W(0xc602)));
    s16 lev = W(LEVEL);
    SW(LEVEL, W(DIFF));
    c_44a1_save_screen();
    if (kind == 4) c_3573_safe();
    else g_3fa6_clue(W(ORGNO), W(CITYNO), (s16)(W(worth) * kind), kind, 0);
    /* GFX#27(0x1BA8, 0x1BA8) */
    c_44c2_restore_screen();
    SCREEN_VIEW->bg = 1;
    if (kind == 4) {
        c_540c_plan(0xb4, 100);
        c_7e72_kit();
    }
    SW(LEVEL, lev);
}

/* 10E8:32E6 - a bug: in what can hold one, one a room */
void c_32e6_bug(void) {
    c_2fc9_front();
    s16 t = (s8)B((u16)(TILE + W(0xb406) * 0x20 + W(0xb90c)));
    if (W(0xbb6e) == 0) return;                        /* none left */
    u16 rf = ROOM(W(0xbdde), 8);
    if (t == -1 || !(B(OBJ(t & 0x3f, 4)) & 4) || (B(rf) & 4)) {
        ds_strcpy(MSGBUF, (B(rf) & 4) ? 0x1d62 : 0x1d77);   /* "Room already bugged." / "Nothing to bug." */
    } else {
        SW(0xa8ea, (s16)(W(0xa8ea) + 1));
        c_0662_sound(10);
        SW(0xbb58, (s16)(W(0xbb58) + W((u16)(W(ROOM(W(0xbdde), 0xa)) * 0x16 + 0xc2))));
        SB(rf, (u8)(B(rf) | 4));
        SW(0xbb6e, (s16)(W(0xbb6e) - 1));
        c_7e72_kit();                                  /* (10E8:7E6E) */
        ds_strcpy(MSGBUF, 0x1d58);                     /* "" */
        ds_strcat(MSGBUF, NAME(t & 0x3f));
        ds_strcat(MSGBUF, 0x1d59);                     /* " bugged." */
    }
    c_347c_message(MSGBUF);
}

/* 10E8:3B0B - the terminal's screen with a line of text */
static void c_3b0b_screen(u16 text) {
    /* GFX#27(0x1B98, 0x1B98): the EGA palette, nothing on MCGA */
    f_c0f4_fill_xyxy(0x63, 0x55, 0xdd, 0x72, 8);
    f_c0f4_fill_xyxy(0x64, 0x57, 0xdc, 0x71, 5);
    f_c0f4_fill_xyxy(0x65, 0x58, 0xdb, 0x70, 8);
    f_c0f4_fill_xyxy(0x69, 0x65, 0xd7, 0x6e, 5);
    f_c018_line(0x65, 0x56, 0xdb, 0x56, 7);
    f_c018_line(0x67, 0x63, 0xd9, 0x63, 5);
    f_c018_line(0x66, 0x70, 0xda, 0x70, 5);
    f_c018_line(0x68, 0x65, 0x68, 0x6e, 7);
    f_c018_line(0xd8, 0x65, 0xd8, 0x6e, 7);
    f_8bf1_text_centered(STR(text), 0xa1, 0x5a, 2);
}

/* 10E8:4078 - FINAL's 0ED2 (editing DS:8DDA in a field of n characters)
 * with the keyboard flushed first, Esc giving up (-1) and NumLock; 1 */
static s16 c_4078_input(s16 x, s16 y, s16 n) {
    f1000_0602_fill(SCREEN_VIEW, x, (s16)(y + 1), (s16)(n * 7), 9, 5);
    SCREEN_VIEW->bg = 5;
    SW(0x4334, 0);
    bool first = true;
    for (s16 i = (s16)strlen(STR(MSGBUF)); i < n; i++) SB((u16)(MSGBUF + i), ' ');
    SB((u16)(MSGBUF + n), 0);
    f_10fb_draw_field(x, y, n);
    f_9b17_flush();                                    /* (10E8:C684) */
    tac_numlock(false);
    for (;;) {
        while (misc0_no_key() != 0) {                  /* the cursor blinks */
            mgr_03_recolor(G, SCREEN_VIEW, W(0x4338), (s16)(y + 1), W(0x4336), 10, 5, 2);
            f_c082_delay(10);
            mgr_03_recolor(G, SCREEN_VIEW, W(0x4338), (s16)(y + 1), W(0x4336), 10, 2, 5);
            if (misc0_no_key() != 0) f_c082_delay(10);
        }
        s16 key = f_99b8_get_key();
        if (key == 0x0d) {
            tac_numlock(true);
            break;
        }
        s16 pos = W(0x4334);
        if (key == 0x4b00 && pos != 0) SW(0x4334, (s16)(pos - 1));
        if (key == 0x4d00 && n - 1 > W(0x4334)) SW(0x4334, (s16)(W(0x4334) + 1));
        pos = W(0x4334);
        if (key == 0x5200) {                           /* Ins */
            char tmp[0x40];
            snprintf(tmp, sizeof tmp, "%s", STR((u16)(MSGBUF + pos)));
            memcpy(STR((u16)(MSGBUF + 1 + pos)), tmp, strlen(tmp) + 1);
            SB((u16)(MSGBUF + pos), ' ');
            SB((u16)(MSGBUF + n), 0);
        }
        if (key == 0x5300) {                           /* Del */
            memmove(STR((u16)(MSGBUF + pos)), STR((u16)(MSGBUF + 1 + pos)), strlen(STR((u16)(MSGBUF + 1 + pos))) + 1);
            SB((u16)(MSGBUF + pos), ' ');
            SB((u16)(MSGBUF - 1 + n), ' ');
            SB((u16)(MSGBUF + n), 0);
        }
        if (key == 8 && pos != 0) {                    /* Backspace */
            memmove(STR((u16)(MSGBUF - 1 + pos)), STR((u16)(MSGBUF + pos)), strlen(STR((u16)(MSGBUF + pos))) + 1);
            SB((u16)(MSGBUF - 1 + n), ' ');
            SB((u16)(MSGBUF + n), 0);
            SW(0x4334, (s16)(pos - 1));
        }
        if (key < 0x80 && key >= 0x20) {
            if (first)
                for (s16 i = 0; i < n; i++) SB((u16)(MSGBUF + i), ' ');
            pos = W(0x4334);
            SB((u16)(MSGBUF + pos), (u8)key);
            if (n - 1 > pos) SW(0x4334, (s16)(pos + 1));
        }
        if (key == 0x1b) return -1;
        first = false;
        f_10fb_draw_field(x, y, n);
    }
    for (s16 i = (s16)(n - 1); i >= 0 && B((u16)(MSGBUF + i)) == ' '; i--) SB((u16)(MSGBUF + i), 0);
    return 1;
}

/* 10E8:4392 - the answer as a photograph: the frame (camera.pic), a face
 * (DS:A8E6 >= 0) or the second picture (-2), DS:8DDA, near (91E2, 91E6).
 * TAC's copy of GAME's clue code calls it where GAME calls its empty
 * FUN_03EA (P->clue_shown), before waiting for a key. */
void c_4392_show(void) {
    s16 x = f_c182_clamp(0x1f, (s16)(W(0x91e2) - 0x92), W(0x91e2));
    s16 y = f_c182_clamp(0x31, (s16)(W(0x91e6) - 0x66), W(0x91e6));
    mgr_31_sprite(G, SCREEN_VIEW, x, y, UW(0x9b6e));
    if (W(0xa8e6) > -1) f_7c67_face_card(UW(0xa8e6), (s16)(x + 0x42), (s16)(y + 0x18));
    if (W(0xa8e6) == -2) mgr_31_sprite(G, SCREEN_VIEW, (s16)(x + 0x37), (s16)(y + 7), UW(0x9b70));
    SCREEN_VIEW->bg = 0xb;
    g_0470_text(0xe, (s16)(x + 0x14), (s16)(y + 0x43), 3);
    g_0470_text(0xe, (s16)(x + 0x13), (s16)(y + 0x43), 5);
    f_984c_frame((s16)(x + 0xd), (s16)(y + 0xa), 0x77, 0x4e, 0xf);
    f_984c_frame((s16)(x + 0x39), (s16)(y + 0x29), 0x1f, 0x10, 0xf);
}

static void strupr_ds(u16 s) { for (char *p = STR(s); *p; p++) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32); }
static bool found_in_msg(const char *what) { strupr_ds(MSGBUF); return strstr(STR(MSGBUF), what) != NULL; }

/* 10E8:3C1C - the database: "Search for:" a person (the dossier), a city
 * (the organisation's people there), an organisation (its people here), an
 * activity (a fact about the participant), one of the four (where he is
 * now); three tries */
static void c_3c1c_database(void) {
    f_c082_delay(0x3c);
    for (s16 tries = 0; tries < 3; tries++) {
        c_3b0b_screen(0x1f97);                         /* "Search for:" */
        SB(MSGBUF, 0);
        c_4078_input(0x6a, 100, 0xf);
        f_9b17_flush();
        char what[0x20];
        snprintf(what, sizeof what, "%s", STR(MSGBUF));
        for (char *p = what; *p; p++) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
        if (strlen(what) == 0) return;
        for (s16 s = 0; s < 0x40; s++) {               /* people */
            u16 st = (u16)(s * 16);
            if (W((u16)(st + 0x700)) == 0) continue;
            SB(MSGBUF, 0);
            f_8562_name(s);
            if (!found_in_msg(what)) continue;
            if (W((u16)(st + 0x702)) != W(CITYNO) && W((u16)(st + 0x6fe)) != W(ORGNO) && W(DIFF) >= 2) continue;
            SB((u16)(st + 0x704), (u8)(B((u16)(st + 0x704)) | 0x1f));
            if (W((u16)(st + 0x702)) == W(CITYNO) && W((u16)(st + 0x6fe)) == W(ORGNO))
                SW((u16)(st + 0x708), (s16)(UW((u16)(st + 0x708)) | (UW((u16)(st + 0x706)) & 0x7fff)));
            f_6b82_dossier(s, 0, 0);
            f_5f98_wait_key();
            return;
        }
        s16 got = -1;
        for (s16 c = 0; c < 0x10 && got == -1; c++) {  /* cities */
            ds_strcpy(MSGBUF, (u16)(c * 0x22 + 0x9e18));
            if (!found_in_msg(what)) continue;
            ds_strcpy(MSGBUF, (u16)(W(ORGNO) * 0x24 + 0xc60a));
            ds_strcat(MSGBUF, 0x1fa3);                 /* " has\n" */
            if (f_8467_presence(c, W(ORGNO)) != 0) {
                ds_strcat(MSGBUF, 0x1fa9);
                g_0774_presence_text(c, W(ORGNO));
                SW((u16)(c * 0x22 + 0x9e34), (s16)(UW((u16)(c * 0x22 + 0x9e34)) | shl16(1, W(ORGNO) & 0xff)));
                f_60f5_link(W(ORGNO), c, 0xc);
                got = 1;
            } else {
                ds_strcat(MSGBUF, 0x1fab);             /* "no operatives" */
                got = 0;
            }
            ds_strcat(MSGBUF, 0x1fb9);                 /* "\nin " */
            ds_strcat(MSGBUF, (u16)(c * 0x22 + 0x9e18));
            ds_strcat(MSGBUF, 0x1fbe);
        }
        for (s16 o = 2; o < 0x10 && got == -1; o++) {  /* organisations */
            ds_strcpy(MSGBUF, (u16)(o * 0x24 + 0xc60a));
            if (!found_in_msg(what)) continue;
            ds_strcpy(MSGBUF, (u16)(o * 0x24 + 0xc60a));
            if (f_8467_presence(W(CITYNO), o) != 0) {
                g_0774_presence_text(W(CITYNO), o);
                u16 cf = (u16)(W(CITYNO) * 0x22 + 0x9e34);
                SW(cf, (s16)(UW(cf) | shl16(1, o & 0xff)));
                f_60f5_link(o, W(CITYNO), 0xc);
                got = 1;
            } else {
                ds_strcat(MSGBUF, 0x1fc0);             /* " has\nno operatives" */
                got = 0;
            }
            ds_strcat(MSGBUF, 0x1fd3);                 /* "\nin " */
            ds_strcat(MSGBUF, (u16)(W(CITYNO) * 0x22 + 0x9e18));
            ds_strcat(MSGBUF, 0x1fd8);
        }
        if (got == 1) {
            SW(0x91e2, 100);
            SW(0x91e6, 100);
            SW(0xa8e6, -2);
            c_4392_show();
            f_5f98_wait_key();
            return;
        }
        if (got == 0) {
            c_34c0_dialog(MSGBUF, 100, 0x50);
            return;
        }
        for (s16 j = 0; j < W(0xbdf2); j++) {          /* activities */
            s16 a = g_5446_activity(j, 0);
            SB(MSGBUF, 0);
            g_5668_activity((u16)a);
            if (found_in_msg(what) && g_4f52_fact(j, W(ORGNO), W(CITYNO)) != 0) return;
        }
        for (s16 k = 0; k < 4; k++) {                  /* the four */
            u16 rec = (u16)(k * 0x12 + 0xc99e);
            if ((s8)B((u16)(rec + 0x11)) == -1) continue;
            ds_strcpy(MSGBUF, rec);
            if (!found_in_msg(what)) continue;
            ds_strcpy(MSGBUF, rec);
            ds_strcat(MSGBUF, 0x1fda);                 /* " now\nin " */
            ds_strcat(MSGBUF, (u16)(W((u16)((s8)B((u16)(rec + 0x11)) * 16 + 0x702)) * 0x22 + 0x9e18));
            ds_strcat(MSGBUF, 0x1fe3);
            c_34c0_dialog(MSGBUF, 100, 0x50);
            return;
        }
        c_3b0b_screen(0x1fe6);                         /* "" */
        f_8bf1_text_centered(STR(0x1fe7), 0xa0, 0x67, 7);   /* "No Data" */
        f_c082_delay(0x5a);
    }
}

/* 10E8:3A3E - the password, then the database; a new password after */
static void c_3a3e_computer(void) {
    c_44a1_save_screen();
    c_3b0b_screen(0x1f67);                             /* "Enter PassWord:" */
    SB(MSGBUF, 0);
    if (c_4078_input(0x74, 100, 0xc) != -1) {
        c_3b0b_screen(0x1f77);                         /* "" */
        if (strcmp(STR(MSGBUF), STR(PASSWORD)) == 0) {
            f_8bf1_text_centered(STR(0x1f78), 0xa0, 0x67, 10);   /* "Access CONFIRMED" */
            c_3c1c_database();
            if (f_c169_random(3) < W(DIFF)) c_6cb1_alarm(W(0xbdde), 0xf0);
        } else {
            f_8bf1_text_centered(STR(0x1f89), 0xa0, 0x67, 0xc);  /* "Access DENIED" */
            c_6cb1_alarm(W(0xbdde), 0xf0);
            f_c082_delay(0x5a);
        }
        c_38bb_password();
    }
    SCREEN_VIEW->bg = 1;
    /* GFX#27(0x1BA8, 0x1BA8) */
    c_44c2_restore_screen();
    c_7e72_kit();
}

/* 10E8:33CA - the computer, if he stands at a terminal */
void c_33ca_computer(void) {
    c_2fc9_front();
    s16 t = (s8)B((u16)(TILE + W(0xb406) * 0x20 + W(0xb90c)));
    if (t != -1 && (UW(OBJ(t & 0x3f, 4)) & 0x200)) c_3a3e_computer();
}
