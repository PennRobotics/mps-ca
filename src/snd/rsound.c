/* Port of RSOUND.CA (see rsound.h). Functions are named after their offsets
 * in the driver's code segment; DS offsets are the original ones. The
 * routines from 0E02 to 1772 were compiled C (the voice loop, the sequence
 * interpreter and its MIDI helpers); the rest is hand-written assembly.
 * Quirks kept:
 * - the MIDI helpers send a status byte only when it differs from the last
 *   one they sent (DS:2D9C), but pause and resume (0A21, 0A65) send their
 *   own status bytes without updating it, so the next message may go out
 *   without the status byte it needs;
 * - stopping the engine twice sends the "previous note" FFh as a data byte;
 * - the tension music's random numbers (0C3B) start with ADC: the carry is
 *   whatever the instruction before the call left. */
#include "rsound.h"
#include <stdlib.h>
#include <string.h>

#define IMAGE_DS 0x1780u        /* the driver sets DS = 0178h: data segment at image +1780h */
#define DS_LEN   0x2D9Fu        /* initialised data in the file; BSS follows */

struct CaRsound {
    u8 d[0x10000];              /* DS */
    u8 cs[0x13];                /* CS:0048..005A: old INT 8 and 0Ah vectors, flags, counters, tick count */
    CaMpuWriteFn write;
    void *ctx;
    bool handler;               /* INT 8 points to the driver's 029D */
    u16 pit;                    /* channel 0 divisor, 0 = 65536 */
    u16 bp8, bp10;              /* SND#1's extra arguments, [bp+8] and [bp+0Ah] in the handlers */
};

/* ------------------------------------------------------------- memory */
static inline u8 D(CaRsound *r, u16 o) { return r->d[o]; }
static inline void SD(CaRsound *r, u16 o, u8 v) { r->d[o] = v; }
static inline u16 DW(CaRsound *r, u16 o) { return (u16)(r->d[o] | r->d[(u16)(o + 1)] << 8); }
static inline void SDW(CaRsound *r, u16 o, u16 v) { r->d[o] = (u8)v; r->d[(u16)(o + 1)] = (u8)(v >> 8); }
/* CS variables, as offsets from CS:0048 */
enum { CS_OLD8 = 0, CS_OLD0A = 4, CS_TIMER = 9, CS_CHAIN = 0xB, CS_INIT = 0xC, CS_TICKS = 0x11 };
static inline u16 ticks(CaRsound *r) { return (u16)(r->cs[CS_TICKS] | r->cs[CS_TICKS + 1] << 8); }

/* DS variables */
enum {
    SYSEX_DONE = 0x17E8,        /* FFh once the sounds are in the MT-32 */
    SYSEX_SUM = 0x17E9,         /* Roland checksum of the message being sent */
    CAL_SUM = 0x17EC, CAL_DELAY = 0x17EE,
    RAND = 0x17F2,              /* 020F's generator */
    T_COUNT = 0x180A, T_PERIOD = 0x180C, T_LAST = 0x180E,
    T_LEVEL = 0x1810, T_SPEED = 0x1812, T_ON = 0x1814, T_RAND = 0x1815,
    E_BASE = 0x187F, E_LBASE = 0x1881, E_SPEED = 0x1883, E_LSPEED = 0x1885, E_NOTE = 0x1887,
    SYSEX_HDR = 0x1889,         /* F0 41 10 16 12, FFh-terminated */
    DISPLAY = 0x188F,           /* "Covert Action" on the MT-32's display */
    RUNNING = 0x2D9C, STATUS = 0x2D9D, CHORD = 0x2D9E,
    PLAYING = 0x2DA0,           /* 0: the timer leaves the voices alone */
    VOICES = 0x2DA2,            /* 8 voices of 22h bytes */
    CHANNEL = 0x2EB2,           /* MIDI channel of the voice being run */
    HELD = 0x2EB4,              /* 4 sounding notes per channel, FFh = none */
    SILENCE = 0x0050,           /* a sequence that silences its voice */
};
#define VOICE(i) ((u16)(VOICES + 0x22 * (i)))
/* voice record */
enum {
    V_DUR = 0, V_BSTEP = 1, V_VSTEP = 2, V_PSTEP = 3, V_NOTE = 4, V_PROG = 5, V_VEL = 6, V_GATE = 7,
    V_OFF = 8, V_VCNT = 9, V_BCNT = 0xA, V_PCNT = 0xB, V_VOL = 0xC, V_BEND = 0xD, V_PAN = 0xE,
    V_VRATE = 0xF, V_BRATE = 0x10, V_PRATE = 0x11, V_BLEFT = 0x12,
    V_START = 0x14, V_PTR = 0x16, V_LOOP1 = 0x18, V_LOOP2 = 0x1A, V_CNT1 = 0x1C, V_CNT2 = 0x1E, V_NEXT = 0x20,
};

