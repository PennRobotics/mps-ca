/* GAME.EXE: clues. The CIA's sources around the world pick up facts about
 * the participants (how close the source is to them decides), and each new
 * fact is shown on a clue card.
 *
 * Clues (DS:1094, 0x0C bytes, 0x50 of them): +0 source organisation
 * (byte), +1 source city (byte), +2 participant (-1: free), +4 what it is
 * about (high byte: 1 face, 2 name, 4 organisation, 8 city, 0x10 the
 * participant; low byte: site/org/city), +6 what the participant does
 * (high byte: role nibble, low: activity), see FUN_5446. */
#include "game_int.h"

#define LOCAL_KEY 0xff00     /* the original's stack buffer for a clues.txt key */

/* 10F7:557C */
static s16 g_557c_phrase(s16 key1, s16 key2) {
    s16 r = (s16)(((key2 >> 8) & 7) * 5);
    for (s16 n = (s16)(key1 >> 8); n > 1; n = (s16)(n >> 1)) r++;
    return r;
}

/* 10F7:5668 - what a participant does ("Money Transfer of $60000") */
void g_5668_activity(u16 key2) {
    if (key2 == 0xffff) return;
    ds_strcat(J(0x7202), UW((u16)(J(0x3042) + (((s16)key2 >> 8) & 0xf) * 0x10 + (((s16)key2 >> 4) & 7) * 2)));
    ds_strcat(J(0x7202), f_e190_itoa((s16)((key2 & 0x3f) + 1), J(0x5514), 10));
    if ((((key2 >> 8)) & 0xf) == 5) ds_strcat(J(0x7202), J(0x31e4));     /* "00" */
    if ((((key2 >> 8)) & 0xf) == 6) ds_strcat(J(0x7202), J(0x31e7));     /* "000" */
}

/* 10F7:55B3 - what a clue is about */
static void g_55b3_subject(s16 i, u16 key) {
    u16 lo = key & 0xff;
    s16 hi = (s16)((s16)key >> 8);
    if (hi == 1) {
        ds_strcat(J(0x7202), J(0x31c4));                     /* "this face." */
        SW(J(0x83c2), W(GSITE(lo, 2)));
    } else if (hi == 2) {
        g_08ee_name((s16)lo);
    } else if (hi == 4) {
        ds_strcat(J(0x7202), GORG(lo, 6));
        SB(GORG(lo, 0x20), B(GORG(lo, 0x20)) | 1);
    } else if (hi == 8) {
        ds_strcat(J(0x7202), GCITY(lo, 0));
    } else if (hi == 0x10) {
        ds_strcat(J(0x7202), W((u16)(0xc * i + J(0x1096))) < W(J(0x97a2)) - W(J(0x7604)) * 4 ? J(0x31cf) : J(0x31d8));   /* "Valkerie" / "Thunderbolt" */
    }
}

/* 10F7:5513 - a clue as one line ("... is involved in ...") */
void g_5513_clue_line(s16 i) {
    u16 r = (u16)(0xc * i);
    if (W(r + J(0x109a)) != -1) {
        g_5668_activity(UW(r + J(0x109a)));
        ds_strcat(J(0x7202), UW((u16)(J(0x2b3e) + 2 * g_557c_phrase(W(r + J(0x1098)), W(r + J(0x109a))))));
    }
    if (W(r + J(0x1098)) != -1) {
        g_55b3_subject(i, UW(r + J(0x1098)));
        ds_strcat(J(0x7202), J(0x31c2));                     /* "." */
    }
}

/* 10F7:570D - a clue's text from CLUES.TXT ("*Cxy": x what the participant
 * does, y what it is about; the participant's own clues "*Cabcd"). The
 * first character is the method (DS:968C). */
