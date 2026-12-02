/* FINAL.EXE after a case (GAME.EXE hands back with state 9): the chief's
 * chronology of the plot, the summary and score, promotion, the Hall of
 * Fame, retirement, and what next. FINAL's own code: FINAL offsets. */
#include "final_int.h"
#include <stdio.h>

#define LOG(r, f) ((u16)(0xe * (r) + 0x84b8 + (f)))    /* activity log, 0x0E bytes (DS:96CA) */
#define ITEM(k, f) ((u16)(0x12 * (k) + 0xac20 + (f)))  /* the plan's items: name, +0x10 icon, +0x11 holder */
#define CGA (W(0x8092) != 0)

/* 1100:2D63 - at the end everything comes out: every person's face and
 * name, who took part (roles), every report, every event */
static void f_2d63_reveal_all(void) {
    for (s16 s = 0; s < W(0x84b6); s++) if (W(SITE(s, 2)) != 0) SW(SITE(s, 6), -1);
    for (s16 p = 0; p < W(0x9fa2); p++) {
        SB(PART(p, 0x27), B(PART(p, 0x27)) | 0x80);
        u16 a = SITE(W(PART(p, 0)), 0xa);
        SW(a, (s16)(UW(a) | shl16(1, p & 0xff)));
    }
    for (s16 r = 0; r < W(0x96ca); r++) SB(LOG(r, 6), B(LOG(r, 6)) | 0xf);
    for (s16 e = 0; e < W(0x9e88); e++) SB(EVT(e, 0x27), B(EVT(e, 0x27)) | 0x80);
}

/* 1100:2C94 - "00:00 AM Jun 00" for time t (minutes); the month is the
 * number of cases (DS:7E08) */
static u16 f_2c94_time_text(s16 t) {
    s16 mm = (s16)(t % 60);
    SW(0x9bea, mm);
    SB(0x2a0d, (u8)(mm / 10 + '0'));
    SB(0x2a0e, (u8)(W(0x9bea) % 10 + '0'));
    s16 hours = (s16)(t / 60);
    SW(0x9e82, (s16)(hours % 24));
    s16 h12 = (s16)((W(0x9e82) + 11) % 12 + 1);
    SB(0x2a0a, (u8)(h12 / 10 + '0'));
    SB(0x2a0b, (u8)(h12 % 10 + '0'));
    SB(0x2a10, W(0x9e82) > 11 ? 'P' : 'A');
    ds_strcpy(0x2a13, UW((u16)(0x367c + 2 * (W(0x7e08) % 12))));  /* the month ends the text */
    ds_strcat(0x2a0a, 0x2a05);                                     /* " 10": the day's place */
    SW(0x7dea, (s16)(hours / 24 + 1));
    SB(0x2a17, (u8)(W(0x7dea) / 10 + '0'));
    SB(0x2a18, (u8)(W(0x7dea) % 10 + '0'));
    return 0x2a0a;
}

/* ------------------------------------------------- the chronology */
/* the participants' panels: four a row, 0x50 x 0x34 */
static s16 panel_x(s16 p) { return (s16)(p % 4 * 0x50); }
static s16 panel_y(s16 p) { return (s16)(p / 4 * 0x34); }

/* 1100:3A22 - cut DS:79E2 to w pixels */
static void f_3a22_fit(s16 w) {
    while (f_8b3b_text_width(STR(0x79e2)) > w) SB((u16)(0x79e1 + strlen(STR(0x79e2))), 0);
}

/* 1100:27CC - participant p's role under the panel at (x, y), on two
 * lines if it has two words */
static void f_27cc_role(s16 x, s16 y, s16 p) {
    ds_strcpy(0x79e2, PART(p, 4));
    char *sp = strstr(STR(0x79e2), STR(0x2a03));         /* " " */
    void (*text)(const char *, s16, s16, s16) = CGA ? f_c038_text : f_c059_text_transparent;
    if (!sp) {
        text(STR(0x79e2), (s16)(x + 2), (s16)(y + 2), 5);
    } else {
        *sp = 0;
        text(STR(0x79e2), (s16)(x + 2), (s16)(y + 2), 5);
        text(sp + 1, (s16)(x + 2), (s16)(y + 0xa), 5);
    }
}

/* 1100:2703 - participant p's panel: face, the hat or hair sprite, role */
static void f_2703_panel(s16 p) {
    s16 x = panel_x(p), y = panel_y(p);
    f1000_0602_fill(SCREEN_VIEW, (s16)(x + 1), (s16)(y + 1), 0x4e, 0x32, CGA ? 3 : 1);
    s16 id = W(SITE(W(PART(p, 0)), 2));
    f_7afe_face(id, (s16)(x + 0x2d), (s16)(y + 8));
    f_2c60_sprite((s16)(((id & 1) ? 0x68 : 0x70) + (id & 3)), (s16)(x + 0x23), (s16)(y + 0x21));
    f_27cc_role(x, y, p);
}

/* 1100:28DE - light up participant p's panel */
static void f_28de_light(s16 p) {
    if (!CGA) mgr_03_recolor(G, SCREEN_VIEW, (s16)(panel_x(p) + 1), (s16)(panel_y(p) + 1), 0x4e, 0x32, 1, 9);
}

/* 1100:28A8 - light up the panels of site s's participants */
static void f_28a8_light_site(s16 s) {
    for (s16 p = 0; p < W(0xb30c); p++) if (W(PART(p, 0)) == s) f_28de_light(p);
}

/* 1100:2941 - the icons of the items site s's participants hold */
static void f_2941_items(s16 s) {
    if (s == -1) return;
    for (s16 p = 0; p < W(0xb30c); p++) {
        if (W(PART(p, 0)) != s) continue;
        s16 x = panel_x(p), y = panel_y(p);
        u8 bg = mgr_12_get_pixel(G, 0, (s16)(x + 1), (s16)(y + 0x12));
        f1000_0602_fill(SCREEN_VIEW, (s16)(x + 1), (s16)(y + 0x13), 0x10, 0x20, bg);
        for (s16 k = 0; k < 4; k++) {
            if ((s8)B(ITEM(k, 0x11)) != s) continue;
            mgr_19_copy_rect(G, VIEWP(0x28be), (s16)((s8)B(ITEM(k, 0x10)) << 4), 0, 0x10, 0x10,
                             SCREEN_VIEW, (s16)(x + 1), (s16)(y + 0x23));
            y = (s16)(y - 0x10);
        }
    }
}

