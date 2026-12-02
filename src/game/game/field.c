/* GAME.EXE: field work at a building - watching it, breaking in, being
 * caught, making an arrest. */
#include "game_int.h"

/* 10F7:023E - play an animation from (x, y) if animations are on (DS:789A
 * bit 3) and their disk is in; otherwise just clear the screen right of x */
void g_023e_play_anim(u16 name, s16 x, s16 y) {
    if (!(B(0x789a) & 8) || f_aaa0_disk_check(4, 0) == 0) {
        /* GFX#27(0x149E, 0x14AE): EGA palette */
        f1000_0602_fill(SCREEN_VIEW, x, 0, (s16)(0x140 - x), 0xc8, 5);
        f_aaa0_disk_check(W(0x16c0), 1);
        return;
    }
    mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 0x140, 200, PAGE1_VIEW, 0, 0);
    ds_strcpy(0x16c2, name);                             /* "animation.pan" */
    s16 bg = SCREEN_VIEW->bg;
    f_abd2_play(0x16c2, -1, x, y);
    SCREEN_VIEW->bg = bg;
    SW(0x42fa, -1);                                      /* the city picture is gone */
    f_aaa0_disk_check(W(0x16c0), 1);
    mgr_26_apply_block(G, F->ds + 0x16ae);
    /* GFX#27(0x149E, 0x14AE) */
    mgr_30_show_page(G, 0);
}

/* 10F7:23C9 - watch organisation o's building in city c: after an hour or
 * two someone leaves - from o itself, or from the organisation that does
 * business with it most (lowest score) - and the player waits, follows the
 * car (CHASE.EXE), or has it traced (BUG.EXE) */
void g_23c9_watch(s16 o, s16 c) {
    for (;;) {
        f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 0xc8, 5);
        g_8708_pass_time((s16)(f_c169_random(2) * 0x3c + 0x3c));
        s16 s, who;
        do {
            s16 best = 999;
            who = o;
            for (s16 j = 1; j < 0x10; j++) {
                if (g_07f3_presence(c, j) == 0) continue;
                s16 r = f_c169_random(0x10);
                s16 v = (s16)(f_8327_distance(UW(GORG(o, 0x1a)), UW(GORG(j, 0x1a))) + r);
                if (o == 0) v = f_c169_random(0x10);
                s16 js = g_4899_site(j, c, 0, 0, 0);
                if (js == -1 || W(GSITE(js, 8)) == 0) v = (s16)(v + f_c169_random(0x18));
                if (UW(GCITY(c, 0x1c)) & shl16(1, j & 0xff)) v = (s16)(v + f_c169_random(0x10));
                if (v < best && j != o) { best = v; who = j; }
            }
            if (f_c169_random(3) != 0 || o == 0) s = g_4899_site(who, c, 9, 0, 0);
            else s = g_4899_site(o, c, 9, 0, 0);
        } while (W(GSITE(s, 0xe)) < 0 || s == 0);
        SW(0x9fac, 0x1a);
        SW(0x9fb2, 0x2d);
        SW(0x83c2, W(GSITE(s, 2)));                      /* the face */
        /* GFX#27(0x15BE, 0x15BE) */
        if (f_98a5_advisor(0x236e, 0x96, 2)) {           /* "binos3.pan" */
            SW(0xa9f2, (B(GSITE(s, 2)) & 1) ? -1 : 1);   /* FUN_B3DF(0, v): animation register 0 */
        } else {
            f1000_0602_fill(SCREEN_VIEW, 0xa8, 8, 0x90, 0x60, 1);
            f_7afe_face(W(0x83c2), 0xe0, 0x20);
            f_2c60_sprite((s16)((W(0x83c2) & 3) + 0x68), 0xd6, 0x39);
        }
        ds_strcpy(0x7202, 0x2379);                       /* "You notice someone" */
        ds_strcat(0x7202, 0x238c);                       /* "\nleaving the building.\n" */
        ds_strcat(0x7202, 0x23a4);                       /* "Do you ... Wait / Follow car. / Trace car. / Check Data" */
        s16 r = g_3c87_dialog(0x7202, 2, 0x14);
        switch (r) {
        case 0: case 3:                                  /* Wait, Check Data */
            if (W(GSITE(s, 6)) == 9) g_49d1_clear_site(s);   /* nothing learnt about them */
            if (r == 3) g_63ad_check_data();
            continue;
        case 1:                                          /* Follow car */
            ds_strcpy(0x7202, (B(GSITE(s, 2)) & 1) ? 0x23db : 0x23e5);   /* "He looks " / "She looks " */
            g_3a95_suspicion(W(GSITE(s, 0)), W(GSITE(s, 4)));
            ds_strcat(0x7202, 0x23f0);                   /* "\n." */
            SW(0x9fae, 1);                               /* draw only */
            g_3c87_dialog(0x7202, 0x14, 0x64);
            ENV[8] = (u8)s;
            ENV[9] = B(0xaa58);
            ENV[0xa] = B(GSITE(s, 2)) & 1;
            SW(0xa3ee, 3);                               /* CHASE.EXE: following */
            SW(0xaa58, who);
            return;
        case 2:                                          /* Trace car */
            /* GFX#27(0x165E, 0x165E) */
            g_023e_play_anim(0x23f3, 0, 0);              /* "bugcar.pan" */
            SW(0xa3ee, 0xc);                             /* BUG.EXE: the car */
            SW(0xaa58, who);
            return;
        default:
            return;
        }
    }
}

