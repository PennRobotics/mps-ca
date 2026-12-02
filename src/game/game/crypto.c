/* GAME.EXE: the Crypto Branch - the intercepted messages, the text a coded
 * message hands to CODE.EXE, and a message decoded. */
#include "game_int.h"
#include <stdio.h>

/* 10F7:0FB8 - a sheet of computer paper: sprocket holes, green bars */
static void g_0fb8_paper(void) {
    CaView *sv = SCREEN_VIEW;
    f1000_0602_fill(sv, 0, 0, 0x140, 0xc8, 0xf);
    f_c018_line(8, 0, 8, 0xc7, 7);
    f_c018_line(0x137, 0, 0x137, 0xc7, 7);
    for (s16 y = 4; y < 0xc7; y = (s16)(y + 0xc)) {
        f1000_0602_fill(sv, 2, y, 4, 4, 8);
        f1000_0602_fill(sv, 0x13a, y, 4, 4, 8);
    }
    for (s16 y = 0x20; y < 0xc7; y = (s16)(y + 0x40)) {
        s16 top = (s16)(y + 1), bottom = (s16)(y + 0x1d);
        f_c018_line(0x17, top, 0x17, bottom, 0xb);
        f_c018_line(0x128, top, 0x128, bottom, 0xb);
        for (s16 t = 0; t < 0x20; t = (s16)(t + 2)) f_c018_line(0x18, (s16)(y + t), 0x127, (s16)(y + t), 0xb);
    }
}

/* the report r is an intercepted message nobody has read yet (as Sam and
 * the coded-message list count them) */
static bool unread_message(s16 r) {
    u16 a = (u16)(0xe * r + 0x7cc2);
    s16 e = W(a + 4);
    if (W(a) != 0 || W(a + 6) == 0) return false;
    u16 k = UW(GEVT(e, 0x26)) & 0xf00;
    if (!(k == 0x200 || k == 0x300 || e < 0)) return false;
    return !(UW(a + 6) & 0x8000);
}

/* 10F7:7CF4 - the plain text of the message in report r, for CODE.EXE to
 * scramble: seven kinds of phrase from TEXT.DTA in random order (where
 * the sender/receiver are and who they are, the message itself, fluff,
 * the alert, a helper) */
