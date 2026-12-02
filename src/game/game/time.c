/* GAME.EXE: time passing, and the enemy's plan advancing with it.
 *
 * Tables (GAME offsets):
 *   sites        DS:0094, 0x10 bytes (DS:7CC0 of them): +0 organisation,
 *                +2 ?, +4 city, +6 flags, +8, +A, +C, +E alert (<0: gone)
 *   participants DS:97A6, 0x30 bytes (DS:97A2): +0 site, +4 name, +26 flags
 *   events       DS:83C6, 0x2C bytes (DS:9688): +0 participant (signed
 *                byte), +2 phase it happened in (999: not yet), +4, +26
 *                type and flags, +28 participants it reveals
 *   reports      DS:7CC2, 0x0E bytes (DS:8EC6): +0 type, +2 time, +4 event...
 *   DS:7604 difficulty, DS:7608 time (minutes), DS:8ED0 plan phase,
 *   DS:A626 the player's city, DS:AA58 building. */
#include "game_int.h"

/* 10F7:8755 - time passes; twice a day (or when forced) the enemy acts */
void g_8755_tick(s16 minutes, s16 force) {
    game_probe("FUN_10f7_8755");
    s16 old_hour = W(0x9682), old_day = W(0x7606);
    SW(0x7608, (s16)(W(0x7608) + minutes));
    g_9680_clock();
    f_c082_delay(2);
    if (!(old_hour < 12 && W(0x9682) >= 12) && old_day == W(0x7606) && force == 0) return;
    SW(0x8ed0, (s16)(W(0x8ed0) + 1));
    for (s16 i = 0; i < 0x10; i++) SW(GCITY(i, 0x1e), 0);
    for (s16 i = 0; i < W(0x7cc0); i++)
        if (W(GSITE(i, 2)) != 0 && W(GSITE(i, 0xe)) >= 0)
            SW(GSITE(i, 0xe), (s16)(W(GSITE(i, 0xe)) - W(GSITE(i, 0xe)) / (W(0x7604) + 3)));
    SW(0x978c, (s16)(W(0x978c) - W(0x978c) / (W(0x7604) + 3)));
    s16 ready = 0;
    SW(0x557e, -2);
    for (s16 i = 0; i < W(0x9688) - 1; i++)
        if (g_92b9_event_ready(i) != -1) ready++;
    if (!(f_c169_random(10) < W(0x7604) + 4 || W(0x8ec6) < 6 || ready == 0 || force != 0)) return;
    if (ready <= W(0x7604)) {
        SW(0x557e, -1);
        for (s16 i = 0; i < W(0x9688) - 1; i++)
            if (g_92b9_event_ready(i) != -1) { ready = 1; break; }
    }
    /* someone may go into hiding first */
    bool hid = false;
    s16 tries, p;
    for (;;) {
        tries = 0;
        do {
            p = W(GPART(f_c169_random((s16)(W(0x97a2) - W(0x7604) * 4)), 0));
            if (W(GSITE(p, 0xe)) >= 0 && p != W(0x557e)) break;
        } while (++tries < 999);
        if (tries == 999 || W(0x8ec6) <= 8) break;
        if (W(GSITE(p, 4)) == W(0xa626) && W(GSITE(p, 0)) == W(0xaa58) && W(0xa66a) == 0) break;
        bool none_pending = true;
        for (s16 i = 0; i < W(0x9688); i++)
            if (W(GPART((s8)B(GEVT(i, 0)), 0)) == p && W(GEVT(i, 2)) == 999) { none_pending = false; break; }
        if (!none_pending && (ready != 0 || W(0x557e) >= 0)) break;
        if (hid && (B(GSITE(p, 6)) & 0xf) != 0) break;
        SW(GSITE(p, 0xe), -2);
        if (W(GSITE(p, 6)) != 0) {
            ds_strcpy(0x7202, 0x3b22);                       /* "Bulletin: " */
            g_08a6_name(p);
            ds_strcat(0x7202, 0x3b2d);                       /* " has gone into hiding.\n" */
            g_10c7_report(0x3b45);                           /* "Surveillance Team" */
        }
        g_7834_log(8, p);
        hid = true;
    }
    /* 10F7:89D1 */
    if ((tries == 999 && ready == 0) || UW(0x7608) > 40000) {     /* nothing left to do, or out of time */
        SW(0x760e, W(0x9a));
        f_a2f6_save_state(0x3b57);                           /* "env.sve" */
        f_aaa0_disk_check(1, 1);
        g_034e_leave();
        ENV[ENV_STATE] = 9;                                  /* FINAL.EXE: the end */
        game_exit();                                         /* FUN_DC26 exit() */
    }
    if (force != 0) return;
    if (ready != 0) {
        s16 e, pre;
        do {
            e = f_c169_random((s16)(W(0x9688) - 1));
            pre = g_92b9_event_ready(e);
        } while (pre == -1);
        if ((UW(GEVT(e, 0x26)) & 0xfff) == 0) {
            SW(GEVT(e, 2), W(0x8ed0));
            u16 first = (u16)(6 * (s8)B(GEVT(e, 0)) + 0xa55e);
            if (W(first) == -1) SW(first, W(0x8ed0));
        } else if ((UW(GEVT(e, 0x26)) & 0x1000) && W(GSITE(W(GPART((s8)B(GEVT(pre, 0)), 0)), 0xe)) < 0) {
            SW(GEVT(e, 2), 0);
        } else if (W(GEVT(pre, 2)) != 999) {
            SW(GEVT(e, 2), W(GEVT(pre, 2)));
        } else {
            SW(GEVT(e, 2), W(0x8ed0));
            u16 first = (u16)(6 * (s8)B(GEVT(e, 0)) + 0xa55e);
            if (W(first) == -1) SW(first, W(0x8ed0));
            SW(GEVT(pre, 2), W(0x8ed0));
            first = (u16)(6 * (s8)B(GEVT(pre, 0)) + 0xa55e);
            if (W(first) == -1) SW(first, W(0x8ed0));
            for (s16 i = 0; i < W(0x9688); i++)
                if (W(GEVT(e, 4)) == W(GEVT(i, 4)) && i != e && i != pre) SW(GEVT(i, 2), -1);
            if (W(GPART((s8)B(GEVT(pre, 0)), 0)) == W(GPART((s8)B(GEVT(e, 0)), 0))) {
                SW(GEVT(e, 2), -1);
                SW(GEVT(pre, 2), -1);
            }
        }
    }
    /* what happened in this phase, and who noticed */
    for (s16 i = 0; i < W(0x9688); i++) {
        if (W(GEVT(i, 2)) != W(0x8ed0)) continue;
        g_7834_log(0, i);
        p = W(GPART((s8)B(GEVT(i, 0)), 0));
        for (s16 k = 0; k < 4; k++) {
            if (UW(GEVT(i, 0x28)) & shl16(1, k)) {
                SB((u16)(0x12 * k + 0xa425), (u8)p);
                if (f_c169_random(2) >= W(0x7604) && !(UW(GEVT(i, 0x26)) & 0x2000) && W(0x8ec6) > 5) {
                    ds_strcpy(0x7202, 0x3b5f);               /* "INTERPOL Bulletin:\n" */
                    ds_strcat(0x7202, (u16)(0x12 * k + 0xa414));
                    ds_strcat(0x7202, 0x3b73);               /* " spotted in " */
                    ds_strcat(0x7202, GCITY(W(GSITE(p, 4)), 0));
                    ds_strcat(0x7202, 0x3b80);               /* "!\n" */
                    g_10c7_report(0x3b83);                   /* "INTERPOL" */
                    g_7834_log(0xb, (s16)((k << 8) + W(GSITE(p, 4))));
                }
            }
            if (UW(GEVT(i, 0x28)) & shl16(0x100, k)) SB((u16)(0x12 * k + 0xa425), 0xff);
        }
        if (UW(GEVT(i, 0x26)) & 0x2000) {
            SB(0x7202, 0);
            g_801e_event_text(i);
            g_10c7_report(0x3b8c);                           /* "" */
            continue;
        }
        if ((UW(GEVT(i, 0x26)) & 0xf00) == 0x200 && W(0x8ec6) > 5) {   /* a message */
            s16 c;
            ds_strcpy(0x7202, 0x3b8d);                       /* "Message traffic detected.\n... " */
            if (f_c169_random(2) != 0) {
                ds_strcat(0x7202, 0x3bac);                   /* "FROM: " */
                ds_strcat(0x7202, GCITY(W(GSITE(p, 4)), 0));
                c = W(GSITE(p, 4));
            } else {
                ds_strcat(0x7202, 0x3bb3);                   /* "TO: " */
                s16 q = W(GPART(B(GEVT(i, 0x26)), 0));       /* (unsigned byte) */
                ds_strcat(0x7202, GCITY(W(GSITE(q, 4)), 0));
                c = W(GSITE(q, 4));
            }
            SW((u16)(2 * c + 0xa628), (s16)(W((u16)(2 * c + 0xa628)) + 1));
            ds_strcat(0x7202, 0x3bb8);                       /* " ...\n" */
            g_10c7_report(0x3bbe);                           /* "Satellite Intercept" */
        }
        s16 b = g_4e4f_building(W(GSITE(p, 0)), W(GSITE(p, 4)), 0);
        if (W(GSITE(p, 0xe)) == -3 || (b != -1 && W((u16)(0xc * b + 0x49a)) > f_c169_random(0x32))) {
            for (s16 k = 0; k < W(0x8ec6); k++) {
                u16 r = (u16)(0xe * k);
                if (W(r + 0x7cc2) != 0 || W(r + 0x7cc6) != i || W(r + 0x7cc4) != W(0x7608)) continue;
                SB(r + 0x7cc8, B(r + 0x7cc8) | 0xf);
                SB(r + 0x7cc9, B(r + 0x7cc9) | 0x80);
                if (W(GSITE(p, 0xe)) == -3) {
                    ds_strcpy(0x7202, 0x3bd2);               /* "Double Agent: " */
                    u16 s = GSITE((s8)B(r + 0x7cce), 0);
                    SB(s + 6, B(s + 6) | 0xc);
                    SW(s + 0xa, (s16)(UW(s + 0xa) | shl16(1, B(GEVT(i, 0x26)))));
                } else {
                    ds_strcpy(0x7202, 0x3be1);               /* "Wiretap at " */
                }
                ds_strcat(0x7202, GORG(W(GSITE(p, 0)), 6));
                ds_strcat(0x7202, 0x3bed);                   /* "/" */
                ds_strcat(0x7202, GCITY(W(GSITE(p, 4)), 0));
                ds_strcat(0x7202, 0x3bef);                   /* " reveals " */
                if (W(GSITE(p, 0xe)) == -3) {
                    ds_strcat(0x7202, (B(GSITE(p, 2)) & 1) ? 0x3bf9 : 0x3bfd);   /* "he " / "she " */
                } else {
                    g_08a6_name(p);
                    ds_strcat(0x7202, 0x3c02);               /* " " */
                }
                g_5f21_report_text(k);
                ds_strcat(0x7202, 0x3c04);                   /* "\n" */
                if ((UW(GEVT(i, 0x26)) & 0xf00) == 0x800) {
                    g_801e_event_text(i);
                    u16 s = GSITE((s8)B(r + 0x7cce), 0);
                    SW(s + 0xa, (s16)(UW(s + 0xa) | UW(s + 8)));
                } else if (W(GSITE(p, 0xe)) == -3) {
                    g_801e_event_text(i);
                }
                g_10c7_report(0x3c06);                       /* "" */
            }
        }
        if ((UW(GEVT(i, 0x26)) & 0xf00) == 0x900 && (B(GSITE(p, 6)) & 1)) {   /* a trip */
            for (s16 k = 0; k < W(0x8ec6); k++) {
                u16 r = (u16)(0xe * k);
                if (W(r + 0x7cc2) != 0 || W(r + 0x7cc6) != i || B(r + 0x7ccd) == B(r + 0x7ccf)) continue;
                ds_strcpy(0x7202, 0x3c07);                   /* "From: " */
                ds_strcat(0x7202, 0x9fde);                   /* (organisation 1) */
                ds_strcat(0x7202, 0x3c0e);                   /* "/" */
                ds_strcat(0x7202, GCITY((s8)B(r + 0x7ccd), 0));
                ds_strcat(0x7202, 0x3c10);                   /* "\n" */
                g_08a6_name(p);
                ds_strcat(0x7202, 0x3c12);                   /* " has just returned from a trip to " */
                ds_strcat(0x7202, GCITY((s8)B(r + 0x7ccf), 0));
                ds_strcat(0x7202, 0x3c35);                   /* ".\n" */
                g_10c7_report(0x3c38);                       /* "Airport Surveillance" */
                SB(r + 0x7cc8, B(r + 0x7cc8) | 9);
            }
        }
    }
    /* one participant may move to another city */
    bool moved = false;
    for (s16 i = 0; i < W(0x97a2); i++) {
        if (moved || !(B(GPART(i, 0x26)) & 8)) continue;
        p = W(GPART(i, 0));
        if (!(B(GSITE(p, 6)) & 8)) continue;
        if (!(W(GSITE(p, 0xe)) > f_c169_random((s16)(0x80 / (W(0x7604) + 1))))) continue;
        if (W(GSITE(p, 4)) == W(0xa626)) continue;
        for (s16 t = 0; t < 4; t++) {
            s16 c = f_c169_random(0x10);
            if (g_07f3_presence(c, W(GSITE(p, 0))) == 0) continue;
            s16 q = g_4899_site(W(GSITE(p, 0)), c, 0, 0, 0);
            if (W(GSITE(q, 8)) != 0 || W(GSITE(q, 6)) != 0) continue;
            ds_strcpy(0x7202, 0x3c4d);                       /* "" */
            g_08a6_name(p);
            ds_strcat(0x7202, 0x3c4e);                       /* " seems to have departed from " */
            ds_strcat(0x7202, GCITY(W(GSITE(p, 4)), 0));
            ds_strcat(0x7202, 0x3c6c);                       /* ".\n" */
            g_10c7_report(0x3c6f);                           /* "Airport Surveillance" */
            g_7834_log(1, (s16)((p << 8) + W(GSITE(p, 4))));
            g_49d1_clear_site(q);
            SW(GSITE(p, 4), c);
            g_91fa_move(p, 8);
            SW(GSITE(p, 0xe), (s16)(W(GSITE(p, 0xe)) / 2));
            moved = true;
            break;
        }
    }
}