/* 10F7:2FB6 - item k of the plan (DS:A414, 0x12 bytes: name, +0x11 the
 * site holding it) was found: every event group of the participant whose
 * event needed it is called off (phase 999) */
static void g_2fb6_item_found(s16 k) {
    u16 bit = shl16(1, k & 0xff);
    s16 who = -1;                                        /* kept from one report to the next */
    for (s16 r = 0; r < W(0x8ec6); r++) {
        u16 a = (u16)(0xe * r + 0x7cc2);
        if (W(a) != 0) continue;
        s16 e = W(a + 4);
        if (UW(GEVT(e, 0x28)) & bit) who = (s8)B(GEVT(e, 0));
        if (who == -1) continue;
        if ((s8)B(GEVT(e, 0)) != who) continue;
        for (s16 j = 0; j < W(0x9688); j++)
            if (W(GEVT(e, 4)) == W(GEVT(j, 4))) SW(GEVT(j, 2), 999);
    }
    g_7834_log(7, k);
    SB((u16)(0x12 * k + 0xa425), 0xff);
}

/* 10F7:2728 - after a break-in at organisation o's building in city c
 * (back from TAC.EXE: ENV+8 how it went, -1 = caught; +9 the alert it
 * caused; +0xA bit 0 documents searched, bit 1 someone captured) */
void g_2728_break_in(s16 o, s16 c) {
    g_7834_log(5, (s16)((o << 8) + c));
    s16 b = g_4e4f_building(o, c, 0xc);
    SB(GORG(o, 0x20), B(GORG(o, 0x20)) | 1);
    s16 v = 0;                                           /* (uninitialised in the original without TAC) */
    if (W(0xa624) != 0) {
        v = (s8)ENV[8];
        g_39bb_alert(o, c, (s8)ENV[9]);
    }
    s16 s = g_4899_site(o, c, 0, 0, 0);
    if (v == -1) {                                       /* caught */
        g_39bb_alert(o, c, 0x64);
        g_3077_arrest();
        return;
    }
    if ((ENV[0xa] & 1) && s != -1) {
        for (s16 k = 0; k < 4; k++) {
            if ((s8)B((u16)(0x12 * k + 0xa425)) != s) continue;
            /* GFX#27(0x168E, 0x168E) */
            f_98a5_advisor(0x23fe, 0, 0);                /* "briefing.pan" */
            SW(0xa9f2, 2);                               /* FUN_B3DF(0, 2) */
            ds_strcpy(0x7202, 0x240b);                   /* "Good job Max, You found the\n" */
            ds_strcat(0x7202, (u16)(0x12 * k + 0xa414));
            ds_strcat(0x7202, 0x2428);                   /* "!. That should really\nslow down their operation.\n" */
            g_3c87_dialog(0x7202, 0x10, 0x95);
            g_2fb6_item_found(k);
        }
    }
    SW((u16)(0xc * b + 0x49a), (s16)(W((u16)(0xc * b + 0x49a)) + v));
    if (ENV[0xa] & 2) g_28a4_captured(s);
}