/* ------------------------------------------------------------ MPU-401 */
/* 048A: a data byte (the driver waits for the port, then drains its input) */
static void out_048a(CaRsound *r, u8 v) { if (r->write) r->write(r->ctx, 0, v); }
/* 044E: a command, acknowledged */
static void cmd_044e(CaRsound *r, u8 v) { if (r->write) r->write(r->ctx, 1, v); }
/* 04C3: reset (up to 5 tries); AX 0 = acknowledged, 52h = no MPU-401 */
static u16 reset_04c3(CaRsound *r) { cmd_044e(r, 0xff); return 0; }
/* 0480: a byte of a SysEx message's body */
static void out_sum_0480(CaRsound *r, u8 v) { SD(r, SYSEX_SUM, (u8)(D(r, SYSEX_SUM) + v)); out_048a(r, v); }

/* 0406: SysEx: the DT1 header, the FFh-terminated address and data at msg,
 * the checksum, F7. A delay loop of DS:17EE turns follows. */
static void sysex_0406(CaRsound *r, u16 msg) {
    for (u16 p = SYSEX_HDR; D(r, p) != 0xff; p++) out_048a(r, D(r, p));
    SD(r, SYSEX_SUM, 0);
    for (u16 p = msg; D(r, p) != 0xff; p++) out_sum_0480(r, D(r, p));
    out_048a(r, (u8)(((D(r, SYSEX_SUM) ^ 0xff) + 1) & 0x7f));
    out_048a(r, 0xf7);
}

/* --------------------------------------------- MIDI helpers (compiled C) */
static void status(CaRsound *r, u8 st) {
    SD(r, STATUS, st);
    if (D(r, STATUS) != D(r, RUNNING)) {
        out_048a(r, D(r, STATUS));
        SD(r, RUNNING, D(r, STATUS));
    }
}
static inline u16 held(CaRsound *r, int i) { return (u16)(HELD + 4 * D(r, CHANNEL) + i); }

/* 0E02: note off for the channel's sounding notes, up to the first free slot */
static void notes_off_0e02(CaRsound *r) {
    for (u8 i = 0; i < 4; i++) {
        u8 n = D(r, held(r, i));
        if (n == 0xff) return;
        status(r, (u8)(D(r, CHANNEL) | 0x90));
        out_048a(r, n);
        out_048a(r, 0);
        SD(r, held(r, i), 0xff);
    }
}
static void note_on_0eba(CaRsound *r, u8 note, u8 vel) {
    status(r, (u8)(D(r, CHANNEL) | 0x90));
    out_048a(r, note);
    out_048a(r, vel);
}
static void program_0f1a(CaRsound *r, u8 p) {
    status(r, (u8)(D(r, CHANNEL) | 0xc0));
    out_048a(r, p);
}
static void volume_0f6c(CaRsound *r, u8 v) {
    status(r, (u8)(D(r, CHANNEL) | 0xb0));
    out_048a(r, 7);
    out_048a(r, v);
}
static void bend_0fca(CaRsound *r, u8 v) {
    status(r, (u8)(D(r, CHANNEL) | 0xe0));
    out_048a(r, 0);
    out_048a(r, v);
}
static void pan_1026(CaRsound *r, u8 v) {
    status(r, (u8)(D(r, CHANNEL) | 0xb0));
    out_048a(r, 0x0a);
    out_048a(r, v);
}

/* 020F: the driver's random numbers */
static void rand_020f(CaRsound *r) {
    u16 ax = (u16)(0x9248 + DW(r, RAND));
    SDW(r, RAND, (u16)((ax >> 3) | (ax << 13)));               /* ROR 3 */
}

