/* GAME.EXE: the airport - the travel menu and the flight across the map. */
#include "game_int.h"
#include <stdlib.h>

/* 10F7:399E - sign of v */
static s16 sign16(s16 v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

/* 10F7:D504 - v clamped to lo..hi */
static s16 clamp16(s16 v, s16 lo, s16 hi) {
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return v;
}

/* 10F7:36D3 - city c's dot on the map and its name beside it */
static void g_36d3_city_marker(s16 c, s16 colour) {
    CaView *sv = SCREEN_VIEW;
    s16 x = B(GCITY(c, 0x20)), y = B(GCITY(c, 0x21));
    f1000_0602_fill(sv, (s16)(x - 1), (s16)(y - 1), 3, 3, 3);
    s16 w = f_8b3b_text_width(STR(GCITY(c, 0)));
    f1000_0602_fill(sv, (s16)(x - 1), (s16)(y - 1), 3, 3, 0xb);
    if ((u16)(0xbd - w) > (u16)x)
        f_c059_text_transparent(STR(GCITY(c, 0)), (s16)(x + 3), (s16)(y - 3), colour);
    else
        f_c059_text_transparent(STR(GCITY(c, 0)), (s16)(x - w - 3), (s16)(y - 3), colour);
}

/* 10F7:3791 - the plane flies from city a to city b; returns the steps */
static s16 g_3791_fly(s16 a, s16 b) {
    CaView *sv = SCREEN_VIEW;
    mgr_19_copy_rect(G, sv, 0, 0, 0xc0, 200, PAGE1_VIEW, 0, 0);
    s16 x = B(GCITY(a, 0x20)), y = B(GCITY(a, 0x21));
    s16 tx = B(GCITY(b, 0x20)), ty = B(GCITY(b, 0x21));
    (void)f_c169_random(8);                              /* drawn but unused */
    s16 steps = 0, alt = 0;
    s16 dx = (s16)(tx - x), dy = (s16)(ty - y);
    s16 dir = (s8)B((u16)(0x2764 + 3 * sign16(dx) + sign16(dy)));   /* 0 = north, clockwise */
    f_041d_sound(0x23);
    s16 peak = 0;
    do {
        s16 want = (s8)B((u16)(0x2764 + 3 * sign16(dx) + sign16(dy)));
        s16 turn = (s16)(want - dir);
        if (turn != 0) {
            if ((turn & 7) < 4) dir++;
            else dir--;
            dir &= 7;
        }
        s16 d = (s16)((abs(dy) + abs(dx)) / 2);
        alt = clamp16((s16)((steps++ & 1) + alt), 0, d);
        if (alt > 8) alt = 8;
        if (alt < peak) {
            f_041d_sound(0x24);
            peak = -1;
        }
        if (peak != -1) peak = alt;
        x = (s16)(x + (s8)B((u16)(0x2750 + dir)));
        y = (s16)(y + (s8)B((u16)(0x2758 + dir)));
        s16 left = clamp16((s16)(x - 5), 0, 999);
        s16 top = (s16)(y - alt - 6);
        mgr_19_copy_rect(G, PAGE1_VIEW, left, top, 0xa, (s16)(alt + 0xc), sv, left, top);
        f_2c60_sprite((s16)(dir + 0x58), (s16)(left + 1), (s16)(y - 4));        /* shadow */
        f_2c60_sprite((s16)(dir + 0x50), (s16)(left + 1), (s16)(y - alt - 4));  /* plane */
        f_c082_delay(0xa);
        dx = (s16)(tx - x);
        dy = (s16)(ty - y);
    } while (dx != 0 || dy != 0);
    return steps;
}

/* 10F7:33AA - the airport: travel to another city, or Check Data */
void g_33aa_travel(void) {
    for (;;) {
        CaView *sv = SCREEN_VIEW;
        switch ((s8)B(GCITY(0, 2))) {                    /* the map of the case's region */
        case 'g': f_c42a_load_pic(0x2704, 1); break;     /* "central.pic" */
        case 'm': f_c42a_load_pic(0x26f9, 1); break;     /* "africa.pic" */
        case 's': f_c42a_load_pic(0x26ee, 1); break;     /* "europe.pic" */
        default: break;
        }
        mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0x140, 200, sv, 0, 0);
        ds_strcpy(0x7202, 0x2710);                       /* "You're in " */
        ds_strcat(0x7202, GCITY(W(0xa626), 0));
        ds_strcat(0x7202, 0x271b);                       /* "\nDo you travel to ...\n" */
        ds_strcat(0x7202, 0x2732);                       /* " Stay here\n" */
        for (s16 i = 0; i < 0x10; i++) {
            ds_strcat(0x7202, 0x273e);                   /* " " */
            ds_strcat(0x7202, GCITY(i, 0));
            ds_strcat(0x7202, 0x2740);                   /* "\n" */
        }
        ds_strcat(0x7202, 0x2742);                       /* " Check Data\n" */
        sv->bg = 0;
        g_0470_text(0x28, 0xc2, 9, 7);
        mgr_03_recolor(G, sv, 0xc0, 9, 0x80, 0x10, 7, 0xf);
        mgr_19_copy_rect(G, sv, 0, 0, 0x140, 200, PAGE1_VIEW, 0, 0);
        s16 sel = -1, joy = 0, done = 0;
        for (;;) {
            g_36d3_city_marker(W(0xa626), W(0x789c) ? 0xf : 7);
            if (sel >= 0 && sel < 0x10) g_36d3_city_marker(sel, 0xf);
            mgr_03_recolor(G, sv, 0xc0, (s16)(sel * 8 + 0x21), 0x80, 8, 7, 0xb);
            if (joy) f_c082_delay(0xa);
            s16 old = sel, key;
            do key = f_9b45_joystick_menu(); while (key == -1 && misc0_no_key() != 0);
            joy = (s16)misc0_no_key();
            if (joy == 0) key = f_99b8_get_key();
            switch ((u16)key) {
            case 0x0d: case 0x20: done = 1; break;
            case 0x1b: sel = -1; done = 1; break;
            case 0x4800: sel--; break;
            case 0x5000: sel++; break;
            default: break;
            }
            sel = clamp16(sel, -1, 0x10);
            if (done) break;
            mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0xc0, 200, sv, 0, 0);
            mgr_03_recolor(G, sv, 0xc0, (s16)(old * 8 + 0x21), 0x80, 8, 0xb, 7);
        }
        f_9b17_flush();
        sv->bg = 7;
        if (sel == W(0xa626)) sel = -1;
        s16 v = (s16)(sel + 1);
        if (v >= 1 && v <= 0x10) {
            s16 c = (s16)(v - 1);
            s16 steps = g_3791_fly(W(0xa626), c);
            s16 minutes = (s16)((steps / 8) * 0x1e + 0x3c);
            SW(0xa626, c);
            g_7834_log(4, c);
            g_8708_pass_time(minutes);
            SW(0x978c, (s16)(W(0x978c) / 3));
            return;
        }
        if (v != 0x11) return;
        g_63ad_check_data();
    }
}