/* 10F7:28A4 - someone (site s) was captured: the interrogation. With
 * evidence (roles the CIA has seen) they are arrested - or, when ENV+0xD
 * is 0, turned into a double agent - and asked about the messages they
 * sent; a MasterMind names everyone. */
void g_28a4_captured(s16 s) {
    SW(0xaa58, 1);
    SW(0x9fac, 0x18);
    SW(0x9fb2, 0x25);
    SW(0x83c2, W(GSITE(s, 2)));
    /* GFX#27(0x161E, 0x161E) */
    f_98a5_advisor(0x245a, 0xe0, 0);                     /* "intrgate.pan" */
    SW(0xa9f2, (B(GSITE(s, 2)) & 1) ? -1 : 1);
    s16 turned = ENV[0xd] == 0;
    ds_strcpy(0x7202, 0x2467);                           /* "You accuse " */
    g_08a6_name(s);
    ds_strcat(0x7202, 0x2473);                           /* "\nof taking part in the plot, 'We know that your role was:\n" */
    if (turned) SW(GSITE(s, 0xa), (s16)(UW(GSITE(s, 0xa)) | (UW(GSITE(s, 8)) & 0x7fff)));
    s16 any = 0, mm = -1;
    s16 n = (s16)(W(0x97a2) - 4 * W(0x7604));
    for (s16 p = 0; p < n; p++) {
        if (UW(GSITE(s, 0xa)) & shl16(1, p & 0xff)) {
            any = 1;
            ds_strcat(0x7202, GPART(p, 4));
            ds_strcat(0x7202, 0x24ae);                   /* ".'\n" */
        }
        if (W(GPART(p, 0)) == s) mm = p;
    }
    if (W(GSITE(s, 0)) != 1 && !turned) g_4ef0_forget_building(W(GSITE(s, 0)), W(GSITE(s, 4)));
    if (!any) {
        SW(GSITE(s, 0xe), -1);
        ds_strcpy(0x7202, 0x24b2);                       /* "You have no evidence\nagainst " */
        g_08a6_name(s);
        ds_strcat(0x7202, (B(GSITE(s, 2)) & 1) ? 0x24d0 : 0x24d5);   /* ".\nHe" / ".\nShe" */
        ds_strcat(0x7202, 0x24db);                       /* " will have to\nbe released.\n" */
        g_3c87_dialog(0x7202, 0x10, 0x15);
        SW(GSITE(s, 0xe), 0x63);
        g_39bb_alert(W(GSITE(s, 0)), W(GSITE(s, 4)), 0x63);
        g_7834_log(9, s);
        if (s == W(0x1454)) SW(0x1454, -1);
        return;
    }
    g_3c87_dialog(0x7202, 0x10, 0x15);
    g_4e4f_building(1, W(0xa626), 0xc);
    SB(0x7202, 0);
    /* (two arguments in the original: the texts have no $RPLC) */
    if (turned) {
        SW(GSITE(s, 0xe), -3);
        g_2eb9_prose(0x24ff, 0x18, 0, 0);                /* "*doublea" */
    } else if (any) {
        SW(GSITE(s, 0xe), -1);
        g_2eb9_prose(0x24f7, 0x18, 0, 0);                /* "*inter1" */
    }
    g_7834_log(turned ? 0xc : 6, s);
    g_d223_clear_left();
    g_3c87_dialog(0x7202, 0x10, 0x15);
    for (s16 r = 0; r < W(0x8ec6); r++) {                /* the messages they sent */
        u16 a = (u16)(0xe * r + 0x7cc2);
        if (!any || W(a) != 0 || (s8)B(a + 0xa) != s) continue;
        if (!(B(a + 6) & 0xf) && W(0x7604) >= 2 && W(GSITE(s, 0xe)) != -3) continue;
        u16 k = UW(GEVT(W(a + 4), 0x26));
        if (!(k & 0x800) && !(k & 0x200)) continue;
        SB(0x7202, 0);
        g_2eb9_prose(0x2508, 0x18, 0, 0);                /* "*inter2": "Isn't it true that you " */
        g_5f21_report_text(r);
        ds_strcat(0x7202, 0x2510);                       /* "," you ask. " */
        s16 t = (s8)B((u16)(0x2b9e + (UW(a + 6) & 0x1f)));   /* pieces of it decoded */
        if (t < 2 * W(0x7604) && W(GSITE(s, 0xe)) != -3) {
            ds_strcat(0x7202, 0x254f);                   /* ""Hmmm..., I don't seem to remember."..." */
            f_8060_wrap(0x18);
            g_d223_clear_left();
            g_3c87_dialog(0x7202, 0x10, 0x15);
            continue;
        }
        ds_strcat(0x7202, 0x251d);                       /* ""Oh yeah, I guess I did," the prisoner responds." */
        f_8060_wrap(0x18);
        g_d223_clear_left();
        g_3c87_dialog(0x7202, 0x10, 0x15);
        mgr_19_copy_rect(G, SCREEN_VIEW, 0xe0, 0, 0x60, 0xc8, PAGE1_VIEW, 0xe0, 0);
        g_7554_decoded(r);
        f1000_0602_fill(SCREEN_VIEW, 0, 0, 0xe0, 0xc8, 5);
        mgr_19_copy_rect(G, PAGE1_VIEW, 0xe0, 0, 0x60, 0xc8, SCREEN_VIEW, 0xe0, 0);
        SW(0x42fe, 0xe0);
    }
    SW(GSITE(s, 6), (s16)(UW(GSITE(s, 6)) | 0x71f));
    if (turned || W(GSITE(s, 0xa)) != 0) {
        if (UW(GPART(mm, 0x26)) & 0x100) {
            ds_strcpy(0x7202, 0x258c);                   /* "The MasterMind breaks down and lists the participants in the plot." */
            f_8060_wrap(0x18);
            g_d223_clear_left();
            g_3c87_dialog(0x7202, 0x10, 0x15);
        }
        for (s16 p = 0; p < (s16)(W(0x97a2) - 4 * W(0x7604)); p++) {
            if (W(GPART(p, 0)) == s) SB(GPART(p, 0x28), B(GPART(p, 0x28)) | 0x1f);
            if (UW(GPART(mm, 0x26)) & 0x100) {
                s16 st = W(GPART(p, 0));
                SB(GSITE(st, 6), B(GSITE(st, 6)) | 0x1f);
                SW(GSITE(st, 0xa), (s16)(UW(GSITE(st, 0xa)) | (UW(GSITE(st, 8)) & 0x7fff)));
                g_58dc_dossier(st, 0, 0);
                f_5f98_wait_key();
            }
        }
        if (!turned) {
            g_3cb4_clear();
            SW(0x9fac, 0x65);
            SW(0x9fb2, 0x13);
            SW(0x83c2, W(GSITE(s, 2)));
            /* GFX#27(0x166E, 0x166E) */
            f_98a5_advisor(0x25cf, 0xa8, 0);             /* "injail.pan" */
            SW(0xa9f2, (B(GSITE(s, 2)) & 1) ? -1 : 1);
            SB(0x7202, 0);
            g_08a6_name(s);
            ds_strcat(0x7202, 0x25da);                   /* "\nis taken to\nthe local jail.\n" */
            g_3c87_dialog(0x7202, 0x18, 0x15);
        }
        g_3cb4_clear();
        /* GFX#27(0x168E, 0x168E) */
        f_98a5_advisor(0x25f8, 0, 0);                    /* "briefing.pan" */
        SW(0xa9f2, 2);
        SB(0x7202, 0);
        g_08a6_name(s);
        size_t nl = strlen(STR(0x7202));                 /* into the original's 20-byte local */
        if (nl > 0x13) nl = 0x13;
        memcpy(STR(0xfe00), STR(0x7202), nl);
        SB((u16)(0xfe00 + nl), 0);
        SB(0x7202, 0);
        g_2eb9_prose(0x2605, 0x24, 0xfe00, (s16)((W(GPART(mm, 0x2c)) - 1) / 3));   /* "*nice0" + rank */
        f_8060_wrap(0x28);
        g_3c87_dialog(0x7202, 0x10, 0x95);
    }
    g_8755_tick(0xf0, 1);
}