/* ------------------------------------------------- the sequence interpreter */
/* one command at p (F2h..FFh); false: F5h (a chord) ends this tick's reading */
static void command(CaRsound *r, u16 v, u16 p) {
    u8 c = D(r, p);
    switch (c) {
    case 0xff:                                                  /* 10F0: repeat from LOOP1 */
        if (DW(r, v + V_CNT1) == 0) {
            p++;
            if (D(r, p) == 0) {
                SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
                SDW(r, v + V_LOOP1, DW(r, v + V_PTR));
                SDW(r, v + V_CNT1, 0);
            } else {
                SDW(r, v + V_CNT1, (u16)(s8)D(r, p));
                SDW(r, v + V_PTR, DW(r, v + V_LOOP1));
            }
        } else {
            SDW(r, v + V_CNT1, (u16)(DW(r, v + V_CNT1) - 1));
            if (DW(r, v + V_CNT1) == 0) {
                SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
                SDW(r, v + V_LOOP1, DW(r, v + V_PTR));
            } else {
                SDW(r, v + V_PTR, DW(r, v + V_LOOP1));
            }
        }
        break;
    case 0xfe:                                                  /* 1172: repeat from LOOP2 */
        if (DW(r, v + V_CNT2) == 0) {
            p++;
            if (D(r, p) == 0) {
                SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
                SDW(r, v + V_LOOP2, DW(r, v + V_PTR));
                SDW(r, v + V_CNT1, 0);
                SDW(r, v + V_CNT2, 0);
            } else {
                SDW(r, v + V_CNT2, (u16)(s8)D(r, p));
                SDW(r, v + V_PTR, DW(r, v + V_LOOP2));
            }
        } else {
            SDW(r, v + V_CNT2, (u16)(DW(r, v + V_CNT2) - 1));
            if (DW(r, v + V_CNT2) == 0) {
                SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
                SDW(r, v + V_LOOP2, DW(r, v + V_PTR));
                SDW(r, v + V_LOOP1, DW(r, v + V_PTR));
            } else {
                SDW(r, v + V_PTR, DW(r, v + V_LOOP2));
            }
        }
        break;
    case 0xfd:                                                  /* 120A: end: the next sequence, or again */
        if (DW(r, v + V_NEXT) == 0) {
            SDW(r, v + V_PTR, DW(r, v + V_START));
        } else {
            u16 n = DW(r, v + V_NEXT);
            SDW(r, v + V_START, n);
            SDW(r, v + V_PTR, n);
            SDW(r, v + V_LOOP1, n);
            SDW(r, v + V_LOOP2, n);
        }
        break;
    case 0xfc:                                                  /* 1256: program */
        p++;
        SD(r, v + V_PROG, D(r, p));
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
        program_0f1a(r, D(r, p));
        break;
    case 0xfb:                                                  /* 127C: gate */
        p++;
        SD(r, v + V_GATE, D(r, p));
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
        break;
    case 0xfa:                                                  /* 1294: bend slide */
        SD(r, v + V_BRATE, D(r, ++p));
        SD(r, v + V_BSTEP, D(r, ++p));
        SD(r, v + V_BLEFT, D(r, ++p));
        SD(r, v + V_BCNT, 1);
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 4));
        break;
    case 0xf9:                                                  /* 12D0: velocity */
        p++;
        SD(r, v + V_VEL, D(r, p));
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
        break;
    case 0xf8:                                                  /* 12E8: volume slide */
        SD(r, v + V_VRATE, D(r, ++p));
        SD(r, v + V_VSTEP, D(r, ++p));
        SD(r, v + V_VCNT, 1);
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 3));
        break;
    case 0xf7:                                                  /* 1316: pitch bend */
        p++;
        SD(r, v + V_BEND, D(r, p));
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
        bend_0fca(r, D(r, p));
        break;
    case 0xf6:                                                  /* 133C: volume */
        p++;
        SD(r, v + V_VOL, D(r, p));
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
        volume_0f6c(r, D(r, p));
        break;
    case 0xf5: {                                                /* 1362: chord of n notes, then a duration */
        p++;
        s8 n = (s8)D(r, p);
        s8 i;
        for (i = 0; i < n; i++) {
            p++;
            u16 h = (u16)(HELD + 4 * D(r, CHANNEL) + i);
            SD(r, h, D(r, p));
            note_on_0eba(r, D(r, h), D(r, v + V_VEL));
        }
        for (i = n; i < 4; i++) SD(r, (u16)(HELD + 4 * D(r, CHANNEL) + i), 0xff);
        p++;
        SD(r, v + V_DUR, D(r, p));
        SD(r, v + V_OFF, (u8)(D(r, v + V_DUR) - (s8)D(r, v + V_GATE)));
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + n + 3));
        SD(r, CHORD, 1);
        break;
    }
    case 0xf4:                                                  /* 1446: pan */
        p++;
        SD(r, v + V_PAN, D(r, p));
        pan_1026(r, D(r, v + V_PAN));
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
        break;
    case 0xf3:                                                  /* 146E: pan slide */
        SD(r, v + V_PRATE, D(r, ++p));
        SD(r, v + V_PSTEP, D(r, ++p));
        if (D(r, v + V_PSTEP) == 0) pan_1026(r, 0x40);
        SD(r, v + V_PCNT, 1);
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 3));
        break;
    case 0xf2: {                                                /* 14AE: a random one of n bytes into the sequence */
        p++;
        s8 n = (s8)D(r, p);
        p++;
        rand_020f(r);
        s8 k = (s8)(u8)((u16)(n - 1) & DW(r, RAND));
        u8 val = D(r, (u16)(p + k));
        u16 to = (u16)(p + n + 1 + (s8)D(r, (u16)(p + n)));
        SD(r, to, val);
        SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + n + 3));
        break;
    }
    }
}

