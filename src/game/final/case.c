/* Port of FINAL.EXE 447.01: setting up a case (1100:0906, 1100:3F4C and
 * helpers), the briefing that follows, and handing the state to GAME.EXE
 * (1100:A2F6). Tables, all in DGROUP and loaded from WORLDn.DTA and
 * CRIMEn.DTA:
 *   DS:8294  cities, 22h bytes (+0 name, +18h location, +1Ah size, +1Ch organisation bits)
 *   DS:A7BE  organisations, 24h bytes (+0 short name, +6 name, +1Ah location, +1Ch, +1Eh,
 *            +20h flags); 0 local contact, 1 CIA (DS:A7FC: its location), 2 MI6, 3 Mossad
 *   DS:9FA6  participants, 30h bytes (+0 site, +2, +4 name, +24h id, +26h flags)
 *   DS:8BCA  crime events, 2Ch bytes
 *   DS:0188  sites (organisation, city) used by the case, 10h bytes, 40h of them
 *   DS:0588  links between sites, 0Ch bytes
 * Same conventions as final.o. */
#include "final_int.h"
#include <stdio.h>

/* 16-bit SHL as the 386 does it (count mod 32) */

/* ---------------------------------------------------------- data files */
/* 1100:4B82 - CRIMEn.DTA: participants and events */
static void f_4b82_load_crime(s16 n) {
    SB(0x327b, (u8)('0' + n));                         /* "crime0.dta " */
    if (n > 9) {
        ds_sprintf(0x327b, "%s", STR(0x326e));         /* "10.dta" */
        SB(0x327c, (u8)(n % 10 + '0'));
    }
    int h = msc_open(STR(0x3276), 0x8000);
    msc_read(h, F->ds + 0x9fa2, 2);                    /* DS:9FA2 participants */
    msc_read(h, F->ds + 0x9e88, 2);                    /* DS:9E88 events */
    msc_read(h, F->ds + 0x9fa6, (u16)(W(0x9fa2) * 0x30));
    msc_read(h, F->ds + 0x8bca, (u16)(W(0x9e88) * 0x2c));
    msc_read(h, F->ds + 0xac20, 0x48);
    msc_close(h);
}

/* ---------------------------------------------------------- geometry */
/* 1100:8327 - distance between two map locations (low nibble x, next y) */
s16 f_8327_distance(u16 a, u16 b) {
    s16 dx = f_e8b2_abs((s16)((a & 0xf) - (b & 0xf)));
    s16 dy = f_e8b2_abs((s16)(((a >> 4) & 0xf) - ((b >> 4) & 0xf)));
    return dy < dx ? (s16)(dx * 2 + dy) : (s16)(dy * 2 + dx);
}

/* 1100:8467 - how strong organisation o is in city c (0 = absent .. 5) */
s16 f_8467_presence(s16 c, s16 o) {   /* (city, organisation) */
    s16 d = f_8327_distance(UW(CITY(c, 0x18)), UW(ORG(o, 0x1a)));
    s16 v = (s16)((s16)((s16)(W(CITY(c, 0x1a)) + 4) * W(ORG(o, 0x1c))) / (s16)(d + 1));
    if (v > 0) {
        s16 div = W(ORG(o, 0x1e));
        (void)(s16)((s16)(0x3c * v) / div + 10);        /* computed and unused */
        v = (s16)((s16)(6 * v) / div + 1);
        if (v > 5) v = 5;
    }
    if (c == W(K(0x7dfa)) && o == W(K(0x7df8))) v = 1;
    if (v <= 0 && W(K(0x7de6)) == 0 && c == 1 && W(SITE(UW(K(0x9fa6)), 0)) == o) v = 1;
    return v;
}

/* 1100:82B3 */
s16 f_82b3_near(s16 a, s16 o, s16 c) {
    u16 p = UW(ORG(a, 0x1a));
    s16 d1 = f_8327_distance(p, UW(CITY(c, 0x18)));
    s16 d2 = f_8327_distance(p, UW(ORG(o, 0x1a)));
    s16 s = f_8467_presence(c, o);
    return (s16)((s16)(d2 * 3) / 2 + d1) < (s16)(s * 4 + 0x10);
}

