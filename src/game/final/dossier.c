/* The dossier and what goes with it: GAME's 58DC, 5F21, 070F, 055B,
 * 4A04, 4899 are FINAL's 6B82, 71C7, 8383, 81CF, 5CAA, 5B3F - the same
 * code (tools/re/twinpairs.py pairs their data offsets) - so they are
 * library code here, in FINAL offsets. Comments keep GAME's addresses. */
#include "final_int.h"
#include <stdio.h>

/* the dialog of the program running (GAME's tidies up after a scene) */
s16 lib_dialog(u16 text, s16 x, s16 y) {
    return P->dialog ? P->dialog(text, x, y) : f_8f74_dialog(text, x, y);
}

/* 1100:7A37 (GAME 80DF) - the TEXT.DTA key "*MSGaabb" (DS:5D3C) */
void f_7a37_msg_key(s16 a, s16 b) {
    ds_strcpy(K(0x5d3c), K(0x3fbd));                     /* "*MSG0000" */
    if (b < 0) { a = 99; b = (s16)(-b / 2); }
    SB(K(0x5d3c) + 4, (u8)(B(K(0x5d3c) + 4) + a / 10));
    SB(K(0x5d3c) + 5, (u8)(B(K(0x5d3c) + 5) + a % 10));
    SB(K(0x5d3c) + 6, (u8)(B(K(0x5d3c) + 6) + b / 10));
    SB(K(0x5d3c) + 7, (u8)(B(K(0x5d3c) + 7) + b % 10));
}

/* 1100:7992 - the text of event e (TEXT.DTA), appended to DS:79E2. GAME's
 * copy (80DF... 801E) also marks the organisation as known. */
void f_7992_event_text(s16 e) {
    ds_strcpy(UW(K(0x3ed8)), K(0x7e1c));
    ds_strcpy(UW(K(0x3ee4)), K(0x7e44));
    s16 s = W(PART((s8)B(EVT(e, 0)), 0));
    ds_strcpy(UW(K(0x3eda)), ORG(W(SITE(s, 0)), 6));
    ds_strcpy(UW(K(0x3ede)), CITY(W(SITE(s, 4)), 0));
    f_7a37_msg_key(W(K(0x9e90)), e >= 0 ? W(EVT(e, 4)) : e);
    f_74f0_read_text(K(0x3fb4), K(0x5d3c));              /* "text.dta" */
}

static void lib_event_text(s16 e) {
    if (P->event_text) P->event_text(e);
    else f_7992_event_text(e);
}

/* 10F7:070F - travel distance between two cities (map coordinates +20/+21) */
s16 f_8383_city_distance(s16 a, s16 b) {
    s16 dx = f_e8b2_abs((s16)(B(CITY(a, 0x20)) - B(CITY(b, 0x20))));
    s16 dy = f_e8b2_abs((s16)(B(CITY(a, 0x21)) - B(CITY(b, 0x21))));
    return dy < dx ? (s16)(dx * 2 + dy) : (s16)(dy * 2 + dx);
}

/* 10F7:055B (= FINAL 1100:81CF) - keep the words of DS:7202 whose bit
 * (word number mod n) is set in mask, "..." for the gaps */
void f_81cf_partial(u16 mask, s16 n) {
    char out[1024];
    out[0] = 0;
    bool in = false;
    s16 word = 0, start = 0;
    for (s16 i = 0; i < (s16)strlen(STR(K(0x79e2))); i++) {
        u8 c = B((u16)(K(0x79e2) + i));
        if (c != ' ' && c != '\n') continue;
        if (mask & shl16(1, word % n)) {
            if (!in) { start = (s16)(i + 1); in = true; }
        } else {
            if (in) {
                SB((u16)(K(0x79e2) + i), 0);
                strncat(out, STR((u16)(K(0x79e2) + start)), sizeof out - strlen(out) - 1);
                SB((u16)(K(0x79e2) + i), ' ');
                strncat(out, STR(K(0x3fde)), sizeof out - strlen(out) - 1);   /* " ... " */
            }
            in = false;
        }
        word++;
    }
    if (in) strncat(out, STR((u16)(K(0x79e2) + start)), sizeof out - strlen(out) - 1);
    strcpy(STR(K(0x79e2)), out);
}

/* 10F7:5F21 - an activity report: what was seen (and with whom), and when.
 * Learning both sides of a meeting tells the other's report too. */