/* 1100:2A30 - bars over the panels of site s's participants: arrested */
static void f_2a30_bars(s16 s) {
    CaView *sv = SCREEN_VIEW;
    for (s16 p = 0; p < W(0xb30c); p++) {
        if (W(PART(p, 0)) != s) continue;
        s16 x = panel_x(p), y = panel_y(p);
        f1000_0602_fill(sv, x, y, 0x50, 0xb, 7);
        f1000_0602_fill(sv, x, (s16)(y + 0xa), 0x18, 0x2a, 7);
        f1000_0602_fill(sv, (s16)(x + 0x48), (s16)(y + 0xa), 8, 0x2a, 7);
        f1000_0602_fill(sv, x, (s16)(y + 0x28), 0x50, 0xc, 7);
        f_c018_line((s16)(x + 0x18), (s16)(y + 0x27), (s16)(x + 0x47), (s16)(y + 0x27), 8);
        for (s16 i = 0x18; i < 0x48; i = (s16)(i + 6)) {
            f_c018_line((s16)(x + i), (s16)(y + 0xb), (s16)(x + i), (s16)(y + 0x27), 7);
            f_c018_line((s16)(x + i + 1), (s16)(y + 0xb), (s16)(x + i + 1), (s16)(y + 0x27), 0);
        }
        f_27cc_role(x, y, p);
    }
}

/* 1100:2B92 - site s's participants as silhouettes (not identified) */
static void f_2b92_silhouette(s16 s) {
    for (s16 p = 0; p < W(0xb30c); p++) {
        if (W(PART(p, 0)) != s) continue;
        for (s16 c = 2; c < 0x10; c++)
            mgr_03_recolor(G, SCREEN_VIEW, (s16)(panel_x(p) + 1), (s16)(panel_y(p) + 9), 0x4e, 0x2a, (u8)c, 0);
    }
}

/* 1100:2C2A - draw the panels of site s's participants again */
static void f_2c2a_redraw(s16 s) {
    for (s16 p = 0; p < W(0xb30c); p++) if (W(PART(p, 0)) == s) f_2703_panel(p);
}

/* 1100:1DA2 - the chronology: the participants' panels above, and every
 * report of the case in turn below, the panels changing with it */
