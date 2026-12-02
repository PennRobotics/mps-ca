/* GAME.EXE: the Data Section's reviews. */
#include "game_int.h"
#include <stdio.h>

/* 10F7:9C61 - every clue about participant p, then the photos */
static void g_9c61_clues_of(s16 p) {
    f_88ac_window(0x3d2e, 0xe);                          /* "Clue" */
    s16 y = 0x10;
    for (s16 i = 0; i < 0x50; i++) {
        u16 r = (u16)(0xc * i);
        if (W(r + 0x1096) != p) continue;
        s16 xo = (s16)(f_c169_random(0xc) + 4);
        if (y != 0x10) f_8b80_sheet(xo, (s16)(y - 2));
        SCREEN_VIEW->bg = 0xf;
        ds_strcpy(0x7202, 0x3d33);                       /* "Source: " */
        ds_strcat(0x7202, GORG((s8)B(r + 0x1094), 6));
        ds_strcat(0x7202, 0x3d3d);                       /* "/" */
        ds_strcat(0x7202, GCITY((s8)B(r + 0x1095), 0));
        ds_strcat(0x7202, 0x3d3f);                       /* "\n" */
        g_56ed_clue_text(i);
        ds_strcat(0x7202, 0x3d41);                       /* "\n" */
        y = (s16)(g_0470_text(0x20, (s16)(xo + 8), y, 5) + 4);
    }
    y = 0x10;
    for (s16 i = 0; i < 0x50; i++) {
        u16 r = (u16)(0xc * i);
        if (W(r + 0x1096) != p || (W(r + 0x1098) >> 8) != 1) continue;
        SB(0x7202, 0);
        g_5513_clue_line(i);
        g_830f_face_card(UW(0x83c2), 0x108, 0x10);       /* (always at the same place) */
        f_2c60_sprite(0x6c, 0x12b, 0x28);
        s16 s = W(GPART(W(r + 0x1096), 0));
        if (W(GSITE(s, 0xe)) == -1) f_c059_text_transparent(STR(0x3d43), 0x102, 0x34, 0xc);   /* "ARRESTED" */
        if (W(GSITE(s, 0xe)) == -2) f_c059_text_transparent(STR(0x3d4c), 0x102, 0x34, 0xc);   /* "IN HIDING" */
        if (W(GSITE(s, 0xe)) == -3) f_c059_text_transparent(STR(0x3d56), 0x102, 0x34, 0xc);   /* " TURNED" */
        y = (s16)(y + 0x40);
        if (y > 0x90) break;
    }
    f_5f98_wait_key();
}

/* 10F7:98C8 - Review Clues: the participants clues are about, as tabs;
 * one is chosen with the cursor keys (DS:3D2C) */