void f_71c7_report_text(s16 r) {
    u16 R = (u16)(0xe * r);
    s16 e = W(R + K(0x84bc));
    ds_strcat(K(0x79e2), e < 0 ? ((e & 1) ? K(0x3d6d) : K(0x3d79)) : EVT(e, 6));   /* "Rcvd msg fm" / "Sent msg to" */
    if ((UW(EVT(e, 0x26)) & 0xfff) != 0 || e < 0) {
        s16 s5 = (s8)B(R + K(0x84c2)), s6 = (s8)B(R + K(0x84c4));
        s16 other = -1;
        if (W(R + K(0x84c8)) == W(R + K(0x84ba))) other = (s16)(r + 1);
        if (W(R + K(0x84ac)) == W(R + K(0x84ba))) other = (s16)(r - 1);
        if (!(B(R + K(0x84be)) & 2)) {
            ds_strcat(K(0x79e2), K(0x3d87));               /* " someone" */
        } else {
            ds_strcat(K(0x79e2), K(0x3d85));               /* " " */
            f_851a_name(s6);
        }
        if (B(R + K(0x84be)) & 4) {
            ds_strcat(K(0x79e2), K(0x3d90));               /* " of the " */
            ds_strcat(K(0x79e2), ORG(W(SITE(s6, 0)), 0));
        }
        if (B(R + K(0x84be)) & 8) {
            ds_strcat(K(0x79e2), K(0x3d99));               /* " in " */
            ds_strcat(K(0x79e2), CITY((s8)B(R + K(0x84c5)), 0));
        }
        u16 O = (u16)(0xe * other);
        u8 f = B(R + K(0x84be)), g = B(SITE(s6, 6));
        if (((f & 2) && (g & 2)) || ((f & 4) && (f & 8) && (g & 4) && (g & 8))) {
            SW(R + K(0x84be), (s16)(UW(R + K(0x84be)) | (UW(SITE(s6, 6)) & 6)));
            SW(O + K(0x84be), (s16)(UW(O + K(0x84be)) | (UW(SITE(s5, 6)) & 6)));
            SW(SITE(s6, 6), (s16)(UW(SITE(s6, 6)) | (UW(R + K(0x84be)) & 6)));
            if ((s8)B(R + K(0x84c5)) == W(SITE(s6, 4))) {
                SW(R + K(0x84be), (s16)(UW(R + K(0x84be)) | (UW(SITE(s6, 6)) & 8)));
                SW(SITE(s6, 6), (s16)(UW(SITE(s6, 6)) | (UW(R + K(0x84be)) & 8)));
            }
        }
        f = B(O + K(0x84be)); g = B(SITE(s5, 6));
        if (((f & 2) && (g & 2)) || ((f & 4) && (f & 8) && (g & 4) && (g & 8))) {
            SW(O + K(0x84be), (s16)(UW(O + K(0x84be)) | (UW(SITE(s5, 6)) & 6)));
            SW(R + K(0x84be), (s16)(UW(R + K(0x84be)) | (UW(SITE(s6, 6)) & 6)));
            SW(SITE(s5, 6), (s16)(UW(SITE(s5, 6)) | (UW(O + K(0x84be)) & 6)));
            if ((s8)B(O + K(0x84c5)) == W(SITE(s5, 4))) {
                SW(O + K(0x84be), (s16)(UW(O + K(0x84be)) | (UW(SITE(s5, 6)) & 8)));
                SW(SITE(s5, 6), (s16)(UW(SITE(s5, 6)) | (UW(O + K(0x84be)) & 8)));
            }
        }
    }
    if (B(R + K(0x84be)) & 1) {
        ds_strcat(K(0x79e2), K(0x3d9e));                   /* " on " */
        ds_strcat(K(0x79e2), UW((u16)(K(0x367c) + 2 * (W(K(0x7e08)) % 12))));
        ds_strcat(K(0x79e2), K(0x3da3));                   /* " " */
        ds_strcat(K(0x79e2), f_e190_itoa((s16)(W(R + K(0x84ba)) / 0x5a0 + 1), K(0x5d1c), 10));
    }
    ds_strcat(K(0x79e2), K(0x3da5));                       /* "." */
}

/* 10F7:58DC - the dossier of site s's person: name, rank, organisation,
 * city, recruitment, role, status, and the activities seen. y == 0 opens
 * its own window (with the photo, if there is one). */