static void f_1da2_chronology(void) {
    CaView *sv = SCREEN_VIEW;
    /* GFX#27(0x1612, 0x1612) */
    f1000_0602_fill(sv, 0, 0, 0x140, 0x68, 7);
    sv->bg = 1;
    for (s16 p = 0; p < W(0xb30c); p++) f_2703_panel(p);
    f_2b92_silhouette(0);
    if (!CGA) mgr_03_recolor(G, sv, 0, 0, 0x140, 0x68, 9, 7);
    f1000_0602_fill(sv, 0, 0x68, 0x140, 0x60, 1);
    sv->bg = 9;
    for (s16 k = 0; k < 4; k++) SB(ITEM(k, 0x11), 0xff);
    for (s16 r = 0; r < W(0x96ca); r++) {
        if (W(LOG(r, 0)) == -1) continue;
        s16 arg = W(LOG(r, 4));
        s16 wait = 0;                                    /* 1: no key, -1: key, text drawn already; 0: draw and key */
        f1000_0602_fill(sv, 8, 0x70, 0x130, 0x50, CGA ? 0 : 9);
        if (!CGA) mgr_03_recolor(G, sv, 0, 0, 0x140, 0x68, 9, 1);
        f_8bf1_text_centered(STR((u16)(f_2c94_time_text(W(LOG(r, 2))) + 9)), 0xa0, 0x72, 7);   /* "Jan 01" */
        s16 type = W(LOG(r, 0));
        bool items = false;
        switch ((u16)type) {
        case 0: {                                        /* a message or a meeting (arg: the event) */
            s16 e = arg;
            if (W(LOG(r, 6)) == 0) { wait = 1; break; }
            if ((UW(EVT(e, 0x26)) & 0x100) && e >= 0) { wait = 1; items = true; break; }
            SB(0x79e2, 0);
            s16 s = (s8)B(LOG(r, 0xa));
            f_851a_name(s);
            if (e >= 0) {
                ds_strcat(0x79e2, 0x28c9);               /* " (" */
                ds_strcat(0x79e2, (u16)(0x30 * (s8)B(EVT(e, 0)) + 0x9faa));
                ds_strcat(0x79e2, 0x28cc);               /* ") " */
                f_28de_light((s8)B(EVT(e, 0)));
            } else {
                f_28a8_light_site(s);
                ds_strcat(0x79e2, 0x28cf);               /* " " */
            }
            if (s != 0) {
                ds_strcat(0x79e2, ORG(W(SITE(s, 0)), 6));
                ds_strcat(0x79e2, 0x28d1);               /* "/" */
                ds_strcat(0x79e2, CITY(W(SITE(s, 4)), 0));
            }
            f_3a22_fit(0x12c);
            f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x7c, 0xf);
            if (e < 0) {                                 /* a message of the enemy's own */
                ds_strcpy(0x79e2, 0x28d3);               /* " sent message to " */
                s16 o = (s8)B(LOG(r, 0xc));
                f_851a_name(o);
                f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x84, 0xf);
                f_c018_line(0x14, 0x96, 0x12b, 0x96, 7);
                ds_strcpy(0x79e2, 0x28e5);               /* "^" */
                f_7992_event_text(e);
                ds_strcat(0x79e2, 0x28e7);               /* "^" */
                f_80e4_text(0x23, 0x14, 0x98, 0xe);
                f_28a8_light_site(o);
            } else {
                ds_strcpy(0x79e2, 0x28e9);               /* "" */
                ds_strcat(0x79e2, EVT(e, 6));
                u16 k = UW(EVT(e, 0x26));
                if (k & 0x200) ds_strcpy(0x79e2, 0x28ea);    /* "sent message to" */
                if (k & 0x400) ds_strcpy(0x79e2, 0x28fa);    /* "sent package to" */
                f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x84, 0xf);
                if (UW(EVT(e, 0x26)) & 0xf00) {          /* with someone else */
                    ds_strcpy(0x79e2, 0x290a);           /* "" */
                    s16 o = (s8)B(LOG(r, 0xc));
                    f_851a_name(o);
                    ds_strcat(0x79e2, 0x290b);           /* " (" */
                    ds_strcat(0x79e2, (u16)(0x30 * B(EVT(e, 0x26)) + 0x9faa));
                    ds_strcat(0x79e2, 0x290e);           /* ") " */
                    if (o != 0) {
                        ds_strcat(0x79e2, ORG(W(SITE(o, 0)), 6));
                        ds_strcat(0x79e2, 0x2911);       /* "/" */
                        ds_strcat(0x79e2, CITY(W(SITE(o, 4)), 0));
                    }
                    f_3a22_fit(0x12c);
                    f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x8c, 0xf);
                    f_28de_light(B(EVT(e, 0x26)));
                    f_c018_line(0x14, 0x96, 0x12b, 0x96, 7);
                    if (!(k & 0x400)) {
                        ds_strcpy(0x79e2, 0x2913);       /* "^" */
                        f_7992_event_text(e);
                        ds_strcat(0x79e2, 0x2915);       /* "^" */
                        f_80e4_text(0x23, 0xc, 0x98, 0xe);
                    }
                }
            }
            wait = -1;
            items = true;
            break;
        }
        case 1:                                          /* someone left a city (arg: site << 8 | city) */
            ds_strcpy(0x79e2, 0x292a);                   /* "" */
            f_851a_name((s16)(arg >> 8));
            ds_strcat(0x79e2, 0x292b);                   /* " left " */
            ds_strcat(0x79e2, CITY(arg & 0xff, 0));
            break;
        case 4:                                          /* Max travelled */
            ds_strcpy(0x79e2, 0x2932);                   /* "You traveled to " */
            ds_strcat(0x79e2, CITY(arg, 0));
            break;
        case 5:                                          /* a break-in (arg: organisation << 8 | city) */
            ds_strcpy(0x79e2, 0x2943);                   /* "You broke in to " */
            ds_strcat(0x79e2, (u16)(0x24 * (arg >> 8) + 0xa7c4));
            ds_strcat(0x79e2, 0x2954);                   /* "/" */
            ds_strcat(0x79e2, CITY(arg & 0xff, 0));
            break;
        case 6:                                          /* an arrest */
            ds_strcpy(0x79e2, 0x2956);                   /* "You arrested " */
            f_851a_name(arg);
            f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x90, 0xf);
            f_2a30_bars(arg);
            wait = -1;
            break;
        case 7: {                                        /* an item confiscated */
            ds_strcpy(0x79e2, 0x2964);                   /* "You confiscated " */
            ds_strcat(0x79e2, ITEM(arg, 0));
            s16 h = (s8)B(ITEM(arg, 0x11));
            SB(ITEM(arg, 0x11), 0xff);
            f_2941_items(h);
            SW(0x7dee, (s16)(UW(0x7dee) | shl16(1, arg & 0xff)));
            break;
        }
        case 8: {                                        /* someone went into hiding */
            SB(0x79e2, 0);
            f_851a_name(arg);
            ds_strcat(0x79e2, 0x2975);                   /* " went into hiding." */
            f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x8c, 0xf);
            s16 left = -1;
            for (s16 j = 0; j < W(0x9e88); j++)
                if (W(EVT(j, 2)) == 999 && W(PART((s8)B(EVT(j, 0)), 0)) == arg) { left = j; break; }
            if (left == -1) {
                ds_strcpy(0x79e2, 0x2988);               /* "Mission completed." */
            } else {
                ds_strcpy(0x79e2, 0x299b);               /* "Unable to" */
                f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x94, 0xf);
                ds_strcpy(0x79e2, 0x29a5);               /* "complete mission." */
            }
            f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x9c, 0xf);
            f_2b92_silhouette(arg);
            wait = -1;
            break;
        }
        case 9: case 0xa: case 0xd:                      /* back: out of hiding, escaped, exchanged */
            SB(0x79e2, 0);
            f_851a_name(arg);
            if (type == 9) ds_strcat(0x79e2, 0x29b7);    /* " came out of hiding." */
            if (type == 0xa) ds_strcat(0x79e2, 0x29cc);  /* " escaped from jail." */
            if (type == 0xd) ds_strcat(0x79e2, 0x29e0);  /* " released by exchange." */
            f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x90, 0xf);
            f_2c2a_redraw(arg);
            wait = -1;
            break;
        case 0xb: wait = 1; break;
        case 0xc:                                        /* turned into a double agent */
            ds_strcpy(0x79e2, 0x29f7);                   /* "You turned " */
            f_851a_name(arg);
            f_28a8_light_site(arg);
            if (!CGA) mgr_03_recolor(G, sv, 0, 0, 0x140, 0x68, 9, 2);
            break;
        default: break;                                  /* 2, 3: the last text again */
        }
        if (items) {                                     /* 1100:2272: the event's items change hands */
            s16 e = arg;
            s16 holder = W(PART((s8)B(EVT(e, 0)), 0));
            for (s16 k = 0; k < 4; k++) {
                if (UW(EVT(e, 0x28)) & shl16(1, k)) {
                    if (wait <= 0) f_5f98_wait_key();
                    f1000_0602_fill(sv, 8, 0x70, 0x130, 0x50, CGA ? 0 : 9);
                    s16 old = (s8)B(ITEM(k, 0x11));
                    SB(ITEM(k, 0x11), (u8)holder);
                    f_2941_items(old);
                    f_2941_items(holder);
                    SB(0x79e2, 0);
                    f_851a_name(holder);
                    ds_strcat(0x79e2, 0x2917);           /* " (" */
                    ds_strcat(0x79e2, (u16)(0x30 * (s8)B(EVT(e, 0)) + 0x9faa));
                    ds_strcat(0x79e2, 0x291a);           /* ") " */
                    f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x8c, 0xf);
                    ds_strcpy(0x79e2, 0x291d);           /* "now has the " */
                    ds_strcat(0x79e2, ITEM(k, 0));
                    f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x94, 0xf);
                    wait = -1;
                    SW(0x7de2, (s16)(UW(0x7de2) | shl16(1, k)));
                }
                if (UW(EVT(e, 0x28)) & shl16(0x100, k)) {    /* used up */
                    s16 h = (s8)B(ITEM(k, 0x11));
                    SB(ITEM(k, 0x11), 0xff);
                    f_2941_items(h);
                }
            }
        }
        if (wait == 0) {                                 /* 1100:2694 */
            f_3a22_fit(0x12c);
            f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x90, 0xf);
        }
        if (wait <= 0 && f_5f98_wait_key() == 0x1b) return;
    }
}