static void g_570d_text(s16 key1, s16 key2, s16 i) {
    char *k = STR(LOCAL_KEY);
    u16 lo = (u8)key1;
    strcpy(k, STR(J(0x31eb)));                            /* "*C00" */
    k[2] = (char)(k[2] + (((u16)key2 >> 8) & 0xf));
    for (s16 n = (s16)(key1 >> 8); n > 1; n = (s16)(n >> 1)) k[3]++;
    u16 len = (u16)strlen(STR(J(0x7202)));
    g_5668_activity((u16)key2);
    ds_strcpy(UW(J(0x3a1e)), (u16)(J(0x7202) + len));        /* $KEY */
    SB((u16)(J(0x7202) + len), 0);
    s16 skip = 1;
    switch (key1 >> 8) {
    case 1: SW(J(0x83c2), W(GSITE(lo, 2))); break;
    case 2:
        g_08ee_name((s16)lo);
        ds_strcpy(UW(J(0x3a20)), (u16)(J(0x7202) + len));    /* $NAME */
        SB((u16)(J(0x7202) + len), 0);
        break;
    case 4: ds_strcpy(UW(J(0x3a22)), GORG(lo, 6)); break; /* $ORG */
    case 8: ds_strcpy(UW(J(0x3a24)), GCITY(lo, 0)); break;/* $CITY */
    case 0x10:
        skip = 2;
        if (W((u16)(0xc * i + J(0x1096))) < W(J(0x97a2)) - W(J(0x7604)) * 4) {
            strcpy(k, STR(J(0x31f0)));                    /* "*C0000" */
            k[5] = (char)(k[5] + (u8)lo);
            k[3] = (char)(k[3] + W(J(0x9690)) % 10);
            k[2] = (char)(k[2] + W(J(0x9690)) / 10);
        } else {
            s16 id = W(GSITE(W(GPART(W((u16)(0xc * i + J(0x1096))), 0)), 2));
            strcpy(k, STR(J(0x31f7)));                    /* "*C0000" */
            k[5] = (char)(k[5] + id % 6);
            k[3] = (char)(k[3] + (s16)(id >> 3) % 4);
        }
        break;
    default: break;
    }
    len = (u16)strlen(STR(J(0x7202)));
    f_750d_read_text(J(0x31fe), LOCAL_KEY, J(0x31b8), J(0x3a1e), 5);   /* "clues.txt" */
    SW(J(0x968c), B((u16)(J(0x7202) + len)) & 0xf);
    char *t = STR((u16)(J(0x7202) + len));
    memmove(t, t + skip, strlen(t + skip) + 1);
}

/* 10F7:56ED */
void g_56ed_clue_text(s16 i) {
    g_570d_text(W((u16)(0xc * i + J(0x1098))), W((u16)(0xc * i + J(0x109a))), i);
}

/* 10F7:5393 - what a new clue is about (and the side effects of learning it) */
static s16 g_5393_subject(s16 i, s16 bit) {
    s16 s = W(GPART(W((u16)(0xc * i + J(0x1096))), 0));
    if (bit == 1 || bit == 2) return (s16)(bit * 0x100 + s);
    if (bit == 4) {
        u16 o = UW(GSITE(s, 0));
        SW((u16)(2 * o + J(0xa648)), (s16)(W((u16)(2 * o + J(0xa648))) + 1));
        SB(GORG(o, 0x20), B(GORG(o, 0x20)) | 1);
        ds_strcat(J(0x7202), GORG(o, 6));
        return (s16)(W(GSITE(s, 0)) + 0x400);
    }
    if (bit == 8) {
        s16 c = W(GSITE(s, 4));
        SW((u16)(2 * c + J(0xa628)), (s16)(W((u16)(2 * c + J(0xa628))) + 1));
        return (s16)(c + 0x800);
    }
    if (bit == 0x10) return (s16)(W((u16)(0xc * i + J(0x1096))) + 0x1000);
    return bit;
}

/* 10F7:5446 - what participant p does (role, activity) */
s16 g_5446_activity(s16 p, s16 full) {
    s16 v = B(GPART(p, 0x24));
    if (full) v &= 0x7f; else v = (s16)(v >> 1);
    if (p < W(J(0x97a2)) - W(J(0x7604)) * 4) return (s16)((B(GPART(p, 0x2a)) << 8) + v);
    /* the decoys: their role comes from CLUES.TXT */
    s16 id = W(GSITE(W(GPART(p, 0)), 2));
    char *k = STR(LOCAL_KEY);
    strcpy(k, STR(J(0x31a6)));                            /* "*C0000" */
    k[5] = (char)(k[5] + id % 6);
    k[3] = (char)(k[3] + (s16)(id >> 3) % 4);
    u16 len = (u16)strlen(STR(J(0x7202)));
    f_750d_read_text(J(0x31ad), LOCAL_KEY, J(0x31b8), J(0x3a1e), 5);   /* "clues.txt" */
    SB((u16)(J(0x7202) + len), 0);
    return (s16)(((B((u16)(J(0x7203) + len)) & 0xf) << 8) + v);
}

/* 10F7:0470 (= FINAL 1100:80E4) - DS:7202 as lines of at most `cols`
 * characters' width at (x, y); returns the next line's y */