void f_6b82_dossier(s16 s, s16 x, s16 y) {
    s16 mode = y;
    if (y == 0) {
        ds_strcpy(K(0x79e2), K(0x3cc6));                   /* "" */
        f_851a_name(s);
        f_88ac_window(K(0x79e2), 3);
        y = 0x12;
        x = (s16)(x + 10);
    } else {
        x = (s16)(x + 4);
    }
    y = (s16)(y + 2);
    ds_strcpy(K(0x79e2), K(0x3cc7));                       /* "Name: " */
    f_851a_name(s);
    f_c059_text_transparent(STR(K(0x79e2)), x, y, 7);
    if (UW(SITE(s, 6)) & 0x100) {
        s16 rank = (s16)((W(SITE(s, 2)) >> 2) & 7);
        for (s16 j = 0; j < W(K(0x9fa2)); j++)
            if (W(PART(j, 0)) == s) rank = W(PART(j, 0x2c));
        ds_strcpy(K(0x79e2), K(0x3cce));                   /* "Rank: " */
        ds_strcat(K(0x79e2), UW((u16)(K(0x3ae0) + 2 * rank)));
        y = (s16)(y + 8);
        f_c059_text_transparent(STR(K(0x79e2)), x, y, 7);
    }
    if (B(SITE(s, 6)) & 4) {
        SB(ORG(W(SITE(s, 0)), 0x20), B(ORG(W(SITE(s, 0)), 0x20)) | 1);
        ds_strcpy(K(0x79e2), K(0x3cd5));                   /* "Org: " */
        ds_strcat(K(0x79e2), ORG(W(SITE(s, 0)), 6));
        y = (s16)(y + 8);
        f_c059_text_transparent(STR(K(0x79e2)), x, y, 7);
    }
    if (B(SITE(s, 6)) & 8) {
        ds_strcpy(K(0x79e2), K(0x3cdc));                   /* "City: " */
        ds_strcat(K(0x79e2), CITY(W(SITE(s, 4)), 0));
        y = (s16)(y + 8);
        f_c059_text_transparent(STR(K(0x79e2)), x, y, 7);
    }
    ds_strcpy(K(0x79e2), K(0x3ce4));                       /* "Recruited" */
    if (UW(SITE(s, 6)) & 0x400) {
        for (s16 j = 0; j < W(K(0x9fa2)); j++) {
            s16 q = W(PART(j, 0));
            if (W(SITE(s, 0)) == W(SITE(q, 0))) {
                if (s != q) {
                    ds_strcat(K(0x79e2), K(0x3cee));       /* " by " */
                    f_8562_name(q);
                }
                break;
            }
        }
    }
    if (UW(SITE(s, 6)) & 0x200) {
        s16 best = -1, bd = 999;
        for (s16 c = 0; c < 0x10; c++) {
            if (c != W(SITE(s, 4)) && f_8383_city_distance(c, W(SITE(s, 4))) < bd) {
                best = c;
                bd = f_8383_city_distance(c, W(SITE(s, 4)));
            }
        }
        if (best != -1) {
            ds_strcat(K(0x79e2), K(0x3cf3));               /* " in " */
            ds_strcat(K(0x79e2), CITY(best, 0));
        }
    }
    if (strlen(STR(K(0x79e2))) > 0xc && mode == 0) {
        ds_strcat(K(0x79e2), K(0x3cf8));                   /* "." */
        y = (s16)(y + 8);
        f_c059_text_transparent(STR(K(0x79e2)), x, y, 7);
    }
    if ((B(SITE(s, 6)) & 1) && mode == 0) {
        f_7c67_face_card(UW(SITE(s, 2)), 0x108, 8);
        f_2c60_sprite(0x6c, 0x12b, 0x28);
    }
    bool any = false;
    y = (s16)(y + 0xa);
    f_c018_line(x, (s16)(y - 2), (s16)(x + 0x80), (s16)(y - 2), 0xc);
    for (s16 j = 0; j < W(K(0x9fa2)); j++) {
        if (UW(SITE(s, 0xa)) & shl16(1, j & 0xff)) {
            ds_strcpy(K(0x79e2), K(0x3cfa));               /* "Role: " */
            ds_strcat(K(0x79e2), PART(j, 4));
            f_c059_text_transparent(STR(K(0x79e2)), x, y, 7);
            any = true;
        }
    }
    if (!any) {
        ds_strcpy(K(0x79e2), ((B(SITE(s, 6)) & 0x1f) == 0x1f && !(UW(SITE(s, 8)) & 0x7fff)) ? K(0x3d02) : K(0x3d16));
        f_c059_text_transparent(STR(K(0x79e2)), x, y, 7);   /* "Role: NOT INVOLVED" / "Role: unknown" */
    }
    if (W(SITE(s, 0xe)) == -1) {
        ds_strcpy(K(0x79e2), K(0x3d25));                   /* "(Under Arrest)" */
        y = (s16)(y + 8);
        f_c059_text_transparent(STR(K(0x79e2)), x, y, 5);
    }
    if (W(SITE(s, 0xe)) == -2) {
        ds_strcpy(K(0x79e2), K(0x3d34));                   /* "(In Hiding)" */
        y = (s16)(y + 8);
        f_c059_text_transparent(STR(K(0x79e2)), x, y, 5);
    }
    if (W(SITE(s, 0xe)) == -3) {
        ds_strcpy(K(0x79e2), K(0x3d40));                   /* "(Turned)" */
        y = (s16)(y + 8);
        f_c059_text_transparent(STR(K(0x79e2)), x, y, 5);
    }
    f_c018_line(x, (s16)(y + 8), (s16)(x + 0x80), (s16)(y + 8), 0xc);
    y = (s16)(y + 2);
    y = f_c182_clamp((s16)(y + 8), (B(SITE(s, 6)) & 1) ? (s16)(mode + 0x36) : 0, 0x63);
    /* the activities seen */
    for (s16 r = 0; r < W(K(0x96ca)); r++) {
        u16 R = (u16)(0xe * r);
        if ((s8)B(R + K(0x84c2)) != s || W(R + K(0x84be)) == 0 || mode != 0) continue;
    again:
        ds_strcpy(K(0x79e2), K(0x3d49));                   /* "" */
        f_71c7_report_text(r);
        y = f_80e4_text(0x25, x, y, 5);
        if (mode == 0) {
            s16 e = W(R + K(0x84bc));
            bool text = false;
            if (UW(R + K(0x84be)) & 0x8000) {
                ds_strcpy(K(0x79e2), K(0x3d4a));           /* "'" */
                lib_event_text(e);
                ds_strcat(K(0x79e2), K(0x3d4c));           /* "'" */
                text = true;
            } else {
                u16 t = UW(EVT(e, 0x26)) & 0xf00;
                if (t == 0x200 || t == 0x300) {
                    f_c038_text(STR(K(0x3d4e)), (s16)(x + 4), y, 4);   /* "(message not decoded)" */
                    y = (s16)(y + 8);
                }
                t = UW(EVT(e, 0x26)) & 0xf00;
                if (t == 0x800 || t == 0x900) {
                    SB(K(0x79e2), 0);
                    lib_event_text(e);
                    f_81cf_partial(UW(R + K(0x84be)), 5);
                    text = true;
                }
            }
            if (text) y = f_80e4_text(0x24, (s16)(x + 4), y, 0xc);
        }
        if (y >= 0xc0) {
            f_c038_text(STR(K(0x3d64)), 0x100, 0xc0, 0xc);   /* "...more" */
            f_5f98_wait_key();
            ds_strcpy(K(0x79e2), K(0x3d6c));               /* "" */
            f_851a_name(s);
            f_88ac_window(K(0x79e2), 3);
            y = 0x10;
            goto again;
        }
    }
}

