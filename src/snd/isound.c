/* Port of ISOUND.CA (see isound.h). The driver is hand-written assembly;
 * functions are named after their offsets in its code segment and DS
 * offsets are the original ones. Sounds are sequences of 5-word notes:
 *   tone ("A"):  priority, ticks, divisor, second divisor, slide
 *   noise ("B"): priority, ticks, noise mask, base divisor, slide
 * ended by a zero word (a zero divisor or mask is a rest).
 * Quirks kept:
 * - resuming (sound 38) switches the speaker on whatever is playing, so
 *   after a pause with nothing playing PIT channel 2's last pitch sounds
 *   until the next sound ends;
 * - sound 35 sets the noise sequence's restart point even when its priority
 *   check turned it away;
 * - the car engine requests (26, 27) only patch sequences no request plays;
 * - a noise sound's last tick plays a low random pitch (mask and base
 *   FFFFh). */
#include "isound.h"
#include <stdlib.h>
#include <string.h>

#define IMAGE_DS 0x06F0u        /* the driver sets DS = 006Fh: data segment at image +06F0h */
#define DS_LEN   0x0FCBu        /* the data segment as stored in the file */

enum { H_NONE, H_FAST, H_SLOW };   /* what INT 8 points to: the BIOS, 05C2, 05FC */

struct CaIsound {
    u8 d[0x10000];              /* DS */
    u8 cs[2];                   /* CS:01A6: tick count */
    CaSpeakerWriteFn write;
    void *ctx;
    int handler;
    u16 pit;                    /* channel 0 divisor, 0 = 65536 */
    u8 p61;                     /* port 61h */
    bool waiting;               /* sound 28 (05A5) */
};

/* ------------------------------------------------------------- memory */
static inline u8 D(CaIsound *r, u16 o) { return r->d[o]; }
static inline void SD(CaIsound *r, u16 o, u8 v) { r->d[o] = v; }
static inline u16 DW(CaIsound *r, u16 o) { return (u16)(r->d[o] | r->d[(u16)(o + 1)] << 8); }
static inline void SDW(CaIsound *r, u16 o, u16 v) { r->d[o] = (u8)v; r->d[(u16)(o + 1)] = (u8)(v >> 8); }

enum {
    FAST_BIOS = 0x0F90,         /* byte: BIOS chain countdown at 300 Hz (16) */
    DIV = 0x0F91,               /* byte: tick countdown at 300 Hz (5), BIOS chain at 60 Hz (3) */
    SAVED = 0x0F92,             /* byte: FFh once the BIOS vector is saved */
    PRIO = 0x0F93,              /* priority of the sound playing */
    B_REP = 0x0F95,             /* noise sequence: repeats left */
    B_RESTART = 0x0F99, B_PTR = 0x0F9B,
    A_REP = 0x0F9D,             /* tone sequence: repeats left */
    A_RESTART = 0x0FA1, A_PTR = 0x0FA3,
    A_TICKS = 0x0FA5, B_TICKS = 0x0FA7,
    A_DIV = 0x0FA9,             /* tone: the divisor sounding */
    B_BASE = 0x0FAB,            /* noise: base divisor */
    DELTA = 0x0FAD,             /* tone: trill step (sign flips); noise: mask */
    SLIDE = 0x0FAF,
    TRILL = 0x0FB1,             /* trill period in updates; nonzero: tone sound (fast timer) */
    TRILL_CNT = 0x0FB3,
    ENGINE1 = 0x0FB5, ENGINE2 = 0x0FB7,
    TENSE_PICK = 0x0FB9, TENSE_RAND = 0x0FBB,
    TENSE = 0x0FBD,             /* sound 31 restarts itself */
    MODE = 0x0FC3,              /* byte: 1 fast timer, FFh slow, 0 none */
    NOISE = 0x0FC6,             /* noise generator */
    ON = 0x0FC9,                /* byte: FFh, 0 while paused */
    UPDATES = 0x0FCA,           /* byte: FFh, 0 while paused (the 300 Hz updates) */
    EMPTY = 0x0450,             /* a zero word: an ended sequence */
};

static u16 ticks(CaIsound *r) { return (u16)(r->cs[0] | r->cs[1] << 8); }