/* ---------------------------------------------- the efficiency report */
/* the next sheet of the pile: a little to the side, lower */
static void next_sheet(s16 *x, s16 *y) {
    *x = (s16)(f_c169_random(0xe) + 2);
    *y = (s16)(*y + 0xa);
    f_5f98_wait_key();
}

/* "EP:" a "/" b */
static void ep_text(s16 a, u16 sep, s16 b) {
    ds_strcpy(0x79e2, 0x2a4a);                           /* "EP:" */
    ds_strcat(0x79e2, f_e190_itoa(a, 0x5ccc, 10));
    ds_strcat(0x79e2, sep);
    ds_strcat(0x79e2, f_e190_itoa(b, 0x5ccc, 10));
}

/* 1100:2E06 - the Efficiency Report: a sheet per participant (arrested,
 * turned, or at large and how well known), per item of the plan, per
 * crime committed, the double agents left; points scored (DS:B308) of
 * the points there were (DS:9BE8). Returns the rating. DS:ABFA counts the
 * arrests; bit 7: the MasterMind caught, bit 6: a crime of weight 5. */
static s16 f_2e06_efficiency(void) {
    f_88ac_window(0x2a1a, 0xe);                          /* "Efficiency Report" */
    s16 y = 0xb, x = 8;
    /* GFX#27(0x1632, 0x1632) */
    for (s16 p = 0; p < W(0xb30c); p++) {
        f_8b80_sheet(x, y);
        ds_strcpy(0x79e2, PART(p, 4));
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x64), (s16)(y + 2), 0);
        s16 s = W(PART(p, 0));
        s16 alert = W(SITE(s, 0xe));
        if (!(UW(PART(p, 0x26)) & 0x100) || alert == -1 || alert == -3) {   /* a MasterMind at large stays hidden */
            f_7c67_face_card(UW(SITE(s, 2)), (s16)(x + 0x66), (s16)(y + 0x10));
            SB(0x79e2, 0);
            f_851a_name(s);
            ds_strcat(0x79e2, 0x2a2c);                   /* ", " */
            ds_strcat(0x79e2, UW((u16)(0x3ae0 + 2 * W(PART(p, 0x2c)))));   /* the rank */
            f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x64), (s16)(y + 0x48), 0);
            SB(0x79e2, 0);
            ds_strcat(0x79e2, ORG(W(SITE(s, 0)), 6));
            ds_strcat(0x79e2, 0x2a2f);                   /* "/" */
            ds_strcat(0x79e2, CITY(W(SITE(s, 4)), 0));
            f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x64), (s16)(y + 0x50), 0);
        }
        /* GFX#27(0x1632, 0x1632) */
        ds_strcpy(0x79e2, 0x2a31);                       /* "At Large" */
        s16 v = 0;
        if (W(SITE(s, 0xe)) == -1) {
            v = 5;
            ds_strcpy(0x79e2, 0x2a3a);                   /* "ARRESTED" */
            SW(0xabfa, (s16)(W(0xabfa) + 1));
        } else if (W(SITE(s, 0xe)) == -3) {
            v = 0xa;
            ds_strcpy(0x79e2, 0x2a43);                   /* "TURNED" */
            SW(0xabfa, (s16)(W(0xabfa) + 1));
        } else {                                         /* what was known of them before the end */
            if ((B(SITE(s, 0xc)) & 0xe) == 0xe) v++;
            if (B(SITE(s, 0xc)) & 1) v++;
        }
        if (s == 0 && v >= 5) SB(0xabfa, B(0xabfa) | 0x80);
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x18), (s16)(y + 2), 0xc);
        s16 rank = W(PART(p, 0x2c));
        v = (s16)((rank + 3) * v);
        s16 max = (s16)(5 * rank + 0xf);
        if (s == 0) { v = (s16)(v << 2); max = (s16)(max << 2); }
        ep_text(v, 0x2a4e, max);                         /* "EP:" v "/" max */
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0xf4), (s16)(y + 2), 1);
        SW(0xb308, (s16)(W(0xb308) + v));
        SW(0x9be8, (s16)(W(0x9be8) + max));
        next_sheet(&x, &y);
    }
    for (s16 k = 0; k < 4; k++) {                        /* the plan's items that turned up */
        u16 bit = shl16(1, k);
        if (!(UW(0x7de2) & bit)) continue;
        f_8b80_sheet(x, y);
        SW(0x9be8, (s16)(W(0x9be8) + 0x32));
        ds_strcpy(0x79e2, ITEM(k, 0));
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x64), (s16)(y + 2), 0);
        ds_strcpy(0x79e2, 0x2a51);                       /* "EP:0" */
        if (UW(0x7dee) & bit) {
            f_c059_text_transparent(STR(0x2a56), (s16)(x + 8), (s16)(y + 2), 0xc);   /* "CONFISCATED" */
            ds_strcpy(0x79e2, 0x2a62);                   /* "EP:50" */
            SW(0xb308, (s16)(W(0xb308) + 0x32));
        } else {
            f_c059_text_transparent(STR(0x2a68), (s16)(x + 0x18), (s16)(y + 2), 0xc);  /* "Not found" */
        }
        ds_strcat(0x79e2, 0x2a72);                       /* "/50" */
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0xf0), (s16)(y + 2), 1);
        next_sheet(&x, &y);
    }
    for (s16 r = 0; r < W(0x96ca); r++) {                /* the crimes committed */
        if (W(LOG(r, 0)) != 0) continue;
        s16 e = W(LOG(r, 4));
        s16 wt = W(EVT(e, 0x2a));
        if (wt == 0) continue;
        f_8b80_sheet(x, y);
        if (wt >= 5) SB(0xabfa, B(0xabfa) | 0x40);
        s16 max = (s16)(0x28 * W(EVT(e, 0x2a)));
        ds_strcpy(0x79e2, EVT(e, 6));
        if (!(UW(EVT(e, 0x26)) & 0x2000)) {
            ds_strcat(0x79e2, 0x2a77);                   /* " " */
            ds_strcat(0x79e2, (u16)(0x30 * (s8)B(EVT(e, 0)) + 0x9faa));
        }
        f_8bf1_text_centered(STR(0x79e2), (s16)(x + 0x97), (s16)(y + 2), 0);
        ds_strcpy(0x79e2, 0x2a79);                       /* "EP: 0/" */
        ds_strcat(0x79e2, f_e190_itoa(max, 0x5ccc, 10));
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0xf0), (s16)(y + 2), 4);
        SW(0x9be8, (s16)(W(0x9be8) + max));
        SB(0x79e2, 0);
        f_7992_event_text(e);
        f_80e4_text(0x20, (s16)(x + 8), (s16)(y + 0x10), 0xc);
        next_sheet(&x, &y);
    }
    if (!(B(0xabfa) & 0x40)) {
        f_8b80_sheet(x, y);
        f_8bf1_text_centered(STR(0x2a80), (s16)(x + 0x97), (s16)(y + 2), 0);   /* "Prevented crime" */
        f_c059_text_transparent(STR(0x2a90), (s16)(x + 0xf0), (s16)(y + 2), 1);   /* "EP:100/100" */
        SW(0xb308, (s16)(W(0xb308) + 0x64));
        SW(0x9be8, (s16)(W(0x9be8) + 0x64));
        next_sheet(&x, &y);
    }
    s16 n = 0;                                           /* double agents left in the CIA's offices */
    for (s16 c = 0; c < 0x10; c++) if (UW(0x9fa0) & shl16(1, c)) n++;
    if (n != 0) {
        f_8b80_sheet(x, y);
        ds_strcpy(0x79e2, 0x2a9c);                       /* "" */
        ds_strcat(0x79e2, f_e190_itoa(n, 0x5ccc, 10));
        ds_strcat(0x79e2, 0x2a9d);                       /* " Double Agent(s)" */
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x64), (s16)(y + 2), 0);
        ds_strcpy(0x79e2, 0x2aae);                       /* "remained undetected" */
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x64), (s16)(y + 0xa), 0);
        ds_strcpy(0x79e2, 0x2ac2);                       /* "within the CIA." */
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x64), (s16)(y + 0x12), 0);
        ds_strcpy(0x79e2, 0x2ad2);                       /* "EP:0/" */
        ds_strcat(0x79e2, f_e190_itoa((s16)(0x32 * n), 0x5ccc, 10));
        f_c059_text_transparent(STR(0x79e2), (s16)(x + 0xf0), (s16)(y + 2), 4);
        SW(0x9be8, (s16)(W(0x9be8) + 0x32 * n));
        next_sheet(&x, &y);
    }
    f_8b80_sheet(x, y);
    s16 d = (s16)(W(0x9be8) / 0x28);
    /* (the original divides by zero - a DOS run-time error - below 40 points) */
    s16 rating = d ? (s16)((s16)(0x19 * W(0xb308)) / d) : 0;
    if (rating < 0) rating = 0;
    f_c059_text_transparent(STR(0x2ad8), (s16)(x + 0x64), (s16)(y + 2), 0);   /* "Efficiency Rating" */
    ds_strcpy(0x79e2, 0x2aea);                           /* "--- " */
    ds_strcat(0x79e2, f_e190_itoa(rating, 0x5ccc, 10));
    ds_strcat(0x79e2, 0x2aef);                           /* " ---" */
    f_c059_text_transparent(STR(0x79e2), (s16)(x + 0x64), (s16)(y + 0x18), 0);
    ep_text(W(0xb308), 0x2af8, W(0x9be8));               /* "EP:" scored "/" possible */
    f_c059_text_transparent(STR(0x79e2), (s16)(x + 0xf0), (s16)(y + 2), 1);
    f_5f98_wait_key();
    return rating;
}