/* 10F7:624A - sleep through the case: an hour at a time until the case
 * is over (DS:A3EE) or a key is pressed */
static void g_624a_sleep(void) {
    SW(0xa66a, 1);
    while (W(0xa3ee) == 0) {
        check_quit();
        if (machine_key_typed(F->mc)) break;             /* kbhit() */
        g_8755_tick(0x3c, 0);
    }
    SW(0xa66a, 0);
}

/* 10F7:6275 - "Your Hotel": the lounge, sleeping, saving, loading, quitting */
void g_6275_hotel(void) {
    do {
        f_c42a_load_pic(0x32ea, 0);                      /* "hotel.pic" */
        ds_strcpy(0x7202, 0x32f4);                       /* "You are at your hotel. Do you..." */
        s16 r = g_3c87_dialog(0x7202, 0x10, 0x28);
        switch (r) {
        case -1: case 0: return;                         /* Leave Hotel */
        case 1:                                          /* Visit the lounge */
            SB(0x7202, 0);
            g_2eb9_prose(0x3367, 0x20, 0, 0);            /* "*lounge" (the original passes stack leftovers; unused) */
            g_3c87_dialog(0x7202, 0x14, 0x50);
            for (s16 p = 0; p < W(0x97a2); p++) {
                s16 s = W(GPART(p, 0));
                if (W(GSITE(s, 4)) == W(0xa626) && !(UW(GPART(p, 0x26)) & 0x100))
                    g_4f52_fact(p, 0, W(0xa626));
            }
            g_39bb_alert(0, W(0xa626), 0x14);
            break;
        case 2: g_624a_sleep(); break;                   /* Sleep through case */
        case 3:                                          /* Save Game */
            SB(0x789a, B(0x789a) & 0xbf);
            ENVSW(0x50, W(0x7604));
            f_9f20_save_menu();
            break;
        case 4: {                                        /* Load Game */
            u16 keep = UW(0x789a);
            f_9c60_load_menu();
            SW(0x789a, (s16)((keep & 0x10) | (UW(0x789a) & 0xffef)));
            g_8708_pass_time(0);
            break;
        }
        case 6: SW(0xa3ee, -1); break;                   /* Quit */
        default: break;
        }
    } while (W(0xa3ee) == 0);
}
