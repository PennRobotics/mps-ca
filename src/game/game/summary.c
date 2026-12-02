/* GAME.EXE: the Data Section's summaries - organisations, cities, and the
 * activity reports. */
#include "game_int.h"

/* 10F7:6C94 - the organisations the CIA knows of, as menu lines; their
 * numbers go to the menu table DS:A9B0 */
static void g_6c94_org_list(void) {
    for (s16 o = 1; o < 0x10; o++) {
        if (!(B(GORG(o, 0x20)) & 1)) continue;
        ds_strcat(0x7202, 0x372c);                       /* " " */
        ds_strcat(0x7202, GORG(o, 6));
        ds_strcat(0x7202, 0x372e);                       /* "\n" */
        SW((u16)(0xa9b0 + 2 * W(0x969a)), o);
        SW(0x969a, (s16)(W(0x969a) + 1));
    }
}

/* 10F7:6A18 - Organization Summary: allies, known buildings, associates */
void g_6a18_organizations(void) {
    for (;;) {
        ds_strcpy(0x7202, 0x36cf);                       /* "Which organization ...\n" */
        SW(0x969a, 0);
        g_6c94_org_list();
        g_d223_clear_left();
        s16 r = g_3c87_dialog(0x7202, 0x10, 0x15);
        if (r == -1) return;
        s16 o = W((u16)(0xa9b0 + 2 * r));
        f_88ac_window(GORG(o, 6), 0xc);
        f_8bf1_text_centered(STR(GORG(o, 6)), 0xa0, 0x10, 5);
        s16 none = 1;                                    /* never cleared: "none" ends the list */
        ds_strcpy(0x7202, 0x36e7);                       /* "Allies: \n " */
        for (s16 j = 1; j < 0x10; j++) {
            if (f_8327_distance(UW(GORG(o, 0x1a)), UW(GORG(j, 0x1a))) < 8 && j != o) {
                ds_strcat(0x7202, GORG(j, 6));
                ds_strcat(0x7202, 0x36f2);               /* "\n " */
            }
        }
        if (none == 1) ds_strcat(0x7202, 0x36f5);        /* "none" */
        SW(0x9fae, 1);                                   /* draw only */
        g_3c87_dialog(0x7202, 0x14, 0x17);
        ds_strcpy(0x7202, 0x36fa);                       /* "Known Locations:\n-" */
        for (s16 c = 0; c < 0x10; c++) {
            if (g_07f3_presence(c, o) == 0) continue;
            if (!(UW(GCITY(c, 0x1c)) & shl16(1, o & 0xff))) continue;
            s16 b = g_4e4f_building(o, c, 0);
            if (!(B((u16)(0xc * b + 0x498)) & 4)) continue;
            g_0774_presence_text(c, o);
            ds_strcat(0x7202, 0x370d);                   /* " in " */
            ds_strcat(0x7202, GCITY(c, 0));
            ds_strcat(0x7202, 0x3712);                   /* "\n-" */
        }
        SW(0x9fae, 1);
        g_3c87_dialog(0x7202, 0x90, 0x17);
        f_c018_line(0x18, 0x19, 0x127, 0x19, 4);
        none = 1;
        ds_strcpy(0x7202, 0x3715);                       /* "Associates: \n " */
        for (s16 j = 1; j < 0x10; j++) {
            s16 d = f_8327_distance(UW(GORG(o, 0x1a)), UW(GORG(j, 0x1a)));
            if (d >= 8 && d < 0xc && j != o) {
                ds_strcat(0x7202, GORG(j, 6));
                ds_strcat(0x7202, 0x3724);               /* "\n " */
            }
        }
        if (none == 1) ds_strcat(0x7202, 0x3727);        /* "none" */
        SW(0x93ec, 1);                                   /* no selection: wait for a key */
        g_3c87_dialog(0x7202, 0x14, 0x67);
    }
}

/* 10F7:6FF1 - the sixteen cities as menu lines */
static void g_6ff1_city_list(void) {
    for (s16 c = 0; c < 0x10; c++) {
        ds_strcat(0x7202, 0x379f);                       /* " " */
        ds_strcat(0x7202, GCITY(c, 0));
        ds_strcat(0x7202, 0x37a1);                       /* "\n" */
        SW((u16)(0xa9b0 + 2 * W(0x969a)), c);
        SW(0x969a, (s16)(W(0x969a) + 1));
    }
}