/* ---------------------------------------------------------- sites */
/* 1100:60F5 - link (organisation o, city c) with flags; returns its index or -1 */
s16 f_60f5_link(s16 o, s16 c, u16 flags) {
    if (flags) SW(CITY(c, 0x1c), (s16)(UW(CITY(c, 0x1c)) | shl16(1, o)));
    for (s16 i = 0;; i++) {
        if (i >= W(K(0x96d0))) {
            if (flags == 0) return -1;
            u16 p = (u16)(W(K(0x96d0)) * 12 + K(0x588));
            SW(p, o); SW((u16)(p + 2), c); SW((u16)(p + 4), (s16)flags);
            SW((u16)(p + 6), 0); SW((u16)(p + 10), 0); SW((u16)(p + 8), 0);
            SW(K(0x96d0), (s16)(W(K(0x96d0)) + 1));
            return (s16)(W(K(0x96d0)) - 1);
        }
        u16 p = (u16)(i * 12 + K(0x588));
        if (W(p) == o && W((u16)(p + 2)) == c) {
            SW((u16)(p + 4), (s16)(UW((u16)(p + 4)) | flags));
            return W((u16)(p + 4)) != 0 ? i : -1;
        }
    }
}

/* 1100:5FF1 - the site for (organisation, city); flags 0 only looks it up */
static s16 f_5ff1_site(s16 o, s16 c, u16 flags) {
    s16 i;
    for (i = 0; i < W(K(0x84b6)); i++) {
        if (W(SITE(i, 0)) == o && W(SITE(i, 4)) == c) {
            SW(SITE(i, 8), (s16)(UW(SITE(i, 8)) | flags));
            return i;
        }
    }
    do i = f_c169_random(0x40); while (W(SITE(i, 2)) != 0 || i == 0);
    if (o == W(K(0x7df8)) && c == W(K(0x7dfa))) i = 0;
    if (flags == 0) return -1;
    SW(SITE(i, 0), o);
    SW(SITE(i, 4), c);
    SW(SITE(i, 6), i == 0 ? W(K(0x7df6)) : 0);
    SW(SITE(i, 8), (s16)flags);
    SW(SITE(i, 10), 0);
    SW(SITE(i, 12), 0);
    if (i != 0) {
        SW(SITE(i, 2), (s16)(f_c169_random(0x7ffe) + 1));
        if (f_c169_random(3) == 0) SB(SITE(i, 2), B(SITE(i, 2)) | 1);
    } else {
        SW(SITE(0, 2), W(K(0x7dfc)));
    }
    SW(SITE(i, 14), 0);
    return i;
}

/* 1100:46B5 */
static void f_46b5_reset_events(void) {
    for (s16 i = 0; i < W(K(0x9e88)); i++) SW((u16)(i * 0x2c + K(0x8bcc)), 999);
}

/* 1100:46DF - place participant i; returns 1 if it worked */
static s16 f_46df_place(s16 i) {
    s16 cnt = 0, o, c, site = 0;
    u16 fl = PART(i, 0x26);
restart:
    SW(PART(i, 0x24), f_c169_random(0x7fff));
    SW(PART(i, 0x28), 0);
    SW((u16)(i * 6 + 0xad6c), -1);
    SW((u16)(i * 6 + 0xad6e), 0);
retry:
    o = -1;
    if (B(fl) & 1) o = W(0xabf6);
    if (B(fl) & 0x80) o = W(0x9e94);
    if (B(fl) & 0x40) o = W(0x9e98);
    if (o == -1) {
        do {
            o = (s16)(f_c169_random(0xf) + 1);
            s16 d = f_8327_distance(UW(ORG(o, 0x1a)), UW(ORG(W(0x9e94), 0x1a)));
            if (d <= 12 && (B(ORG(o, 0x1a)) & 0xf) > 4 && o != 1) break;
        } while (++cnt < 999);
    }
    c = -1;
    if (B(fl) & 0x20) c = W(0x96da);
    if (B(fl) & 0x10) c = W(0x96dc);
    if (B(fl) & 2) c = W(0xac1e);
    if (c == -1) {
        do {
            c = f_c169_random(0x10);
            s16 d = f_8327_distance(UW(CITY(c, 0x18)), UW(CITY(W(0x96da), 0x18)));
            if (d >= 8 && f_8467_presence(c, o) != 0) break;
        } while (++cnt < 999);
    }
    if (f_8467_presence(c, o) == 0 && ++cnt < 999) goto retry;
    if (UW(fl) & 0x100) {
        o = W(0x7df8);
        c = W(0x7dfa);
    } else if (o == W(0x7df8) && c == W(0x7dfa) && ++cnt < 999) {
        goto retry;
    }
    if (W(0x7de6) == 0 && i == 0) c = 1;
    site = f_5ff1_site(o, c, 0);
    if (site != -1 && W(SITE(site, 8)) != 0 && ++cnt < 999) goto retry;
    if (cnt < 999) {
        u16 bit = shl16(1, i);
        site = f_5ff1_site(o, c, bit);
        if ((UW(fl) & 0x100) && W(SITE(site, 6)) != 0) SW(SITE(site, 10), (s16)(UW(SITE(site, 10)) | bit));
        if (W(SITE(site, 14)) < 0) SW(SITE(site, 8), (s16)(UW(SITE(site, 8)) & ~shl16(1, i)));
    }
    if (W(SITE(site, 14)) < 0 && ++cnt < 999) goto restart;
    SW(PART(i, 0), site);
    if (UW(fl) & 0x200) SB(SITE(site, 2), B(SITE(site, 2)) & 0xfe);
    return cnt < 999;
}