/* GAME.EXE: sites (people at organisations in cities), names. */

/* 10F7:4899 (= FINAL 1100:5B3F) - the site of organisation o in city c,
 * created with flags if there is none (an unused slot 1..63, or slot 0 for
 * the player's own contact, DS:7610/7612); flags are added to an existing
 * one. With `announce`, what the player learns is shown (FUN_4A04). */
s16 f_5b3f_site(s16 o, s16 c, u16 flags, s16 announce, s16 unused) {
    (void)unused;
    s16 s;
    u16 old;
    for (s = 0; s < W(K(0x84b6)); s++) {
        if (W(SITE(s, 0)) == o && W(SITE(s, 4)) == c) {
            old = UW(SITE(s, 6));
            SW(SITE(s, 6), (s16)(old | flags));
            if (UW(SITE(s, 6)) == 0) return -1;
            goto found;
        }
    }
    do s = (s16)(f_c169_random(0x3f) + 1); while (W(SITE(s, 2)) != 0);
    if (o == W(K(0x7df8)) && c == W(K(0x7dfa))) {
        s = 0;
        flags |= UW(K(0x7df6));
    }
    if (flags == 0) return -1;
    old = UW(SITE(s, 6));
    SW(SITE(s, 0), o);
    SW(SITE(s, 4), c);
    SW(SITE(s, 6), (s16)flags);
    SW(SITE(s, 8), 0);
    SW(SITE(s, 0xa), 0);
    bool ok;
    do {                         /* an identity (+2): the original's test is (x == 0x3F) & y */
        ok = true;
        SW(SITE(s, 2), f_c169_random(0x7fff));
        for (s16 j = 0; j < W(K(0x84b6)); j++)
            if (((W(SITE(j, 2)) == 0x3f ? 1 : 0) & B(SITE(s, 2)) & 0x3f) && s != j) ok = false;
    } while (!ok);
found:
    if (announce) f_5caa_new_site(s, old);
    return s;
}

