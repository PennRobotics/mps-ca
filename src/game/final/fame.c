/* FINAL.EXE: the Hall of Fame (FAME.DTA) and the scene that shows the
 * agent's time off after a case (FINAL3.CAT / FINAL4.CAT). */
#include "final_int.h"

/* ------------------------------------------------------------ FAME.DTA */
/* Six 0x2C-byte entries at DS:B1C0: +0 score (-1 = empty), +2 name,
 * +22 flags (0x80 = female), +24 plot, +26 phase, +28 EP, +2A months. */
#define FAME(i, f) ((u16)(0xb1c0 + 0x2c * (i) + (f)))

/* 1100:4CAA */
void f_4caa_clear_fame(void) {
    for (s16 i = 0; i < 6; i++) SW(FAME(i, 0), -1);
}

/* 1100:4CD0 - read FAME.DTA if there is one */
void f_4cd0_load_fame(void) {
    f_4caa_clear_fame();
    if (msc_access(STR(0x328e), 4) != -1) {               /* "fame.dta" */
        int h = msc_open(STR(0x3297), 0x8102);
        msc_read(h, F->ds + 0xb1c0, 0x108);
        msc_close(h);
    }
}

/* 1100:4D1D - write it back; the original only rewrites a file that is
 * already there (access(name, 2)) */
void f_4d1d_save_fame(void) {
    if (msc_access(STR(0x32a0), 2) != -1) {
        int h = msc_open(STR(0x32a9), 0x8302);
        msc_write(h, F->ds + 0xb1c0, 0x108);
        msc_close(h);
    }
}

/* ------------------------------------------------------------ screens */
/* 1100:89F3 - the title tab at the top of a window */
void f_89f3_tab(s16 x, s16 y, s16 colour) {
    s16 si = (s16)(x + 0xa);
    f1000_0602_fill(SCREEN_VIEW, si, y, 0x8c, 8, colour);
    if (y != 0) {
        s16 di = (s16)(y - 1);
        f_c018_line(si, di, (s16)(x + 0x93), di, 5);
    }
    si = (s16)(y + 8);
    f_c018_line(0, si, x, si, 8);
    f_c018_line((s16)(x + 0x9e), si, 0x13f, si, 8);
    f_2c60_sprite(0x6d, x, y);
    f_2c60_sprite(0x6e, (s16)(x + 0x93), y);
    mgr_03_recolor(G, SCREEN_VIEW, x, y, 0xa0, 8, 0xd, (u8)colour);
}

/* 1100:88AC - full-screen window with a title */
void f_88ac_window(u16 title, s16 colour) {
    SW(K(0x47c0), 0x140);
    if (W(K(0x8092)) != 0) colour = 2;                          /* CGA */
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 0xa, 6);
    f1000_0602_fill(SCREEN_VIEW, 0, 0xa, 0x140, 0xbe, colour);
    SCREEN_VIEW->bg = colour;
    f_89f3_tab(0xa0, 2, colour);
    f_c018_line(0, 0, 0, 0xc7, 6);
    f_c018_line(0x13f, 0, 0x13f, 0xc7, 6);
    f1000_0602_fill(SCREEN_VIEW, 8, 0xe, 0x130, 0xba, 0xf);
    f_c018_line(0xa, 0xd, 0x138, 0xd, 7);
    f_c018_line(0x138, 0xd, 0x138, 0xc7, 8);
    s16 w = f_8b3b_text_width(STR(title));
    s16 si = (s16)(w / 2);
    f1000_0602_fill(SCREEN_VIEW, (s16)(0xef - si), 3, (s16)(w + 2), 9, 7);
    f_c059_text_transparent(STR(title), (s16)(0xf0 - si), 4, 0);
    SCREEN_VIEW->bg = 0xf;
}

/* 1100:8B80 - a sheet of paper from (x,y) to the bottom of the screen */
void f_8b80_sheet(s16 x, s16 y) {
    f1000_0602_fill(SCREEN_VIEW, x, y, 0x130, (s16)(0xc8 - y), 0xf);
    s16 si = (s16)(x + 0x130);
    f_c018_line((s16)(x + 1), y, si, y, 7);
    f_c018_line(si, y, si, 0xc7, 8);
    f_c018_line(x, (s16)(y + 1), x, 0xc7, 7);
}

/* 1100:5F98 - wait for a key (or a joystick button: 1), then flush */
s16 f_5f98_wait_key(void) {
    s16 k = -1;
    while (misc0_no_key()) {
        if (k != -1) break;
        if ((B(K(0x8090)) & 0x10) && (f_9c3e_button(0) || f_9c3e_button(1))) k = 1;
    }
    if (k == -1) k = f_99b8_get_key();
    f_9b17_flush();
    return k;
}

/* 1100:4D67 - the Hall of Fame. p = -1 from the main menu: keys 1-5 show
 * that agent's scene. Otherwise entry p is the agent who just retired
 * (5 = did not make the top five) and the screen offers "Clear"; returns
 * 1 when C was pressed. */