s16 g_0470_text(s16 cols, s16 x, s16 y, s16 colour) { return f_80e4_text(cols, x, y, colour); }

/* 10F7:830F (= FINAL 1100:7C67) - a framed face (as photographed) */
void g_830f_face_card(u16 bits, s16 x, s16 y) { f_7c67_face_card(bits, x, y); }

/* 10F7:5035 (= FINAL 1100:62DB) - a new clue: participant p's `bit`,
 * learned by the source (organisation o in city c); shown on a card with
 * the related clues */
static void g_5035_clue(s16 o, s16 c, s16 p, u16 bit) {
    game_probe("FUN_10f7_5035");
    if (UW(GPART(p, 0x28)) & bit) return;
    for (s16 i = 0; i < 0x50; i++) {
        u16 r = (u16)(0xc * i);
        if (W(r + J(0x1096)) != -1) continue;
        SB(r + J(0x1094), (u8)o);
        SB(r + J(0x1095), (u8)c);
        SW(r + J(0x1096), p);
        if ((s16)bit > 0x1f) bit = (u16)((s16)bit >> 5);
        SW(r + J(0x1098), g_5393_subject(i, (s16)bit));
        SW(r + J(0x109a), g_5446_activity(p, 0));
        SW(GPART(p, 0x28), (s16)(UW(GPART(p, 0x28)) | bit));
        f_88ac_window(J(0x3143), 9);                      /* "Clue" */
        SCREEN_VIEW->bg = 0xf;
        ds_strcpy(J(0x7202), J(0x3148));                     /* "Source: " */
        ds_strcat(J(0x7202), GORG((s8)B(r + J(0x1094)), 6));
        ds_strcat(J(0x7202), J(0x3152));                     /* "/" */
        ds_strcat(J(0x7202), GCITY((s8)B(r + J(0x1095)), 0));
        ds_strcat(J(0x7202), J(0x3154));                     /* "\n" */
        g_56ed_clue_text(i);
        if ((s8)B(r + J(0x1094)) > 1) SW(J(0x968c), W(J(0x83c4)) == 1);
        ds_strcat(J(0x7202), J(0x3156));                     /* "\nMethod: " */
        ds_strcat(J(0x7202), UW((u16)(J(0x317c) + 2 * W(J(0x968c)))));
        g_0470_text(0x1f, 0x10, 0x11, 5);
        if (bit == 1) {
            g_830f_face_card(UW(J(0x83c2)), 0x108, 0x12);
            f_2c60_sprite(0x6c, 0x12b, 0x2e);
        } else {
            f_2c60_sprite((s16)(W(J(0x968c)) + 0x60), 0x110, 0x10);
        }
        f_c059_text_transparent(STR(J(0x3161)), 0x10, 0x42, 5);   /* "Related Clues:" */
        s16 y = 0x4c, any = 0, fy = 0x49;
        for (s16 pass = 0; pass < 2; pass++) {
            for (s16 m = 0; m < 0x50; m++) {
                u16 q = (u16)(0xc * m);
                if (W(q + J(0x1096)) == -1 || i == m) continue;
                if (y > 0xb4) break;
                if (!((pass != 0 && W(r + J(0x1098)) == W(q + J(0x1098))) || (pass == 0 && W(r + J(0x109a)) == W(q + J(0x109a)))))
                    continue;
                SB(J(0x7202), 0);
                s16 xo = (s16)(f_c169_random(0xc) + 4);
                f_8b80_sheet(xo, (s16)(y - 2));
                if ((W(q + J(0x1098)) >> 8) == 0x10) g_56ed_clue_text(m); else g_5513_clue_line(m);
                ds_strcat(J(0x7202), J(0x3171));             /* "\n" */
                any = 1;
                y = (s16)(g_0470_text(0x20, (s16)(xo + 8), y, 0) + 4);
                if ((W(q + J(0x1098)) >> 8) == 1) {
                    g_830f_face_card(UW(GSITE(W(GPART(W(q + J(0x1096)), 0)), 2)), 0x108, f_c182_clamp(fy, 0, 0x96));
                    f_2c60_sprite(0x6c, 0x12b, f_c182_clamp((s16)(fy + 0x18), 0, 0xb0));
                    fy = (s16)(fy + 0x28);
                }
            }
        }
        if (!any) f_c059_text_transparent(STR(J(0x3173)), 0x10, 0x48, 5);   /* "...none" */
        f_5f98_wait_key();
        SW(J(0x83c2), -1);
        break;
    }
}

