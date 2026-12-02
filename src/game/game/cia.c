/* GAME.EXE: the CIA building in Washington - the Data Section, the
 * Intelligence Section, the Crypto Branch. */
#include "game_int.h"

/* 10F7:6458 */
void g_6458_cia(void) {
    if (W(0xa624) == 2) {                                /* back from CODE.EXE */
        if (ENV[9] != 0) {
            g_736f_messages();
            g_7554_decoded((s8)ENV[8]);
        }
        g_8708_pass_time((s16)(0x1e * (s8)ENV[0xa]));
        SW(0xa624, 0);
    }
    for (;;) {
        g_3cb4_clear();
        ds_strcpy(0x7202, 0x33ee);                       /* "You are in the CIA building. Which floor ?" */
        s16 floor = g_3c87_dialog(0x7202, 8, 0x15);
        s16 c;
        if (floor == -1 || floor == 3) return;
        if (floor == 0) {                                /* Data Section */
            do {
                /* GFX#27(0x158E, 0x158E) */
                f_98a5_advisor(0x35c4, 0xa8, 0);         /* "research.pan" */
                ds_strcpy(0x7202, 0x35d1);
                ds_strcat(0x7202, 0x3625);
                c = g_3c87_dialog(0x7202, 0x14, 0x15);
                switch (c) {
                case 0: g_98c8_review_clues(-1); break;
                case 1: g_7129_review_suspects(); break;
                case 2: g_704a_inside_information(); break;
                case 3: g_790c_bulletins(0, 0); break;
                case 4: g_6a18_organizations(); break;
                case 5: g_6cfa_cities(); break;
                case 6: g_6801_activity_reports(); break;
                default: break;
                }
            } while (c != -1);
        } else if (floor == 1) {                         /* Intelligence Section */
            do {
                /* GFX#27(0x156E, 0x156E) */
                f_98a5_advisor(0x3466, 0xa8, 0);         /* "comm.pan" */
                ds_strcpy(0x7202, 0x346f);
                c = g_3c87_dialog(0x7202, 0x14, 0x15);
                if (c == 0) {                            /* Local Scan */
                    if (g_3fa6_clue(1, W(0xa626), 0x64, 0, 0) == 0) {
                        g_d223_clear_left();
                        g_3c87_dialog(0x34df, 0x14, 0x29);   /* "No new information" */
                    }
                    g_8708_pass_time(0xf0);
                } else if (c == 1) {                     /* International Scan */
                    s16 got = 0;
                    for (s16 k = 0; k < 4; k++) {
                        g_8708_pass_time(0x3c);
                        got = (s16)(got + g_3fa6_clue(1, f_c169_random(0x10), 0x32, 0, 0));
                    }
                    if (got == 0) {
                        g_d223_clear_left();
                        g_3c87_dialog(0x34f3, 0x14, 0x29);
                    }
                } else if (c == 2) {                     /* Active Wire Taps */
                    g_692a_wiretaps();
                } else if (c == 3) {                     /* Accuse Double Agent */
                    if (UW(0x97a0) & shl16(1, B(0xa626))) {
                        ds_strcpy(0x7202, 0x3507);       /* "The local agent confesses and is replaced." */
                        ds_strcat(0x7202, 0x3533);       /* "You search his files..." */
                        g_3c87_dialog(0x7202, 0x14, 0x14);
                        SW(0x97a0, (s16)(UW(0x97a0) - shl16(1, B(0xa626))));
                        for (s16 k = 0; k < 3; k++)
                            if (g_3fa6_clue(1, W(0xa626), 0x64, 0, 0) != 0) break;
                    } else {
                        ds_strcpy(0x7202, 0x3567);       /* "The local agent is checked and proved innocent." */
                        g_3c87_dialog(0x7202, 0x14, 0x14);
                        g_4ef0_forget_building(1, W(0xa626));
                        return;
                    }
                } else if (c == 4) {                     /* Check with Sam */
                    g_9e58_sam();
                }
            } while (c != -1);
        } else if (floor == 2) {                         /* Crypto Branch */
            for (;;) {
                /* GFX#27(0x157E, 0x157E) */
                f_98a5_advisor(0x365c, 0xa8, 0);         /* "crypto.pan" */
                ds_strcpy(0x7202, 0x3667);
                c = g_3c87_dialog(0x7202, 0x14, 0x15);
                if (c == 0) {                            /* Coded Messages */
                    if (W(0xa624) == 0) {
                        ENV[8] = 0xff;
                        g_736f_messages();
                        if (ENV[8] != 0xff) SW(0xa3ee, 2);   /* CODE.EXE */
                    }
                } else if (c == 1) {                     /* Crime Chronology */
                    g_790c_bulletins(1, 0);
                }
                if (c == -1 || W(0xa3ee) != 0) break;
            }
        }
        if (W(0xa3ee) != 0) return;
    }
}

