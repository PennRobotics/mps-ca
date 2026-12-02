/* GAME.EXE: the enemy's plan - which event can happen next, the activity
 * log the CIA's sources feed, buildings. */
#include "game_int.h"

/* 10F7:951C - may the player have a chance to catch participant p (site
 * index) in the act? Sets DS:557E and DS:1454 */
static s16 g_951c_chance(s16 p, s16 e) {
    (void)e;
    for (s16 k = 0; W(0x97a2) - W(0x7604) * 4 > k; k++)
        if (UW(GPART(k, 0x26)) & 0x100) SW(0x5580, W(GPART(k, 0)));
    if ((W(0x557e) == -1 || f_c169_random(8) < W(0x7604)) && W(GSITE(p, 0xe)) == -1 && W(0x7604) > 1 &&
        !(B(GSITE(p, 6)) & 0x40) && W(GSITE(W(0x5580), 0xe)) != -1) {
        SW(0x557e, p);
        SW(0x1454, p);
        return 1;
    }
    return 0;
}

/* 10F7:92B9 - can event e happen now? -1 if not; otherwise 1, or the
 * event it completes (same participant, same group). Participants come
 * out of hiding here. */
s16 g_92b9_event_ready(s16 e) {
    if (W(GEVT(e, 2)) != 999) return -1;
    s16 p = W(GPART((s8)B(GEVT(e, 0)), 0));
    if (W(GSITE(p, 0xe)) == -3 && W(GEVT(e, 0x2a)) != 0) return -1;
    for (s16 j = 0; j < e; j++)
        if (W(GEVT(j, 2)) == 999 && B(GEVT(e, 0)) == B(GEVT(j, 0))) return -1;
    if ((UW(GEVT(e, 0x26)) & 0xfff) == 0) {
        if (W(0x8ec6) <= 5) return -1;
        s16 a = W(GSITE(p, 0xe));
        if (a >= 0 || a == -3) return 1;
        g_951c_chance(p, e);
        return -1;
    }
    s16 q = B(GEVT(e, 0x26));                        /* the other participant (unsigned byte) */
    s16 pq = W(GPART(q, 0));
    bool gone = W(GSITE(pq, 0xe)) < 0 && W(GSITE(pq, 0xe)) != -3 && (UW(GEVT(e, 0x26)) & 0x1000);
    s16 found = -1;
    for (s16 j = 0; j < W(0x9688); j++) {
        if ((s8)B(GEVT(j, 0)) != q) continue;
        if (W(GEVT(e, 4)) == W(GEVT(j, 4))) { found = j; break; }
        if (W(GEVT(j, 2)) == 999 && !gone) return -1;
    }
    if (W(GSITE(p, 0xe)) == -1) { g_951c_chance(p, e); return -1; }
    if (W(GSITE(pq, 0xe)) == -1) { g_951c_chance(pq, e); return -1; }
    if (W(GSITE(p, 0xe)) == -2 && W(GSITE(pq, 0xe)) != -1) {
        SW(GSITE(p, 0xe), 0);
        ds_strcpy(0x7202, 0x3c86);                   /* "Bulletin:\n" */
        g_08a6_name(p);
        ds_strcat(0x7202, 0x3c91);                   /* " has come out of hiding!\n" */
        g_10c7_report(0x3cab);                       /* "Surveillance Team" */
        g_7834_log(9, p);
    }
    if (W(GSITE(pq, 0xe)) == -2 && W(GSITE(p, 0xe)) != -1) {
        SW(GSITE(pq, 0xe), 0);
        ds_strcpy(0x7202, 0x3cbd);                   /* "Bulletin:\n" */
        g_08a6_name(pq);
        ds_strcat(0x7202, 0x3cc8);                   /* " has come out of hiding!\n" */
        g_10c7_report(0x3ce2);                       /* "Surveillance Team" */
        g_7834_log(9, pq);
    }
    return found;
}

/* 10F7:7834 - add an entry to the activity log (DS:7CC2, 0x0E bytes):
 * +0 type, +2 time, +4 argument, +6 flags, +8 alert, +A site, +B city,
 * +C other site, +D its city */
void g_7834_log(s16 type, s16 arg) {
    u16 r = (u16)(0xe * W(0x8ec6));
    SW(r + 0x7cc4, W(0x7608));
    SW(r + 0x7cc2, type);
    SW(r + 0x7cc6, arg);
    SW(r + 0x7cc8, 0);
    SB(r + 0x7ccc, 0xff);
    SW(r + 0x7cca, 0);
    if (type == 0) {                                 /* an event */
        s16 p = W(GPART((s8)B(GEVT(arg, 0)), 0));
        SB(r + 0x7ccc, (u8)p);
        SB(r + 0x7ccd, B(GSITE(p, 4)));
        SW(r + 0x7cca, W(GSITE(p, 0xe)));
        if (UW(GEVT(arg, 0x26)) & 0xfff) {
            s16 q = W(GPART(B(GEVT(arg, 0x26)), 0));
            SB(r + 0x7cce, (u8)q);
            SB(r + 0x7ccf, B(GSITE(q, 4)));
        }
    }
    SW(0x8ec6, (s16)(W(0x8ec6) + 1));
    if (W(0x8ec6) > 0x7f) {
        ds_strcpy(0x7202, 0x3886);                   /* "NSYN Overflow\n" */
        g_3c87_dialog(0x7202, 0x32, 0x32);
    }
}

/* 10F7:4E4F - the building of organisation o in city c (DS:0494, 0x0C
 * bytes, DS:8ECE of them); with flags, it is added or its flags are
 * extended. -1 if there is none. */
s16 g_4e4f_building(s16 o, s16 c, u16 flags) {
    if (flags) SW(GCITY(c, 0x1c), (s16)(UW(GCITY(c, 0x1c)) | shl16(1, o & 0xff)));
    for (s16 k = 0; k < W(J(0x8ece)); k++) {
        u16 b = (u16)(0xc * k);
        if (W(b + J(0x494)) == o && W(b + J(0x496)) == c) {
            SW(b + J(0x498), (s16)(UW(b + J(0x498)) | flags));
            return W(b + J(0x498)) != 0 ? k : -1;
        }
    }
    if (flags == 0) return -1;
    u16 b = (u16)(0xc * W(J(0x8ece)));
    SW(b + J(0x494), o);
    SW(b + J(0x496), c);
    SW(b + J(0x498), (s16)flags);
    SW(b + J(0x49a), 0);
    SW(b + J(0x49e), 0);
    SW(b + J(0x49c), 0);
    SW(J(0x8ece), (s16)(W(J(0x8ece)) + 1));
    return (s16)(W(J(0x8ece)) - 1);
}