/* 10F7:4F52 (= FINAL 1100:61F8) - one more fact about participant p */
s16 g_4f52_fact(s16 p, s16 o, s16 c) {
    if ((B(GPART(p, 0x28)) & 0x1f) == 0x1f) return 0;
    u16 bit;
    do {
        bit = shl16(1, f_c169_random(5) & 0xff);
        if (W(J(0x7604)) == 0 && !(B(GPART(p, 0x28)) & 0x10)) bit = 0x10;
        if (W(GPART(p, 0x2a)) == 2 && W(J(0x7604)) < 2 && !(B(GPART(p, 0x28)) & 8)) bit = 8;
    } while (UW(GPART(p, 0x28)) & bit);
    g_5035_clue(o, c, p, bit);
    return 1;
}

/* 10F7:0774 (= FINAL 1100:83E8) - " hideout" ... " office" for how strong
 * organisation o is in city c */
s16 g_0774_presence_text(s16 c, s16 o) {
    s16 v = g_07f3_presence(c, o);
    if (v == 1) ds_strcat(J(0x7202), J(0x16e8));
    if (v == 2) ds_strcat(J(0x7202), J(0x16f1));
    if (v == 3) ds_strcat(J(0x7202), J(0x16f8));
    if (v == 4) ds_strcat(J(0x7202), J(0x1703));
    if (v == 5) ds_strcat(J(0x7202), J(0x170f));
    return v;
}

/* 10F7:3FA6 - what organisation o's people in city c find out, with the
 * effort `effort`; with `rumour`, something is said even if nothing is
 * found. Returns the number of new clues. */