/* 10F7:6CFA - City Summary: known buildings, suspects, clues */
void g_6cfa_cities(void) {
    g_d223_clear_left();
    for (;;) {
        ds_strcpy(0x7202, 0x3730);                       /* "Which city ...\n" */
        SW(0x969a, 0);
        g_6ff1_city_list();
        s16 r = g_3c87_dialog(0x7202, 0x14, 0x15);
        if (r == -1) return;
        s16 c = W((u16)(0xa9b0 + 2 * r));
        f_88ac_window(GCITY(c, 0), 2);
        f_8bf1_text_centered(STR(GCITY(c, 0)), 0xa0, 0xf, 5);
        s16 any = 0;
        ds_strcpy(0x7202, 0x3740);                       /* "Known Locations:\n-" */
        for (s16 o = 1; o < 0x10; o++) {
            if (g_07f3_presence(c, o) == 0) continue;
            if (g_4e4f_building(o, c, 0) == -1) continue;
            s16 b = g_4e4f_building(o, c, 0);
            if (!(B((u16)(0xc * b + 0x498)) & 4)) {
                ds_strcat(0x7202, 0x3753);               /* "Unknown building." */
            } else {
                ds_strcat(0x7202, GORG(o, 6));
                g_0774_presence_text(c, o);
            }
            ds_strcat(0x7202, 0x3765);                   /* "\n-" */
            any = 1;
        }
        if (!any) ds_strcat(0x7202, 0x3768);             /* "none\n" */
        SW(0x9fae, 1);                                   /* draw only */
        g_3c87_dialog(0x7202, 0xa0, 0x19);
        any = 0;
        ds_strcpy(0x7202, 0x376e);                       /* "Suspects:\n-" */
        for (s16 s = 0; s < 0x40; s++) {
            if (!(B(GSITE(s, 6)) & 8) || W(GSITE(s, 4)) != c) continue;
            g_08a6_name(s);
            if (B(GSITE(s, 6)) & 4) {
                ds_strcat(0x7202, 0x377a);               /* "/" */
                ds_strcat(0x7202, GORG(W(GSITE(s, 0)), 0));
            }
            for (s16 p = 0; p < W(0x97a2); p++) {
                if (UW(GSITE(s, 0xa)) & shl16(1, p & 0xff)) {
                    ds_strcat(0x7202, 0x377c);           /* "\n... " */
                    ds_strcat(0x7202, GPART(p, 4));
                }
            }
            ds_strcat(0x7202, 0x3783);                   /* "\n- " */
            any = 1;
        }
        if (!any) ds_strcat(0x7202, 0x3787);             /* "none\n" */
        SW(0x9fae, 1);
        g_3c87_dialog(0x7202, 0x14, 0x19);
        f_c018_line(0x18, 0x19, 0x127, 0x19, 0xa);
        any = 0;
        ds_strcpy(0x7202, 0x378d);                       /* "Clues:\n" */
        for (s16 i = 0; i < 0x50; i++) {
            s16 v = W((u16)(0xc * i + 0x1098));
            if ((v >> 8) == 8 && (v & 0xff) == c) {      /* a clue about this city */
                ds_strcat(0x7202, 0x3795);               /* "-" */
                g_5513_clue_line(i);
                ds_strcat(0x7202, 0x3797);               /* "\n" */
                any = 1;
            }
        }
        if (!any) ds_strcat(0x7202, 0x3799);             /* "none\n" */
        f_8060_wrap(0x10);
        g_3c87_dialog(0x7202, 0x14, 0x71);
        g_d223_clear_left();
        g_d223_clear_left();
    }
}

/* 10F7:6801 - Activity Report Summary: bars of the activity reported in
 * each city (DS:A628) and by each organisation (DS:A648) */
void g_6801_activity_reports(void) {
    CaView *sv = SCREEN_VIEW;
    f_97f4_box(0, 0, 0x13f, 0xc7, 1);
    s16 tc = 0, to = 0;
    for (s16 i = 0; i < 0x10; i++) {
        tc = (s16)(tc + W((u16)(0xa628 + 2 * i)));
        to = (s16)(to + W((u16)(0xa648 + 2 * i)));
    }
    f_c038_text(STR(0x369b), 0x60, 6, 0xf);              /* "Activity Report Summary" */
    s16 y = 0x14;
    for (s16 i = 0; i < 0x10; i++) {
        f_c038_text(STR(GCITY(i, 0)), 2, y, W(0x789c) ? 0xf : 3);
        /* (the original divides by zero - a DOS run-time error - when nothing was reported) */
        s16 n = (s16)(0xa0 * W((u16)(0xa628 + 2 * i)));
        f1000_0602_fill(sv, 0x52, (s16)(y + 1), tc ? (s16)(n / tc) : 0, 6, 0xb);
        if (i != 0) {
            f_c038_text(STR(GORG(i, 0)), 0xa2, (s16)(y - 8), 0xc);
            n = (s16)(0xa0 * W((u16)(0xa648 + 2 * i)));
            f1000_0602_fill(sv, 0xf2, (s16)(y - 7), to ? (s16)(n / to) : 0, 6, 0xe);
        }
        y = (s16)(y + 8);
    }
    f_5f98_wait_key();
}