/* -------------------------------------------------------------- ports */
static void out(CaIsound *r, u16 port, u8 v) { if (r->write) r->write(r->ctx, port, v); }
/* 02EB: PIT channel 2's count */
static void count_02eb(CaIsound *r, u16 ax) { out(r, 0x42, (u8)ax); out(r, 0x42, (u8)(ax >> 8)); }
/* 0259: speaker off (IN 61h, AND FCh, OUT 61h) */
static void off_0259(CaIsound *r) { r->p61 &= 0xfc; out(r, 0x61, r->p61); }
/* 0458: speaker on */
static void on_0458(CaIsound *r) { r->p61 |= 3; out(r, 0x61, r->p61); }
/* 0454: channel 2 to a square wave, speaker on */
static void start_0454(CaIsound *r) { out(r, 0x43, 0xb6); on_0458(r); }

/* ------------------------------------------------------------- timer */
/* 0623: the 300 Hz handler */
static void fast_0623(CaIsound *r) {
    if (D(r, MODE) == 1) return;
    SD(r, MODE, 1);
    SD(r, FAST_BIOS, 0x10);
    r->handler = H_FAST;
    r->pit = 0x0f88;
}
/* 0655: the 60 Hz handler */
static void slow_0655(CaIsound *r) {
    if (D(r, MODE) == 0xff) return;
    SD(r, MODE, 0xff);
    SD(r, DIV, 3);
    r->handler = H_SLOW;
    r->pit = 0x4c90;
}
/* 0687: save INT 8 */
static void save_0687(CaIsound *r) {
    if (D(r, SAVED) != 0) return;
    SD(r, SAVED, 0xff);           /* (CS:05BE: the BIOS's vector) */
}
/* 06AE: restore INT 8 and the 18.2 Hz timer */
static void restore_06ae(CaIsound *r) {
    if (D(r, SAVED) == 0) return;
    SD(r, SAVED, 0);
    SD(r, MODE, 0);
    r->handler = H_NONE;
    r->pit = 0;
}

/* ------------------------------------------------------------- sounds */
/* inline at 01E3 and 02D3 */
static u16 noise_next(CaIsound *r) {
    u16 ax = (u16)(0x9248 + DW(r, NOISE));
    ax = (u16)(ax >> 3 | ax << 13);
    SDW(r, NOISE, ax);
    return ax;
}

/* 020B: silence and forget everything */
static void reset_020b(CaIsound *r) {
    static const u16 vars[] = { ENGINE1, ENGINE2, A_DIV, SLIDE, A_TICKS, B_TICKS, PRIO, B_REP, A_REP,
                                TRILL, TRILL_CNT };
    for (size_t i = 0; i < sizeof vars / sizeof vars[0]; i++) SDW(r, vars[i], 0);
    SDW(r, B_PTR, EMPTY);
    SDW(r, A_PTR, EMPTY);
    off_0259(r);
}

/* 03A6: the next tone note at bx */
static void tone_03a6(CaIsound *r, u16 bx) {
    SDW(r, PRIO, DW(r, bx)); bx += 2;
    SDW(r, A_TICKS, DW(r, bx)); bx += 2;
    u16 ax = DW(r, bx);
    SDW(r, A_DIV, ax); bx += 2;
    if (ax == 0) { SDW(r, A_PTR, bx); off_0259(r); return; }          /* 03E5 */
    SDW(r, DELTA, (u16)(ax - DW(r, bx))); bx += 2;
    SDW(r, SLIDE, DW(r, bx)); bx += 2;
    SDW(r, A_PTR, bx);
    start_0454(r);
    count_02eb(r, DW(r, A_DIV));
    if (DW(r, TRILL) == 0) return;
    fast_0623(r);
}

/* 0418: the next noise note at bx */
static void noise_0418(CaIsound *r, u16 bx) {
    SDW(r, NOISE, 0);
    SDW(r, PRIO, DW(r, bx)); bx += 2;
    SDW(r, B_TICKS, DW(r, bx)); bx += 2;
    u16 ax = DW(r, bx);
    SDW(r, DELTA, ax); bx += 2;
    if (ax == 0) { SDW(r, B_PTR, bx); off_0259(r); return; }          /* 0438 */
    SDW(r, B_BASE, DW(r, bx)); bx += 2;
    SDW(r, SLIDE, DW(r, bx)); bx += 2;
    SDW(r, B_PTR, bx);
    fast_0623(r);
    start_0454(r);
}