/* ------------------------------------------- Hall of Fame and career */
#define FAME(i, f) ((u16)(0x2c * (i) + 0xb1c0 + (f)))  /* FAME.DTA: 6 entries */

/* 1100:5164 - the case's entry in the Hall of Fame (score x difficulty),
 * shown; if the player clears the list there, the entry goes in again.
 * Slot 5 always takes it when it ranks nowhere. */
static s16 f_5164_fame_entry(s16 score) {
    s16 v = (s16)(score * (W(0x7de6) + 1));
    for (;;) {
        s16 i = 0;
        for (; i < 6; i++) if (W(FAME(i, 0)) < v || i == 5) break;
        if (i == 6) return -1;
        for (s16 j = 5; j > i; j--) memmove(F->ds + FAME(j, 0), F->ds + FAME(j - 1, 0), 0x2c);
        SW(FAME(i, 0), v);
        ds_strcpy(FAME(i, 2), 0x7e6c);                   /* the code name */
        SW(FAME(i, 0x22), W(0x7de6));
        if (B(0x8090) & 2) SB(FAME(i, 0x22), B(FAME(i, 0x22)) | 0x80);   /* a woman */
        SW(FAME(i, 0x24), W(0x7df2));
        SW(FAME(i, 0x26), W(0x7e00));
        SW(FAME(i, 0x28), score);
        SW(FAME(i, 0x2a), W(0x7e08));
        if (f_4d67_hall_of_fame(i) == 0) return i;
        f_4caa_clear_fame();
    }
}