s16 f_4d67_hall_of_fame(s16 p) {
    u16 saved[6] = {0};          /* the original's frame slots; read only after they are set */
    for (;;) {
        f_88ac_window(0x32b2, 1);                            /* "Hall of Fame" */
        SCREEN_VIEW->bg = 0xf;
        f_8bf1_text_centered(STR(0x32bf), 0xa0, 0x10, 0);    /* "COVERT ACTION" */
        f_8bf1_text_centered(STR(0x32cd), 0xa0, 0x18, 0);    /* "HALL OF FAME" */
        f_c018_line(0x50, 0x20, 0xf0, 0x20, 0xe);
        s16 y = 0x28;
        for (s16 i = 0; i < 6 && (i == p || i != 5); i++) {
            if (p == 5 && i == 4) continue;
            s16 x = (s16)(f_c169_random(8) + 0xc);
            f_8b80_sheet((s16)(x - 8), (s16)(y - 4));
            saved[i] = UW(FAME(i, 0));
            if (B(FAME(i, 0x22)) & 0x80) saved[i] |= 0x8000;
            if (W(FAME(i, 0)) == -1) {
                ds_sprintf(0x79e2, "%s", STR(0x32da));       /* " ---" */
                f_c038_text(STR(0x79e2), x, y, 0);
                y = (s16)(y + 0x1a);
                continue;
            }
            SB(0x79e2, 0);
            ds_strcat(0x79e2, f_e190_itoa((s16)(i + 1), 0x5d0c, 10));
            ds_strcat(0x79e2, 0x32df);                       /* ". " */
            ds_strcat(0x79e2, 0x32e2);                       /* "Max '" */
            ds_strcat(0x79e2, FAME(i, 2));
            ds_strcat(0x79e2, 0x32e8);                       /* "' Remington,  Case #" */
            s16 m = W(FAME(i, 0x2a));
            ds_strcat(0x79e2, f_e190_itoa((s16)(m + 1), 0x5d0c, 10));
            ds_strcat(0x79e2, 0x32fd);                       /* " " */
            ds_strcat(0x79e2, UW((u16)(0x367c + 2 * (m % 12))));   /* month */
            ds_strcat(0x79e2, 0x32ff);                       /* " " */
            ds_strcat(0x79e2, f_e190_itoa((s16)(m / 12 + 1990), 0x5d0c, 10));
            f_c038_text(STR(0x79e2), x, y, 0);
            y = (s16)(y + 8);
            s16 plot = W(FAME(i, 0x24)), phase = W(FAME(i, 0x26));
            s16 crime = W((u16)(0x1eb8 + 0x4a * plot + 2 * phase));
            ds_sprintf(0x79e2, "%s", STR(UW((u16)(0x2d5c + 2 * crime))));
            ds_strcat(0x79e2, 0x3301);                       /* "/" */
            ds_strcat(0x79e2, UW((u16)(0x1ec8 + 0x4a * plot + 4 * phase)));
            f_c038_text(STR(0x79e2), x, y, 9);
            y = (s16)(y + 8);
            ds_sprintf(0x79e2, "%s", STR(0x3303));           /* "EP: " */
            ds_strcat(0x79e2, f_e190_itoa(W(FAME(i, 0x28)), 0x5d0c, 10));
            ds_strcat(0x79e2, 0x3308);                       /* "    \x80--- SCORE: " */
            ds_strcat(0x79e2, f_e190_itoa(W(FAME(i, 0)), 0x5d0c, 10));
            ds_strcat(0x79e2, 0x3319);                       /* " ---" */
            f_c038_text(STR(0x79e2), x, y, 7);
            y = (s16)(y + 0xe);
            if (i == p) mgr_03_recolor(G, SCREEN_VIEW, (s16)(x - 4), (s16)(y - 0x20), 0x128, 0x1a, 0xf, 0xe);
        }
        if (p != -1) {
            f_c038_text(STR(0x331e), 0xfc, 0xbd, 0);         /* "C\x83lear" */
            f_984c_frame(0xec, 0xbb, 0x3c, 10, 0xb);
        }
        s16 k = f_5f98_wait_key();
        if (p != -1) return (k == 'c' || k == 'C') ? 1 : 0;
        if (k < '1' || k > '5') return 0;
        u16 v = saved[k - '1'];
        SB(0x8090, B(0x8090) & 0xfd);                        /* the scene follows the entry's sex */
        if (v & 0x8000) SB(0x8090, B(0x8090) | 2);
        f_3bcc_time_off(f_c182_clamp((s16)((v & 0x7fff) / 0x96), 0, 0x14), 0);
        f_5f98_wait_key();
        f_041d_sound(1);
        f_aaa0_disk_check(1, 1);
    }
}

/* --------------------------------------------------------- time off */
/* 1100:C5D8 / C608 - while a CAT archive is open (DS:4C84 = its handle),
 * PIC loads look in it first (FUN_C1A0, C62E). */
s16 f_c5d8_open_cat(u16 name) {
    CaCat cat;
    if (!ca_cat_open(STR(name), &cat)) return 0;            /* _dos_open failed */
    if (F->have_cat) ca_cat_close(&F->cat);                 /* (the original would leak it) */
    F->cat = cat;
    F->have_cat = true;
    SW(K(0x4c84), 5);                                          /* the DOS handle it gets */
    return 1;
}