void g_98c8_review_clues(s16 unused) {
    (void)unused;
    for (;;) {
        CaView *sv = SCREEN_VIEW;
        f1000_0602_fill(sv, 0, 0, 0x140, 0x14, 8);
        for (s16 j = 0; j < W(0x97a2); j++) SB(GPART(j, 0x27), B(GPART(j, 0x27)) & 0xbf);
        SW(0x969a, 0);
        s16 y = 6;
        char status[0x10];
        for (s16 i = 0; i < 0x50; i++) {
            s16 p = W((u16)(0xc * i + 0x1096));
            if (p == -1 || (UW(GPART(p, 0x26)) & 0x4000)) continue;
            SB(GPART(p, 0x27), B(GPART(p, 0x27)) | 0x40);
            SW((u16)(0xa9b0 + 2 * W(0x969a)), p);
            SW(0x969a, (s16)(W(0x969a) + 1));
            s16 s = W(GPART(p, 0));
            SB(0x7202, 0);
            if (W(GSITE(s, 0xe)) == -1) ds_strcpy(0x7202, 0x3d0e);   /* "ARRESTED" */
            if (W(GSITE(s, 0xe)) == -3) ds_strcpy(0x7202, 0x3d17);   /* "TURNED" */
            snprintf(status, sizeof status, "%s", STR(0x7202));
            SB(0x7202, 0);
            g_5668_activity(UW((u16)(0xc * i + 0x109a)));
            s16 colour = W((u16)(0x3d24 + 2 * (W(0x969a) & 3)));
            if (W(0x789c) != 0) colour = 2;
            f1000_0602_fill(sv, 0, (s16)(y + 8), 0x140, 8, colour);
            s16 x = (W(0x969a) & 1) ? 0xa0 : 0;
            f_89f3_tab(x, y, colour);
            f1000_0602_fill(sv, (s16)(x + 0xc), (s16)(y + 1), 0x86, 9, 7);
            f_8bf1_text_centered(STR(0x7202), (s16)(x + 0x50), (s16)(y + 2), 0);
            f_8bf1_text_centered(status, (s16)(x + 0x50), (s16)(y + 6), 0xc);
            y = (s16)(y + 6);
        }
        f1000_0602_fill(sv, 0, (s16)(y + 0xa), 0x140, (s16)(0xbe - y), 8);
        ds_strcpy(0x7202, 0x3d1e);                       /* "Clues" */
        f_c059_text_transparent(STR(0x7202), 0x90, (s16)(y + 0x10), 0xf);
        f_984c_frame(0x8e, (s16)(y + 0xe), (s16)(f_8b3b_text_width(STR(0x7202)) + 4), 0xa, 7);
        f_984c_frame(0x10, (s16)(y + 0xc), 0x120, 0x18, 0);
        s16 done = 0;
        do {
            s16 hx = (B(0x3d2c) & 1) ? 0xc : 0xac;
            s16 hy = (s16)(6 * W(0x3d2c) + 7);
            mgr_03_recolor(G, sv, hx, hy, 0x88, 9, 7, 0xf);
            f_c082_delay(0x14);
            s16 key;
            do key = f_9b45_joystick_menu(); while (key == -1 && misc0_no_key() != 0);
            if (misc0_no_key() == 0) key = f_99b8_get_key();
            switch ((u16)key) {
            case 0x0d: case 0x20: done = 1; break;
            case 0x1b: done = -1; break;
            case 0x4800: if (W(0x3d2c) > 0) SW(0x3d2c, (s16)(W(0x3d2c) - 1)); break;
            case 0x5000: if (W(0x969a) - 1 > W(0x3d2c)) SW(0x3d2c, (s16)(W(0x3d2c) + 1)); break;
            default: break;
            }
            mgr_03_recolor(G, sv, hx, hy, 0x88, 9, 0xf, 7);
        } while (done == 0);
        f_9b17_flush();
        if (done == -1) return;
        g_9c61_clues_of(W((u16)(0xa9b0 + 2 * W(0x3d2c))));
    }
}

/* 10F7:716A - the suspects (sites the CIA knows something about) as a
 * menu; returns the site chosen or -1 */
static s16 g_716a_choose_suspect(void) {
    ds_strcpy(0x7202, 0x37f4);                           /* " " */
    for (s16 s = 0; s < W(0x7cc0); s++) {
        if (W(GSITE(s, 6)) == 0) continue;
        g_08a6_name(s);
        if (B(GSITE(s, 6)) & 4) {
            ds_strcat(0x7202, 0x37f6);                   /* " of the " */
            ds_strcat(0x7202, GORG(W(GSITE(s, 0)), 0));
        }
        if (B(GSITE(s, 6)) & 8) {
            ds_strcat(0x7202, 0x37ff);                   /* " in " */
            ds_strcat(0x7202, GCITY(W(GSITE(s, 4)), 0));
        }
        ds_strcat(0x7202, 0x3804);                       /* ".\n " */
        bool more = false;
        for (s16 j = 0; j < 0xf; j++) {
            if (UW(GSITE(s, 0xa)) & shl16(1, j)) {
                ds_strcat(0x7202, 0x3808);
                ds_strcat(0x7202, GPART(j, 4));
                ds_strcat(0x7202, 0x380b);
                more = true;
            }
        }
        if (W(GSITE(s, 0xe)) == -1) { ds_strcat(0x7202, 0x380d); more = true; }   /* "(Arrested)" */
        if (W(GSITE(s, 0xe)) == -2) { ds_strcat(0x7202, 0x3818); more = true; }   /* "(Hiding)" */
        if (W(GSITE(s, 0xe)) == -3) { ds_strcat(0x7202, 0x3821); more = true; }   /* "(Turned)" */
        if (W(GSITE(s, 0xe)) == -4) { ds_strcat(0x7202, 0x382a); more = true; }   /* "(In Custody)" */
        SW((u16)(0xa9b0 + 2 * W(0x969a)), s);
        SW(0x969a, (s16)(W(0x969a) + 1));
        if (more) {
            ds_strcat(0x7202, 0x3837);                   /* "\n " */
            SW((u16)(0xa9b0 + 2 * W(0x969a)), s);
            SW(0x969a, (s16)(W(0x969a) + 1));
        }
    }
    if (W(0x969a) == 1) {
        ds_strcat(0x7202, 0x383a);                       /* "none \n" */
        SW((u16)(0xa9b0 + 2 * W(0x969a)), -1);
    }
    s16 c = g_3c87_dialog(0x7202, 0xa, 0x11);
    return W((u16)(0xa9b2 + 2 * c));
}