/* 10F7:323B - the captors offer an exchange: for the arrested participant
 * worth least to them (participant +2, less 2 for each event of theirs
 * already called off), or for two double agents. Returns 1 if taken. */
static s16 g_323b_exchange(void) {
    s16 best = -1, low = 0x63;
    for (s16 p = 0; p < (s16)(W(0x97a2) - 4 * W(0x7604)); p++) {
        s16 s = W(GPART(p, 0));
        s16 v = W(GPART(p, 2));
        for (s16 e = 0; e < (s16)(W(0x9688) - 1); e++)
            if ((s8)B(GEVT(e, 0)) == p && W(GEVT(e, 2)) == 999) v = (s16)(v - 2);
        if (W(GSITE(s, 0xe)) == -1 && v <= low) { best = s; low = v; }
    }
    ds_strcat(0x7202, 0x2696);                           /* " No thanks, Squinty.\n Agree to exchange.\n" */
    if (g_3c87_dialog(0x7202, 0x10, 0x15) != 1) return 0;
    ds_strcpy(0x7202, 0x26c0);                           /* "You are exchanged\nfor " */
    if (best != -1) {
        g_08a6_name(best);
        ds_strcat(0x7202, 0x26d7);                       /* ".\n" */
        SW(GSITE(best, 0xe), 0x63);
        SB(GSITE(best, 6), B(GSITE(best, 6)) | 0x40);
        g_4ef0_forget_building(W(GSITE(best, 0)), W(GSITE(best, 4)));
        g_7834_log(0xd, best);
    } else {
        ds_strcat(0x7202, 0x26da);                       /* "two double agents.\n" */
        SW(0x97a0, (s16)(UW(0x97a0) | shl16(1, f_c169_random(0x10))));
        SW(0x97a0, (s16)(UW(0x97a0) | shl16(1, f_c169_random(0x10))));
    }
    g_3c87_dialog(0x7202, 0x10, 0x79);
    return 1;
}