/* ---------------------------------------------------------- portraits */
/* 1100:1214 - framed portrait of person p (DS:1CFE table) at (x, y) */
void f_1214_portrait(s16 p, s16 x, s16 y) {
    s16 bits = f_11b7_face_bits(p);
    /* GFX#27(0x1612, 0x1612): no-op on MCGA */
    f1000_0602_fill(SCREEN_VIEW, (s16)(x - 2), (s16)(y - 2), 0x36, 0x38, 7);
    f1000_0602_fill(SCREEN_VIEW, (s16)(x - 1), (s16)(y - 1), 0x34, 0x36, 0xd);
    f1000_0602_fill(SCREEN_VIEW, (s16)(x + 2), (s16)(y + 2), 0x2e, 0x2d, 5);
    s16 col = (((bits >> 2) & 3) == 3 && B(0xae2c) != 'C') ? 7 : 3;
    f1000_0602_fill(SCREEN_VIEW, (s16)(x + 3), (s16)(y + 3), 0x2c, 0x2b, col);
    f_7afe_face(bits, (s16)(x + 0xc), (s16)(y + 3));
    f_2c60_sprite((s16)(((bits & 1) ? 0x68 : 0x70) + W((u16)(p * 0x10 + 0x1d0c))), (s16)(x + 3), (s16)(y + 0x1c));
}

/* 1100:1394 - "I'm sure you recognize the head of the ... among these
 * faces": the manual check. Returns 1 if passed. The 447.01 executable in
 * the user's folder decides: its two bytes at 1100:172E are either the
 * original's JNE (the answer counts) or NOPs (any answer passes). */
static s16 f_1394_face_check(void) {
    s16 used[26], who[15];
    mgr_26_apply_block(G, F->ds + 0x24b0);
    for (int i = 0; i < 26; i++) used[i] = 0;
    s16 head = f_c169_random(0x1a);
    s16 slot = f_c169_random(0xf);
    used[head] = 1;
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 320, 200, 5);
    ds_sprintf(0x79e2, "%s", STR(0x24c1));             /* "Max, I'm sure you recognize the head of\nthe " */
    ds_strcat(0x79e2, UW((u16)(head * 2 + 0x2d76)));    /* organisation names */
    ds_strcat(0x79e2, 0x24ee);                          /* " among these faces.\n" */
    SW(0xa7b0, 1);                                      /* draw only */
    f_8f74_dialog(0x79e2, 0x10, 1);
    for (s16 i = 0; i < 15; i++) {
        s16 t;
        if (i == slot) t = head;
        else {
            do t = f_c169_random(0x1a); while (used[t]);
            used[t] = 1;
        }
        f_1214_portrait(t, (s16)((i % 5) * 64 + 4), (s16)((i / 5) * 60 + 0x18));
        who[i] = t;
    }
    (void)who;
    s16 col = 2, row = 1, sel = 7, done = 0;
    do {
        if (W(0x8092)) f_984c_frame((s16)((sel % 5) * 64 + 1), (s16)((sel / 5) * 60 + 0x15), 0x37, 0x39, 0);
        else mgr_03_recolor(G, SCREEN_VIEW, (s16)((sel % 5) * 64 + 3), (s16)((sel / 5) * 60 + 0x17), 0x36, 0x38, 0, 0xd);
        if (misc0_no_key() != 0) f_c082_delay(0xf);
        s16 jx, jy;
        s16 key = f_9bc2_direction(&jx, &jy);           /* the joystick's direction (-1: none) */
        if ((B(0x8090) & 0x10) && f_9c3e_button(0)) key = 0x0d;
        if (key == -1 && misc0_no_key() == 0) key = f_99b8_get_key();
        if (key != -1) {
            switch ((u16)key) {
            case 0x0d: case 0x1b: case 0x20: done = 1; break;
            case 0x4900: case 2: col++; row--; break;
            case 0x4800: case 1: row--; break;
            case 0x4700: case 8: col--; row--; break;
            case 0x4b00: case 7: col--; break;
            case 0x4d00: case 3: col++; break;
            case 0x4f00: case 6: col--; row++; break;
            case 0x5000: case 5: row++; break;
            case 0x5100: case 4: col++; row++; break;
            }
            col = f_c182_clamp(col, 0, 4);
            row = f_c182_clamp(row, 0, 2);
            sel = (s16)(5 * row + col);
        }
        if (W(0x8092)) f_984c_frame((s16)((sel % 5) * 64 + 1), (s16)((sel / 5) * 60 + 0x15), 0x37, 0x39, 0xf);
        else mgr_03_recolor(G, SCREEN_VIEW, (s16)((sel % 5) * 64 + 3), (s16)((sel / 5) * 60 + 0x17), 0x36, 0x38, 0xd, 0);
        f_c082_delay(0xf);
    } while (!done);
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 320, 200, 5);
    mgr_26_apply_block(G, F->ds + 0x1652);
    if (F->face_check_patched) return 1;
    return sel == slot ? 1 : 0;
}