/* 10F7:4A04 - what was learned about site s's person (its flags went from
 * `old` to what they are now), one fact at a time, with the dossier */
void f_5caa_new_site(s16 s, u16 old) {
    u16 cur = UW(SITE(s, 6));
    SW(SITE(s, 6), (s16)old);
    if (cur == old) return;
    do {
        f_6b82_dossier(s, 0, 0);
        SW(K(0xa7b0), 0);
        cur |= UW(SITE(s, 6));
        u16 diff = cur ^ UW(SITE(s, 6));
        u16 tail = 0;
        if (diff & 0x10) {
            SB(SITE(s, 6), B(SITE(s, 6)) | 0x10);
            ds_strcpy(K(0x79e2), K(0x3696));
            f_851a_name(s);
            tail = K(0x3697);                               /* " has been identified as a participant..." */
        } else if (diff & 2) {
            ds_strcpy(K(0x79e2), K(0x36cb));
            f_851a_name(s);
            ds_strcat(K(0x79e2), K(0x36cc));                   /* " has been positively identified as " */
            SB(SITE(s, 6), B(SITE(s, 6)) | 2);
            f_851a_name(s);
            tail = K(0x36f0);
        } else if (diff & 1) {
            SB(SITE(s, 6), B(SITE(s, 6)) | 1);
            ds_strcpy(K(0x79e2), K(0x36f2));                   /* "We have acquired a photograph of " */
            f_851a_name(s);
            tail = K(0x3714);
        } else if (diff & 8) {
            SB(SITE(s, 6), B(SITE(s, 6)) | 8);
            ds_strcpy(K(0x79e2), K(0x3717));
            f_851a_name(s);
            ds_strcat(K(0x79e2), K(0x3718));                   /* " has been spotted in " */
            ds_strcat(K(0x79e2), CITY(W(SITE(s, 4)), 0));
            ds_strcat(K(0x79e2), K(0x372e));
            lib_dialog(K(0x79e2), 0x14, 0x3c);
            u16 a = (u16)(2 * W(SITE(s, 4)) + K(0xae38));
            SW(a, (s16)(W(a) + 1));
        } else if (diff & 4) {
            SB(SITE(s, 6), B(SITE(s, 6)) | 4);
            ds_strcpy(K(0x79e2), K(0x3730));
            f_851a_name(s);
            ds_strcat(K(0x79e2), K(0x3731));                   /* " has been identified as a member of the " */
            ds_strcat(K(0x79e2), ORG(W(SITE(s, 0)), 6));
            ds_strcat(K(0x79e2), K(0x375a));
            lib_dialog(K(0x79e2), 0x14, 0x3c);
            SB(ORG(W(SITE(s, 0)), 0x20), B(ORG(W(SITE(s, 0)), 0x20)) | 1);
            u16 a = (u16)(2 * W(SITE(s, 0)) + K(0xae58));
            SW(a, (s16)(W(a) + 1));
        } else if (diff & 0x20) {
            SB(SITE(s, 6), B(SITE(s, 6)) | 0x20);
            ds_strcpy(K(0x79e2), K(0x375c));                   /* "We have obtained additional information concerning " */
            f_851a_name(s);
            tail = K(0x3790);
        } else if (diff & 0x100) {
            SB(SITE(s, 7), B(SITE(s, 7)) | 1);
            ds_strcpy(K(0x79e2), K(0x3792));                   /* "We have determined the rank of " */
            f_851a_name(s);
            tail = K(0x37b2);
        } else if (diff & 0x200) {
            SB(SITE(s, 7), B(SITE(s, 7)) | 2);
            ds_strcpy(K(0x79e2), K(0x37b4));                   /* "We found recruiting information about " */
            f_851a_name(s);
            tail = K(0x37db);
        } else if (diff & 0x400) {
            SB(SITE(s, 7), B(SITE(s, 7)) | 4);
            ds_strcpy(K(0x79e2), K(0x37dd));                   /* "We found recruiting information about " */
            f_851a_name(s);
            tail = K(0x3804);
        }
        if (tail) {
            ds_strcat(K(0x79e2), tail);
            lib_dialog(K(0x79e2), 0x14, 0x3c);
        }
        check_quit();                                    /* (the original could loop here forever) */
    } while (UW(SITE(s, 6)) != cur);
    f_6b82_dossier(s, 0, 0);
    f_5f98_wait_key();
}