/* 1084: one tick of voice v on MIDI channel DS:2EB2 */
static void voice_1084(CaRsound *r, u16 v) {
    if (D(r, v + V_DUR) != 0) {
        if (D(r, v + V_OFF) != 0) {
            SD(r, v + V_OFF, (u8)(D(r, v + V_OFF) - 1));
            if (D(r, v + V_OFF) == 0) notes_off_0e02(r);
        }
        SD(r, v + V_DUR, (u8)(D(r, v + V_DUR) - 1));
        if (D(r, v + V_DUR) == 0) {
            /* 10C5. A sequence of commands without a note would hang the
             * original here; the port gives up after 64K commands. */
            for (long guard = 0; guard < 0x10000; guard++) {
                u16 p = DW(r, v + V_PTR);
                u8 c = D(r, p);
                if ((c & 0x80) && (s8)c > (s8)0xf1) {
                    command(r, v, p);
                    if (D(r, CHORD) == 0) continue;             /* 1540 */
                    SD(r, CHORD, 0);
                    break;
                }
                if (D(r, CHORD) != 0) { SD(r, CHORD, 0); break; }   /* 154E */
                SD(r, v + V_NOTE, D(r, p));                     /* 1559: note, duration */
                SD(r, v + V_DUR, D(r, (u16)(p + 1)));
                SDW(r, v + V_PTR, (u16)(DW(r, v + V_PTR) + 2));
                if (D(r, v + V_NOTE) == 0 || D(r, v + V_DUR) == 0) {
                    notes_off_0e02(r);
                } else {
                    SD(r, v + V_OFF, (u8)(D(r, v + V_DUR) - (s8)D(r, v + V_GATE)));
                    if ((s8)D(r, v + V_GATE) >= 0 || D(r, held(r, 0)) != D(r, v + V_NOTE))
                        note_on_0eba(r, D(r, v + V_NOTE), D(r, v + V_VEL));
                    SD(r, held(r, 0), D(r, v + V_NOTE));
                }
                break;
            }
        }
    }
    /* 162F: slides, also for silent voices */
    if (D(r, v + V_VSTEP) != 0) {
        SD(r, v + V_VCNT, (u8)(D(r, v + V_VCNT) - 1));
        if (D(r, v + V_VCNT) == 0) {
            SD(r, v + V_VCNT, D(r, v + V_VRATE));
            SD(r, v + V_VOL, (u8)(D(r, v + V_VOL) + D(r, v + V_VSTEP)));
            volume_0f6c(r, D(r, v + V_VOL));
        }
    }
    if (D(r, v + V_BSTEP) != 0) {
        SD(r, v + V_BCNT, (u8)(D(r, v + V_BCNT) - 1));
        if (D(r, v + V_BCNT) == 0) {
            SD(r, v + V_BCNT, D(r, v + V_BRATE));
            SD(r, v + V_BEND, (u8)(D(r, v + V_BEND) + D(r, v + V_BSTEP)));
            bend_0fca(r, D(r, v + V_BEND));
        }
        SD(r, v + V_BLEFT, (u8)(D(r, v + V_BLEFT) - 1));
        if (D(r, v + V_BLEFT) == 0) SD(r, v + V_BSTEP, 0);
    }
    if (D(r, v + V_PSTEP) != 0) {
        SD(r, v + V_PCNT, (u8)(D(r, v + V_PCNT) - 1));
        if (D(r, v + V_PCNT) == 0) {
            SD(r, v + V_PCNT, D(r, v + V_PRATE));
            SD(r, v + V_PAN, (u8)(D(r, v + V_PAN) + D(r, v + V_PSTEP)));
            pan_1026(r, D(r, v + V_PAN));
        }
    }
    SD(r, CHANNEL, (u8)(D(r, CHANNEL) + 1));
}

/* 170E: voices 0-6 on channels 1-7, voice 7 on 9 (the rhythm part) */
static void voices_170e(CaRsound *r) {
    if (D(r, PLAYING) == 0) return;
    SD(r, CHANNEL, 1);
    for (int i = 0; i < 7; i++) voice_1084(r, VOICE(i));
    SD(r, CHANNEL, 9);
    voice_1084(r, VOICE(7));
}

/* 0546: start voice bx on sequence cx, then ax (0: repeat cx) */
static void voice_start_0546(CaRsound *r, u16 bx, u16 cx, u16 ax) {
    u8 dl = D(r, PLAYING);
    SD(r, PLAYING, 0);
    SD(r, bx + V_BSTEP, 0);
    SD(r, bx + V_VSTEP, 0);
    SD(r, bx + V_PSTEP, 0);
    SD(r, bx + V_VRATE, 0xff);
    SD(r, bx + V_VOL, 0x64);
    SD(r, bx + V_BEND, 0x40);
    SD(r, bx + V_PAN, 0x40);
    SDW(r, bx + V_START, cx);
    SDW(r, bx + V_PTR, cx);
    SDW(r, bx + V_LOOP1, cx);
    SDW(r, bx + V_LOOP2, cx);
    SDW(r, bx + V_CNT1, 0);
    SDW(r, bx + V_CNT2, 0);
    SD(r, bx + V_GATE, 0);
    SDW(r, bx + V_NEXT, ax);
    SD(r, bx + V_DUR, 1);
    SD(r, PLAYING, dl);
}
/* 0592: restart voice bx's sequence */
static void voice_restart_0592(CaRsound *r, u16 bx) {
    u8 dl = D(r, PLAYING);
    SD(r, PLAYING, 0);
    SD(r, bx + V_BSTEP, 0);
    SD(r, bx + V_VRATE, 0xff);
    SD(r, bx + V_VSTEP, 0);
    u16 cx = DW(r, bx + V_START);
    SDW(r, bx + V_PTR, cx);
    SDW(r, bx + V_LOOP1, cx);
    SDW(r, bx + V_LOOP2, cx);
    SDW(r, bx + V_CNT1, 0);
    SDW(r, bx + V_CNT2, 0);
    SD(r, bx + V_GATE, 0);
    SD(r, bx + V_DUR, 1);
    SD(r, PLAYING, dl);
}