void f_c608_close_cat(void) {
    if (W(K(0x4c84)) != -1) {
        if (F->have_cat) ca_cat_close(&F->cat);
        F->have_cat = false;
        SW(K(0x4c84), -1);
    }
}

/* GFX#9: copy a page to the screen in dissolve order. The driver's loop is
 * calibrated to the retrace; the port steps it one retrace at a time. */
void f_dissolve(s16 page) {
    do {
        mgr_09_dissolve(G, page, MGR_DISSOLVE_PER_FRAME);
        machine_wait_retraces(F->mc, 1);
        check_quit();
    } while (mgr_dissolve_active(G));
}

/* 1100:3BCC - the agent's time off: the laundromat, the office, the beach
 * or the casino (table DS:2F3E, five words a row: the place, then the
 * people who join one by one). With text, a line about it comes first. */
void f_3bcc_time_off(s16 row, s16 text) {
    u16 r = (u16)(0x2f3e + 10 * row);
    s16 place = W(r);
    CaView *pv = VIEWP(0x28be);                              /* view DS:28AC */
    if (text != 0) {
        f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 200, 0);
        if (place >= 0 && place <= 3) {
            static const u16 lines[4] = {0x2de6, 0x2e27, 0x2e6c, 0x2ea9};
            ds_sprintf(0x79e2, "%s", STR(lines[place]));
        }
        f_8060_wrap(0x18);
        SW(0xa7b0, 1);
        f_8f74_dialog(0x79e2, 0x40, 0x50);
        f_c082_delay(0x78);
    }
    f_aaa0_disk_check(place < 2 ? 4 : 3, 1);
    f_c5d8_open_cat(place < 2 ? 0x2ee9 : 0x2ef4);            /* "final4.cat" / "final3.cat" */
    pv->page = 2;
    mgr_17_pool_init(G);
    u16 prefix = UW((u16)(0x2f36 + 2 * place));              /* "lau" "off" "bch" "cas" */
    ds_sprintf(0x79e2, "%s", STR(prefix));
    ds_strcat(0x79e2, 0x2eff);                               /* "back.pic" */
    f_c42a_load_pic(0x79e2, 2);
    SW(0x8082, (s16)mgr_02_grab_sprite(G, 2, 0, 0, 0x140, 200));
    ds_sprintf(0x79e2, "%s", STR(prefix));
    ds_strcat(0x79e2, 0x2f08);                               /* "hand" */
    ds_strcat(0x79e2, (B(0x8090) & 2) ? 0x2f0d : 0x2f13);    /* "f.pic" / "m.pic" */
    f_c42a_load_pic(0x79e2, 2);
    SW(0x8084, (s16)mgr_02_grab_sprite(G, 2, 0, 0, 0x140, 200));
    f_041d_sound((s16)(place + 0x28));
    SW(0x808e, 0);
    if (place <= 1 && f_c169_random(3) != 0) {
        f_c42a_load_pic(0x2f19, 2);                          /* "laudude1.pic", in the office too */
        SW(0x808e, (s16)mgr_02_grab_sprite(G, 2, 0, 0, 0x140, 200));
    }
    mgr_31_sprite(G, pv, 0, 0, UW(0x8082));
    if (W(0x808e) != 0) mgr_31_sprite(G, pv, 0, 0, UW(0x808e));
    mgr_31_sprite(G, pv, 0, 0, UW(0x8084));
    mgr_19_copy_rect(G, pv, 0, 0, 0x140, 200, SCREEN_VIEW, 0, 0);
    for (s16 i = 1; i <= 4; i++) {
        u16 e = (u16)(r + 2 * i);
        if (W(e) == -1) continue;
        ds_sprintf(0x79e2, "%s", STR(UW((u16)(0x2f36 + 2 * place))));
        ds_strcat(0x79e2, (B(0x8090) & 2) ? 0x2f26 : 0x2f2b);   /* "dude" / "babe" */
        ds_strcat(0x79e2, f_e190_itoa(W(e), 0x5cec, 10));
        ds_strcat(0x79e2, 0x2f30);                           /* ".pic" */
        f_c42a_load_pic(0x79e2, 2);
        SW((u16)(0x8084 + 2 * i), (s16)mgr_02_grab_sprite(G, 2, 0, 0, 0x140, 200));
        mgr_31_sprite(G, pv, 0, 0, UW(0x8082));
        for (s16 j = 1; j <= i; j++) mgr_31_sprite(G, pv, 0, 0, UW((u16)(0x8084 + 2 * j)));
        mgr_31_sprite(G, pv, 0, 0, UW(0x8084));
        f_dissolve(2);
        mgr_19_copy_rect(G, pv, 0, 0, 0x140, 200, SCREEN_VIEW, 0, 0);
        mgr_30_show_page(G, 0);
    }
    mgr_07_pool_shrink(G);
    f_c608_close_cat();
    mgr_free_block(G, UW(0x8082));                           /* FUN_EA0A: _dos_freemem */
}