/* 10F7:692A - Active Wire Taps: the buildings with a tap (building +6 > 1:
 * the percentage it picks up) */
void g_692a_wiretaps(void) {
    f_88ac_window(0x36b3, 7);                            /* "WireTaps" */
    ds_strcpy(0x7202, 0x36bc);                           /* "" */
    s16 any = 0;
    for (s16 k = 0; k < W(0x8ece); k++) {
        u16 b = (u16)(0xc * k + 0x494);
        if (W(b + 6) <= 1) continue;
        ds_strcat(0x7202, GORG(W(b), 6));
        ds_strcat(0x7202, 0x36bd);                       /* "/" */
        ds_strcat(0x7202, GCITY(W(b + 2), 0));
        ds_strcat(0x7202, 0x36bf);                       /* " ... " */
        ds_strcat(0x7202, f_e190_itoa(W(b + 6), 0x5524, 10));
        ds_strcat(0x7202, 0x36c5);                       /* "%\n" */
        any = 1;
    }
    if (!any) ds_strcat(0x7202, 0x36c8);                 /* "none \n" */
    g_3c87_dialog(0x7202, 0x32, 0x15);
}

/* 10F7:9E58 - Check with Sam: which organisations and cities have been
 * busy, then the best lead - an intercepted message for the Crypto
 * branch, or the suspect the CIA knows most about. At the first level
 * (DS:7604 = 0), in Washington, he points at the first participant. */
