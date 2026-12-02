/* Port of TSOUND.CA (see tsound.h). The driver is hand-written assembly;
 * functions are named after their offsets in its code segment and DS
 * offsets are the original ones.
 *
 * A voice is 1Dh bytes (V_* below). A sequence is a byte stream: a byte
 * below 80h is a note length in ticks, followed by the period word (FFFFh:
 * a rest); a zero length ends the voice. Bytes from 80h are commands:
 *   80 n   loop: n > 0 repeats from the mark n times, 0 sets the mark
 *   F3 n   a second loop, the same way
 *   90 p w pitch slide: add w to the period every p ticks
 *   A0 b   volume envelope: low nibble the step, high nibble the period
 *   B0 n   the envelope and tremolo start when n ticks of the note are left
 *   C0 a   base attenuation
 *   D0 a   the envelope stops at attenuation a
 *   E0     no slide;  F1 n tremolo every n ticks;  F2 no tremolo
 *   F4     no slide, envelope or tremolo
 *   F5 m b addr  a random byte (rand & m) + b stored at addr
 *   F0 (and any other) restart the sequence, effects off
 * Quirks kept:
 * - the random numbers take in the carry flag (see tsound.h; inside the
 *   driver it comes from the instruction before the call, which for the
 *   tension music can be an address computation's carry);
 * - sound 23 sets one of its random bytes twice and another not at all;
 * - sound 12 starts two sequences on the effects voice, the second at once
 *   replacing the first. */
#include "tsound.h"
#include <stdlib.h>
#include <string.h>

#define IMAGE_DS 0x0A10u        /* the driver sets DS = 00A1h: data segment at image +0A10h */
#define DS_LEN   0x1880u

struct CaTsound {
    u8 d[0x10000];              /* DS */
    u8 cs[3];                   /* CS:00F5 tick count (word), CS:096C installed flag */
    CaPsgWriteFn write;
    void *ctx;
    u16 pit;
    s16 bp8, bp10;              /* SND#1's extra arguments, [bp+8] and [bp+0Ah] in the handlers */
};

/* ------------------------------------------------------------- memory */
static inline u8 D(CaTsound *r, u16 o) { return r->d[o]; }
static inline void SD(CaTsound *r, u16 o, u8 v) { r->d[o] = v; }
static inline u16 DW(CaTsound *r, u16 o) { return (u16)(r->d[o] | r->d[(u16)(o + 1)] << 8); }
static inline void SDW(CaTsound *r, u16 o, u16 v) { r->d[o] = (u8)v; r->d[(u16)(o + 1)] = (u8)(v >> 8); }
static u16 ticks(CaTsound *r) { return (u16)(r->cs[0] | r->cs[1] << 8); }

/* voices */
#define V1 0x50u
#define V2 0x6Du
#define V3 0x8Au
#define V4 0xA7u                /* the noise generator's */
#define V5 0xC4u                /* effects, on any generator */
enum {
    V_FREQ = 0,                 /* word: period, FFFFh a rest */
    V_SLIDE = 2,                /* word */
    V_SRATE = 4, V_SCNT = 5,
    V_ESTEP = 6, V_ERATE = 7, V_ECNT = 8,
    V_TDIR = 9,                 /* tremolo: +1 / -1 */
    V_TRATE = 0xA, V_TCNT = 0xB,
    V_L2CNT = 0xC, V_L2 = 0xD,  /* F3 loop: count, word target */
    V_L1CNT = 0xF, V_L1 = 0x10, /* 80 loop */
    V_START = 0x12, V_PTR = 0x14,
    V_HOLD = 0x16,
    V_ATT = 0x17,               /* attenuation byte as sent (latch, channel, value) */
    V_TATT = 0x18,              /* tremolo's */
    V_ELIM = 0x19,
    V_BASE = 0x1A,
    V_TICKS = 0x1B,             /* 0: idle */
    V_SAVED = 0x1C,             /* V_TICKS while paused */
    V_LEN = 0x1D,
};
#define F(v, f) ((u16)((v) + (f)))