/* ---------------------------------------------------------- briefing */
/* 1100:499E - what the CIA knows, then cleared or not */
static void f_499e_case_briefing(s16 world) {
    ds_sprintf(0x79e2, "%s", STR(0x301c));             /* "We have indications that " */
    ds_strcat(0x79e2, 0x3036);
    if (world == 0) ds_strcat(0x79e2, 0x3063);          /* "Europe." */
    else if (world == 1) ds_strcat(0x79e2, 0x306b);     /* "Africa/Middle East." */
    else if (world == 2) ds_strcat(0x79e2, 0x307f);     /* "Central America." */
    if (W(0x7de6) < 2) {
        s16 o = W(SITE(W(PART(f_c169_random(W(0x9fa2)), 0)), 0));
        ds_strcat(0x79e2, 0x3090);                      /* " The " */
        ds_strcat(0x79e2, ORG(o, 6));
        ds_strcat(0x79e2, 0x3096);                      /* " is known to be involved." */
        SB(ORG(o, 0x20), B(ORG(o, 0x20)) | 1);
    }
    f_8060_wrap(0x28);
    f_8f74_dialog(0x79e2, 8, 0x95);
    ds_sprintf(0x79e2, "%s", STR(0x30b0));             /* "Your mission is to prevent ..." */
    ds_strcat(0x79e2, 0x30eb);
    if (W(0x7de6) != 0) ds_strcat(0x79e2, 0x3123);      /* double agents */
    f_173c_clear_text_area();
    f_8060_wrap(0x28);
    f_8f74_dialog(0x79e2, 8, 0x95);
    if ((W(0x7e08) == 0 || !(B(0x8090) & 0x80)) && f_1394_face_check() == 0) {
        SW(0xb30e, 4);                                  /* FUN_AC01(0, 4) */
        ds_sprintf(0x79e2, "%s", STR(0x3171));         /* "I'm afraid you're not quite up to speed yet Max. " */
        ds_strcat(0x79e2, 0x31a3);
    } else {
        SW(0xb30e, 1);                                  /* FUN_AC01(0, 1): cleared */
        SB(0x79e2, 0);
        if (W(0x7e08) == 0) ds_strcat(0x79e2, 0x31e6); /* "OK, you're cleared. " */
        ds_strcat(0x79e2, 0x31fb);
        ds_strcat(0x79e2, 0x3236);
        SB(0x8090, B(0x8090) | 0x80);
    }
    /* GFX#27(0x15d2, 0x15d2): no-op on MCGA */
    f_98a5_advisor(0x3261, 0, 0);                       /* "briefing.pan" */
    f_8060_wrap(0x28);
    f_8f74_dialog(0x79e2, 8, 0x95);
}

/* ---------------------------------------------------------- 0906 */
/* 1100:0906 - the next phase of the plot; briefs only at the start of a
 * plot (DS:AE32 clear) */