/* 10F7:7129 - Review Suspects */
void g_7129_review_suspects(void) {
    for (;;) {
        f_88ac_window(0x37e6, 7);                        /* "Suspect Files" */
        SW(0x969a, 1);
        SW(0xa9b0, -1);
        s16 s = g_716a_choose_suspect();
        if (s == -1) return;
        g_58dc_dossier(s, 0, 0);
        f_5f98_wait_key();
    }
}

/* 10F7:0978 (= FINAL 1100:85EC, TAC 10E8:B4A6) - a document: organisation
 * o's personnel file (with `reveal`, everything about its people becomes
 * known), or for o == 0 the master plan (the participants' photos and roles) */
void g_0978_document(s16 o, s16 reveal) {
    if (o != 0) {
        SW(J(0xa668), (s16)(UW(J(0xa668)) | shl16(1, o & 0xff)));
        f_88ac_window(J(0x1ddc), 9);                        /* "Personnel File" */
        ds_strcpy(J(0x7202), GORG(o, 6));
        ds_strcat(J(0x7202), J(0x1deb));                       /* " Action Team" */
        f_c059_text_transparent(STR(J(0x7202)), 0x50, 0x10, 5);
        s16 y = 0x20;
        bool none = true;
        for (s16 s = 1; s < W(J(0x7cc0)); s++) {
            if (W(GSITE(s, 0)) != o || !(UW(GSITE(s, 8)) & 0x7fff)) continue;
            if (reveal) SB(GSITE(s, 6), B(GSITE(s, 6)) | 0xe);
            SB(J(0x7202), 0);
            g_08a6_name(s);
            if (B(GSITE(s, 6)) & 8) {
                ds_strcat(J(0x7202), J(0x1df8));               /* ", " */
                ds_strcat(J(0x7202), GCITY(W(GSITE(s, 4)), 0));
            }
            f_c059_text_transparent(STR(J(0x7202)), 0x50, y, 0xc);
            y = (s16)(y + 8);
            none = false;
        }
        if (none) f_c059_text_transparent(STR(J(0x1dfb)), 0x50, y, 0xc);   /* "(No activity)" */
    } else {
        SB(J(0xa668), B(J(0xa668)) | 1);
        f_88ac_window(J(0x1daa), 9);                        /* "Master Plan" */
        s16 y = 0x20;
        SB(J(0x7202), 0);
        for (int k = 0; k < 5; k++) ds_strcat(J(0x7202), J(0x1db6));   /* "--SECRET--" */
        f_c059_text_transparent(STR(J(0x7202)), 0xc, 0x10, 0xe);
        f_c059_text_transparent(STR(J(0x7202)), 0xc, 0xbc, 0xe);
        for (s16 j = 0; W(J(0x97a2)) - W(J(0x7604)) * 4 > j; j++) {
            if (UW(GPART(j, 0x26)) & 0x100) continue;
            s16 x = (s16)((j & 3) * 0x48 + 0x1c);
            if (j == 4) y = (s16)(y + 0x50);
            s16 s = W(GPART(j, 0));
            if ((B(GSITE(s, 6)) & 0x81) != 0x80) g_830f_face_card(UW(GSITE(s, 2)), x, y);
            SB(J(0x7202), 0);
            if (W(GSITE(s, 0xe)) == -1) ds_strcpy(J(0x7202), J(0x1dc1));   /* "ARRESTED" */
            if (W(GSITE(s, 0xe)) == -2) ds_strcpy(J(0x7202), J(0x1dca));   /* "IN HIDING" */
            if (W(GSITE(s, 0xe)) == -3) ds_strcpy(J(0x7202), J(0x1dd4));   /* " TURNED" */
            f_c059_text_transparent(STR(J(0x7202)), (s16)(x - 1), (s16)(y + 0x10), 5);
            f_c059_text_transparent(STR(J(0x7202)), (s16)(x - 2), (s16)(y + 0x10), 0xc);
            ds_strcpy(J(0x7202), GPART(j, 4));
            f_8bf1_text_centered(STR(J(0x7202)), (s16)(x + 0x19), (s16)(y + 0x38), 0xc);
            y = (s16)(y ^ 8);
        }
    }
    f_5f98_wait_key();
}