enum {
    NOISE_LAST = 0xE1,          /* the noise control byte last sent */
    T_BEAT = 0xE2, T_BEATS = 0xE4,
    T_CUR = 0xE6,               /* tension level playing */
    T_LEVEL = 0xE8, T_ARG = 0xEA,
    T_ON = 0xEC, T_SAVED = 0xED,
    RAND = 0xEE,
    MUTE = 0xF0,                /* FFh: the tick sends nothing */
    BUSY = 0xF1,                /* FFh: a voice is being set up, the tick waits */
    DAC = 0xF4,                 /* FFh: INT 1Ah AH=81h said Tandy SL/TL sound */
    BIOS_DIV = 0xF7,
    END = 0x180C,               /* a sequence that ends at once */
};

/* --------------------------------------------------------------- chip */
static void out(CaTsound *r, u8 v) { if (r->write) r->write(r->ctx, v); }

/* 0285: DS:00EE = DS:00EE + 7131h + CF + ticks (ADC, ADC) */
static u16 rand_0285(CaTsound *r, int cf) {
    u32 s = (u32)DW(r, RAND) + 0x7131u + (u32)cf;
    u32 t = (u16)s + (u32)ticks(r) + (s >> 16);
    SDW(r, RAND, (u16)t);
    return (u16)t;
}

/* 011D / 0124: clear n bytes from o */
static void clear(CaTsound *r, u16 o, u16 n) { for (u16 i = 0; i < n; i++) SD(r, (u16)(o + i), 0); }

/* 0618: silence: every voice cleared, the generators set to quiet */
static void silence_0621(CaTsound *r) {
    static const u8 b[] = { 0x82, 0x00, 0xa3, 0x00, 0xc4, 0x00, 0xe3, 0x9f, 0xbf, 0xdf, 0xff };
    for (size_t i = 0; i < sizeof b; i++) out(r, b[i]);
}
static void silence_0618(CaTsound *r) {
    SD(r, BUSY, 0xff);
    clear(r, V1, 0xa0);
    SD(r, BUSY, 0);
    silence_0621(r);
}

/* 0439: a voice ends: its generator silenced, the record cleared */
static void end_0439(CaTsound *r, u16 di) {
    u8 al = D(r, F(di, V_ATT));
    if (al) out(r, al | 0x9f);
    clear(r, di, V_LEN);
}

/* 0224: the voice's period and attenuation to the chip */
static void output_0224(CaTsound *r, u16 di) {
    if (D(r, MUTE) == 0xff) return;
    u16 bx = DW(r, F(di, V_FREQ));
    if (bx == 0xffff) return;
    u8 lo = (u8)(bx & 0xf), hi = (u8)((bx >> 4) & 0x3f);
    u8 al = D(r, F(di, V_TRATE)) ? D(r, F(di, V_TATT)) : D(r, F(di, V_ATT));
    out(r, al);
    al = (u8)((al & 0xe0) | lo);
    if (al < 0xe0) { out(r, al); out(r, hi); return; }               /* 027E */
    /* the noise control: the noise voice leaves it to an effect playing a
     * low period there, and it is sent only when it changes (sending it
     * restarts the noise) */
    if (di == V4 && D(r, F(V5, V_TICKS)) != 0 && DW(r, F(V5, V_FREQ)) <= 7) return;
    if (al == D(r, NOISE_LAST)) return;
    SD(r, NOISE_LAST, al);
    out(r, al);
}