void f_0906_next_phase(void) {
    s16 r;
    s16 plot = W(0x7df2);                               /* bp-4: read once, also after FUN_0734 */
    for (;;) {
        s16 cnt = 0, ok;
        for (;;) {
            r = f_c169_random(6);
            u16 row = (u16)(0x4a * plot + 0x1eb8 + 2 * r);
            ok = ((UW(0x7df4) & shl16(1, r)) == 0 && W(row) != -1) ? 1 : 0;
            if (W((u16)(row + 2)) == -1) {
                u16 m = (u16)(0xff >> (8 - r));
                if ((m & UW(0x7df4)) != m) ok = 0;
            }
            if (r == W(0x7e00) && ++cnt < 99) ok = 0;
            if (!ok && ++cnt < 999) continue;
            break;
        }
        if (cnt < 999) break;
        f_0734_first_briefing();
    }
    SW(0x7e00, r);
    SW(0x7e02, W((u16)(0x4a * plot + 0x1eb8 + 2 * r)));
    if (r < 7) {
        u16 di = (u16)(r * 4 + 0x4a * plot);
        ds_sprintf(0x7e1c, "%s", STR(UW((u16)(di + 0x1ec8))));
        ds_sprintf(0x7e44, "%s", STR(UW((u16)(di + 0x1eca))));
    } else {
        ds_sprintf(0x7e1c, "%s", STR(0x235c));         /* "Max Remington's apartment" */
        ds_sprintf(0x7e44, "%s", STR(0x2376));         /* "a mattress full of cash" */
    }
    ds_sprintf(0x28c0, "%s", STR(((shl16(1, r) & 3) | UW(0x7df4)) == 3 ? 0x238e : 0x2396));
    SB(0x28c3, (u8)(W(0x7df2) / 10 + '0'));
    SB(0x28c4, (u8)(W(0x7df2) % 10 + '0'));
    SB(0x28c5, (u8)(r + '0'));
    if (W(0xae32) == 0 || r == 7) {
        SW(0xb30e, 4);
        /* GFX#27(0x15d2, 0x15d2): no-op on MCGA */
        f_98a5_advisor(0x239e, 0, 0);                   /* "briefing.pan" */
        s16 t;
        do {
            SB(0x79e2, 0);
            t = f_74f0_read_text(0x23ab, 0x28c0);       /* "plot.txt" */
            if (t != 0) {
                f_8060_wrap(0x28);
                f_8f74_dialog(0x79e2, 8, 0x95);
                f_173c_clear_text_area();
            }
            SB(0x28c6, (u8)(B(0x28c6) + 1));
        } while (t != 0);
    }
    SW(0xae78, 0); SW(0x96d6, 0); SW(0xae7a, 0); SW(0x96d0, 0);
    SW(0x96d2, 0); SW(0x7df0, 0); SW(0x96ca, 0);
}

/* ---------------------------------------------------------- 3F4C */
/* 1100:3F4C - generate the case: where the organisations work, the
 * participants and their sites, the red herrings */