/* 0183: all voices silent, tension music off */
static void clear_0183(CaRsound *r) {
    SDW(r, T_SPEED, 0);
    SDW(r, T_LEVEL, 0);
    SDW(r, T_LAST, 0);
    SD(r, PLAYING, 0);
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 4; k++) SD(r, (u16)(VOICE(i) + k), 0);
    SD(r, PLAYING, 0xff);
}

/* ------------------------------------------------------ tension music */
/* 0C3B: DS:1815 = DS:1815 + 7131h + CF + ticks (ADC, ADC); cf = the carry
 * the caller's last instruction left */
static u16 rand_0c3b(CaRsound *r, int cf) {
    u32 s = (u32)DW(r, T_RAND) + 0x7131u + (u32)cf;
    u32 t = (u16)s + (u32)ticks(r) + (s >> 16);
    SDW(r, T_RAND, (u16)t);
    return (u16)t;
}
static void stop_0c86(CaRsound *r) {
    SD(r, T_ON, 0);
    SDW(r, VOICE(0) + V_PTR, SILENCE);
    SDW(r, VOICE(1) + V_PTR, SILENCE);
    SDW(r, VOICE(2) + V_PTR, SILENCE);
    SDW(r, T_LAST, 0);
}
/* 0CB9: the drum pattern's note (4 places in sequence 08E6) */
static void drums_0cb9(CaRsound *r, u8 al) {
    SD(r, 0x8e9, al);
    SD(r, 0x901, al);
    SD(r, 0x919, al);
    SD(r, 0x931, al);
}
static void end0_0ca2(CaRsound *r) { SDW(r, VOICE(0) + V_PTR, SILENCE); }
static void end12_0cab(CaRsound *r) {
    SDW(r, VOICE(1) + V_PTR, SILENCE);
    SDW(r, VOICE(2) + V_PTR, SILENCE);
    drums_0cb9(r, 0x45);
}
/* 0DEC / 0DC6: the bass line's note length (byte 04BF of sequence 04BE) */
static void length_0dc6(CaRsound *r) {
    u16 bx = (u16)((u16)((DW(r, T_RAND) & 0xff) + 1) / DW(r, T_LEVEL) | 1);
    u16 ax = (u16)(DW(r, T_SPEED) * 0x14 + bx);
    if ((s16)ax > 0xff) ax = 0xff;
    SD(r, 0x4bf, (u8)ax);
}
/* 0D91: voice 2's next bass phrase, at random for the level */
static void phrase_0d91(CaRsound *r) {
    u16 lvl = (u16)(DW(r, T_LEVEL) - 1);
    u16 bx = (u16)(lvl << 4);
    u16 ax = rand_0c3b(r, (lvl >> 12) & 1);                     /* CF from the last SHL */
    if (DW(r, T_LEVEL) == 1) { ax = (u16)((ax & 0x1e) + bx); bx = 0x1817; }
    else { ax = (u16)((ax & 0x0e) + bx); bx = 0x1827; }
    SDW(r, VOICE(2) + V_START, DW(r, (u16)(bx + ax)));
}
/* 0D7D: keep the bass going */
static void bass_0d7d(CaRsound *r) {
    if (D(r, VOICE(2) + V_DUR) != 0) return;
    voice_start_0546(r, VOICE(2), 0x4be, 0);
    phrase_0d91(r);
}
/* 0C4A: levels 4 and 5: the drums on voice 0 */
static void drums_0c4a(CaRsound *r) {
    u16 w = DW(r, VOICE(0));
    if (w == 0) {
        SDW(r, T_PERIOD, 0x70);
        SDW(r, T_COUNT, 0x72);
        drums_0cb9(r, 0x45);
        voice_start_0546(r, VOICE(0), 0x8e6, 0);
    } else if (w == 1) {
        SDW(r, VOICE(0) + V_START, DW(r, (u16)(0x1877 + (DW(r, T_RAND) & 6))));
    }
}
/* 0D3E: level 5 */
static void top_0d3e(CaRsound *r) {
    if (DW(r, T_LAST) != 5) {
        drums_0cb9(r, 0x5f);
        voice_start_0546(r, VOICE(1), 0x4be, 0x87e);
        voice_start_0546(r, VOICE(2), 0x4be, 0);
        u16 ax = (u16)(DW(r, T_COUNT) - 1);
        if ((s16)ax < 0) ax = DW(r, T_PERIOD);
        SD(r, 0x4bf, (u8)ax);
    }
    if (D(r, VOICE(2) + V_DUR) == 1) phrase_0d91(r);
}
/* 0D09: levels 4 and up */
static void high_0d09(CaRsound *r) {
    drums_0c4a(r);
    if (DW(r, T_COUNT) == 0) SDW(r, T_COUNT, DW(r, T_PERIOD));
    SDW(r, T_COUNT, (u16)(DW(r, T_COUNT) - 1));
    if (DW(r, T_LEVEL) == 5) { top_0d3e(r); return; }
    if (DW(r, T_LAST) == 5) end12_0cab(r);
    bass_0d7d(r);
    length_0dc6(r);
}
/* 0CEE: levels 1-3 */
static void low_0cee(CaRsound *r) {
    if (DW(r, T_LAST) >= 4) {
        end0_0ca2(r);
        end12_0cab(r);
    }
    bass_0d7d(r);
    length_0dc6(r);
}
/* 0CC6: every tick while DS:1814 is set */
static void tension_0cc6(CaRsound *r) {
    if (DW(r, T_LEVEL) == 0 || DW(r, T_SPEED) == 0) { stop_0c86(r); return; }
    rand_0c3b(r, 0);                                            /* after CMP x,0: no carry */
    if (DW(r, T_LEVEL) >= 4) high_0d09(r);
    else low_0cee(r);
    SDW(r, T_LAST, DW(r, T_LEVEL));
}