/* 0483: commands up to the next note length (returned; bx past it) */
static u8 commands_0483(CaTsound *r, u16 di, u16 *pbx) {
    u16 bx = *pbx;
    for (long guard = 0;; guard++) {
        if (guard > 0x100000) { *pbx = bx; return 0; }   /* no note: the original hangs; the voice ends */
        u8 al = D(r, bx++);
        if (!(al & 0x80)) { *pbx = bx; return al; }
        u8 arg = D(r, bx);
        switch (al) {
        case 0xc0:
            al = (u8)((D(r, F(di, V_BASE)) & 0xf0) | arg);
            SD(r, F(di, V_BASE), al);
            SD(r, F(di, V_ATT), al);
            bx++;
            break;
        case 0xa0:
            SD(r, F(di, V_ESTEP), arg & 0xf);
            SD(r, F(di, V_ERATE), arg >> 4);
            SD(r, F(di, V_ECNT), arg >> 4);
            bx++;
            break;
        case 0x90:
            SD(r, F(di, V_SRATE), arg);
            SD(r, F(di, V_SCNT), arg);
            bx++;
            SDW(r, F(di, V_SLIDE), DW(r, bx));
            bx += 2;
            break;
        case 0x80:                                                     /* 04D1 */
            bx++;
            if (D(r, F(di, V_L1CNT)) != 0) {
                SD(r, F(di, V_L1CNT), (u8)(D(r, F(di, V_L1CNT)) - 1));
                if (D(r, F(di, V_L1CNT)) != 0) goto again_04ee;
                goto mark_04df;
            }
            if (arg == 0) goto mark_04df;
            SD(r, F(di, V_L1CNT), arg);
        again_04ee:
            bx = DW(r, F(di, V_L1));
            SDW(r, F(di, V_L2), bx);
            break;
        mark_04df:
            SDW(r, F(di, V_L1), bx);
            SDW(r, F(di, V_L2), bx);
            break;
        case 0xf3:                                                     /* 04FA */
            bx++;
            if (D(r, F(di, V_L2CNT)) != 0) {
                SD(r, F(di, V_L2CNT), (u8)(D(r, F(di, V_L2CNT)) - 1));
                if (D(r, F(di, V_L2CNT)) != 0) goto again_0515;
                goto mark_0508;
            }
            if (arg == 0) goto mark_0508;
            SD(r, F(di, V_L2CNT), arg);
        again_0515:
            bx = DW(r, F(di, V_L2));
            break;
        mark_0508:
            SDW(r, F(di, V_L2), bx);
            break;
        case 0xb0: SD(r, F(di, V_HOLD), arg); bx++; break;
        case 0xd0: SD(r, F(di, V_ELIM), arg); bx++; break;
        case 0xf1:
            SD(r, F(di, V_TRATE), arg);
            SD(r, F(di, V_TCNT), arg);
            SD(r, F(di, V_TDIR), 1);
            bx++;
            break;
        case 0xf2:
            SDW(r, F(di, V_TRATE), 0);
            SD(r, F(di, V_TDIR), 0);
            break;
        case 0xe0:
            SDW(r, F(di, V_SLIDE), 0);
            SDW(r, F(di, V_SRATE), 0);
            break;
        case 0xf5: {                                                   /* 0567: after CMP, no carry */
            u8 rnd = (u8)rand_0285(r, 0);
            u16 cx = DW(r, bx);
            bx += 2;
            rnd = (u8)((rnd & (u8)cx) + (u8)(cx >> 8));
            SD(r, DW(r, bx), rnd);
            bx += 2;
            break;
        }
        case 0xf4:
            SD(r, F(di, V_TDIR), 0);
            SDW(r, F(di, V_TRATE), 0);
            SDW(r, F(di, V_SLIDE), 0);
            SDW(r, F(di, V_SRATE), 0);
            SD(r, F(di, V_ESTEP), 0);
            SDW(r, F(di, V_ERATE), 0);
            break;
        default:                                                       /* 0599: F0 and the rest */
            bx = DW(r, F(di, V_START));
            SDW(r, F(di, V_L2), bx);
            SDW(r, F(di, V_L1), bx);
            SD(r, F(di, V_HOLD), 0xff);
            SDW(r, F(di, V_SLIDE), 0);
            SDW(r, F(di, V_ESTEP), 0);
            SDW(r, F(di, V_TRATE), 0);
            break;
        }
    }
}

/* 042D: the note is over: the next one, or the voice ends */
static void next_042d(CaTsound *r, u16 di) {
    u16 bx = DW(r, F(di, V_PTR));
    if (D(r, bx) == 0) { end_0439(r, di); return; }
    u8 len = commands_0483(r, di, &bx);                                /* 044F */
    SD(r, F(di, V_TICKS), len);
    if (len == 0) { end_0439(r, di); return; }
    u8 al = D(r, F(di, V_BASE));
    SD(r, F(di, V_ATT), al);
    if (D(r, F(di, V_TRATE)) != 0) SD(r, F(di, V_TATT), al);
    u16 ax = DW(r, bx);
    SDW(r, F(di, V_FREQ), ax);
    bx += 2;
    SDW(r, F(di, V_PTR), bx);
    if (ax != 0xffff) { output_0224(r, di); return; }
    out(r, D(r, F(di, V_BASE)) | 0x9f);                                /* 0478: a rest */
}