void f_3f4c_generate(void) {
    SW(0xae36, 1);
    SW(0xb374, 1);
    SW(0x9f8c, 0);
    SW(0x9e90, W(0x7e02));                              /* DS:9E90 crime */
    s16 world = W(0x7e04);
    f_4b82_load_crime(W(0x9e90));
    f_4c2c_load_world(world);
    for (s16 i = 0; i < 0x50; i++) SW((u16)(i * 12 + 0x118a), -1);
    for (s16 i = 0; i < 0x10; i++) { SW((u16)(i * 2 + 0xae58), 2); SW((u16)(i * 2 + 0xae38), 2); }
    SW(0x9fa0, 0);                                      /* DS:9FA0 double agents */
    for (s16 i = 0; i < W(0x7de6); i++) SW(0x9fa0, (s16)(UW(0x9fa0) | shl16(1, f_c169_random(0x10))));
    SB(0x9fa0, B(0x9fa0) & 0xfd);
    for (;;) {
        for (s16 i = 0; i < 0x40; i++) {
            SW(SITE(i, 0), -1); SW(SITE(i, 2), 0); SW(SITE(i, 6), 0); SW(SITE(i, 14), 0);
        }
        SW(0x84b6, 0x40);
        SW(0x96d2, 99);
        SW(0xb07e, -1);
        s16 cnt = 0;
        { s16 k = -1; do k++; while (B((u16)(k * 0x2c + 0x8bca)) != 0xff); }
        do {                                            /* DS:ABF6 an organisation based near the CIA */
            SW(0xabf6, (s16)(f_c169_random(0xf) + 1));
            s16 d = f_8327_distance(UW(0xa7fc), UW(ORG(W(0xabf6), 0x1a)));
            if (d <= 10 && W(0xabf6) != 1) break;
        } while (++cnt < 999);
        do {                                            /* DS:9E94 */
            SW(0x9e94, (s16)(f_c169_random(0xf) + 1));
            s16 d1 = f_8327_distance(UW(0xa7fc), UW(ORG(W(0x9e94), 0x1a)));
            s16 d2 = f_8327_distance(UW(ORG(W(0x7df8), 0x1a)), UW(ORG(W(0x9e94), 0x1a)));
            if (d1 >= 8 && d2 <= 8 && (B(ORG(W(0x9e94), 0x1a)) & 0xf) > 4) break;
        } while (++cnt < 999);
        do {                                            /* DS:9E98 */
            SW(0x9e98, (s16)(f_c169_random(0xf) + 1));
            s16 d = f_8327_distance(UW(ORG(W(0x9e94), 0x1a)), UW(ORG(W(0x9e98), 0x1a)));
            if (d <= 8 && (B(ORG(W(0x9e98), 0x1a)) & 0xf) > 4) break;
        } while (++cnt < 999);
        do {                                            /* DS:96DA */
            SW(0x96da, f_c169_random(0x10));
            s16 d = f_8327_distance(UW(0xa7fc), UW(CITY(W(0x96da), 0x18)));
            if (d >= 8 && f_8467_presence(W(0x96da), W(0x9e94)) != 0 && W(0x7dfa) != W(0x96da)) break;
        } while (++cnt < 999);
        do {                                            /* DS:96DC */
            SW(0x96dc, f_c169_random(0x10));
            s16 d = f_8327_distance(UW(CITY(W(0x96da), 0x18)), UW(CITY(W(0x96dc), 0x18)));
            if (d <= 12 && f_8467_presence(W(0x96dc), W(0x9e98)) != 0 && W(0x7dfa) != W(0x96dc)) break;
        } while (++cnt < 999);
        do {                                            /* DS:AC1E */
            SW(0xac1e, f_c169_random(0x10));
            s16 d = f_8327_distance(UW(0xa7fc), UW(CITY(W(0xac1e), 0x18)));
            if (d <= 10 && f_8467_presence(W(0xac1e), W(0xabf6)) != 0) break;
        } while (++cnt < 999);
        if (cnt >= 999) continue;
        for (s16 o = 0; o < 0x10; o++) {                /* move bases east of x = 8 a little */
            u16 loc = ORG(o, 0x1a);
            if ((B(loc) & 0xf) >= 8) {
                s16 lo = f_c182_clamp((s16)(f_c169_random(5) + (W(loc) & 0xf) - 2), 0, 0xf);
                s16 r = f_c169_random(5);
                s16 hi = f_c182_clamp((s16)(W(loc) / 16 + r - 2), 0, 0xf);
                SW(loc, (s16)(hi * 16 + lo));
            }
        }
        for (s16 i = 0; i < W(0x9fa2); i++) cnt = (s16)(cnt + (f_46df_place(i) ? 0 : 999));
        if (cnt >= 999) continue;
        break;
    }
    f_46b5_reset_events();
    f_499e_case_briefing(world);
    for (s16 o = 0; o < 0x10; o++) SW(ORG(o, 0x20), 0);
    for (s16 o = 0; o < 0x10; o++) {                    /* cities near each organisation */
        s16 best = 999, second = -1, first = -1;
        for (s16 c = 0; c < 0x10; c++) {
            s16 near = f_82b3_near(1, o, c);
            s16 s = f_8467_presence(c, o);
            if (s != 0) {
                s16 d = f_8327_distance(UW(CITY(c, 0x18)), UW(ORG(o, 0x1a)));
                if (d < best) { best = d; second = first; first = c; }
            }
            if (near != 0 || o == 0) {
                f_60f5_link(o, c, 4);
                SW(CITY(c, 0x1c), (s16)(UW(CITY(c, 0x1c)) | shl16(1, o)));
                SB(ORG(o, 0x20), B(ORG(o, 0x20)) | 1);
                best = -1;
            }
        }
        if (first != -1) { f_60f5_link(o, first, 4); SW(CITY(first, 0x1c), (s16)(UW(CITY(first, 0x1c)) | shl16(1, o))); }
        if (second != -1) { f_60f5_link(o, second, 4); SW(CITY(second, 0x1c), (s16)(UW(CITY(second, 0x1c)) | shl16(1, o))); }
    }
    for (s16 c = 0; c < 0x10; c++) {                    /* and organisations for each city */
        s16 n = 0, best = 999, second = -1, first = -1;
        for (s16 o = 4; o < 0x10; o++) {
            s16 near = f_82b3_near(1, o, c);
            s16 s = f_8467_presence(c, o);
            if (s != 0) {
                s16 d = f_8327_distance(UW(CITY(c, 0x18)), UW(ORG(o, 0x1a)));
                if (d < best) { best = d; second = first; first = o; }
            }
            if (near != 0) n++;
        }
        if (n < 2 && first != -1) { f_60f5_link(first, c, 4); SW(CITY(c, 0x1c), (s16)(UW(CITY(c, 0x1c)) | shl16(1, first))); }
        if (n < 3 && second != -1) { f_60f5_link(second, c, 4); SW(CITY(c, 0x1c), (s16)(UW(CITY(c, 0x1c)) | shl16(1, second))); }
    }
    for (s16 i = W(0x9fa2); i < W(0x7de6) * 4 + W(0x9fa2); i++) {   /* red herrings */
        s16 o, c;
        for (;;) {
            do o = (s16)(f_c169_random(0xc) + 4); while (o == W(0x7df8));
            do c = f_c169_random(0x10); while (f_8467_presence(c, o) == 0);
            if (f_5ff1_site(o, c, 0) == -1) break;
        }
        SW(PART(i, 0), f_5ff1_site(o, c, 0x8000));
        ds_sprintf(PART(i, 4), "%s", STR(0x3010));      /* "Red Herring" */
        SW(PART(i, 2), (s16)(f_c169_random(4) + 3));
        s16 ok;
        do {
            SW(PART(i, 0x24), f_c169_random(0x7fff));
            ok = 1;
            for (s16 j = 0; j < i; j++)
                if ((B(PART(j, 0x24)) & 0x7e) == (B(PART(i, 0x24)) & 0x7e)) ok = 0;
        } while (!ok);
        SW(PART(i, 0x26), 0);
        SW(PART(i, 0x28), 0);
        SW((u16)(i * 6 + 0xad6c), (s16)(f_c169_random((s16)(W(0x9e88) / 2)) + 4));
        SW((u16)(i * 6 + 0xad6e), 0);
        SW(PART(i, 0x2a), f_c169_random(7));
        SW(PART(i, 0x2c), f_c169_random(7));
    }
    SW(0x9fa2, (s16)(W(0x9fa2) + W(0x7de6) * 4));
}