s16 g_3fa6_clue(s16 o, s16 c, s16 effort, s16 rumour, s16 unused) {
    (void)unused;
    game_probe("FUN_10f7_3fa6");
    s16 got = 0;
    SW(J(0x83c4), rumour);
    if (effort <= 0) return 0;
    for (s16 s = 0; s < W(J(0x7cc0)); s++) {
        if (W(GSITE(s, 2)) == 0) continue;
        s16 so = W(GSITE(s, 0)), sc = W(GSITE(s, 4));
        s16 d1 = f_8327_distance(UW(GORG(o, 0x1a)), UW(GORG(so, 0x1a)));
        s16 d2 = f_8327_distance(UW(GCITY(c, 0x18)), UW(GCITY(sc, 0x18)));
        s16 w1 = (s16)((s32)(s16)((d1 + 2) * (d2 + 2)) * 256 / (s32)(s16)(effort + 1));
        s16 w2 = (s16)((s32)(s16)((d1 + 3) * (d2 + 6)) * 64 / (s32)(s16)(effort + 1));
        s16 x = (s16)((s16)(10000 / (W(J(0x7604)) + 2)) / w1);
        s16 v = (s16)(W(GSITE(s, 0xc)) / 2 + x + 1);
        SW(GSITE(s, 0xc), (s16)(W(GSITE(s, 0xc)) + (s16)(((s32)x * x) / v)));
        /* the participants at this site */
        for (s16 j = 0; j < W(J(0x97a2)); j++) {
            if (W(GPART(j, 0)) != s) continue;
            u16 a = (u16)(6 * j + J(0xa55e));
            if (W(a) > W(J(0x8ed0)) || W(a) == -1) continue;
            SW(a + 2, (s16)(W(a + 2) + (s16)((s16)(5000 / (W(J(0x7604)) + 3)) / w2)));
            for (;;) {
                s16 n = (s8)B((u16)(J(0x2b9e) + (UW(GPART(j, 0x28)) & 0x1f)));
                s16 t = (s16)((n + 2) * (n + 2) * 32);
                if (!((s16)(W(a + 2) * (W(GPART(j, 2)) + 2)) > t)) break;
                if ((B(GPART(j, 0x28)) & 0x1f) == 0x1f) break;
                got = (s16)(got + g_4f52_fact(j, o, c));
            }
        }
        if (W(GSITE(s, 6)) == 0 && d1 != 0 && d2 != 0) continue;
        /* what was seen of the site's activities */
        u16 flags = UW(GSITE(s, 6));
        s16 k = 2;
        for (s16 ri = 0; ri < W(J(0x8ec6)); ri++) {
            u16 r = (u16)(0xe * ri);
            if ((s8)B(r + J(0x7ccc)) != s) continue;
            s16 e = W(r + J(0x7cc6));
            for (;;) {
                s16 lim = (s16)(2 * (s8)B((u16)(J(0x2b9e) + (UW(r + J(0x7cc8)) & 0xf))) + k);
                s16 q = (s16)((s16)(W(GPART((s8)B(GEVT(e, 0)), 2)) * W(GSITE(s, 0xc))) / 0x60);
                if (!(q > lim)) break;
                if ((B(r + J(0x7cc8)) & 0xf) == 0xf) break;
                u16 bit = shl16(1, f_c169_random(4));
                if (UW(r + J(0x7cc8)) & bit) continue;
                g_58dc_dossier(s, 0, 0);
                SB(J(0x7202), 0);
                if (UW(GEVT(e, 0x26)) & 0x200) ds_strcpy(J(0x7202), J(0x2ab8));   /* " CODED MESSAGE:\n" */
                if (UW(GEVT(e, 0x26)) & 0x800) ds_strcpy(J(0x7202), J(0x2acf));   /* " MEETING NOTES:\n" */
                ds_strcat(J(0x7202), W(r + J(0x7cc8)) == 0 ? J(0x2ae6) : J(0x2afe));    /* NEW / ADDITIONAL INFORMATION */
                g_08a6_name(s);
                ds_strcat(J(0x7202), J(0x2b1a));                                  /* " " */
                g_5f21_report_text(ri);
                ds_strcat(J(0x7202), J(0x2b1c));                                  /* "\n... " */
                if (bit & 1) {
                    ds_strcat(J(0x7202), J(0x2b22));                              /* "on " */
                    ds_strcat(J(0x7202), UW((u16)(J(0x2bbe) + 2 * (W(J(0x7620)) % 12))));
                    ds_strcat(J(0x7202), J(0x2b26));                              /* " " */
                    ds_strcat(J(0x7202), f_e190_itoa((s16)(W(r + J(0x7cc4)) / 0x5a0 + 1), J(0x5514), 10));
                }
                if (UW(GEVT(e, 0x26)) & 0xfff) {
                    s16 q2 = (s8)B(r + J(0x7cce));
                    if (bit & 2) { SB(GSITE(q2, 6), B(GSITE(q2, 6)) | 2); g_08a6_name(q2); }
                    if (bit & 4) { ds_strcat(J(0x7202), J(0x2b28)); ds_strcat(J(0x7202), GORG(W(GSITE(q2, 0)), 6)); }   /* "of the " */
                    if (bit & 8) { ds_strcat(J(0x7202), J(0x2b30)); ds_strcat(J(0x7202), GCITY((s8)B(r + J(0x7ccf)), 0)); } /* "in " */
                    ds_strcat(J(0x7202), J(0x2b34));                              /* "\n" */
                    f_97f4_box(0x10, 0x60, 0x108, 0x30, W(J(0x789c)) != 0 ? 4 : 3);
                    SCREEN_VIEW->bg = 3;
                    g_0470_text(0x20, 0x14, 0x64, 0xb);
                    f_5f98_wait_key();
                    SW(r + J(0x7cc8), (s16)(UW(r + J(0x7cc8)) | bit));
                    g_58dc_dossier(s, 0, 0);
                    f_5f98_wait_key();
                    SB(GSITE(s, 6), B(GSITE(s, 6)) | 0x10);
                } else {
                    SB(r + J(0x7cc8), B(r + J(0x7cc8)) | 0xe);
                    f_5f98_wait_key();
                }
                SW(r + J(0x7cc8), (s16)(UW(r + J(0x7cc8)) | bit));
                if (UW(GSITE(s, 0xa)) & shl16(1, B(GEVT(e, 0)))) continue;
                if (!(W(J(0x7604)) < 1 && (s16)(d1 + d2) == 0 && (B(r + J(0x7cc8)) & 0xf) == 0xf))
                    if (UW(GEVT(e, 0x26)) & 0xfff) continue;
                SW(GSITE(s, 0xa), (s16)(UW(GSITE(s, 0xa)) | shl16(1, B(GEVT(e, 0)))));
                flags |= 0x10;
                SB(GSITE(s, 6), B(GSITE(s, 6)) & 0xef);
                SB(r + J(0x7cc8), B(r + J(0x7cc8)) | 0xf);
            }
            k++;
            if ((UW(GEVT(e, 0x26)) & 0xf00) && (B(r + J(0x7cc8)) & 0xe)) {
                s16 x8 = (s8)B(r + J(0x7cce));
                g_4899_site(W(GSITE(x8, 0)), W(GSITE(x8, 4)), UW(r + J(0x7cc8)) & 6, 0, 0);
                if ((s8)B(r + J(0x7ccf)) == W(GSITE(x8, 4)))
                    g_4899_site(W(GSITE(x8, 0)), W(GSITE(x8, 4)), UW(r + J(0x7cc8)) & 8, 0, 0);
            }
        }
        /* what the site's people may be known by now */
        while (flags != 0) {
            u16 si = flags & 0x70f;
            s16 nb = (s16)((s8)B((u16)(J(0x2b9e) + (si >> 8))) + (s8)B((u16)(J(0x2b9e) + (flags & 0xf))));
            if ((s16)(nb * 0x19) >= W(GSITE(s, 0xc)) || si == 0x70f) break;
            if (o == so && !(flags & 4)) { flags |= 4; break; }
            if (c == sc && !(flags & 8)) { flags |= 8; break; }
            u16 b2;
            do b2 = shl16(1, f_c169_random(0xc)); while ((b2 & flags & 0x70f) || !(b2 & 0x70f));
            flags |= b2;
        }
        if (UW(GSITE(s, 6)) != flags) {
            g_4899_site(so, sc, flags, 1, 0);
            got++;
        }
    }
    if (got != 0 || rumour == 0) return got;
    /* nothing found: a rumour */
    ds_strcpy(J(0x7202), J(0x2b36));                         /* "" */
    s16 p = W(GPART(f_c169_random(W(J(0x97a2))), 0));
    SW(J(0x83c2), -1);
    u16 r = (u16)f_c169_random((s16)(8 - W(J(0x7604))));
    switch (r) {
    case 0: {
        u16 cc = UW(GSITE(p, 4));
        ds_strcpy(J(0x7202), GCITY(cc, 0));
        SW((u16)(2 * cc + J(0xa628)), (s16)(W((u16)(2 * cc + J(0xa628))) + 1));
        break;
    }
    case 1: {
        u16 oo = UW(GSITE(p, 0));
        ds_strcpy(J(0x7202), GORG(oo, 6));
        SW((u16)(2 * oo + J(0xa648)), (s16)(W((u16)(2 * oo + J(0xa648))) + 1));
        SB(GORG(oo, 0x20), B(GORG(oo, 0x20)) | 1);
        break;
    }
    case 2:
        ds_strcpy(J(0x7202), J(0x2b37));                     /* " " */
        SW(J(0x83c2), W(GSITE(p, 2)));
        break;
    case 3: {
        u16 old = UW(GSITE(p, 6));
        SB(GSITE(p, 6), B(GSITE(p, 6)) | 2);
        SB(J(0x7202), 0);
        g_08a6_name(p);
        SW(GSITE(p, 6), (s16)old);
        break;
    }
    case 4: case 5: case 6: case 7: {
        s16 ro, rc;
        if (r == 4 || r == 6) {
            ro = W(J(0xaa58));
            rc = W(GSITE(W(GPART(f_c169_random(W(J(0x97a2))), 0)), 4));
        } else {
            ro = W(GSITE(W(GPART(f_c169_random(W(J(0x97a2))), 0)), 0));
            rc = W(J(0xa626));
        }
        if (f_82b3_near(W(J(0xaa58)), ro, rc) == 0) { SB(J(0x7202), 0); break; }
        u16 bit = shl16(1, ro & 0xff);
        if (UW(GCITY(rc, 0x1c)) & bit) { SB(J(0x7202), 0); break; }
        if (g_07f3_presence(rc, ro) == 0) { SB(J(0x7202), 0); break; }
        SW(GCITY(rc, 0x1c), (s16)(UW(GCITY(rc, 0x1c)) | bit));
        g_4e4f_building(ro, rc, 0xc);
        SB(GORG(ro, 0x20), B(GORG(ro, 0x20)) | 1);
        ds_strcpy(J(0x7202), GORG(ro, 6));
        g_0774_presence_text(rc, ro);
        ds_strcat(J(0x7202), J(0x2b39));                     /* " in " */
        ds_strcat(J(0x7202), GCITY(rc, 0));
        SW(J(0x83c2), -2);
        break;
    }
    default: break;
    }
    if (B(J(0x7202)) != 0) {
        if (P->clue_shown) P->clue_shown();          /* FUN_03EA: empty in GAME, BUG's camera */
        f_5f98_wait_key();
    }
    return got;
}