/* 016A: one voice's tick */
static void voice_016a(CaTsound *r, u16 di) {
    if (D(r, F(di, V_TICKS)) == 0) return;
    SD(r, F(di, V_TICKS), (u8)(D(r, F(di, V_TICKS)) - 1));
    if (D(r, F(di, V_TICKS)) == 0) { next_042d(r, di); return; }
    if (DW(r, F(di, V_FREQ)) == 0xffff) return;
    /* the envelope, once the note is down to its hold time */
    if (!(D(r, F(di, V_HOLD)) < D(r, F(di, V_TICKS))) && D(r, F(di, V_ERATE)) != 0) {
        SD(r, F(di, V_ECNT), (u8)(D(r, F(di, V_ECNT)) - 1));
        if (D(r, F(di, V_ECNT)) == 0) {
            SD(r, F(di, V_ECNT), D(r, F(di, V_ERATE)));
            u8 att = D(r, F(di, V_ATT));
            u8 hi = att & 0xf0, lo = att & 0x0f;
            if (lo != D(r, F(di, V_ELIM)))
                SD(r, F(di, V_ATT), (u8)(((lo + D(r, F(di, V_ESTEP))) & 0xf) | hi));
        }
    }
    /* 01AD: the pitch slide */
    if (D(r, F(di, V_SCNT)) != 0) {
        SD(r, F(di, V_SCNT), (u8)(D(r, F(di, V_SCNT)) - 1));
        if (D(r, F(di, V_SCNT)) == 0) {
            SD(r, F(di, V_SCNT), D(r, F(di, V_SRATE)));
            SDW(r, F(di, V_FREQ), (u16)((DW(r, F(di, V_FREQ)) + DW(r, F(di, V_SLIDE))) & 0x3ff));
        }
    }
    /* 01C8: the tremolo: one step up or down from the attenuation, and back */
    if (D(r, F(di, V_TCNT)) == 0) {
        if (!(D(r, F(di, V_TICKS)) >= D(r, F(di, V_HOLD))) && D(r, F(di, V_ERATE)) != 0) goto out_0224;
    }
    SD(r, F(di, V_TCNT), (u8)(D(r, F(di, V_TCNT)) - 1));               /* 01DC */
    if (D(r, F(di, V_TCNT)) == 0) {
        SD(r, F(di, V_TCNT), D(r, F(di, V_TRATE)));
        u8 al = D(r, F(di, V_TATT));
        if (al == 0) al = D(r, F(di, V_ATT));
        u8 hi = al & 0xf0, lo = al & 0x0f;
        if (lo != 0xf) {
            lo = (u8)((lo + D(r, F(di, V_TDIR))) & 0x0f);
            u8 ah = (u8)(hi | lo);
            SD(r, F(di, V_TATT), ah);
            u8 att = D(r, F(di, V_ATT));
            if (ah != att && (u8)(ah + 1) != att && (u8)(ah - 1) != att) {
                SD(r, F(di, V_TATT), att);
                SD(r, F(di, V_TDIR), D(r, F(di, V_TDIR)) ^ 0xfe);
            }
        }
    }
out_0224:
    output_0224(r, di);
}

/* 05E8: a sequence on a voice (al: the attenuation byte that picks its generator) */
static void start_05e8(CaTsound *r, u16 di, u8 al, u16 bx) {
    u8 ah = D(r, BUSY);
    SD(r, BUSY, 0xff);
    end_0439(r, di);
    SD(r, F(di, V_BASE), al);
    SDW(r, F(di, V_L2), bx);
    SDW(r, F(di, V_L1), bx);
    SDW(r, F(di, V_START), bx);
    SDW(r, F(di, V_PTR), bx);
    SD(r, F(di, V_HOLD), 0xff);
    SD(r, F(di, V_ELIM), 0xf);
    SD(r, F(di, V_TICKS), 1);
    SD(r, BUSY, ah);
}
static void v1_05c7(CaTsound *r, u16 bx) { start_05e8(r, V1, 0x93, bx); }
static void v2_05d0(CaTsound *r, u16 bx) { start_05e8(r, V2, 0xb3, bx); }
static void v3_05d9(CaTsound *r, u16 bx) { start_05e8(r, V3, 0xd3, bx); }
static void v4_05e2(CaTsound *r, u16 bx) { start_05e8(r, V4, 0xf3, bx); }
/* 065A-0669: the effects voice on generator 0-3 */
static void fx_065a(CaTsound *r, u16 bx, int gen) { start_05e8(r, V5, (u8)(0x93 + 0x20 * gen), bx); }

