/* GAME.EXE: the city screen, the buildings in it, the CIA building. */
#include "game_int.h"
#include <stdio.h>

/* 10F7:D223 - clear the left of the screen (to DS:42FE) and redraw the
 * status box */
void g_d223_clear_left(void) {
    f1000_0602_fill(SCREEN_VIEW, 0, 0, W(0x42fe), 200, 5);
    g_9680_clock();
    SCREEN_VIEW->bg = 5;
}

/* 10F7:4EF0 - forget the building of organisation o in city c */
void g_4ef0_forget_building(s16 o, s16 c) {
    for (s16 k = 0; k < W(0x8ece); k++) {
        u16 b = (u16)(0xc * k);
        if (W(b + 0x494) == o && W(b + 0x496) == c) {
            SW(b + 0x498, 0);
            SW(b + 0x49e, 0);
            SW(b + 0x49c, 0);
            SW(b + 0x49a, 0);
            SW(GCITY(c, 0x1c), (s16)(UW(GCITY(c, 0x1c)) & ~shl16(1, o & 0xff)));
            return;
        }
    }
}

/* 10F7:3A95 - how alert organisation o's people in city c are (0..99);
 * the word for it is appended to DS:7202 */
s16 g_3a95_suspicion(s16 o, s16 c) {
    if (g_07f3_presence(c, o) == 0) {
        ds_strcat(0x7202, 0x2769);                       /* "quiet" */
        return 0;
    }
    s16 s = g_4899_site(o, c, 0, 0, 0);
    s16 v = (s16)((s16)(f_8327_distance(UW(0x9ff2), UW(GORG(o, 0x1a))) * W(0x978c)) / 0x18);
    if (s != -1) v = (s16)((W(GSITE(s, 0xe)) + v) / 2);
    if (UW(0x97a0) & shl16(1, c & 0xff)) v = (s16)(v + 0x10);
    if (v < 0) v = 99;
    static const u16 words[5] = { 0x276f, 0x277c, 0x2785, 0x2790, 0x2798 };   /* "unsuspecting" ... "very nervous" */
    s16 k = (s16)(v / 0xc);
    ds_strcat(0x7202, words[k >= 0 && k < 4 ? k : 4]);
    return v;
}

/* 10F7:39BB - the player's activity (effort) as organisation o in city c
 * puts the enemy's people on alert, the more the closer they are */
void g_39bb_alert(s16 o, s16 c, s16 effort) {
    if (effort <= 0) return;
    SW(0x978c, (s16)(W(0x978c) + effort / 2));
    for (s16 s = 0; s < W(0x7cc0); s++) {
        if (W(GSITE(s, 2)) == 0 || W(GSITE(s, 0xe)) < 0) continue;
        s16 d1 = f_8327_distance(UW(GORG(o, 0x1a)), UW(GORG(W(GSITE(s, 0)), 0x1a)));
        s16 d2 = f_8327_distance(UW(GCITY(c, 0x18)), UW(GCITY(W(GSITE(s, 4)), 0x18)));
        s16 w = (s16)((s32)(s16)((d1 + 4) * (d2 + 2)) * 256 / (s32)(s16)(effort + 1));
        SW(GSITE(s, 0xe), (s16)(W(GSITE(s, 0xe)) + (s16)(2500 / w)));
    }
}

/* 10F7:2F56 - replace every `token` in DS:7202 by `with` */
static void g_2f56_replace(u16 token, u16 with) {
    char rest[0x1000];
    char *p;
    while ((p = strstr(STR(0x7202), STR(token))) != NULL) {
        snprintf(rest, sizeof rest, "%s", p);
        *p = 0;
        ds_strcat(0x7202, with);
        strcat(STR(0x7202), rest + strlen(STR(token)));
    }
}

/* 10F7:2EB9 - a text from PROSE.DTA ("*key"; a trailing '0' takes the
 * digit), with $RPLC, $NAME, $CITY, $ORG, $US filled in, wrapped */