static void g_7cf4_message_text(s16 r) {
    u16 a = (u16)(0xe * r);
    s16 e = W(a + 0x7cc6);
    ds_strcpy(0x7202, 0x3a75);                           /* "" */
    s16 from = (s8)B(a + 0x7ccc), to = (s8)B(a + 0x7cce);
    s16 swapped = 0;                                     /* (uninitialised in the original when e < 0) */
    if (e >= 0 && (UW(GEVT(e, 0x26)) & 0xf00) == 0x300) {
        s16 t = from; from = to; to = t;
        swapped = 1;
    }
    ds_strcpy(UW(0x3a1e), 0x7634);
    ds_strcpy(UW(0x3a2a), 0x765c);
    ds_strcpy(UW(0x3a20), GORG(W(GSITE(from, 0)), 6));
    ds_strcpy(UW(0x3a22), GORG(W(GSITE(to, 0)), 6));
    u16 c1 = (u16)(0x22 * (s8)B(a + 0x7ccd) + 0x7a9e), c2 = (u16)(0x22 * (s8)B(a + 0x7ccf) + 0x7a9e);
    if (!swapped) {
        ds_strcpy(UW(0x3a24), c1);
        ds_strcpy(UW(0x3a26), c2);
    } else {
        ds_strcpy(UW(0x3a26), c1);
        ds_strcpy(UW(0x3a24), c2);
    }
    u16 used = 0;
    do {
        s16 k = f_c169_random(7);
        u16 bit = shl16(1, k & 0xff);
        if (used & bit) continue;
        used |= bit;
        switch (k) {
        case 0: if (B(GSITE(from, 6)) & 8) f_795d_random_text(0x3a7e, 0x3a76, 8); break;   /* "*SLOC00" */
        case 1: if (B(GSITE(to, 6)) & 8) f_795d_random_text(0x3a8f, 0x3a87, 8); break;     /* "*RLOC00" */
        case 2: if (B(GSITE(from, 6)) & 4) f_795d_random_text(0x3aa0, 0x3a98, 8); break;   /* "*SORG00" */
        case 3: if (B(GSITE(to, 6)) & 4) f_795d_random_text(0x3ab1, 0x3aa9, 8); break;     /* "*RORG00" */
        case 4:                                          /* the message: "*MSGnnmm" between markers */
            g_80df_msg_key(W(0x9690), e >= 0 ? W(GEVT(e, 4)) : e);
            ds_strcat(0x7202, 0x3aba);
            f_74f0_read_text(0x3abc, 0x5554);            /* "text.dta" */
            ds_strcat(0x7202, 0x3ac5);
            break;
        case 5: f_795d_random_text(0x3acf, 0x3ac7, 0xc); break;                            /* "*FLUF00" */
        case 6: {
            ds_strcpy(0x5554, 0x3ad8);                   /* "*ALRT00" */
            s16 alert = W(a + 0x7cca);
            SB(0x555a, (u8)(B(0x555a) + f_c182_clamp((s16)(alert / 0x14), 0, 4)));
            if (alert > 0xf) {
                f_74f0_read_text(0x3ae0, 0x5554);        /* "text.dta" */
            } else {
                s16 p = f_c169_random((s16)(W(0x97a2) - 4 * W(0x7604)));
                s16 o = W(GSITE(W(GPART(p, 0)), 0));
                if (W(GSITE(from, 0)) != o && W(GSITE(to, 0)) != o) {
                    ds_strcpy(UW(0x3a28), GORG(o, 6));
                    f_795d_random_text(0x3af1, 0x3ae9, 2);   /* "*AIDD00" */
                }
            }
            break;
        }
        default: break;
        }
    } while (used != 0x7f);
}

/* 10F7:736F - Coded Messages: the unread intercepts, one line each; the
 * one chosen goes to CODE.EXE (ENV+8 the report, ENV+0x200 its text).
 * Back from CODE.EXE (DS:A624 set) only the window is drawn. */
void g_736f_messages(void) {
    char line[0x40];
    f_88ac_window(0x3841, 7);                            /* "Coded Messages" */
    SW(0x969a, 1);
    SW(0xa9b0, -1);
    ds_strcpy(0x7202, 0x3850);                           /* " " */
    for (s16 r = 0; r < W(0x8ec6); r++) {
        if (!unread_message(r)) continue;
        g_08a6_name((s8)B((u16)(0xe * r + 0x7ccc)));
        ds_strcat(0x7202, 0x3852);                       /* " " */
        u16 n = (u16)strlen(STR(0x7202));
        g_5f21_report_text(r);
        snprintf(line, sizeof line, "%s", STR((u16)(0x720d + n)));   /* the report after its first 11 characters */
        while (f_8b3b_text_width(line) > 0x124) line[strlen(line) - 1] = 0;
        SB((u16)(0x720d + n), 0);
        ds_strcat(0x7202, 0x3854);                       /* "\n ..." */
        strcat(STR(0x7202), line);
        ds_strcat(0x7202, 0x385a);                       /* "\n " */
        SW((u16)(0xa9b0 + 2 * W(0x969a)), r);
        SW(0x969a, (s16)(W(0x969a) + 1));
        SW((u16)(0xa9b0 + 2 * W(0x969a)), r);
        SW(0x969a, (s16)(W(0x969a) + 1));
    }
    if (W(0xa624) != 0) return;
    if (W(0x969a) == 1) {
        ds_strcat(0x7202, 0x385d);                       /* " none\n" */
        SW((u16)(0xa9b0 + 2 * W(0x969a)), -1);
    }
    s16 sel = g_3c87_dialog(0x7202, 0xa, 0xf);
    s16 r = W((u16)(0xa9b2 + 2 * sel));
    if (r == -1) return;
    ENV[8] = (u8)r;
    g_7cf4_message_text(r);
    memcpy(ENV + 0x200, F->ds + 0x7202, 0x200);
}