/* -------------------------------------------------------------- the tick */
/* 0220: the work of one timer interrupt (also sound slot 103) */
static void tick_0220(CaRsound *r) {
    u16 t = (u16)(ticks(r) + 1);
    r->cs[CS_TICKS] = (u8)t;
    r->cs[CS_TICKS + 1] = (u8)(t >> 8);
    if (D(r, T_ON) != 0) tension_0cc6(r);
    rand_020f(r);
    voices_170e(r);
}

bool rsound_irq(CaRsound *r) {
    if (!r->handler) return true;
    tick_0220(r);                                               /* 029D */
    if (--r->cs[CS_CHAIN] != 0) return false;
    r->cs[CS_CHAIN] = 3;
    return true;
}

u16 rsound_pit_divisor(const CaRsound *r) { return r->pit; }
bool rsound_handler_installed(const CaRsound *r) { return r->handler; }

/* ------------------------------------------------------------- sounds */
/* 0ACD: everything off: voices, notes and controllers on channels 9..1,
 * "Covert Action" on the display */
static void stop_all_0acd(CaRsound *r) {
    clear_0183(r);
    for (u8 ch = 9; ch >= 1; ch--) {
        u8 st = (u8)(ch | 0xb0);
        SD(r, RUNNING, st);
        out_048a(r, st);
        out_048a(r, 0x7b); out_048a(r, 0);                     /* all notes off */
        out_048a(r, 0x79); out_048a(r, 0);                     /* reset controllers */
        out_048a(r, 0x07); out_048a(r, 0x64);                  /* volume */
        out_048a(r, 0x0a); out_048a(r, 0x40);                  /* pan */
    }
    sysex_0406(r, DISPLAY);
}

/* 0966 / 0972: the car engine's note on channel 7 */
static void engine_097b(CaRsound *r, u16 base) {
    SDW(r, E_BASE, base);
    u16 bx = r->bp8;
    SDW(r, E_SPEED, bx);
    if (bx == 0) {                                              /* 09DB: off */
        SD(r, RUNNING, 0x97);
        out_048a(r, 0x97);
        out_048a(r, (u8)DW(r, E_NOTE));
        out_048a(r, 0);
        SDW(r, E_NOTE, 0xffff);
        SDW(r, E_BASE, 0xffff);
    } else if (DW(r, E_BASE) != DW(r, E_LBASE) || bx != DW(r, E_LSPEED)) {
        if (DW(r, E_LSPEED) == 0) {
            SD(r, RUNNING, 0xc7);
            out_048a(r, 0xc7);
            out_048a(r, 0);
        }
        SD(r, RUNNING, 0x97);
        out_048a(r, 0x97);
        if (DW(r, E_NOTE) != 0xffff) {
            out_048a(r, (u8)DW(r, E_NOTE));
            out_048a(r, 0);
        }
        u16 n = (u16)(DW(r, E_SPEED) * 2 + DW(r, E_BASE));
        SDW(r, E_NOTE, n);
        out_048a(r, (u8)n);
        out_048a(r, 0x69);
    }
    SDW(r, E_LSPEED, DW(r, E_SPEED));
    SDW(r, E_LBASE, DW(r, E_BASE));
}

/* 0A21 / 0A65: pause and resume (status bytes sent without DS:2D9C) */
static const u8 CTL_STATUS[8] = {0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb9};
static void pause_0a21(CaRsound *r) {
    SD(r, PLAYING, 0);
    for (int i = 0; i < 8; i++) {                               /* 0A0A */
        out_048a(r, CTL_STATUS[i]);
        out_048a(r, 7); out_048a(r, 0);
        out_048a(r, 0x7b); out_048a(r, 0);
    }
}
static void resume_0a65(CaRsound *r) {
    for (int i = 0; i < 8; i++) {                               /* 0A58 */
        out_048a(r, CTL_STATUS[i]);
        out_048a(r, 7);
        out_048a(r, D(r, VOICE(i) + V_VOL));
    }
    SD(r, PLAYING, 0xff);
}