void g_2eb9_prose(u16 key, s16 width, u16 rplc, s16 digit) {
    size_t n = strlen(STR(key));
    if (n && B((u16)(key + n - 1)) == '0') SB((u16)(key + n - 1), (u8)(B((u16)(key + n - 1)) + digit));
    f_750d_read_text(0x260c, key, 0x3a10, 0x3a1e, 1);    /* "prose.dta" */
    g_2f56_replace(0x2616, rplc);                         /* $RPLC */
    g_2f56_replace(0x262a, 0x261c);                       /* $NAME: the agent */
    g_2f56_replace(0x2630, GCITY(W(0xa626), 0));          /* $CITY */
    g_2f56_replace(0x2636, GORG(W(0xaa58), 6));           /* $ORG */
    g_2f56_replace(0x263b, 0x9fde);                       /* $US */
    f_8060_wrap(width);
}

/* 10F7:231A - entering the building of organisation o in city c */
static void g_231a_enter(s16 o, s16 c) {
    if (W(0xa624) == 0) {
        g_39bb_alert(o, c, 0x14);
        u16 bit = shl16(1, B(0xaa58));
        u16 v = GCITY(W(0xa626), 0x1e);
        if (!(UW(v) & bit)) SW(v, (s16)(UW(v) | bit));
        if (W(0xaa58) == 1) {
            g_3cb4_clear();
            /* GFX#27(0x155E, 0x155E) */
            if (f_98a5_advisor(0x232a, 0xa8, 0) == 0) SB(0x789a, B(0x789a) & 0xf7);   /* "hq.pan" */
            if (W(0x7604) == 0) {
                ds_strcpy(0x7202, 0x2331);               /* "You arrive at the CIA building and check with your contact." */
                g_3c87_dialog(0x7202, 0x10, 0x11);
                g_9e58_sam();
            }
        }
    }
    if (W(0xaa58) == 1) g_6458_cia();
    SW(0xa624, 0);
}