/* 0374: a tone sound (trill period cx), unless one of higher priority plays */
static void tone_0374(CaIsound *r, u16 bx, u16 cx) {
    if (DW(r, PRIO) > DW(r, bx)) return;
    SDW(r, TRILL, cx);
    SDW(r, B_TICKS, 0);                                                /* 038C */
    SDW(r, B_REP, 0);
    SDW(r, A_REP, 0);
    SDW(r, B_RESTART, EMPTY);
    SDW(r, A_RESTART, bx);
    tone_03a6(r, bx);
}

/* 03EF: a noise sound played 1 + ax times, unless one of higher priority plays */
static void noise_03ef(CaIsound *r, u16 bx, u16 ax) {
    if (DW(r, PRIO) > DW(r, bx)) return;
    SDW(r, TRILL, 0);
    SDW(r, A_TICKS, 0);
    SDW(r, A_REP, 0);
    SDW(r, B_REP, ax);
    SDW(r, A_RESTART, EMPTY);
    SDW(r, B_RESTART, bx);
    noise_0418(r, bx);
}

/* 012E: sound 31's two variants, picked at random each time round */
static void tense_012e(CaIsound *r) {
    u16 ax = (u16)(0x4567 + DW(r, TENSE_RAND));
    ax = (u16)(ax >> 3 | ax << 13);
    SDW(r, TENSE_RAND, ax);
    ax = (u16)((ax & 4) >> 2);
    SDW(r, TENSE_PICK, ax);
    u16 si = (u16)(0x466 + ax * 4);
    SDW(r, 0x432 + 4, DW(r, si));
    SDW(r, 0x432 + 0xc, DW(r, (u16)(si + 2)));
}
/* 0167, 0186: the engines' notes from the speed (0452 + 4 x speed) */
static void engine_0167(CaIsound *r) {
    u16 si = (u16)(0x452 + (u16)(DW(r, ENGINE1) << 2));
    SDW(r, 0x3a6 + 2, DW(r, si));
    SDW(r, 0x3a6 + 6, DW(r, (u16)(si + 2)));
}
static void engine_0186(CaIsound *r) {
    u16 si = (u16)(0x452 + (u16)(DW(r, ENGINE2) << 2));
    SDW(r, 0x3b2 + 2, DW(r, si));
    SDW(r, 0x3b2 + 6, DW(r, (u16)(si + 2)));
}

/* 0263: the tick (60 Hz) */
static void tick_0263(CaIsound *r) {
    u16 t = (u16)(ticks(r) + 1);
    r->cs[0] = (u8)t;
    r->cs[1] = (u8)(t >> 8);
    if (D(r, ON) != 0xff) return;
    if ((DW(r, A_TICKS) | DW(r, A_REP)) != 0) {
        /* 0321: a tone sound */
        SDW(r, A_TICKS, (u16)(DW(r, A_TICKS) - 1));
        if (DW(r, A_TICKS) == 0) {
            u16 bx = DW(r, A_PTR);
            if (DW(r, bx) != 0) { tone_03a6(r, bx); return; }
            if (DW(r, A_REP) == 0) {                                   /* 0350 */
                SDW(r, TRILL, 0);                                      /* 0304 */
                goto end_030a;
            }
            SDW(r, A_REP, (u16)(DW(r, A_REP) - 1));
            tone_03a6(r, DW(r, A_RESTART));
            return;
        }
        if (DW(r, A_DIV) == 0) return;                                 /* 0338 */
        SDW(r, A_DIV, (u16)(DW(r, A_DIV) + DW(r, SLIDE)));
        start_0454(r);
        count_02eb(r, DW(r, A_DIV));
        return;
    }
    if ((DW(r, B_TICKS) | DW(r, B_REP)) == 0) goto end_030a;
    SDW(r, B_TICKS, (u16)(DW(r, B_TICKS) - 1));
    if (DW(r, B_TICKS) == 0) {
        u16 bx = DW(r, B_PTR);
        if (DW(r, bx) != 0) { noise_0418(r, bx); return; }
        if (DW(r, B_REP) == 0) goto end_030a;                          /* 02F2 */
        SDW(r, B_REP, (u16)(DW(r, B_REP) - 1));
        noise_0418(r, DW(r, B_RESTART));
        return;
    }
    if (DW(r, DELTA) == 0) return;                                     /* 0298 */
    if (DW(r, B_TICKS) == 1 && DW(r, DW(r, B_PTR)) == 0 && DW(r, B_REP) == 0) {
        SDW(r, SLIDE, 0);
        SDW(r, NOISE, 0);
        SDW(r, B_BASE, 0xffff);
        SDW(r, DELTA, 0xffff);
    }
    SDW(r, B_BASE, (u16)(DW(r, B_BASE) + DW(r, SLIDE)));               /* 02C5 */
    count_02eb(r, (u16)((noise_next(r) & DW(r, DELTA)) + DW(r, B_BASE)));
    return;
end_030a:                                                              /* 030A */
    if (DW(r, TENSE) != 0) {
        tense_012e(r);
        noise_0418(r, 0x432);
        return;
    }
    reset_020b(r);
    slow_0655(r);
}