/* 1100:35D6 - The Career of Max: a line pair per case from the record at
 * DS:7E7C (a case: crime << 4 | plot, arrests and flags, the points high
 * byte first, and a fifth byte, the MasterMind, when one was caught; 0xFF
 * ends it), the totals, and the MasterMinds arrested (DS:807C bits). */
static void f_35d6_career(void) {
    f_88ac_window(0x2c91, 1);                            /* "Career" */
    f_8bf1_text_centered(STR(0x2c98), 0xa0, 0x10, 0);    /* "The Career of" */
    ds_strcpy(0x79e2, 0x2ca6);                           /* "Max '" */
    ds_strcat(0x79e2, 0x7e6c);
    ds_strcat(0x79e2, 0x2cac);                           /* "' Remington" */
    f_8bf1_text_centered(STR(0x79e2), 0xa0, 0x18, 0);
    s16 mm = 0, agents = 0, ep = 0, n = 0, i = 0, y = 0x24;
    while (B((u16)(0x7e7c + i)) != 0xff && i < 0x100) {
        u8 b = B((u16)(0x7e7c + i));
        s16 crime = b >> 4, plot = b & 0xf;
        ds_strcpy(0x79e2, 0x2cb8);                       /* "Case #" */
        ds_strcat(0x79e2, f_e190_itoa((s16)(n + 1), 0x5cdc, 10));
        ds_strcat(0x79e2, 0x2cbf);                       /* ", " */
        ds_strcat(0x79e2, UW((u16)(0x367c + 2 * (n % 12))));
        ds_strcat(0x79e2, 0x2cc2);                       /* " " */
        ds_strcat(0x79e2, f_e190_itoa((s16)(n / 12 + 1990), 0x5cdc, 10));
        ds_strcat(0x79e2, 0x2cc4);                       /* ".  Arrests: " */
        s16 a = B((u16)(0x7e7d + i)) & 0xf;
        ds_strcat(0x79e2, f_e190_itoa(a, 0x5cdc, 10));
        agents = (s16)(agents + a);
        ds_strcat(0x79e2, 0x2cd1);                       /* " EP: " */
        s16 e = (s16)((B((u16)(0x7e7e + i)) << 8) + B((u16)(0x7e7f + i)));
        ds_strcat(0x79e2, f_e190_itoa(e, 0x5cdc, 10));
        ep = (s16)(ep + e);
        f_c038_text(STR(0x79e2), 0x10, y, 0);
        y = (s16)(y + 8);
        ds_strcpy(0x79e2, (B((u16)(0x7e7d + i)) & 0x40) ? 0x2cd7 : 0x2cea);   /* "... couldn't stop " / "... prevented " */
        s16 k = W((u16)(0x1eb8 + 0x4a * crime + 2 * plot));
        ds_strcat(0x79e2, UW((u16)(0x2d5c + 2 * k)));
        ds_strcat(0x79e2, 0x2cf9);                       /* "/" */
        ds_strcat(0x79e2, UW((u16)(0x1ec8 + 0x4a * crime + 4 * plot)));
        f_3a22_fit(0x12c);
        f_c038_text(STR(0x79e2), 0xc, y, 7);
        y = (s16)(y + 8);
        if (B((u16)(0x7e7d + i)) & 0x80) {
            ds_strcpy(0x79e2, 0x2cfb);                   /* "... arrested " */
            ds_strcat(0x79e2, UW((u16)(0x2d76 + 2 * B((u16)(0x7e80 + i)))));
            ds_strcat(0x79e2, 0x2d09);                   /* " MasterMind!" */
            i++;
            f_c038_text(STR(0x79e2), 0xc, y, 0xc);
            y = (s16)(y + 8);
            mm++;
        }
        y = (s16)(y + 2);
        i = (s16)(i + 4);
        n++;
        if (y > 0xb4) {
            f_5f98_wait_key();
            f_88ac_window(0x2d16, 1);                    /* "Career" */
            y = 0x10;
        }
    }
    (void)ep;
    f_c018_line(0xc, (s16)(y + 1), 0x12f, (s16)(y + 1), 0);
    ds_strcpy(0x79e2, 0x2d1d);                           /* "Arrested, MasterMinds: " */
    ds_strcat(0x79e2, f_e190_itoa(mm, 0x5cdc, 10));
    ds_strcat(0x79e2, 0x2d35);                           /* "  Agents: " */
    ds_strcat(0x79e2, f_e190_itoa(agents, 0x5cdc, 10));
    f_c038_text(STR(0x79e2), 0xc, (s16)(y + 4), 0);
    f_5f98_wait_key();
    u32 caught = (u32)UW(0x807c) | ((u32)UW(0x807e) << 16);
    if (caught == 0) return;
    s16 py = 999, px = 999;
    for (s16 k = 0; k < 0x1a; k++) {
        if (!(caught & (1u << k))) continue;
        SW(0xac68, (s16)(W(0xac68) + 1));                /* MasterMinds arrested */
        if (px > 0x100) {
            px = 0x1c;
            py = (s16)(py + 0x50);
        }
        if (py > 0x8c) {
            if (py < 999) f_5f98_wait_key();
            f_88ac_window(0x2d40, 1);                    /* "Career" */
            f_8bf1_text_centered(STR(0x2d47), 0xa0, 0x10, 0);   /* "MasterMinds Arrested" */
            py = 0x20;
        }
        f_1214_portrait(k, px, py);
        f_8bf1_text_centered(STR(UW((u16)(0x2d76 + 2 * k))), (s16)(px + 0x19), (s16)(py + 0x38), CGA ? 0 : 0xc);
        px = (s16)(px + 0x48);
        py = (s16)(py ^ 8);
    }
    f_5f98_wait_key();
}