/* --------------------------------------------------------- tension music */
static void notes_02fd(CaTsound *r, u8 al) {
    SD(r, 0x15b4, al); SD(r, 0x15d3, al); SD(r, 0x15f2, al); SD(r, 0x1611, al);
}
static void stop_02ca(CaTsound *r) {
    SD(r, T_ON, 0);
    SDW(r, F(V1, V_PTR), END);
    SDW(r, F(V2, V_PTR), END);
    SDW(r, F(V3, V_PTR), END);
    SDW(r, T_CUR, 0);
}
static void stop_bass_02e6(CaTsound *r) { SDW(r, F(V1, V_PTR), END); }
static void stop_upper_02ef(CaTsound *r) {
    SDW(r, F(V2, V_PTR), END);
    SDW(r, F(V3, V_PTR), END);
    notes_02fd(r, 7);
}

/* 0294: the bass: a new riff when it starts, a random next one as it ends */
static void bass_0294(CaTsound *r) {
    if (DW(r, F(V1, V_TICKS)) == 0) {                                 /* (a word: TICKS and SAVED) */
        SDW(r, T_BEATS, 0x70);                                         /* 02B5 */
        SDW(r, T_BEAT, 0x72);
        notes_02fd(r, 7);
        v1_05c7(r, 0x15b1);
        return;
    }
    if (DW(r, F(V1, V_TICKS)) != 1) return;
    u16 ax = (u16)(rand_0285(r, 0) & 6);                               /* after CMP equal: no carry */
    SDW(r, F(V1, V_START), DW(r, (u16)(0x168d + ax)));
}

/* 03C6: the melody's next phrase, by level; cf the carry left before.
 * Returns the carry the last addition leaves. */
static int phrase_03c6(CaTsound *r, int cf_unused) {
    (void)cf_unused;
    u16 lvl = (u16)(DW(r, T_LEVEL) - 1);
    int cf = (lvl >> 12) & 1;                                          /* the last SHL's */
    u16 bx = (u16)(lvl << 4);
    u16 ax = rand_0285(r, cf);
    u16 base;
    if (DW(r, T_LEVEL) == 1) { ax &= 0x1e; base = 0x162d; }
    else { ax &= 0xe; base = 0x163d; }
    ax = (u16)(ax + bx);
    u32 sum = (u32)base + ax;
    SDW(r, F(V3, V_START), DW(r, (u16)sum));
    return (int)(sum >> 16);
}
/* 03B8: the melody voice, when free; returns the carry left */
static int melody_03b8(CaTsound *r) {
    if (D(r, F(V3, V_TICKS)) != 0) return 0;                           /* CMP x,0 */
    v3_05d9(r, 0x105b);
    return phrase_03c6(r, 0);
}
/* 0421: the melody's note length */
static void length_0421(CaTsound *r, u16 ax) {
    int cf = ax & 1;
    ax >>= 1;
    SD(r, 0x105b, (u8)ax);
    ax = (u16)(ax + cf);
    SD(r, 0x105e, (u8)ax);
}
/* 03FB: the melody's tempo from the level and the argument */
static void tempo_03fb(CaTsound *r, int cf) {
    u16 ax = (u16)((rand_0285(r, cf) & 0xff) + 1);
    u16 bx = DW(r, T_LEVEL);
    ax = (u16)(ax / bx);
    bx = (u16)(ax | 1);
    ax = (u16)((u32)DW(r, T_ARG) * 0x14);
    ax = (u16)(ax + bx);
    if ((s16)ax > 0xff) ax = 0xff;
    length_0421(r, ax);
}