/* 10F7:7554 - report r's message decoded: who sent it to whom (the CIA
 * now knows more of both, and the roles), and what it says */
void g_7554_decoded(s16 r) {
    g_0fb8_paper();
    f_c059_text_transparent(STR(0x3864), 0x78, 0x12, 5);     /* "Message Decode" */
    u16 a = (u16)(0xe * r);
    s16 e = W(a + 0x7cc6);
    u16 kind = UW(GEVT(e, 0x26));
    s16 role = (s16)(kind & 0xff);
    s16 from = (s8)B(a + 0x7ccc), to = (s8)B(a + 0x7cce);
    s16 other = r;                                       /* (uninitialised in the original without a twin report) */
    if (e >= 0) {
        if ((kind & 0xf00) == 0x300) { s16 t = from; from = to; to = t; }
        for (s16 j = 0; j < W(0x8ec6); j++) {            /* the reports of the same message (the same time) */
            u16 b = (u16)(0xe * j);
            if (W(b + 0x7cc4) != W(a + 0x7cc4)) continue;
            for (s16 t = 0; t < 2 - W(0x7604); t++) {    /* decode more of it */
                u16 old = UW(b + 0x7cc8);
                do SW(b + 0x7cc8, (s16)(UW(b + 0x7cc8) | shl16(1, f_c169_random(4))));
                while (UW(b + 0x7cc8) == old && (old & 0xe) != 0xe);
            }
            if (!(B(b + 0x7cc8) & 0xe)) SB(b + 0x7cc8, B(b + 0x7cc8) | 2);
            if (j != r) other = j;
        }
        u16 o = (u16)(0xe * other);
        u16 sa = GSITE((s8)B(a + 0x7ccc), 0), so = GSITE((s8)B(o + 0x7ccc), 0);
        SW(sa + 6, (s16)(UW(sa + 6) | (UW(o + 0x7cc8) & 0xe)));
        SW(so + 6, (s16)(UW(so + 6) | (UW(a + 0x7cc8) & 0xe)));
        SW(sa + 0xa, (s16)(UW(sa + 0xa) | shl16(1, B(GEVT(e, 0)))));
        u16 sc = GSITE((s8)B(a + 0x7cce), 0);
        SW(sc + 0xa, (s16)(UW(sc + 0xa) | shl16(1, role & 0xff)));
        SW(a + 0x7cc8, (s16)(UW(a + 0x7cc8) | (UW(so + 6) & 0xe)));
        SW(o + 0x7cc8, (s16)(UW(o + 0x7cc8) | (UW(sa + 6) & 0xe)));
    } else {                                             /* everything about both */
        SW(GSITE(from, 0xa), (s16)(UW(GSITE(from, 0xa)) | (UW(GSITE(from, 8)) & 0x7fff)));
        SW(GSITE(to, 0xa), (s16)(UW(GSITE(to, 0xa)) | (UW(GSITE(to, 8)) & 0x7fff)));
        other = r;
    }
    f_c059_text_transparent(STR(0x3873), 0x20, 0x30, 5);     /* "FROM:" */
    f_c059_text_transparent(STR(0x3879), 0xa0, 0x30, 5);     /* "TO:" */
    if (W(GSITE(from, 6)) != 0) g_58dc_dossier(from, 0x20, 0x38);
    if (W(GSITE(to, 6)) != 0) g_58dc_dossier(to, 0xa0, 0x38);
    f_c059_text_transparent(STR(0x387d), 0x20, 0x77, 5);     /* "MESSAGE:" */
    SB(0x7202, 0);
    g_801e_event_text(e);
    g_0470_text(0x1e, 0x20, 0x7f, 0);
    SW(0x42fe, 0x140);
    f_5f98_wait_key();
    SB((u16)(a + 0x7cc9), B((u16)(a + 0x7cc9)) | 0x80);           /* read */
    SB((u16)(0xe * other + 0x7cc9), B((u16)(0xe * other + 0x7cc9)) | 0x80);
}