/* 1100:3A49 - retirement: Max and the MasterMinds arrested, at random */
static void f_3a49_retire(void) {
    f_041d_sound(2);
    s16 x0 = (B(0x8090) & 2) ? 0 : 0x61;
    f_c42a_load_pic(0x2daa, 1);                          /* "gender.pic" */
    f1000_0602_fill(PAGE1_VIEW, x0, 0, 0xdf, 0xc8, 5);
    mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0x140, 0xc8, SCREEN_VIEW, 0, 0);
    s16 cx = (B(0x8090) & 2) ? 0x104 : 0x38;
    f_8bf1_text_centered(STR(0x2db5), cx, 0x56, 0xe);    /* "Max" */
    f_8bf1_text_centered(STR(0x7e6c), cx, 0x5e, 0xe);
    f_8bf1_text_centered(STR(0x2db9), cx, 0x66, 0xe);    /* "Remington" */
    u32 caught = (u32)UW(0x807c) | ((u32)UW(0x807e) << 16);
    for (s16 k = 0; k < 0x1a; k++) {
        if (!(caught & (1u << k))) continue;
        s16 rx = (s16)(f_c169_random(0xa4) + 4);
        s16 ry = (s16)(f_c169_random(0x8c) + 4);
        s16 x = (s16)(rx + x0);
        f_1214_portrait(k, x, ry);
        f_c059_text_transparent(STR(0x2dc3), (s16)(x + 1), (s16)(ry + 0x18), 0);   /* "ARRESTED" */
        f_c059_text_transparent(STR(0x2dcc), x, (s16)(ry + 0x17), 0xc);
        f_c082_delay(0x1e);
    }
    f_c082_delay(0x78);
    f_8f74_dialog(0x79e2, (s16)(x0 + 0x18), 0x40);
    f_041d_sound(1);
}

/* 1100:0538 + exit(): the game ends */
static void end_game(void) {
    F->mc->env[ENV_STATE] = 0xFF;
    final_exit();
}

/* the chief at his desk (animation register 0: his pose) */
static void chief(s16 pose, u16 pan) {
    SW(0xb30e, pose);                                    /* FUN_AC01(0, pose) */
    /* GFX#27(0x15D2, 0x15D2) */
    f_98a5_advisor(pan, 0, 0);                           /* "briefing.pan" */
}

/* 1100:175E - after a case: the chronology, the efficiency report, the
 * plot explained (PLOT.TXT), what interrogations told of Mr. Big, the
 * MasterMind, time off, the Hall of Fame, the career record, promotion,
 * retirement, and Continue / Save / End / Change Difficulty */