/* 032F: levels 1-3 */
static void low_032f(CaTsound *r) {
    if (DW(r, T_CUR) >= 4) {
        stop_bass_02e6(r);
        stop_upper_02ef(r);
    }
    int cf = melody_03b8(r);
    tempo_03fb(r, cf);
}
/* 034A: levels from 4: the bass, and at 5 the pulsing chords */
static void high_034a(CaTsound *r) {
    bass_0294(r);
    if (DW(r, T_BEAT) == 0) SDW(r, T_BEAT, DW(r, T_BEATS));
    SDW(r, T_BEAT, (u16)(DW(r, T_BEAT) - 1));
    if (DW(r, T_LEVEL) == 5) {
        if (DW(r, T_CUR) != 5) {                                       /* 037F */
            notes_02fd(r, 3);
            v2_05d0(r, 0x105b);
            SDW(r, F(V2, V_START), 0x151d);
            v3_05d9(r, 0x105b);
            u16 ax = (u16)(DW(r, T_BEAT) - 1);
            if ((s16)ax < 0) ax = DW(r, T_BEATS);
            length_0421(r, ax);
        }
        if (D(r, F(V3, V_TICKS)) == 1) phrase_03c6(r, 0);             /* 03AD */
        return;
    }
    if (DW(r, T_CUR) != 4 && DW(r, T_CUR) == 5) stop_upper_02ef(r);
    int cf = melody_03b8(r);
    tempo_03fb(r, cf);
}

/* 030A: from the tick while the tension music is on */
static void tension_030a(CaTsound *r) {
    if (DW(r, T_LEVEL) == 0 || DW(r, T_ARG) == 0) { stop_02ca(r); return; }
    if (DW(r, T_LEVEL) < 4) low_032f(r);
    else high_034a(r);
    SDW(r, T_CUR, DW(r, T_LEVEL));
}

/* 0131: the tick (60.88 Hz); cf: the interrupted code's carry */
static void tick_0131(CaTsound *r, int cf) {
    u16 t = (u16)(ticks(r) + 1);
    r->cs[0] = (u8)t;
    r->cs[1] = (u8)(t >> 8);
    rand_0285(r, cf);
    if (D(r, BUSY) == 0xff) return;
    if (D(r, T_ON) != 0) tension_030a(r);
    static const u16 v[] = { V1, V2, V3, V4, V5 };
    for (int i = 0; i < 5; i++) voice_016a(r, v[i]);
}

bool tsound_irq(CaTsound *r) {
    if (!r->cs[2]) return true;                                        /* the BIOS's */
    tick_0131(r, 0);                                                   /* 096D */
    SD(r, BIOS_DIV, (u8)(D(r, BIOS_DIV) - 1));
    if (D(r, BIOS_DIV) != 0) return false;
    SD(r, BIOS_DIV, 3);
    return true;
}

/* ------------------------------------------------------------- sounds */
/* 084A: a random length 6-13 */
static u8 len_084a(CaTsound *r) { return (u8)((rand_0285(r, 0) & 7) + 6); }

/* 085C: three voices of drones with random lengths */
static void drone_085c(CaTsound *r) {
    u8 al = len_084a(r);
    SD(r, 0x1829, al); SD(r, 0x1848, al); SD(r, 0x1867, al);
    al = len_084a(r);
    SD(r, 0x182c, al); SD(r, 0x184b, al); SD(r, 0x184b, al);
    len_084a(r);
    v2_05d0(r, 0x1823);
    v3_05d9(r, 0x1842);
    fx_065a(r, 0x1861, 0);
}

/* 0895: the engine at speed [bp+8] (0: the drones) */
static void engine_0895(CaTsound *r, u16 bx) {
    if (D(r, F(V1, V_TICKS)) == 0) v1_05c7(r, 0x1817);
    u16 ax = (u16)r->bp8;
    if (ax == 0) {                                                     /* 0854 */
        SDW(r, F(V1, V_START), 0x1823);
        drone_085c(r);
        return;
    }
    SD(r, 0x181a, (u8)bx);
    bx = (u16)((bx & 0xff00) | (u8)(4 - (u8)ax));
    SDW(r, 0x181d, bx);
    SD(r, 0x1818, (u8)(7 - ax));
    ax = (u16)(ax << 2);
    SD(r, 0x181f, (u8)(0x18 - ax));
    ax = (u16)(ax << 1);
    SDW(r, 0x1820, (u16)(0x3d0 - ax));
}

