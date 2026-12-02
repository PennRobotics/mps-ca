/* GAME.EXE: sites (people at organisations in cities), names. */
#include "game_int.h"

/* 10F7:4899 (= FINAL 1100:5B3F) - the site of organisation o in city c,
 * created with flags if there is none (an unused slot 1..63, or slot 0 for
 * the player's own contact, DS:7610/7612); flags are added to an existing
 * one. With `announce`, what the player learns is shown (FUN_4A04). */
s16 g_4899_site(s16 o, s16 c, u16 flags, s16 announce, s16 unused) { return f_5b3f_site(o, c, flags, announce, unused); }

/* 10F7:49D1 (= FINAL 1100:5C77) - free a site nobody is known at */
void g_49d1_clear_site(s16 s) {
    if ((UW(GSITE(s, 8)) & 0x7fff) == 0) {
        SW(GSITE(s, 2), 0);
        SW(GSITE(s, 0), -1);
        SW(GSITE(s, 4), -1);
        SW(GSITE(s, 6), 0);
    }
}

/* 10F7:91FA - participant p moved: what was known about them (flags) no
 * longer holds */
void g_91fa_move(s16 p, u16 flags) {
    SW(GSITE(p, 6), (s16)(UW(GSITE(p, 6)) & ~flags));
    SW(GSITE(p, 0xc), (s16)(W(GSITE(p, 0xc)) / 2));
    if (flags == 1) SB(GSITE(p, 6), B(GSITE(p, 6)) | 0x80);
    for (s16 j = 0; j < W(0x9688); j++) {
        s8 q = (s8)B(GEVT(j, 0));
        if (W(GPART(q, 0)) == p) {
            SW(GPART(q, 0x28), (s16)(UW(GPART(q, 0x28)) & ~flags));
            u16 a = (u16)(6 * q + 0xa560);
            SW(a, (s16)(W(a) / 2));
        }
    }
    for (s16 j = 0; j < 0x50; j++) {
        u16 r = (u16)(0xc * j);
        if (W(GPART(W(r + 0x1096), 0)) == p && (W(r + 0x1098) >> 8) == (s16)flags) SW(r + 0x1096, -1);
    }
}

/* 10F7:08EE (= FINAL 1100:8562) - "First Last" of site p's person, by
 * nationality (organisation +22) and identity bits (+2), appended to DS:7202 */
void g_08ee_name(s16 p) { f_8562_name(p); }

/* 10F7:08A6 (= FINAL 1100:851A) - the name if it is known, else "Agent X" */
void g_08a6_name(s16 p) { f_851a_name(p); }

/* 10F7:07F3 (= FINAL 1100:8467) */
s16 g_07f3_presence(s16 c, s16 o) { return f_8467_presence(c, o); }

/* 10F7:4A04 - what was learned about site s's person (its flags went from
 * `old` to what they are now), one fact at a time, with the dossier */
void g_4a04_new_site(s16 s, u16 old) { f_5caa_new_site(s, old); }