void f_175e_after_case(void) {
    f_041d_sound(2);
    chief(4, 0x2504);
    ds_strcpy(0x79e2, 0x2511);                           /* "It looks like that about wraps it up, Max. " */
    ds_strcat(0x79e2, 0x253d);                           /* "We've been able to put together a pretty good chronology..." */
    f_8060_wrap(0x28);
    f_8f74_dialog(0x79e2, 8, 0x95);
    f_173c_clear_text_area();
    f_c42a_load_pic(0x2591, 2);                          /* "icons.pic" */
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 0xc8, 1);
    SW(0xb30c, (s16)(W(0x9fa2) - 4 * W(0x7de6)));        /* the participants shown */
    for (s16 s = 0; s < W(0x84b6); s++) SW(SITE(s, 0xc), W(SITE(s, 6)));   /* what was known before the end */
    SW(0x7df6, W(SITE(0, 6)));
    f_2d63_reveal_all();
    SW(SITE(0, 6), W(0x7df6));
    SW(0x7de2, 0); SW(0x9be8, 0); SW(0x7dee, 0); SW(0xb308, 0); SW(0xabfa, 0);
    f_1da2_chronology();
    s16 score = f_2e06_efficiency();
    f_041d_sound(1);
    ds_strcpy(0x28c0, 0x259b);                           /* "*PL0000" */
    SB(0x28c3, (u8)(W(0x7df2) / 10 + '0'));
    SB(0x28c4, (u8)(W(0x7df2) % 10 + '0'));
    SB(0x28c5, (u8)(B(0x7e00) + '0'));
    if (B(0xabfa) & 0x40) SB(0x28c6, '5');               /* the crime happened: the other ending */
    SW(0xb30e, (B(0xabfa) & 0x40) ? 4 : 3);
    /* GFX#27(0x15D2, 0x15D2) */
    f_98a5_advisor(0x25a3, 0, 0);                        /* "briefing.pan" */
    s16 got;
    do {                                                 /* "*PLccpn", n counting up while there is text */
        SB(0x79e2, 0);
        got = f_74f0_read_text(0x25b0, 0x28c0);          /* "plot.txt" */
        if (got) {
            f_8060_wrap(0x28);
            f_8f74_dialog(0x79e2, 8, 0x95);
            f_173c_clear_text_area();
        }
        SB(0x28c6, (u8)(B(0x28c6) + 1));
    } while (got);
    if (B(0xabfa) & 0x40) {
        SW(0x7df4, (s16)(UW(0x7df4) | shl16(1, B(0x7e00))));
    } else {
        s16 bit = -1;                                    /* the last thing still unknown of Mr. Big */
        if (!(B(0x7df6) & 8)) bit = 8;
        if (!(B(0x7df6) & 4)) bit = 4;
        if (!(B(0x7df6) & 1)) bit = 1;
        if (!(B(0x7df6) & 2)) bit = 2;
        if (bit != -1 && W(0x7df2) != 0) {
            ds_strcpy(0x79e2, 0x25b9);                   /* "Interrogation of the suspects has revealed..." */
            f_8060_wrap(0x28);
            f_8f74_dialog(0x79e2, 8, 0x95);
            f_5b3f_site(W(0x7df8), W(0x7dfa), (u16)bit, 1, 0);   /* the dossier, with what is new */
            SW(0x7df6, (s16)(W(0x7df6) | bit));
        }
    }
    if (W(SITE(0, 0xe)) == -1) {                         /* the MasterMind arrested */
        ds_strcpy(0x79e2, 0x260e);                       /* "You have captured the MasterMind controlling the " */
        ds_strcat(0x79e2, ORG(W(0x7df8), 6));
        ds_strcat(0x79e2, 0x2640);                       /* "! The country has been saved from a dangerous plot. " */
        ds_strcat(0x79e2, 0x2675);                       /* "Congratulations, the President commends you.\n" */
        f_173c_clear_text_area();
        f_8060_wrap(0x26);
        f_8f74_dialog(0x79e2, 8, 0x95);
    }
    f_3bcc_time_off(f_c182_clamp((s16)(score * (W(0x7de6) + 1) / 0x96), W(0x7e08) != 0 ? 1 : 0, 0x14), 1);
    f_9b17_flush();
    f_5f98_wait_key();
    f_041d_sound(1);
    f_aaa0_disk_check(1, 1);
    f_4cd0_load_fame();
    f_5164_fame_entry(score);
    f_4d1d_save_fame();
    SW(0x7e08, (s16)(W(0x7e08) + 1));                    /* cases */
    SW(0x7dec, -1);
    for (s16 i = 0; i < 0x1fc; i++) if (B((u16)(0x7e7c + i)) == 0xff) { SW(0x7dec, i); break; }
    if (W(0x7dec) != -1) {                               /* the career record: crime and plot, */
        u16 at = UW(0x7dec);                             /* the arrests and flags, the points */
        SB((u16)(0x7e7c + at++), (u8)((B(0x7df2) << 4) + B(0x7e00)));   /* (high byte first), */
        SB((u16)(0x7e7c + at++), B(0xabfa));             /* and the MasterMind if caught */
        SB((u16)(0x7e7c + at++), (u8)(score / 256));
        SB((u16)(0x7e7c + at++), (u8)score);
        if (B(0xabfa) & 0x80) SB((u16)(0x7e7c + at++), B(0x7dfe));
        SB((u16)(0x7e7c + at), 0xff);
        SW(0x7dec, (s16)at);
    }
    if (B(0xabfa) & 0x80) {                              /* this case's MasterMind */
        u32 bits = ((u32)UW(0x807c) | ((u32)UW(0x807e) << 16)) | (1u << (B(0x7dfe) & 31));
        SW(0x807c, (s16)(bits & 0xffff));
        SW(0x807e, (s16)(bits >> 16));
    }
    f_35d6_career();
    SW(0x7e06, (s16)(W(0x7e06) + (s16)(score * (W(0x7de6) + 1)) / 16));
    s16 rank = f_c182_clamp((s16)((s16)(0x64 * W(0x7e08) + 0x2710) / (s16)(W(0x7e06) + 0x64)), 1, 0x63);
    if (rank < W(0x7e18)) {                              /* promoted */
        ds_strcpy(0x79e2, 0x26a3);                       /* "Congratulations Max, we've decided to promote you from 00" */
        ds_strcat(0x79e2, f_e190_itoa(W(0x7e18), 0x5cbc, 10));
        ds_strcat(0x79e2, 0x26dd);                       /* " rank to 00" */
        ds_strcat(0x79e2, f_e190_itoa(rank, 0x5cbc, 10));
        ds_strcat(0x79e2, 0x26e9);                       /* " rank. Here's a commendation from the President." */
        SW(0x7e18, rank);
        SW(0xb30e, 1);
        /* GFX#27(0x15D2, 0x15D2) */
        f_98a5_advisor(0x271a, 0, 0);                    /* "briefing.pan" */
        f_8060_wrap(0x24);
        f_8f74_dialog(0x79e2, 8, 0x95);
        f_173c_clear_text_area();
    }
    SW(0x98e0, 0);
    if (W(0xac68) == 0x1a) ds_strcpy(0x79e2, 0x2727);    /* "INCREDIBLE: You have arrested all 26 Masterminds!" */
    if (W(0x7e08) == 0x78) ds_strcpy(0x79e2, 0x275a);    /* "You have completed a ten year career with the CIA." */
    if (W(0xac68) == 0x1a || W(0x7e08) == 0x78) {
        ds_strcat(0x79e2, 0x278e);                       /* "You retire to a well-deserved life of relaxation." */
        f_3a49_retire();
        end_game();
    }
    for (;;) {
        ds_strcpy(0x79e2, 0x27c2);                       /* "Do you want to... Continue Game / Save Game / End Game" */
        if (W(0x7de6) < 3 && (B(0xabfa) & 0x80)) ds_strcat(0x79e2, 0x27f9);   /* " Change Difficulty Level\n" */
        s16 sel = f_8f74_dialog(0x79e2, 0x50, 0x50);
        if (sel == 3) {
            SW(0x7de6, (s16)(W(0x7de6) + 1));
            ds_strcpy(0x79e2, 0x2813);                   /* "Which difficulty level? ..." */
            SW(0x7de6, f_c182_clamp(f_8f74_dialog(0x79e2, 0x50, 0x50), 0, 3));
            continue;
        }
        if (sel == 2) end_game();
        if (sel == 1) {
            SB(0x8090, B(0x8090) | 0x40);                /* between cases */
            SW(0x7df0, 0);
            SW(0xae36, 1);
            f_9f20_save_menu();
            ds_strcpy(0x79e2, 0x2872);                   /* "Do you want to... Continue Game / End Game" */
            if (f_8f74_dialog(0x79e2, 0x50, 0x50) == 1) end_game();
        }
        break;
    }
    chief(4, 0x289e);
}