/* 078B: sounds 13 and 15 */
static void alarm_078b(CaTsound *r, u8 al, u8 bl, u8 cl) {
    SD(r, 0x1789, al);
    SD(r, 0x1790, bl);
    SD(r, 0x1799, al);
    SD(r, 0x1794, cl);
    fx_065a(r, 0x1770, 2);
    v4_05e2(r, 0x1788);
}

static void four_voices(CaTsound *r, u16 a, u16 b, u16 c, u16 d) {
    v1_05c7(r, a); v2_05d0(r, b); v3_05d9(r, c); v4_05e2(r, d);
}

/* SND#1 n: the table at CS:0048 */
static void sound(CaTsound *r, s16 n) {
    switch (n) {
    case 0: silence_0618(r); return;
    case 1:                                                            /* 094F: every voice ends */
        SDW(r, F(V1, V_PTR), END); SDW(r, F(V2, V_PTR), END); SDW(r, F(V3, V_PTR), END);
        SDW(r, F(V4, V_PTR), END); SDW(r, F(V5, V_PTR), END);
        return;
    case 2: four_voices(r, 0xf8, 0x2b7, 0x3da, 0x503); return;
    case 3:                                                            /* 07C5 */
        v4_05e2(r, 0x17b2); SDW(r, F(V4, V_L2), END);
        SDW(r, F(V4, V_L2), 0x17ac);
        return;
    case 4:                                                            /* 07B5 */
        v4_05e2(r, 0x17be); SDW(r, F(V4, V_L2), END);
        SDW(r, F(V4, V_L2), 0x17ac);
        return;
    case 5: v4_05e2(r, 0x16f9); return;
    case 6: v4_05e2(r, 0x179e); return;
    case 7: v4_05e2(r, 0x1802); return;
    case 8: v4_05e2(r, 0x17fa); return;
    case 9: v4_05e2(r, 0x1755); return;
    case 10: fx_065a(r, 0x16c9, 2); return;
    case 11: v4_05e2(r, 0x16d5); return;
    case 12: fx_065a(r, 0x17ca, 1); fx_065a(r, 0x17d4, 2); return;
    case 13: alarm_078b(r, 8, 2, 0xa); return;
    case 14: fx_065a(r, 0x1761, 2); return;
    case 15: alarm_078b(r, 0xc, 7, 0xe); return;
    case 16: fx_065a(r, 0x16a1, 2); return;
    case 17: fx_065a(r, 0x1695, 2); return;
    case 18: SD(r, 0x1815, 0); fx_065a(r, 0x180d, 2); return;
    case 19: v1_05c7(r, 0x17ec); return;
    case 20: v1_05c7(r, 0x17de); return;
    case 23: drone_085c(r); return;
    case 26: engine_0895(r, 0x18); return;
    case 27: engine_0895(r, 0x200); return;
    case 28: v4_05e2(r, 0x16e1); return;
    case 29: v4_05e2(r, 0x16ed); return;
    case 30: SD(r, 0x1815, 0xff); fx_065a(r, 0x180d, 2); return;
    case 31: v4_05e2(r, 0x1705); return;
    case 32: v4_05e2(r, 0x16fd); return;
    case 33: v4_05e2(r, 0x17b2); SDW(r, F(V4, V_L2), END); return;
    case 34: v4_05e2(r, 0x17be); SDW(r, F(V4, V_L2), END); return;
    case 35: v3_05d9(r, 0x172b); v4_05e2(r, 0x1737); return;
    case 36: v3_05d9(r, 0x1715); v4_05e2(r, 0x1721); return;
    case 37: {                                                         /* 08ED: pause */
        static const u16 v[] = { V1, V2, V3, V4, V5 };
        SD(r, T_SAVED, D(r, T_ON));
        SD(r, T_ON, 0);
        for (int i = 0; i < 5; i++) SD(r, F(v[i], V_SAVED), D(r, F(v[i], V_TICKS)));
        for (int i = 0; i < 5; i++) SD(r, F(v[i], V_TICKS), 0);
        silence_0621(r);
        return;
    }
    case 38: {                                                         /* 092A: resume */
        static const u16 v[] = { V1, V2, V3, V4, V5 };
        SD(r, T_ON, D(r, T_SAVED));
        for (int i = 0; i < 5; i++) SD(r, F(v[i], V_TICKS), D(r, F(v[i], V_SAVED)));
        return;
    }
    case 39: four_voices(r, 0xf0a, 0xf6e, 0xfd2, 0x102a); return;
    case 40: four_voices(r, 0x82b, 0x88f, 0x8f3, 0x90b); return;
    case 41: four_voices(r, 0xbf7, 0xd11, 0xd93, 0xe71); return;
    case 42: four_voices(r, 0x5f8, 0x67f, 0x702, 0x7dc); return;
    case 43: four_voices(r, 0x932, 0xad6, 0xb49, 0xbc2); return;
    case 44:                                                           /* 08DB: the tension music */
        SDW(r, T_LEVEL, (u16)r->bp8);
        SDW(r, T_ARG, (u16)r->bp10);
        SD(r, T_ON, 0xff);
        return;
    case 45: v3_05d9(r, 0x16b8); return;
    case 46:                                                           /* 07ED */
        v3_05d9(r, 0x1062);
        v2_05d0(r, 0x1062);
        SDW(r, F(V3, V_L2), 0x1151);
        SDW(r, F(V2, V_L2), 0x117c);
        SD(r, F(V2, V_TICKS), 0x15);
        SDW(r, F(V2, V_FREQ), 0xffff);
        return;
    default: return;                                                   /* 21, 22, 24, 25: RET */
    }
}