/* 10F7:1E5A - at a building: what the player does there */
void g_1e5a_building(void) {
    static s16 choice, found, pres;   /* the original's uninitialised locals keep their last value */
    SW(0x54ec, 0);
    do {
        if (W(0xa624) == 3 || W(0xa624) == 0xc || W(0xa624) == 99) SW(0xa624, 0);
        s16 c = W(0xa626), o = W(0xaa58);
        SW(0x54ee, f_c182_clamp((s16)(0x63 - 6 * f_8327_distance(UW(0x9ff2), UW(GORG(o, 0x1a)))), 0, 0x63));
        if (o == 1) {
            choice = -2;                                 /* the CIA building */
        } else {
            ds_strcpy(0x7202, 0x21c6);                   /* "You are at the\n" */
            s16 b = g_4e4f_building(o, c, 0);
            if (B((u16)(0xc * b + 0x498)) & 4) {
                ds_strcat(0x7202, GORG(o, 6));
                pres = g_0774_presence_text(c, o);
            } else {
                ds_strcat(0x7202, 0x21d6);               /* "unknown building" */
            }
            u16 len = (u16)strlen(STR(0x7202));
            s16 susp = g_3a95_suspicion(o, c);
            SB((u16)(0x7202 + len), 0);
            s16 lvl = susp < 0 ? (s16)-((s16)-susp >> 4) : (s16)(susp >> 4);
            if (lvl == 1) ds_strcat(0x7202, 0x21e7);        /* "A few guards are peering through the windows." */
            else if (lvl == 2) ds_strcat(0x7202, 0x2216);   /* "It appears extra guards have been posted." */
            else if (lvl != 0) ds_strcat(0x7202, 0x2241);   /* "The building is swarming with guards." */
            ds_strcat(0x7202, 0x2268);                   /* "Do you ... Place wiretap" */
            ds_strcat(0x7202, 0x2284);                   /* " Break into building" */
            ds_strcat(0x7202, 0x229a);                   /* " Watch the building / Check Data / Leave" */
            SCREEN_VIEW->bg = 5;
            if (W(0xa624) == 0) {
                ds_strcpy(0x54dc, 0x22c2);               /* "blding01.pan" */
                s16 k = f_c182_clamp((s16)(pres - 2), 0, 3);
                SB(0x54e3, (u8)(k + '1'));
                SW(0x3d0c, 4);
                /* GFX#27(0x15CE + 16k) */
                f_98a5_advisor(0x54dc, 0, 0);
                SW((u16)(K(0xb30e) + 2 * 0xa), f_c182_clamp((s16)(lvl + 1), 1, 4));   /* FUN_B3DF(10, ...) */
                choice = g_3c87_dialog(0x7202, 2, 0x21);
            } else if (W(0xa624) == 1) {
                choice = 1;
            } else if (W(0xa624) >= 3 && W(0xa624) <= 4) {
                choice = 0;
            }
        }
        switch (choice) {
        case -2:                                         /* the CIA building */
            g_231a_enter(o, c);
            SW(0x54ec, 1);
            break;
        case 2:                                          /* watch the building */
            g_23c9_watch(o, c);
            if (W(0xaa58) == 1) SW(0x54ec, 1);
            break;
        case 1:                                          /* break in */
            if (W(0xa624) == 0 && W(0x9686) != 0) {
                SW(0x3d0c, 4);
                g_8708_pass_time(0x3c);
                SW(0xa3ee, 1);                           /* TAC.EXE */
                f_c42a_load_pic(0x22cf, 1);              /* "sneakin.pic" */
                f_dissolve(1);
                if (W(0x42fc) < 2) f_c082_delay(0x3c);
            } else {
                g_2728_break_in(o, c);
                SW(0xa624, 0);
            }
            break;
        case 0:                                          /* place a wiretap */
            if (W(0xa624) == 0 && W(0x9686) != 0) {
                f_c42a_load_pic(0x22db, 0);              /* "wiretap.pic" */
                ds_strcpy(0x7202, 0x22e7);               /* "The guards are " */
                s16 m = f_c182_clamp((s16)(10 - g_3a95_suspicion(o, c) / 5), 2, 10);
                ds_strcat(0x7202, 0x22f7);               /* ".\nYou will have " */
                ds_strcat(0x7202, f_e190_itoa(m, 0x54dc, 10));
                ds_strcat(0x7202, 0x2308);               /* " minutes.\n" */
                SW(0x9fae, 1);
                g_3c87_dialog(0x7202, 0x14, 0x14);
                SW(0xa3ee, 4);                           /* BUG.EXE */
            } else {
                SW(0xa624, 0);
                if (W(0x9686) != 0) {
                    found = (s8)ENV[8];
                    g_39bb_alert(W(0xaa58), W(0xa626), (s16)(0x32 * (s8)ENV[9]));
                }
                if (found != 0) {
                    s16 b = g_4e4f_building(o, c, 4);
                    SW((u16)(0xc * b + 0x49a), (s16)(W((u16)(0xc * b + 0x49a)) + found));
                }
                g_8708_pass_time(0x3c);
            }
            break;
        case 3:                                          /* check data */
            g_63ad_check_data();
            break;
        case -1: case 4:                                 /* leave */
            SW(0x54ec, 1);
            if (W(0x7604) != 0 && g_3a95_suspicion(W(0xaa58), W(0xa626)) > 0x32) {
                f_98a5_advisor(0x2313, 0, 0);            /* "followed.pan" */
                SB(0x7202, 0);
                g_2eb9_prose(0x2320, 0x20, 0, 0);        /* "*followed" */
                g_3c87_dialog(0x7202, 0x18, 0x91);
                /* GFX#27(0x164E, 0x164E) */
                ENV[9] = (u8)W(0xaa58);
                SW(0xa3ee, 6);                           /* CHASE.EXE */
            }
            break;
        default: break;
        }
    } while (W(0x54ec) == 0 && W(0xa3ee) == 0);
    if (W(0xaa58) == 1 && (UW(0x97a0) & shl16(1, B(0xa626))))
        g_39bb_alert(W(0x9694), W(0xa626), 0x28);
}

/* 10F7:1608 - the city: what happened while the player was away (the
 * action programs come back here), then where to go */