/* 10F7:3077 - Max is caught: an exchange, or days in a cell (with any
 * jailbreak DS:1454 the enemy has planned happening meanwhile) and an
 * escape (TAC.EXE, state 7) */
void g_3077_arrest(void) {
    /* GFX#27(0x15AE, 0x15AE) */
    f_98a5_advisor(0x263f, 0xe0, 0);                     /* "surndr01.pan" */
    SB(0x7202, 0);
    g_2eb9_prose(0x264c, 0x18, 0, 0);                    /* "*grilled" (two arguments: no $RPLC) */
    if (g_323b_exchange() != 0) {
        if (W(0x7604) != 0) g_4ef0_forget_building(W(0xaa58), W(0xa626));
        SW(0x54ec, 1);
        return;
    }
    for (s16 i = 0; f_c169_random(3) + 2 > i; i++) {
        g_8708_pass_time(0x168);
        s16 j = W(0x1454);
        if (j == -1) continue;
        g_3cb4_clear();
        /* GFX#27(0x167E, 0x167E) */
        f_98a5_advisor(0x2655, 0xa0, 0);                 /* "warning.pan" */
        ds_strcpy(0x7202, 0x2661);                       /* "JailBreak in " */
        ds_strcat(0x7202, GCITY(W(GSITE(j, 4)), 0));
        ds_strcat(0x7202, 0x266f);                       /* "!\n" */
        ds_strcat(0x7202, GORG(W(GSITE(j, 0)), 6));
        ds_strcat(0x7202, 0x2672);                       /* " agents\nfree " */
        g_08a6_name(j);
        ds_strcat(0x7202, 0x2680);                       /* "!\n" */
        g_3c87_dialog(0x7202, 0x10, 0x15);
        SB(GSITE(j, 6), B(GSITE(j, 6)) | 0x40);
        SW(GSITE(j, 0xe), 0x63);
        g_4ef0_forget_building(W(GSITE(j, 0)), W(GSITE(j, 4)));
        g_7834_log(0xa, j);
        SW(0x1454, -1);
    }
    /* GFX#27(0x159E, 0x159E) */
    f_98a5_advisor(0x2683, 0xe0, 0);                     /* "escape.pan" */
    SB(0x7202, 0);
    g_2eb9_prose(0x268e, 0x18, 0, 0);                    /* "*escape" */
    g_3c87_dialog(0x7202, 0x10, 0x15);
    SW(0xa3ee, 7);                                       /* TAC.EXE: the escape */
}