/* 01D5 (routine 4): the 300 Hz update between ticks: a new noise pitch, or
 * the trill */
static void update_01d5(CaIsound *r) {
    if (D(r, UPDATES) != 0xff) return;
    if (DW(r, TRILL) == 0) {
        count_02eb(r, (u16)((noise_next(r) & DW(r, DELTA)) + DW(r, B_BASE)));
        return;
    }
    if (DW(r, A_DIV) == 0) return;                                     /* 01A8 */
    SDW(r, TRILL_CNT, (u16)(DW(r, TRILL_CNT) - 1));
    if ((s16)DW(r, TRILL_CNT) > 0) return;
    SDW(r, TRILL_CNT, DW(r, TRILL));
    SDW(r, DELTA, (u16)-DW(r, DELTA));
    u16 ax = (u16)(DW(r, A_DIV) + DW(r, DELTA));
    count_02eb(r, ax);
    SDW(r, A_DIV, ax);
}

bool isound_irq(CaIsound *r) {
    switch (r->handler) {
    case H_FAST:                                                       /* 05C2 */
        SD(r, DIV, (u8)(D(r, DIV) - 1));
        if (D(r, DIV) == 0) { SD(r, DIV, 5); tick_0263(r); }
        else update_01d5(r);
        SD(r, FAST_BIOS, (u8)(D(r, FAST_BIOS) - 1));
        if (D(r, FAST_BIOS) != 0) return false;
        SD(r, FAST_BIOS, 0x10);
        return true;
    case H_SLOW:                                                       /* 05FC */
        tick_0263(r);
        SD(r, DIV, (u8)(D(r, DIV) - 1));
        if (D(r, DIV) != 0) return false;
        SD(r, DIV, 3);
        return true;
    default:
        return true;
    }
}

/* sound 28's loop (05A5): until every count is out */
static bool busy_05a5(const CaIsound *r) {
    static const u16 w[] = { B_REP, A_REP, B_TICKS, A_TICKS };
    for (int i = 0; i < 4; i++)
        if (r->d[w[i]] | r->d[w[i] + 1]) return true;
    return false;
}
bool isound_waiting(const CaIsound *r) { return r->waiting && busy_05a5(r); }