/* ---------------------------------------------------------- A2F6 */
/* What FUN_A2F6 and FUN_A6DD move: words of the shared block, then
 * regions of the data segment (counts: -1 participants x 0x30, -2
 * participants x 6, -3 events x 0x2C). */
const StateField STATE_FIELDS[STATE_NFIELDS] = {
    {0x20, 0xae36}, {0x22, 0xb374}, {0x24, 0x8090}, {0x26, 0x9e90}, {0x28, 0x9e94}, {0x2a, 0x9e98},
    {0x2c, 0x96da}, {0x2e, 0x96dc}, {0x30, 0x7df0}, {0x32, 0x84b6}, {0x34, 0x96d0}, {0x36, 0x96d2},
    {0x38, 0xb07e}, {0x3a, 0x7de6}, {0x3c, 0x9e8a}, {0x3e, 0x9fa2}, {0x40, 0x9e88}, {0x42, 0x1548},
    {0x46, 0x96ca}, {0x4a, 0x9fa0}, {0x4c, 0xae78}, {0x4e, 0xa7b2}, {0x52, 0x9f8c},
};
const StatePart STATE_PARTS[STATE_NPARTS] = {
    {0x7df2, 0x28e}, {0x9fa6, -1}, {0xad6c, -2}, {0x8bca, -3}, {0x8294, 0x220}, {0xa7be, 0x240},
    {0x188, 0x400}, {0x588, 0xc00}, {0x1188, 0x3c0}, {0x84b8, 0x700}, {0xac20, 0x48}, {0xae38, 0x40},
};
u16 state_part_len(int i) {
    s16 n = STATE_PARTS[i].n;
    return n == -1 ? (u16)(W(K(0x9fa2)) * 0x30) : n == -2 ? (u16)(W(K(0x9fa2)) * 6)
         : n == -3 ? (u16)(W(K(0x9e88)) * 0x2c) : (u16)n;
}

/* 1100:A2F6 - hand the state to the next program. For "env.sve" it is not
 * a file: everything goes into COVERT.EXE's memory right after the shared
 * block, which the next program reads (machine env). Other names (saved
 * games) are written as files with the same layout. */
void f_a2f6_save_state(u16 name) {
    u8 *env = F->mc->env;
    SW(K(0x7e0a), W(K(0x7df0)));
    for (int i = 0; i < STATE_NFIELDS; i++) memcpy(env + STATE_FIELDS[i].off, F->ds + K(STATE_FIELDS[i].var), 2);
    s16 gfx = (s16)(s8)B(K(0xae2c));
    memcpy(env + 0x44, &gfx, 2);
    int h = -1;
    if (strcmp(STR(name), STR(K(0x4a30))) == 0) {          /* "env.sve" */
        SW(K(0x5e0c), 0x400);
    } else {
        h = msc_open(STR(name), 0x8301);
        SW(K(0x5e0e), (s16)h);
        msc_write(h, env + 0x10, 0x3f0);
        ds_sprintf(K(0x7e0c), "%s", STR(CITY(W(K(0xae36)), 0)));
        SW(K(0x5e0c), 0);
    }
    for (int i = 0; i < STATE_NPARTS; i++) {                /* FUN_A62B */
        u16 n = state_part_len(i);
        if (W(K(0x5e0c)) != 0) {
            u16 at = UW(K(0x5e0c));
            SW(K(0x5df8), (s16)(0x4c0 + at));                  /* far pointer DS:5DF8, offset part */
            if ((size_t)at + n <= ENV_SIZE) memcpy(env + at, F->ds + K(STATE_PARTS[i].off), n);
            SW(K(0x5e0c), (s16)(at + n));
        } else {
            msc_write(h, F->ds + K(STATE_PARTS[i].off), n);
        }
    }
    if (W(K(0x5e0c)) == 0) msc_close(h);
}