/* 10F7:704A - Inside Information: the documents found */
void g_704a_inside_information(void) {
    for (;;) {
        f_88ac_window(0x37a3, 7);                        /* "Documents" */
        ds_strcpy(0x7202, 0x37ad);                       /* "Select Document:\n " */
        SW(0xa9b0, -1);
        SW(0x969a, 1);
        for (s16 o = 0; o < 0x10; o++) {
            if (!(UW(0xa668) & shl16(1, o))) continue;
            SW((u16)(0xa9b0 + 2 * W(0x969a)), o);
            SW(0x969a, (s16)(W(0x969a) + 1));
            if (o == 0) {
                ds_strcat(0x7202, 0x37c0);               /* "Master Plan\n " */
            } else {
                ds_strcat(0x7202, GORG(o, 6));
                ds_strcat(0x7202, 0x37ce);               /* " Personel File\n " */
            }
        }
        if (W(0x969a) == 1) {
            ds_strcat(0x7202, 0x37df);                   /* "none \n" */
            SW(0xa9b2, -1);
        }
        s16 c = g_3c87_dialog(0x7202, 0x14, 0x17);
        s16 d = W((u16)(0xa9b2 + 2 * c));
        if (d != -1) g_0978_document(d, 0);
        if (d == -1) return;
    }
}

/* 10F7:790C - News Bulletins (the public events), or with chrono the Crime
 * Chronology (also what is known of the plan's events) */
void g_790c_bulletins(s16 chrono, s16 unused) {
    (void)unused;
    f_88ac_window(chrono ? 0x3895 : 0x38a0, 0xe);        /* "Chronology" / "News" */
    s16 y = 0x10;
    for (s16 r = 0; r < W(0x8ec6); r++) {
        u16 R = (u16)(0xe * r);
        if (W(R + 0x7cc2) == -1) continue;
    again:
        if (W(R + 0x7cc2) == 0) {
            s16 e = W(R + 0x7cc6);
            if (UW(GEVT(e, 0x26)) & 0x2000) {            /* public */
                f_c059_text_transparent(STR((u16)(g_95ab_time_text(UW(R + 0x7cc4)) + 9)), 8, y, 7);
                y = (s16)(y + 8);
                SB(0x7202, 0);
                g_801e_event_text(e);
                y = g_0470_text(0x24, 0xc, y, 0);
            } else if (W(R + 0x7cc8) != 0 && chrono) {
                s16 colour_text = 0;
                if ((UW(R + 0x7cc8) & 0x8000) &&
                    ((UW(GEVT(e, 0x26)) & 0xf00) == 0x200 || (UW(GEVT(e, 0x26)) & 0xf00) == 0x800)) {
                    ds_strcpy(0x7202, GPART((s8)B(GEVT(e, 0)), 4));
                    ds_strcat(0x7202, (UW(GEVT(e, 0x26)) & 0x200) ? 0x38a5 : 0x38b3);   /* " sent msg to " / " met with " */
                    ds_strcat(0x7202, GPART(UW(GEVT(e, 0x26)) & 0xf, 4));
                    f_c059_text_transparent(STR(0x7202), 8, y, 7);
                    y = (s16)(y + 8);
                    ds_strcpy(0x7202, 0x38be);           /* "'" */
                    g_801e_event_text(e);
                    ds_strcat(0x7202, 0x38c0);           /* "'" */
                    colour_text = 1;
                } else if ((UW(GEVT(e, 0x26)) & 0xf00) == 0x800) {
                    f_c059_text_transparent(STR(0x38c2), 8, y, 7);   /* "Meeting Noted" */
                    y = (s16)(y + 8);
                    SB(0x7202, 0);
                    g_801e_event_text(e);
                    g_055b_partial(UW(R + 0x7cc8), 5);
                    colour_text = 1;
                }
                if (colour_text) y = g_0470_text(0x24, 0xc, y, 0xc);
            }
        }
        if (y >= 0xc0) {
            f_c038_text(STR(0x38d0), 0x100, 0xc0, 0xc);  /* "...more" */
            f_5f98_wait_key();
            f_88ac_window(chrono ? 0x38d8 : 0x38e3, 0xe);
            y = 0x10;
            goto again;
        }
    }
    if (y == 0x10) f_c059_text_transparent(STR(0x38e8), 0xc, y, 7);   /* "none" */
    f_5f98_wait_key();
}

/* 10F7:63AD - "Check Data" from the airport: the Data Section's files */
void g_63ad_check_data(void) {
    s16 r;
    do {
        g_3cb4_clear();
        f_2c60_sprite(0x65, 0x40, 4);
        ds_strcpy(0x7202, 0x336f);                       /* "Data Files... Clues Suspects ..." */
        ds_strcat(0x7202, 0x33b3);
        r = g_3c87_dialog(0x7202, 0x14, 0x1f);
        g_3cb4_clear();
        switch (r) {
        case 0: g_98c8_review_clues(-1); break;
        case 1: g_7129_review_suspects(); break;
        case 2: g_704a_inside_information(); break;
        case 3: g_790c_bulletins(0, 0); break;
        case 4: g_6a18_organizations(); break;
        case 5: g_6cfa_cities(); break;
        case 6: g_6801_activity_reports(); break;
        default: break;
        }
    } while (r != -1);
}