void g_9e58_sam(void) {
    /* GFX#27(0x162E, 0x162E): EGA palette */
    f_98a5_advisor(B(0x789a) & 2 ? 0x3d5e : 0x3d6a, 0xa8, 0);   /* "officem.pan" / "officef.pan" */
    SW(0xa9f2, (B(0x789a) & 2) ? -1 : 1);                /* FUN_B3DF(0, v): animation register 0 */
    ds_strcpy(0x7202, 0x3d76);                           /* "Max, I've been going over the info..." */
    g_3c87_dialog(0x7202, 0x10, 0x11);
    s16 tut = W(GPART(0, 0));
    if (!(W(0x7604) == 0 && W(GSITE(tut, 0xe)) >= 0 && W(0xa626) == 1)) tut = -1;
    s16 max = 3;
    for (s16 i = 0; i < 0x10; i++) if (W((u16)(0xa648 + 2 * i)) > max) max = W((u16)(0xa648 + 2 * i));
    s16 any = 0;
    ds_strcpy(0x7202, 0x3daf);                           /* "I'd look into these organizations:" */
    for (s16 o = 0; o < 0x10; o++) {
        if ((s16)(max - max / 4) <= W((u16)(0xa648 + 2 * o)) || (tut != -1 && W(GSITE(tut, 0)) == o)) {
            ds_strcat(0x7202, 0x3dd3);                   /* " " */
            ds_strcat(0x7202, GORG(o, 6));
            ds_strcat(0x7202, 0x3dd5);                   /* "\n" */
            any = 1;
        }
    }
    if (!any) SB(0x7202, 0);
    max = 3;
    for (s16 i = 0; i < 0x10; i++) if (W((u16)(0xa628 + 2 * i)) > max) max = W((u16)(0xa628 + 2 * i));
    any = 0;
    u16 len = (u16)strlen(STR(0x7202));
    ds_strcat(0x7202, 0x3dd7);                           /* "These cities have been pretty active lately:" */
    for (s16 c = 0; c < 0x10; c++) {
        if ((s16)(max - max / 4) <= W((u16)(0xa628 + 2 * c)) || (tut != -1 && c == 1)) {
            ds_strcat(0x7202, GCITY(c, 0));
            ds_strcat(0x7202, 0x3e08);                   /* "\n " */
            any = 1;
        }
    }
    if (!any) {
        SB((u16)(0x7202 + len), 0);
        if (len == 0) ds_strcpy(0x7202, 0x3e0b);         /* "There's not much to go at this point." */
    }
    if (tut != -1) {
        s16 o = W(GSITE(tut, 0));
        s16 b = g_4e4f_building(o, 1, 0xc);
        if (b == -1 || W((u16)(0xc * b + 0x49a)) == 0) {   /* no wiretap there yet */
            SW(0x93ec, 1);                               /* no selection: wait for a key */
            g_3c87_dialog(0x7202, 0x10, 0x51);
            g_d223_clear_left();
            ds_strcpy(0x7202, 0x3e32);                   /* "The " */
            ds_strcat(0x7202, GORG(o, 6));
            ds_strcat(0x7202, 0x3e37);                   /* " has a" */
            g_0774_presence_text(1, o);
            ds_strcat(0x7202, 0x3e3e);                   /* " right here in " */
            ds_strcat(0x7202, GCITY(W(0xa626), 0));
            ds_strcat(0x7202, 0x3e4e);                   /* "! I'd suggest you go there and place a wiretap or break in." */
            f_8060_wrap(0x10);
            g_3c87_dialog(0x7202, 0x10, 0x11);
            return;
        }
    }
    s16 best = -1, top = 0;
    for (s16 r = 0; r < W(0x8ec6); r++) {                /* an intercepted message nobody has read yet */
        u16 a = (u16)(0xe * r + 0x7cc2);
        s16 e = W(a + 4);
        if (W(a) != 0 || W(a + 6) == 0) continue;
        u16 k = UW(GEVT(e, 0x26)) & 0xf00;
        if (!(k == 0x200 || k == 0x300 || e < 0)) continue;
        if (UW(a + 6) & 0x8000) continue;
        s16 st = (s8)B(a + 0xa);
        if (UW(GSITE(st, 0xa)) & 0x7fff) continue;
        ds_strcpy(0x7202, 0x3e8a);                       /* "This message should give us some vital info: " */
        g_08a6_name(st);
        ds_strcat(0x7202, 0x3eb8);                       /* " " */
        g_5f21_report_text(r);
        ds_strcat(0x7202, 0x3eba);                       /* ". Check with the Crypto branch." */
        top = 6;
        best = -2;
    }
    for (s16 st = 0; st < W(0x7cc0); st++) {             /* the suspect the CIA knows most about */
        if (!(B(GSITE(st, 6)) & 8) || !(UW(GSITE(st, 8)) & 0x7fff)) continue;
        s16 v = 0;
        if (W(GSITE(st, 0xe)) < 0) continue;
        if (B(GSITE(st, 6)) & 1) v++;
        if (B(GSITE(st, 6)) & 4) v++;
        if ((B(GSITE(st, 6)) & 8) && W(GSITE(st, 4)) == W(0xa626)) v = (s16)(v + 2);
        if (UW(GSITE(st, 0xa)) & 0x7fff) v = (s16)(v + 5);
        if (v > top) { best = st; top = v; }
    }
    SW(0x93ec, 1);
    if (best > -1) {
        g_58dc_dossier(best, 0, 0);
        ds_strcpy(0x7202, (UW(GSITE(best, 0xa)) & 0x7fff) ? 0x3eda : 0x3f10);   /* "...enough evidence to arrest..." / "...check out this person." */
        if (W(GSITE(best, 4)) == W(0xa626)) {
            ds_strcat(0x7202, (B(GSITE(best, 2)) & 1) ? 0x3f3b : 0x3f3e);       /* "He" / "She" */
            ds_strcat(0x7202, 0x3f42);                   /* "'s right here in " */
            ds_strcat(0x7202, GCITY(W(0xa626), 0));
            ds_strcat(0x7202, 0x3f54);                   /* ". " */
            if (B(GSITE(best, 6)) & 4) {
                u16 org = GORG(W(GSITE(best, 0)), 6);
                if (g_4e4f_building(W(GSITE(best, 0)), W(0xa626), 0) != -1)
                    g_2eb9_prose(W(GSITE(best, 0xa)) != 0 ? 0x3f57 : 0x3f60, 0x20, org, 0);   /* "*advicea" / "*advice1" */
                else
                    g_2eb9_prose(0x3f69, 0x20, org, 0);  /* "*advice2" */
            } else {
                /* (two arguments in the original: the texts have no $RPLC) */
                g_2eb9_prose((B(GSITE(best, 6)) & 3) ? 0x3f72 : 0x3f7b, 0x20, 0, 0);   /* "*advice3" / "*advice4" */
            }
        } else {
            g_2eb9_prose(0x3f84, 0x20, GCITY(W(GSITE(best, 4)), 0), 0);   /* "*advice5" */
        }
        g_3c87_dialog(0x7202, 0x18, 0x68);
    }
    if (best == -2) {
        f_8060_wrap(0x10);
        g_3c87_dialog(0x7202, 0x10, 0x51);
    }
    if (best == -1) g_3c87_dialog(0x7202, 0x10, 0x51);
}