/* ------------------------------------------------- names and texts */
/* 1100:8562 - "First Last" of site s's person, by the nationality of the
 * organisation (+22) and the identity bits (+2), appended to DS:79E2 */
void f_8562_name(s16 s) {
    s16 id = W(SITE(s, 2));
    s16 nat = (s8)B(ORG(W(SITE(s, 0)), 0x22));
    ds_strcat(K(0x79e2), UW((u16)(K(0x4526) + ((id & 1) << 7) + 2 * (2 * nat + ((id >> 1) & 0xf)))));
    ds_strcat(K(0x79e2), K(0x4523));                     /* " " */
    ds_strcat(K(0x79e2), UW((u16)(K(0x4626) + 2 * (2 * nat + ((id >> 5) & 0xf)))));
}

/* 1100:851A - the name if the CIA knows it, else "Agent X" */
void f_851a_name(s16 s) {
    if (B(SITE(s, 6)) & 2) {
        f_8562_name(s);
    } else {
        ds_strcat(K(0x79e2), K(0x4013));                 /* "Agent A" */
        size_t n = strlen(STR(K(0x79e2)));
        SB((u16)(K(0x79e2) - 1 + n), (u8)(s % 0x1a + 'A'));
    }
}

/* 1100:80E4 - DS:79E2 as a paragraph of at most cols*8 pixels a line from
 * (x, y), down to y = 0xC0; returns the next line's y */
s16 f_80e4_text(s16 cols, s16 x, s16 y, s16 colour) {
    u16 t = K(0x79e2);
    s16 brk = 0, start = 0, w = 0;
    for (s16 i = 0; i < (s16)strlen(STR(t)); i++) {
        u8 c = B((u16)(t + i));
        w = (s16)(w + mgr_04_char_advance(G, SCREEN_VIEW->font, (s16)(s8)c));
        if (c == ' ' || c == '\n') brk = i;
        if (c == '\n' || cols * 8 < w) {
            u8 save = B((u16)(t + brk));
            SB((u16)(t + brk), 0);
            f_c059_text_transparent(STR((u16)(t + start)), x, y, colour);
            SB((u16)(t + brk), save);
            y = (s16)(y + 8);
            w = 0;
            start = (s16)(brk + 1);
            i = brk;
            if (y >= 0xc0) break;
        }
    }
    if (w > 0 && y < 0xc0) {
        f_c059_text_transparent(STR((u16)(t + start)), x, y, colour);
        y = (s16)(y + 8);
    }
    return y;
}

/* 1100:7C67 - a framed face, as photographed */
void f_7c67_face_card(u16 bits, s16 x, s16 y) {
    CaView *v = SCREEN_VIEW;
    /* GFX#27: EGA palette */
    f1000_0602_fill(v, (s16)(x - 2), (s16)(y - 2), 0x36, 0x38, 7);
    f1000_0602_fill(v, (s16)(x - 1), (s16)(y - 1), 0x34, 0x36, 0xf);
    f1000_0602_fill(v, (s16)(x + 2), (s16)(y + 2), 0x2e, 0x2d, 0);
    f1000_0602_fill(v, (s16)(x + 3), (s16)(y + 3), 0x2c, 0x2b, (((bits >> 2) & 3) == 3 && B(K(0xae2c)) != 'C') ? 7 : 3);
    f_7afe_face((s16)bits, (s16)(x + 0xd), (s16)(y + 3));
    if (B(K(0xae2c)) != 'C') {                           /* a photo: shades of grey */
        static const u8 rc[8][2] = { {8, 5}, {0xc, 7}, {0xe, 0xf}, {6, 8}, {4, 8}, {1, 8}, {10, 7}, {9, 7} };
        for (int k = 0; k < 8; k++) mgr_03_recolor(G, v, x, y, 0x32, 0x32, rc[k][0], rc[k][1]);
    }
    f_2c60_sprite((s16)(((bits & 1) ? 0x68 : 0x70) + (bits & 3)), (s16)(x + 3), (s16)(y + 0x1c));
}