u16 tsound_call(CaTsound *r, int routine, s16 arg1, s16 arg2, s16 arg3) {
    switch (routine) {
    case 0:                                                            /* 00A6 */
        silence_0618(r);
        SD(r, DAC, 0);                                                 /* INT 1Ah AH=81h: not there */
        if (!r->cs[2]) {                                               /* 0998 */
            r->cs[2] = 0xff;
            SD(r, BIOS_DIV, 3);
            r->pit = 0x4c90;
        }
        SD(r, BUSY, 0);
        SD(r, MUTE, 0);
        return 0;
    case 1:                                                            /* 00D8 */
        r->bp8 = arg2;
        r->bp10 = arg3;
        /* JG: larger numbers do nothing; negative ones would jump through
         * the bytes before the table (no program sends one) */
        if (arg1 >= 0 && arg1 <= 0x2e) sound(r, arg1);
        return 0;
    case 2:                                                            /* 010F */
        silence_0618(r);
        if (r->cs[2] == 0xff) {                                        /* 09D8 */
            r->cs[2] = 0;
            r->pit = 0;
        }
        return 0;
    case 3: tick_0131(r, 0); return 0;                                 /* 00F7: a tick by hand */
    case 5: return ticks(r);                                           /* 010A */
    default: return 0;                                                 /* 4, 6-10: RETF */
    }
}

/* ------------------------------------------------------------ setup */
CaTsound *tsound_create(const u8 *file, size_t len) {
    if (!file || len < 0x40) return NULL;
    size_t hdr = (size_t)(file[8] | file[9] << 8) * 16;
    if (hdr >= len || len - hdr < IMAGE_DS + DS_LEN) return NULL;
    const u8 *img = file + hdr;
    if (memcmp(img + 0x10, "Tandy Covert10-09-90", 20) != 0) return NULL;
    CaTsound *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    memcpy(r->d, img + IMAGE_DS, DS_LEN);
    r->cs[0] = img[0xf5];
    r->cs[1] = img[0xf6];
    r->cs[2] = img[0x96c];
    return r;
}

void tsound_destroy(CaTsound *r) { free(r); }
void tsound_set_writer(CaTsound *r, CaPsgWriteFn fn, void *ctx) { r->write = fn; r->ctx = ctx; }
u16 tsound_pit_divisor(const CaTsound *r) { return r->pit; }
bool tsound_handler_installed(const CaTsound *r) { return r->cs[2] != 0; }
u8 *tsound_ds(CaTsound *r) { return r->d; }
u8 *tsound_cs_vars(CaTsound *r) { return r->cs; }
