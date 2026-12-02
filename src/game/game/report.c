/* GAME.EXE: what the CIA knows about a person (the dossier), and the
 * activity reports in it. */
#include "game_int.h"

/* 10F7:070F - travel distance between two cities (map coordinates +20/+21) */
s16 g_070f_city_distance(s16 a, s16 b) { return f_8383_city_distance(a, b); }

/* 10F7:055B (= FINAL 1100:81CF) - keep the words of DS:7202 whose bit
 * (word number mod n) is set in mask, "..." for the gaps */
void g_055b_partial(u16 mask, s16 n) { f_81cf_partial(mask, n); }

/* 10F7:80DF - the TEXT.DTA key "*MSGaabb" (DS:5554) */
void g_80df_msg_key(s16 a, s16 b) { f_7a37_msg_key(a, b); }

/* 10F7:801E - the text of event e (TEXT.DTA), appended to DS:7202 */
void g_801e_event_text(s16 e) {
    f_7992_event_text(e);
    s16 s = W(GPART((s8)B(GEVT(e, 0)), 0));
    SB(GORG(W(GSITE(s, 0)), 0x20), B(GORG(W(GSITE(s, 0)), 0x20)) | 1);
}

/* 10F7:5F21 - an activity report: what was seen (and with whom), and when.
 * Learning both sides of a meeting tells the other's report too. */
void g_5f21_report_text(s16 r) { f_71c7_report_text(r); }

/* 10F7:58DC - the dossier of site s's person: name, rank, organisation,
 * city, recruitment, role, status, and the activities seen. y == 0 opens
 * its own window (with the photo, if there is one). */
void g_58dc_dossier(s16 s, s16 x, s16 y) { f_6b82_dossier(s, x, y); }

/* 10F7:147D - a drawing from a table of 0x0C-byte records (DS): +0 kind
 * (0 line, 1 filled box, 2 repeat the previous +8 records +6 times moved
 * by +2/+4, 3 frame, -1 end), +2 x0, +4 y0, +6 x1, +8 y1, +A colour */
void g_147d_drawing(u16 table) {
    s16 dy = 0, dx = 0, idx = 0, count = 0;
    for (;;) {
        u16 r = (u16)(table + 0xc * idx);
        s16 kind = W(r);
        if (kind == -1) {
            idx = -1;
        } else if (kind == 0) {
            f_c018_line((s16)(W(r + 2) + dx), (s16)(W(r + 4) + dy), (s16)(W(r + 6) + dx), (s16)(W(r + 8) + dy), W(r + 10));
        } else if (kind == 1) {
            f_c0f4_fill_xyxy((s16)(W(r + 2) + dx), (s16)(W(r + 4) + dy), (s16)(W(r + 6) + dx), (s16)(W(r + 8) + dy), W(r + 10));
        } else if (kind == 2) {
            if (W(r + 10) == 0) {
                dy = 0; dx = 0;
                count = W(r + 6);
                SW(r + 10, 1);
            }
            if (--count == 0) {
                SW(r + 10, 0);
                dy = 0; dx = 0;
            } else {
                dx = (s16)(dx + W(r + 2));
                dy = (s16)(dy + W(r + 4));
                idx = (s16)(idx - (W(r + 8) + 1));
            }
        } else if (kind == 3) {
            s16 x0 = (s16)(W(r + 2) + dx), y0 = (s16)(W(r + 4) + dy);
            s16 x1 = (s16)(W(r + 6) + dx), y1 = (s16)(W(r + 8) + dy), c = W(r + 10);
            f_c018_line(x0, y0, x0, y1, c);
            f_c018_line(x0, y0, x1, y0, c);
            f_c018_line(x1, y1, x1, y0, c);
            f_c018_line(x1, y1, x0, y1, c);
        }
        if (++idx == 0) return;
    }
}

/* 10F7:10C7 - an intelligence report (DS:7202) comes in on the teletype,
 * line by line; a key finishes it */
void g_10c7_report(u16 source) {
    CaView *sv = SCREEN_VIEW;
    mgr_19_copy_rect(G, sv, 0, 0, 0x140, 200, PAGE1_VIEW, 0, 0);
    /* GFX#27(0x14FE, 0x14FE) */
    f1000_0602_fill(sv, 0, 0, 0x140, 100, 5);
    g_147d_drawing(0x1e22);
    f1000_0602_fill(sv, 0x32, 0x96, 0xdc, 0xd, 0xf);
    f_8bf1_text_centered(STR(source), 0xa0, 0x98, 0xc);
    f_8bf1_text_centered(STR(0x1e14), 0x40, 0xba, 10);   /* "Incoming Msg" */
    f_c018_line(0x31, 0x96, 0x31, 0xa2, 8);
    f_c018_line(0x10e, 0x96, 0x10e, 0xa2, 8);
    mgr_19_copy_rect(G, sv, 0, 100, 0x140, 100, PAGE2_VIEW, 0, 100);
    sv->page = 2;                                    /* the paper is typeset on page 2 */
    f1000_0602_fill(sv, 0x32, 0x44, 0xdc, 0x5f, 0xf);
    sv->bg = 0xf;
    s16 yend = g_0470_text(0x19, 0x3a, 0x4c, 5);
    sv->page = 0;
    f_9b17_flush();
    s16 d = (s16)(yend - 0x4c);
    s16 lines = d < 0 ? (s16)-((s16)-d >> 3) : (s16)(d >> 3);
    s16 L = 0, x = 0;
    for (; L < lines; L++) {
        mgr_19_copy_rect(G, sv, 0x31, (s16)(0x96 - 8 * L), 0xde, (s16)(8 * L + 0xd), sv, 0x31, (s16)(0x8e - 8 * L));
        f1000_0602_fill(sv, 0x32, 0x9b, 0xdc, 8, 0xf);
        f_041d_sound(0x1f);
        for (x = 0x34; x < 0xf0; x++) {
            mgr_19_copy_rect(G, PAGE2_VIEW, (s16)(x - 2), (s16)(8 * L + 0x4a), 2, 10, sv, (s16)(x - 2), 0x99);
            f_c018_line((s16)(x - 1), 0xa3, (s16)(x - 1), 0xa6, 7);
            f_2c60_sprite(0x6f, x, 0x9a);
            f_c082_delay((x & 7) == 0 ? 3 : 1);
            if (misc0_no_key() == 0) break;
        }
        f_041d_sound(0x20);
        f_c082_delay(0xf);
        mgr_19_copy_rect(G, PAGE2_VIEW, (s16)(x - 2), (s16)(8 * L + 0x4a), 0x20, 10, sv, (s16)(x - 2), 0x99);
        f1000_0602_fill(sv, (s16)(x - 1), 0xa3, 0x20, 4, 7);
        if (misc0_no_key() == 0) break;
    }
    s16 y2 = (s16)(0x8e - 8 * L);
    mgr_19_copy_rect(G, sv, 0x31, (s16)(0x96 - 8 * L), 0xde, (s16)(8 * L + 0xd), sv, 0x31, y2);
    f1000_0602_fill(sv, 0x32, 0x9b, 0xdc, 8, 0xf);
    mgr_19_copy_rect(G, sv, 0x31, y2, 0xde, (s16)(8 * L + 0x15), sv, 0x31, (s16)(0x88 - 8 * L));
    f1000_0602_fill(sv, 0x32, 0x9b, 0xdc, 8, 0xf);
    f_2c60_sprite(0x6f, 0x34, 0x9a);
    f_5f98_wait_key();
    mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0x140, 200, sv, 0, 0);
    /* GFX#27(0x149E, 0x14AE) */
}