void g_1608_city(s16 city) {
    static s16 choice;             /* the original's uninitialised local keeps its last value */
top:
    SW(0x3d0c, 0xae);
    if (W(0xa624) == 0 && W(0x1454) != -1) {             /* a jailbreak */
        s16 p = W(0x1454);
        /* GFX#27(0x167E, 0x167E) */
        f_98a5_advisor(0x206e, 0xa8, 0);                 /* "warning.pan" */
        ds_strcpy(0x7202, 0x207a);                       /* "JailBreak in " */
        ds_strcat(0x7202, GCITY(W(GSITE(p, 4)), 0));
        ds_strcat(0x7202, 0x2088);                       /* "!\n" */
        ds_strcat(0x7202, GORG(W(GSITE(p, 0)), 6));
        ds_strcat(0x7202, 0x208b);                       /* " agents are trying to free " */
        g_08a6_name(p);
        ds_strcat(0x7202, 0x20a7);                       /* "!\n" */
        g_3c87_dialog(0x7202, 0x10, 0x15);
        SB(GSITE(p, 6), B(GSITE(p, 6)) | 0x40);
        ENV[0xc] = (u8)p;
        SW(0x1454, -1);
        SW(0xa3ee, 8);                                   /* TAC.EXE: the jail */
        SW(0xaa58, 1);
        return;
    }
    if (W(0xa624) == 8) {                                /* back from the jail */
        s16 p = (s8)ENV[0xc];
        if ((s8)ENV[8] == -1) {
            /* GFX#27(0x169E, 0x169E) */
            f_98a5_advisor(0x20aa, 0xa8, 0);             /* "bustout.pan" */
            SW(K(0xb30e), (B(GSITE(p, 2)) & 1) ? -1 : 1);   /* FUN_B3DF(0, ...) */
            g_08a6_name(p);
            ds_strcat(0x7202, 0x20b6);                   /* " escapes!\n" */
            SW(GSITE(p, 0xe), 0x63);
            SB(GSITE(p, 6), B(GSITE(p, 6)) | 0x40);
            g_4ef0_forget_building(W(GSITE(p, 0)), W(GSITE(p, 4)));
            g_7834_log(10, p);
        } else {
            g_d223_clear_left();
            ds_strcat(0x7202, 0x20c1);                   /* "Escape attempt foiled!\n" */
        }
        g_3c87_dialog(0x7202, 0x14, 0x15);
        SW(0xa624, 0);
    }
    if (W(0xa624) == 0xc) {                              /* back from a car chase */
        g_39bb_alert(W(0xaa58), W(0xa626), (s16)(0x19 * (s8)ENV[9]));
        if ((s8)ENV[8] < 0x19) {
            SW(0xa624, 0);
        } else {
            g_4e4f_building(W(0xaa58), city, 8);
            ds_strcpy(0x7202, 0x20d9);                   /* "Your car tracer leads you to a new building." */
            g_3c87_dialog(0x7202, 0x10, 0x78);
        }
    }
    if (W(0xa624) == 3) {                                /* back from a break-in */
        if (ENV[9] == 1) g_4e4f_building(W(0xaa58), city, 8);
        else SW(0xa624, 0);
        if (ENV[9] == 2) g_28a4_captured((s8)ENV[8]);
        g_39bb_alert(W(0xaa58), city, (s8)ENV[0xa]);
    }
    if (W(0xa624) == 6) {                                /* back from following someone */
        if (ENV[9] != 0) {
            g_3cb4_clear();
            SB(0x7202, 0);
            g_2eb9_prose(0x2107, 0x20, 0, 0);            /* "*carcap" */
            g_3c87_dialog(0x7202, 0x14, 0x20);
            ENV[0xc] = (u8)W(0xaa58);
            SW(0xa3ee, 10);
            return;
        }
        SW(0xaa58, (s8)ENV[0xe]);
        SW(0x978c, 0);
        SW(0xa624, 3);
    }
    if (W(0xa624) == 7) {
        if ((s8)ENV[8] == -1) g_3077_arrest();
        if (W(0xa3ee) != 0) return;
        SW(0xa624, 0);
    }
    if ((((ENV[0xa] & 2) == 0 && (s8)ENV[8] != -1 && W(0xa624) == 1) || W(0xa624) == 7 ||
         (W(0xa624) == 10 && (s8)ENV[8] != -1)) && ENV[0xb] != 0) {   /* wounded */
        /* GFX#27(0x163E, 0x163E) */
        f_98a5_advisor(0x210f, 0xe0, 0);                 /* "wounded.pan" */
        ds_strcpy(0x7202, 0x211b);                       /* "You take time to recover from your wounds" */
        g_3c87_dialog(0x7202, 0x14, 0x15);
        for (s16 k = 0; k < (s8)ENV[0xb]; k++)
            for (s16 j = 0; j < 6; j++) g_8708_pass_time(0x3c);
        if (W(0xa624) != 10) SW(0xa624, 0);
    }
    if (W(0xa624) == 10) {                               /* back from a surprise attack */
        s16 p = (s8)ENV[0xc];
        SW(0x978c, 0);
        s16 s = g_4899_site(p, city, 0, 0, 0);
        if (s != -1 && W(GSITE(s, 0xe)) > 0) SW(GSITE(s, 0xe), 0);
        if ((s8)ENV[8] == -1) {
            if (W(0x7604) == 0) {
                SB(0x7202, 0);
                g_2eb9_prose(0x2146, 0x20, GORG(p, 6), 0);   /* "*surpriseL" */
                g_3c87_dialog(0x7202, 0x14, 0x20);
            } else {
                SW(0xaa58, p);
                g_3077_arrest();
                if (W(0xa3ee) != 0) return;
            }
        } else {
            SB(0x7202, 0);
            g_2eb9_prose(0x2151, 0x20, GORG(p, 6), 0);   /* "*surpriseW" */
            g_3c87_dialog(0x7202, 0x14, 0x20);
            g_4e4f_building(p, W(0xa626), 0xc);
        }
        SW(0xa624, 0);
    }
    for (;;) {
        g_3cb4_clear();
        SW(0x93ee, -1);
        if (W(0xa624) == 0) g_3cfd_city_picture(W(0xa626), 0xf0, 0x8c);
        SCREEN_VIEW->bg = 5;
        g_8708_pass_time(0);
        ds_strcpy(0x7202, 0x215c);                       /* "You are in " */
        ds_strcat(0x7202, GCITY(W(0xa626), 0));
        ds_strcat(0x7202, 0x2168);                       /* "\nDo you go to ...\n" */
        ds_strcat(0x7202, 0x217b);                       /* " The Airport.\n" */
        ds_strcat(0x7202, 0x218a);                       /* " Your Hotel.\n " */
        SW(0x969a, 2);
        for (s16 o = 1; o < 0x10; o++) {
            s16 b = g_4e4f_building(o, city, 0);
            if (b == -1) continue;
            SW((u16)(0xa9b0 + 2 * W(0x969a)), o);
            SW(0x969a, (s16)(W(0x969a) + 1));
            if (B((u16)(0xc * b + 0x498)) & 4) {
                ds_strcat(0x7202, GORG(o, 6));
                g_0774_presence_text(city, o);
            } else {
                ds_strcat(0x7202, 0x2199);               /* "unknown building" */
            }
            ds_strcat(0x7202, 0x21aa);                   /* "\n " */
        }
        for (s16 i = 0; i < 0x50; i++) {                 /* where someone was seen doing something */
            u16 r = (u16)(0xc * i);
            if (W(r + 0x1096) == -1 || (W(r + 0x109a) >> 8) != 2 || (W(r + 0x1098) >> 8) != 8) continue;
            s16 s = W(GPART(W(r + 0x1096), 0));
            if (W(GSITE(s, 4)) != W(0xa626)) continue;
            g_5668_activity(UW(r + 0x109a));
            ds_strcat(0x7202, 0x21ad);                   /* "\n " */
            SW((u16)(0xa9b0 + 2 * W(0x969a)), W(GSITE(s, 0)));
            SW(0x969a, (s16)(W(0x969a) + 1));
        }
        ds_strcat(0x7202, 0x21b0);                       /* "Check Data\n" */
        SW((u16)(0xa9b0 + 2 * W(0x969a)), -1);
        if (W(0xa624) == 0) {
            choice = g_3c87_dialog(0x7202, 0x10, 9);
            s16 po = W(GSITE(W(GPART(f_c169_random(W(0x97a2)), 0)), 0));
            if (W(0x7604) != 0 && choice > 2 && choice < W(0x969a)) {
                s16 susp = g_3a95_suspicion(po, W(0xa626));
                if (susp > ((UW(0x97a0) & shl16(1, B(0xa626))) ? 0x14 : 0x32)) {   /* a surprise attack */
                    ENV[0xc] = (u8)po;
                    SW(0xa3ee, 10);
                    SW(0x978c, 0);
                    g_3cb4_clear();
                    SB(0x7202, 0);
                    g_2eb9_prose(0x21bc, 0x10, 0, 0);    /* "*surprise" */
                    g_3c87_dialog(0x7202, 0x18, 0x1f);
                    return;
                }
            }
        } else {
            s16 a = W(0xa624);
            if (a == 2) {
                choice = 2;
                SW(0xa9b4, 1);
            } else if (a == 1 || (a >= 3 && a <= 4) || a == 0xc || a == 99) {
                choice = 2;
                SW(0xa9b4, W(0xaa58));
            }
        }
        if (choice != W(0x969a)) break;
        g_63ad_check_data();
    }
    if (choice == 1) g_6275_hotel();
    else if (W(0xa624) != 1 || !(ENV[0xa] & 2)) g_8708_pass_time(0x78);
    if (choice > 1) {
        SW(0xaa58, W((u16)(0xa9b0 + 2 * choice)));
        if (W(0xaa58) != 0) g_1e5a_building();
    }
    if (choice > 0 && W(0xa3ee) == 0) goto top;
}