/* SND#1 n: the table at CS:0048 */
static void sound(CaIsound *r, s16 n) {
    switch (n) {
    case 0: case 1: reset_020b(r); return;
    case 2: noise_03ef(r, 0x46e, 4); return;
    case 3: noise_03ef(r, 0x8a, 0); return;
    case 4: noise_03ef(r, 0xa6, 0); return;
    case 5: tone_0374(r, 0xc2, 1); return;
    case 6: noise_03ef(r, 0x242, 7); return;
    case 7: noise_03ef(r, 0x24e, 0); return;
    case 8: noise_03ef(r, 0x25a, 0); return;
    case 9: noise_03ef(r, 0x266, 0); return;
    case 10: noise_03ef(r, 0x282, 0); return;
    case 11: noise_03ef(r, 0x2ac, 0); return;
    case 12: noise_03ef(r, 0x2b8, 0); return;
    case 13: tone_0374(r, 0x2c4, 1); return;
    case 14: tone_0374(r, 0x2d0, 1); return;
    case 15: tone_0374(r, 0x2dc, 1); return;
    case 16: noise_03ef(r, 0x2e8, 0); return;
    case 17: noise_03ef(r, 0x2f4, 0); return;
    case 18: tone_0374(r, 0x300, 1); return;
    case 19: tone_0374(r, 0x30c, 1); return;
    case 20: tone_0374(r, 0x318, 1); return;
    case 21: noise_03ef(r, 0x324, 0); return;
    case 22: noise_03ef(r, 0x330, 2); return;
    case 23: noise_03ef(r, 0x33c, 0); return;
    case 24: noise_03ef(r, 0x348, 0); return;
    case 25: noise_03ef(r, 0x39a, 0); return;
    case 28:                                                           /* 057C */
        noise_03ef(r, 0x3be, 0);
        r->waiting = true;
        return;
    case 29: noise_03ef(r, 0x3ca, 0); return;
    case 30: tone_0374(r, 0x426, 1); return;
    case 31: noise_03ef(r, 0x432, 0); return;
    case 32: noise_03ef(r, 0x444, 0); return;
    case 33: noise_03ef(r, 0x5c, 0); return;
    case 34: noise_03ef(r, 0x50, 0); return;
    case 35:                                                           /* 0493 */
        noise_03ef(r, 0x68, 0xff);
        SDW(r, B_RESTART, 0x72);
        return;
    case 36: noise_03ef(r, 0x7e, 0); return;
    case 37:                                                           /* 045F: pause */
        SD(r, ON, 0);
        SD(r, UPDATES, 0);
        off_0259(r);
        return;
    case 38:                                                           /* 046C: resume */
        SD(r, ON, 0xff);
        SD(r, UPDATES, 0xff);
        on_0458(r);
        return;
    case 45: tone_0374(r, 0xce, 1); return;
    case 46: noise_03ef(r, 0x1aa, 0); return;
    default: return;                                                   /* 26, 27, 39-44: RET */
    }
}

u16 isound_call(CaIsound *r, int routine, s16 arg1, s16 arg2, s16 arg3) {
    (void)arg3;
    r->waiting = false;
    switch (routine) {
    case 0:                                                            /* 00A6 */
        reset_020b(r);                                                 /* 0202 */
        save_0687(r);
        slow_0655(r);
        SD(r, ON, 0xff);
        return 0;
    case 1:                                                            /* 00CA */
        if (arg1 == 0x1f) SDW(r, TENSE, 1);
        else {
            SDW(r, TENSE, 0);
            if (arg1 == 0x1a) { SDW(r, ENGINE1, (u16)arg2); SDW(r, ENGINE2, 0); engine_0167(r); }
            else if (arg1 == 0x1b) { SDW(r, ENGINE2, (u16)arg2); SDW(r, ENGINE1, 0); engine_0186(r); }
        }
        /* JG: larger numbers do nothing; negative ones would jump through
         * the bytes before the table (no program sends one) */
        if (arg1 >= 0 && arg1 <= 0x2e) sound(r, arg1);
        return 0;
    case 2:                                                            /* 00BC */
        reset_020b(r);
        restore_06ae(r);
        return 0;
    case 4: update_01d5(r); return 0;                                  /* (uses the caller's DS) */
    case 5: return ticks(r);                                           /* 0126 */
    default: return 0;                                                 /* 3, 6-10: RETF */
    }
}

/* ------------------------------------------------------------ setup */
CaIsound *isound_create(const u8 *file, size_t len) {
    if (!file || len < 0x40) return NULL;
    size_t hdr = (size_t)(file[8] | file[9] << 8) * 16;
    if (hdr >= len || len - hdr < IMAGE_DS + DS_LEN) return NULL;
    const u8 *img = file + hdr;
    if (memcmp(img + 0x10, "CovertActIBM10-12-90", 20) != 0) return NULL;
    CaIsound *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    memcpy(r->d, img + IMAGE_DS, DS_LEN);
    memcpy(r->cs, img + 0x1a6, 2);
    return r;
}

void isound_destroy(CaIsound *r) { free(r); }
void isound_set_writer(CaIsound *r, CaSpeakerWriteFn fn, void *ctx) { r->write = fn; r->ctx = ctx; }
u16 isound_pit_divisor(const CaIsound *r) { return r->pit; }
bool isound_handler_installed(const CaIsound *r) { return r->handler != H_NONE; }
u8 *isound_ds(CaIsound *r) { return r->d; }
u8 *isound_cs_vars(CaIsound *r) { return r->cs; }
u8 isound_port61(const CaIsound *r) { return r->p61; }