/* the sequences the sound routines start, per voice (0: voice not used) */
typedef struct { u16 seq[8]; } Start;
static void start(CaRsound *r, const Start *s) {
    for (int i = 0; i < 8; i++)
        if (s->seq[i]) voice_start_0546(r, VOICE(i), s->seq[i], 0);
}

/* SND#1 n: the table at CS:0B4B */
static void sound(CaRsound *r, u16 n) {
    static const Start seqs[] = {
        [2]  = {{0x05e, 0x0ee, 0x19c, 0x2cc, 0x354, 0x3f4, 0x490, 0}},
        [3]  = {{0, 0, 0, 0x1464}}, [4] = {{0, 0, 0, 0, 0x1472}},
        [5]  = {{0, 0, 0, 0x14ac}}, [6] = {{0, 0, 0, 0x1490}},
        [7]  = {{0, 0, 0, 0, 0, 0x1512}}, [8] = {{0, 0, 0, 0, 0, 0x151a}},
        [9]  = {{0, 0, 0, 0x14b4}}, [10] = {{0, 0, 0, 0x1562, 0x1570}},
        [11] = {{0, 0, 0, 0x15a2}}, [12] = {{0, 0, 0, 0x1594}},
        [13] = {{0, 0, 0, 0, 0x14be}}, [14] = {{0, 0, 0, 0, 0x14c6}}, [15] = {{0, 0, 0, 0, 0x14ce}},
        [16] = {{0, 0, 0, 0x14d6}}, [17] = {{0, 0, 0, 0x14de}},
        [18] = {{0, 0, 0, 0, 0, 0x14ec, 0, 0x1428}},
        [19] = {{0, 0, 0x1522}}, [20] = {{0, 0, 0x152a}},
        [22] = {{0, 0, 0, 0, 0, 0, 0, 0x14fc}},
        [23] = {{0, 0x1508, 0, 0, 0, 0, 0, 0x1502}},
        [24] = {{0, 0, 0, 0, 0, 0, 0, 0x1510}},
        [25] = {{0, 0x1508, 0, 0, 0, 0, 0, 0x1502}},
        [28] = {{0x1536, 0, 0, 0, 0x154c}},
        [29] = {{0x157e}}, [30] = {{0x1586}}, [31] = {{0x15aa}}, [32] = {{0x15bc}},
        [33] = {{0, 0, 0, 0x1480}}, [34] = {{0, 0, 0, 0, 0x1488}},
        [39] = {{0x12c4, 0x1306, 0x1382, 0x13b8, 0x13f0}},
        [40] = {{0x946, 0x956, 0, 0, 0, 0, 0, 0x966}},
        [41] = {{0x97c, 0xa5e, 0xab2, 0xaf2, 0xb1c, 0xbb0}},
        [42] = {{0xc82, 0xd3e, 0xda6, 0xe04, 0xcde, 0, 0, 0xe40}},
        [43] = {{0xe7e, 0xeec, 0xfe8, 0x1158, 0, 0, 0, 0x11d8}},
        [45] = {{0x15be}}, [46] = {{0x15d6}},
    };
    switch (n) {
    case 0: stop_all_0acd(r); return;                           /* 0ACD */
    case 1:                                                     /* 05CB: music voices to silence */
        for (int i = 0; i < 7; i++) SDW(r, (u16)(VOICE(i) + V_PTR), SILENCE);
        return;
    case 21: return;                                            /* 0A09 */
    case 26: engine_097b(r, 0x2b); return;                      /* 0966 */
    case 27: engine_097b(r, 0x30); return;                      /* 0972 */
    case 35:                                                    /* 08B8: engine idle */
        SD(r, RUNNING, 0xc7); out_048a(r, 0xc7); out_048a(r, 0x0c);
        SD(r, RUNNING, 0x97); out_048a(r, 0x97); out_048a(r, 0x30); out_048a(r, 0x64);
        return;
    case 36:                                                    /* 08D9 */
        SD(r, RUNNING, 0x97); out_048a(r, 0x97); out_048a(r, 0x30); out_048a(r, 0);
        return;
    case 37: pause_0a21(r); return;
    case 38: resume_0a65(r); return;
    case 44:                                                    /* 093A: tension music level, speed */
        SDW(r, T_LEVEL, r->bp8);
        SDW(r, T_SPEED, r->bp10);
        SD(r, T_ON, 0xff);
        return;
    default:
        if (n >= 47 && n <= 54) { voice_restart_0592(r, VOICE(n - 47)); return; }   /* 0B13.. */
        if (n < CA_ARRAY_LEN(seqs)) start(r, &seqs[n]);
        return;
    }
}

/* ------------------------------------------------------- the API */
/* 012D: the delay after each SysEx (DS:17EE) from 16 timings of a short
 * loop with the PIT; the port uses what a 6000-cycle DOSBox measures (100
 * counts a loop). The delay itself only paces a real MT-32. */