/* 10F7:3F69 - remove the blanks from a DS string */
static void g_3f69_squeeze(u16 s) {
    for (u16 i = 0; i < strlen(STR(s)); i++)
        while (B((u16)(s + i)) == ' ') memmove(STR((u16)(s + i)), STR((u16)(s + i + 1)), strlen(STR((u16)(s + i + 1))) + 1);
}

/* 10F7:3E38 - load a city's picture from CITIES.CAT to page 1 and find its
 * size (DS:8ED6 x DS:8EDA, where the picture's frame ends) */
static void g_3e38_load_city_picture(u16 name) {
    if (f_aaa0_disk_check(3, 0) == 0) {
        SW(0x8eda, 0);
        SW(0x8ed6, 0);
        f_aaa0_disk_check(2, 1);
        return;
    }
    f1000_0602_fill(PAGE1_VIEW, 0, 0, 0x140, 0xc8, 0);
    f_c5d8_open_cat(0x285c);                             /* "cities.cat" */
    f_c42a_load_pic(name, 1);
    f_c608_close_cat();
    f_aaa0_disk_check(2, 1);
    if (W(0x789c) != 0) {
        for (s16 x = 0; x < 0xa0; x++) if (mgr_12_get_pixel(G, 1, x, 0) != 0) SW(0x8ed6, x);
        for (s16 y = 0; y < 0x64; y++) if (mgr_12_get_pixel(G, 1, 0, y) != 0) SW(0x8eda, y);
    } else {
        SW(0x8ed6, 0);
        while (mgr_12_get_pixel(G, 1, W(0x8ed6), 0) != 0 && W(0x8ed6) < 0xa0) SW(0x8ed6, (s16)(W(0x8ed6) + 1));
        SW(0x8eda, 0);
        while (mgr_12_get_pixel(G, 1, 0, W(0x8eda)) != 0 && W(0x8eda) < 0x64) SW(0x8eda, (s16)(W(0x8eda) + 1));
    }
}

/* 10F7:3CFD - the city's picture and name, centred on (cx, cy); the
 * picture is kept on page 2 until another city's is needed (DS:42FA) */
void g_3cfd_city_picture(s16 c, s16 cx, s16 cy) {
    if (c != W(0x42fa)) {
        ds_strcpy(0x7202, GCITY(c, 0));
        g_3f69_squeeze(0x7202);
        if (strlen(STR(0x7202)) > 8) SB(0x720a, 0);
        ds_strcat(0x7202, 0x2854);                       /* ".pic" */
        g_3e38_load_city_picture(0x7202);
        mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, W(0x8ed6), W(0x8eda), PAGE2_VIEW, 0, 0);
        SW(0x42fa, c);
        SW(0x5510, W(0x8ed6));
        SW(0x5512, W(0x8eda));
    }
    cy = (s16)(cy - W(0x5512) / 2);
    ds_strcpy(0x7202, GCITY(c, 0));
    ds_strcat(0x7202, 0x2859);                           /* ", " */
    ds_strcat(0x7202, GCITY(c, 0xc));
    f_8bf1_text_centered(STR(0x7202), cx, (s16)(cy - 0xa), 0xf);
    cx = (s16)(cx - W(0x5510) / 2);
    if (W(0x8ed6) != 0) {
        f_984c_frame((s16)(cx - 1), (s16)(cy - 1), (s16)(W(0x5510) + 1), (s16)(W(0x5512) + 1), 0xf);
        mgr_19_copy_rect(G, PAGE2_VIEW, 0, 0, W(0x5510), W(0x5512), SCREEN_VIEW, cx, cy);
    }
    SCREEN_VIEW->bg = 5;
}