static void calibrate_012d(CaRsound *r) {
    SDW(r, CAL_SUM, 0);
    for (int i = 0; i < 16; i++) SDW(r, CAL_SUM, (u16)(DW(r, CAL_SUM) + 100));
    u16 bx = (u16)(DW(r, CAL_SUM) >> 4);
    if ((s16)bx > 0xa28) bx = 0xa28;
    u16 ax = (u16)(0x5140 / bx + 1);
    if (ax > 0x3f) ax = 0x3f;
    SDW(r, CAL_DELAY, (u16)(ax << 10));
}
/* 0260: INT 8 to 029D, the PIT at 1193182 / 4C90h = 60.9 Hz */
static void timer_0260(CaRsound *r) {
    if (r->cs[CS_TIMER] == 1) return;
    r->cs[CS_TIMER] = 1;
    r->cs[CS_CHAIN] = 3;
    r->handler = true;
    r->pit = 0x4c90;
}
/* 005B: hook INT 0Ah (MPU-401 input) and INT 8, once */
static void install_005b(CaRsound *r) {
    if (r->cs[CS_INIT] != 0) return;
    r->cs[CS_INIT] = 0xff;
    r->cs[CS_TIMER] = 0;
    timer_0260(r);
}
/* 00AE: unhook, PIT back to 18.2 Hz */
static void uninstall_00ae(CaRsound *r) {
    r->handler = false;
    r->pit = 0;
    r->cs[CS_TIMER] = 0;
    r->cs[CS_INIT] = 0;
}
/* 02CD: the sounds into the MT-32, once */
static void upload_02cd(CaRsound *r) {
    static const u16 msgs[] = {
        0x188f, 0x18a7, 0x18c2, 0x19c6, 0x19fa, 0x1a81, 0x1b7b, 0x1c75, 0x1cfc, 0x1d83, 0x1dce,
        0x1e19, 0x1e64, 0x1eeb, 0x1f42, 0x1fc9, 0x2050, 0x214a, 0x21a1, 0x2228, 0x22af, 0x2306,
        0x235d, 0x23e4, 0x246b, 0x24f2, 0x25ec, 0x2673, 0x2736, 0x27bd, 0x2844, 0x289b, 0x28f2,
        0x2979, 0x2a00, 0x2a87, 0x2b0e, 0x2b59, 0x2c1c, 0x2c73, 0x2cca, 0x2d51,
    };
    if (D(r, SYSEX_DONE) != 0) return;
    stop_all_0acd(r);
    for (size_t i = 0; i < CA_ARRAY_LEN(msgs); i++) sysex_0406(r, msgs[i]);
    SD(r, SYSEX_DONE, 0xff);
}

static u16 take_result(CaRsound *r) {
    u16 ax = DW(r, 0x17ea);
    SDW(r, 0x17ea, 0);
    return ax;
}

u16 rsound_call(CaRsound *r, int routine, s16 arg1, s16 arg2, s16 arg3) {
    switch (routine) {
    case 0: {                                                   /* 0BB9 */
        calibrate_012d(r);
        clear_0183(r);
        install_005b(r);
        u16 ax = reset_04c3(r);
        if (ax != 0) return ax;
        cmd_044e(r, 0x3f);                                      /* UART mode */
        upload_02cd(r);
        return 0;
    }
    case 1:                                                     /* 0BE3 */
        /* the original jumps through the table for any n <= 36h, negative
         * ones included (into its code); the programs only use 0..54 */
        if (arg1 > 0x36 || arg1 < 0) return 0;
        r->bp8 = (u16)arg2;
        r->bp10 = (u16)arg3;
        sound(r, (u16)arg1);
        return 0;
    case 2:                                                     /* 0BFE */
        stop_all_0acd(r);
        reset_04c3(r);
        uninstall_00ae(r);
        return take_result(r);
    case 3:                                                     /* 0C1C */
        tick_0220(r);
        return take_result(r);
    case 5: return ticks(r);                                    /* 0C31 */
    default: return 0;
    }
}

/* ------------------------------------------------------------ setup */
CaRsound *rsound_create(const u8 *file, size_t len) {
    if (!file || len < 0x40) return NULL;
    size_t hdr = (size_t)(file[8] | file[9] << 8) * 16;
    if (hdr >= len || len - hdr < IMAGE_DS + DS_LEN) return NULL;
    const u8 *img = file + hdr;
    size_t ilen = len - hdr;
    if (memcmp(img + 0x10, "RolandMT-32g15-10-90", 20) != 0) return NULL;
    CaRsound *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    size_t n = ilen - IMAGE_DS;
    memcpy(r->d, img + IMAGE_DS, n < 0x10000 ? n : 0x10000);
    memcpy(r->cs, img + 0x48, sizeof r->cs);
    return r;
}

void rsound_destroy(CaRsound *r) { free(r); }
void rsound_set_writer(CaRsound *r, CaMpuWriteFn fn, void *ctx) { r->write = fn; r->ctx = ctx; }
u8 *rsound_ds(CaRsound *r) { return r->d; }
u8 *rsound_cs_vars(CaRsound *r) { return r->cs; }
