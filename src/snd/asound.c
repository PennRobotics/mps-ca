/* Port of ASOUND.CA (see asound.h). Functions are named after their
 * offsets in the driver's code segment; DS offsets are the original ones.
 * The routines from 0048 to 0B62 were compiled C (stack arguments); the
 * rest is hand-written assembly (register arguments), whose quirks are
 * kept: see music_tick and rand_1906. */
#include "asound.h"
#include "../core/crc32.h"
#include <stdlib.h>
#include <string.h>

#define IMAGE_DS 0x1AC0u        /* the driver sets DS = 01ACh: data segment at image +1AC0h */

struct CaAsound {
    u8 d[0x10000];              /* DS */
    u8 cs[0x12];                /* CS:0BB4.. old INT 8 vector, mode, counters, tick count */
    CaOplWriteFn write;
    void *ctx;
    int handler;                /* INT 8 vector: 0 BIOS, 1 driver 1036h (music), 2 driver 0F80h (effects) */
    u16 pit;                    /* channel 0 divisor, 0 = 65536 */
    u16 bp8, bp10;              /* SND#1's extra arguments, [bp+8] and [bp+0Ah] in the handlers */
};

/* ------------------------------------------------------------- memory */
static inline u8 D(CaAsound *a, u16 o) { return a->d[o]; }
static inline void SD(CaAsound *a, u16 o, u8 v) { a->d[o] = v; }
static inline u16 DW(CaAsound *a, u16 o) { return (u16)(a->d[o] | a->d[(u16)(o + 1)] << 8); }
static inline void SDW(CaAsound *a, u16 o, u16 v) { a->d[o] = (u8)v; a->d[(u16)(o + 1)] = (u8)(v >> 8); }
/* CS variables */
enum { CS_OLDVEC = 0, CS_MODE = 4, CS_CHAIN16 = 5, CS_DIV = 6, CS_INIT = 7, CS_TICKS = 8 };
static inline u16 ticks(CaAsound *a) { return (u16)(a->cs[CS_TICKS] | a->cs[CS_TICKS + 1] << 8); }

/* 0E53: AL = register, BL = value. The shadow copy lives at DS:2400. */
static void opl(CaAsound *a, u8 reg, u8 val) {
    a->d[0x2400 + reg] = val;
    if (a->write) a->write(a->ctx, reg, val);
}
static inline u8 shadow(CaAsound *a, u8 reg) { return a->d[0x2400 + reg]; }

/* 0E28: mute an operator (total level 3Fh) */
static void mute_0e28(CaAsound *a, u8 reg) { opl(a, reg, (u8)(shadow(a, reg) | 0x3f)); }
/* 0E36: operator level from a volume (BH ^ 3Fh), keeping the KSL bits */
static void level_0e36(CaAsound *a, u8 reg, u8 vol) { opl(a, reg, (u8)((shadow(a, reg) & 0xc0) | (vol ^ 0x3f))); }
/* 0E74: AL = channel, BX = block/F-number, key on */
static void freq_0e74(CaAsound *a, u8 ch, u16 f) {
    opl(a, (u8)(ch + 0xa0), (u8)f);
    opl(a, (u8)(ch + 0xb0), (u8)((f >> 8) | 0x20));
}

/* the operator offsets of the current channel (DS:23FC): table DS:2046 gives
 * two slot numbers a channel, DS:2058 their register offsets (signed bytes) */
static s16 op_offset(CaAsound *a, int second) {
    u8 ch = D(a, 0x23fc);
    s16 slot = (s8)D(a, (u16)(0x2046 + 2 * ch + second));
    return (s8)D(a, (u16)(0x2058 + slot));
}

/* ------------------------------------------------------- timer modes */
/* 0F49: music mode, IRQ 0 at 60.876 Hz into 1036h, BIOS every 3rd */
static void mode_a_0f49(CaAsound *a) {
    if (a->cs[CS_MODE] == 1) return;
    a->cs[CS_MODE] = 1;
    a->cs[CS_DIV] = 3;
    a->handler = 1;
    a->pit = 0x4c90;
}
/* 0FFF: effects mode, 300.1 Hz into 0F80h, music every 5th, BIOS every 16th */
static void mode_b_0fff(CaAsound *a) {
    if (a->cs[CS_MODE] == 0xff) return;
    a->cs[CS_MODE] = 0xff;
    a->cs[CS_CHAIN16] = 0x10;
    a->handler = 2;
    a->pit = 0xf88;
}

/* ------------------------------------------------- compiled C, 0048-0739 */
/* 0048: total level of the current channel's carrier from a volume 0-3Fh */
static void level_0048(CaAsound *a, u16 vol) {
    u16 reg = (u16)(op_offset(a, 1) + 0x40);
    u16 v = (u16)((shadow(a, (u8)reg) & 0xc0) | (0x3f - (vol & 0x3f)));
    opl(a, (u8)reg, (u8)v);
}

/* 009A: frequency of a note (12 a octave, DS:202A F-numbers), plus detune */
static void note_freq_009a(CaAsound *a, u8 note, s8 detune) {
    u16 reg = (u16)(D(a, 0x23fc) + 0xa0);
    u8 rem = (u8)(note % 12), oct = (u8)(note / 12);
    u16 f = (u16)(detune + DW(a, (u16)(0x202a + 2 * rem)));
    opl(a, (u8)reg, (u8)f);
    reg = (u16)(reg + 0x10);
    u8 b = (u8)(shadow(a, (u8)reg) & 0x20);
    b |= (u8)((f >> 8) | (u16)(oct << 2));
    opl(a, (u8)reg, b);
}

/* 018E: pitch bend: add to block/F-number (13 bits) */
static void bend_018e(CaAsound *a, s8 delta) {
    u16 ra = (u16)(D(a, 0x23fc) + 0xa0), rb = (u16)(ra + 0x10);
    u16 f = (u16)((shadow(a, (u8)rb) & 0x1f) << 8);
    f = (u16)(f + shadow(a, (u8)ra) + delta);
    f &= 0x1fff;
    opl(a, (u8)ra, (u8)f);
    u8 b = (u8)(shadow(a, (u8)rb) & 0x20);
    b |= (u8)(f >> 8);
    opl(a, (u8)rb, b);
}

/* 0272: key off the current channel */
static void key_off_0272(CaAsound *a) {
    u8 reg = (u8)(D(a, 0x23fc) + 0xb0);
    opl(a, reg, (u8)(shadow(a, reg) & 0xdf));
}

/* 029A: note on. Instruments with a wobble count (DS:2500 + 8 * channel)
 * take one of the two wobble slots (23F2/23FD, 23F3/23FE) and switch the
 * timer to effects mode. */
static void note_on_029a(CaAsound *a, u8 note, u8 vol, s8 detune) {
    u8 ch = D(a, 0x23fc);
    u16 w = (u16)(0x2500 + 8 * ch);
    if (D(a, w) != 0) {
        if (D(a, 0x23f2) == 0) {
            SD(a, 0x23fd, ch);
            SD(a, 0x23f2, D(a, w));
            SDW(a, 0x23f4, DW(a, (u16)(w + 2)));
            SDW(a, 0x2316, DW(a, (u16)(w + 4)));
            SDW(a, 0x231a, DW(a, (u16)(w + 6)));
        } else {
            SD(a, 0x23fe, ch);
            SD(a, 0x23f3, D(a, w));
            SDW(a, 0x23f6, DW(a, (u16)(w + 2)));
            SDW(a, 0x2318, DW(a, (u16)(w + 4)));
            SDW(a, 0x231c, DW(a, (u16)(w + 6)));
        }
        mode_b_0fff(a);
    }
    note_freq_009a(a, note, detune);
    level_0048(a, vol);
    u8 reg = (u8)(D(a, 0x23fc) + 0xb0);
    opl(a, reg, (u8)(shadow(a, reg) | 0x20));
}

/* 03D6..05D8: one operator of an instrument. DS:255E = operator offset,
 * DS:2562 = its 16h-byte record, DS:2558 = the channel */
static void rhythm_03d6(CaAsound *a) {
    u8 v = (u8)(shadow(a, 0xbd) & 0x3f);
    if (D(a, 0x2042)) v |= 0x80;
    if (D(a, 0x2043)) v |= 0x40;
    opl(a, 0xbd, v);
}
static void csm_0420(CaAsound *a) { opl(a, 8, D(a, 0x2044) ? 0x40 : 0); }
static void tl_043c(CaAsound *a) {
    u16 p = DW(a, 0x2562);
    u16 v = (u16)(0x3f - (D(a, (u16)(p + 6)) & 0x3f));
    v |= (u16)(D(a, (u16)(p + 7)) << 6);
    opl(a, (u8)(DW(a, 0x255e) + 0x40), (u8)v);
}
static void fb_0482(CaAsound *a) {
    u16 p = DW(a, 0x2562);
    u16 v = (u16)(D(a, (u16)(p + 0xa)) << 1);
    v |= D(a, (u16)(p + 0xd)) ? 0 : 1;
    opl(a, (u8)(DW(a, 0x2558) + 0xc0), (u8)v);
}
static void ad_04ca(CaAsound *a) {
    u16 p = DW(a, 0x2562);
    u16 v = (u16)((D(a, p) << 4) | (D(a, (u16)(p + 1)) & 0xf));
    opl(a, (u8)(DW(a, 0x255e) + 0x60), (u8)v);
}
static void sr_050c(CaAsound *a) {
    u16 p = DW(a, 0x2562);
    u16 v = (u16)((D(a, (u16)(p + 2)) << 4) | (D(a, (u16)(p + 3)) & 0xf));
    opl(a, (u8)(DW(a, 0x255e) + 0x80), (u8)v);
}
static void flags_0550(CaAsound *a) {
    u16 p = DW(a, 0x2562);
    u16 v = D(a, (u16)(p + 0xb)) ? 0x80 : 0;
    v = (u16)(v + (D(a, (u16)(p + 0xc)) ? 0x40 : 0));
    v = (u16)(v + (D(a, (u16)(p + 4)) ? 0x20 : 0));
    v = (u16)(v + (D(a, (u16)(p + 5)) ? 0x10 : 0));
    v = (u16)(v + (D(a, (u16)(p + 9)) & 0xf));
    opl(a, (u8)(DW(a, 0x255e) + 0x20), (u8)v);
}
static void wave_05d8(CaAsound *a) {
    u16 p = DW(a, 0x2562);
    opl(a, (u8)(DW(a, 0x255e) + 0xe0), (u8)(D(a, (u16)(p + 8)) & 3));
}
static void operator_0602(CaAsound *a) {
    rhythm_03d6(a);
    csm_0420(a);
    tl_043c(a);
    fb_0482(a);
    ad_04ca(a);
    sr_050c(a);
    flags_0550(a);
    wave_05d8(a);
}

/* 061C: load instrument n (DS:0050, 2Ch bytes: two operators) into the
 * current channel, with its wobble parameters */
static void instrument_061c(CaAsound *a, u8 n) {
    u16 reg = (u16)(D(a, 0x23fc) + 0xb0);
    SDW(a, 0x2558, reg);
    opl(a, (u8)reg, (u8)(shadow(a, (u8)reg) & 0xdf));
    u8 ch = D(a, 0x23fc);
    SDW(a, 0x2558, ch);
    u16 p = (u16)(0x50 + 0x2c * n);
    SDW(a, 0x2562, p);
    SDW(a, 0x255e, (u16)op_offset(a, 0));
    operator_0602(a);
    u16 w = (u16)(0x2500 + 8 * D(a, 0x23fc));
    SD(a, w, D(a, (u16)(DW(a, 0x2562) + 0xe)));
    SDW(a, (u16)(w + 2), DW(a, (u16)(DW(a, 0x2562) + 0x10)));
    SDW(a, (u16)(w + 4), DW(a, (u16)(DW(a, 0x2562) + 0x12)));
    SDW(a, (u16)(w + 6), DW(a, (u16)(DW(a, 0x2562) + 0x14)));
    SDW(a, 0x2562, (u16)(p + 0x16));
    SDW(a, 0x255e, (u16)op_offset(a, 1));
    operator_0602(a);
}

/* 073A: one tick of the voice at DS:2560 (1Ah bytes):
 *   +0 ticks left  +1 bend  +2 volume step  +3 note  +4 instrument  +5 volume
 *   +6 gate (key off this many ticks early)  +7 gate counter
 *   +8/+9 volume-step counter/period  +A start  +C position
 *   +E/+12 inner loop mark/count  +10/+14 outer loop mark/count
 *   +16 sequence to continue with  +18 detune
 * Events: note, ticks; F7 detune; F8 period, step; F9 volume; FA bend;
 * FB gate; FC instrument; FD end (loop or continue); FE/FF repeat. */
static void voice_073a(CaAsound *a) {
    u16 v = DW(a, 0x2560);
    if (D(a, v) != 0) {
        if (D(a, (u16)(v + 7)) != 0) {
            SD(a, (u16)(v + 7), (u8)(D(a, (u16)(v + 7)) - 1));
            if (D(a, (u16)(v + 7)) == 0) key_off_0272(a);
        }
        SD(a, v, (u8)(D(a, v) - 1));
        if (D(a, v) == 0) {
            for (;;) {                                          /* 0783 */
                u16 p = DW(a, (u16)(v + 0xc));
                s8 c = (s8)D(a, p);
                if (!(c & 0x80) || c <= -10) {                  /* a note (0A58) */
                    p = DW(a, (u16)(v + 0xc));
                    SD(a, (u16)(v + 3), D(a, p));
                    SD(a, v, D(a, (u16)(p + 1)));
                    SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                    if (D(a, (u16)(v + 3)) == 0 || D(a, v) == 0) {
                        key_off_0272(a);
                    } else {
                        SD(a, (u16)(v + 7), (u8)(D(a, v) - (s8)D(a, (u16)(v + 6))));
                        note_on_029a(a, D(a, (u16)(v + 3)), D(a, (u16)(v + 5)), (s8)D(a, (u16)(v + 0x18)));
                    }
                    break;
                }
                switch (c + 9) {
                case 0:                                         /* F7 detune */
                    SD(a, (u16)(v + 0x18), D(a, (u16)(p + 1)));
                    SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                    break;
                case 1:                                         /* F8 volume steps */
                    SD(a, (u16)(v + 9), D(a, (u16)(p + 1)));
                    SD(a, (u16)(v + 2), D(a, (u16)(p + 2)));
                    SD(a, (u16)(v + 8), 1);
                    SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 3));
                    break;
                case 2:                                         /* F9 volume */
                    SD(a, (u16)(v + 5), D(a, (u16)(p + 1)));
                    SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                    level_0048(a, D(a, (u16)(v + 5)));
                    break;
                case 3:                                         /* FA bend */
                    SD(a, (u16)(v + 1), D(a, (u16)(p + 1)));
                    SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                    break;
                case 4:                                         /* FB gate */
                    SD(a, (u16)(v + 6), D(a, (u16)(p + 1)));
                    SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                    break;
                case 5:                                         /* FC instrument */
                    SD(a, (u16)(v + 4), D(a, (u16)(p + 1)));
                    SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                    instrument_061c(a, D(a, (u16)(v + 4)));
                    break;
                case 6:                                         /* FD end */
                    if (DW(a, (u16)(v + 0x16)) == 0) {
                        SDW(a, (u16)(v + 0xc), DW(a, (u16)(v + 0xa)));
                    } else {
                        u16 n = DW(a, (u16)(v + 0x16));
                        SDW(a, (u16)(v + 0xa), n);
                        SDW(a, (u16)(v + 0xc), n);
                        SDW(a, (u16)(v + 0xe), n);
                        SDW(a, (u16)(v + 0x10), n);
                    }
                    break;
                case 7:                                         /* FE n: outer repeat */
                    if (DW(a, (u16)(v + 0x14)) == 0) {
                        if (D(a, (u16)(p + 1)) == 0) {
                            SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                            SDW(a, (u16)(v + 0x10), DW(a, (u16)(v + 0xc)));
                            SDW(a, (u16)(v + 0xe), DW(a, (u16)(v + 0xc)));
                            SDW(a, (u16)(v + 0x12), 0);
                            SDW(a, (u16)(v + 0x14), 0);
                        } else {
                            SDW(a, (u16)(v + 0x14), (u16)(s8)D(a, (u16)(p + 1)));
                            SDW(a, (u16)(v + 0xc), DW(a, (u16)(v + 0x10)));
                        }
                    } else {
                        SDW(a, (u16)(v + 0x14), (u16)(DW(a, (u16)(v + 0x14)) - 1));
                        if (DW(a, (u16)(v + 0x14)) == 0) {
                            SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                            SDW(a, (u16)(v + 0x10), DW(a, (u16)(v + 0xc)));
                            SDW(a, (u16)(v + 0xe), DW(a, (u16)(v + 0xc)));
                        } else {
                            SDW(a, (u16)(v + 0xc), DW(a, (u16)(v + 0x10)));
                        }
                    }
                    break;
                case 8:                                         /* FF n: inner repeat */
                    if (DW(a, (u16)(v + 0x12)) == 0) {
                        if (D(a, (u16)(p + 1)) == 0) {
                            SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                            SDW(a, (u16)(v + 0xe), DW(a, (u16)(v + 0xc)));
                            SDW(a, (u16)(v + 0x12), 0);
                        } else {
                            SDW(a, (u16)(v + 0x12), (u16)(s8)D(a, (u16)(p + 1)));
                            SDW(a, (u16)(v + 0xc), DW(a, (u16)(v + 0xe)));
                        }
                    } else {
                        SDW(a, (u16)(v + 0x12), (u16)(DW(a, (u16)(v + 0x12)) - 1));
                        if (DW(a, (u16)(v + 0x12)) == 0) {
                            SDW(a, (u16)(v + 0xc), (u16)(DW(a, (u16)(v + 0xc)) + 2));
                            SDW(a, (u16)(v + 0xe), DW(a, (u16)(v + 0xc)));
                        } else {
                            SDW(a, (u16)(v + 0xc), DW(a, (u16)(v + 0xe)));
                        }
                    }
                    break;
                }
            }
        }
    }
    if (D(a, (u16)(v + 1)) != 0) bend_018e(a, (s8)D(a, (u16)(v + 1)));   /* 0AEB */
    if (D(a, (u16)(v + 8)) != 0) {
        SD(a, (u16)(v + 8), (u8)(D(a, (u16)(v + 8)) - 1));
        if (D(a, (u16)(v + 8)) == 0) {
            SD(a, (u16)(v + 8), D(a, (u16)(v + 9)));
            if (D(a, (u16)(v + 2)) != 0) {
                SD(a, (u16)(v + 5), (u8)(D(a, (u16)(v + 5)) + D(a, (u16)(v + 2))));
                level_0048(a, D(a, (u16)(v + 5)));
            }
        }
    }
    SD(a, 0x23fc, (u8)(D(a, 0x23fc) + 1));
}

/* 0B64: all seven voices, channels 0-6 */
static void sequencer_0b64(CaAsound *a) {
    if (D(a, 0x2320) == 0) return;
    SD(a, 0x23fc, 0);
    for (int i = 0; i < 7; i++) {
        SDW(a, 0x2560, (u16)(0x2322 + 0x1a * i));
        voice_073a(a);
    }
}

/* --------------------------------------------------------- voices */
/* 1066: start sequence cx on voice bx, continuing with ax at its end */
static void voice_start_1066(CaAsound *a, u16 bx, u16 cx, u16 ax) {
    u8 dl = D(a, 0x2320);
    SD(a, 0x2320, 0);
    SD(a, (u16)(bx + 1), 0);
    SD(a, (u16)(bx + 9), 0xff);
    SD(a, (u16)(bx + 2), 0);
    SD(a, (u16)(bx + 0x18), 0);
    SDW(a, (u16)(bx + 0xa), cx);
    SDW(a, (u16)(bx + 0xc), cx);
    SDW(a, (u16)(bx + 0xe), cx);
    SDW(a, (u16)(bx + 0x10), cx);
    SDW(a, (u16)(bx + 0x12), 0);
    SDW(a, (u16)(bx + 0x14), 0);
    SD(a, (u16)(bx + 6), 0);
    SDW(a, (u16)(bx + 0x16), ax);
    SD(a, bx, 1);
    SD(a, 0x2320, dl);
}

#define VOICE(i) ((u16)(0x2322 + 0x1a * (i)))

/* 0CED: silence everything: voices, wobble, all OPL registers 0FFh..1 to 0,
 * then the waveform-select enable */
static void reset_0ced(CaAsound *a) {
    SDW(a, 0x227e, 0);
    SDW(a, 0x227c, 0);
    SDW(a, 0x2280, 0);
    SD(a, 0x2320, 0);
    for (int i = 0; i < 8; i++) {
        SD(a, VOICE(i), 0);
        SD(a, (u16)(VOICE(i) + 1), 0);
        SD(a, (u16)(VOICE(i) + 2), 0);
    }
    SD(a, 0x23f2, 0);
    SD(a, 0x23f3, 0);
    SDW(a, 0x23f4, 0);
    SDW(a, 0x23f6, 0);
    SDW(a, 0x2316, 0);
    SDW(a, 0x2318, 0);
    SDW(a, 0x231a, 0);
    SDW(a, 0x231c, 0);
    SD(a, 0x2320, 0xff);
    for (int r = 0xff; r != 0; r--) opl(a, (u8)r, 0);
    opl(a, 1, 0x20);
}

/* ------------------------------------------------------ car engine */
/* channel 8 (and 7 for the second engine) slides towards a target pitch;
 * DS:2295 is the table of block/F-numbers by speed */
static void engine_pitch_1332(CaAsound *a) {
    u16 v = DW(a, (u16)(0x2295 + 2 * D(a, 0x2287)));
    SD(a, 0x228c, (u8)(v >> 8));
    SD(a, 0x228d, (u8)v);
}
static void engine_target_1346(CaAsound *a) { SDW(a, 0x2290, DW(a, (u16)(0x2295 + 2 * a->bp8))); }
static void engine2_pitch_1353(CaAsound *a) { SD(a, 0x228e, 0x1a); SD(a, 0x228f, 0x85); }
static void engine_on_147f(CaAsound *a) {
    opl(a, 0xa8, D(a, 0x228d));
    opl(a, 0xb8, (u8)(D(a, 0x228c) | 0x20));
}
static void engine2_on_1495(CaAsound *a) {
    opl(a, 0xa7, D(a, 0x228f));
    opl(a, 0xb7, (u8)(D(a, 0x228e) | 0x20));
}
static void engine_off_14ab(CaAsound *a) {
    SD(a, 0x2320, 0);
    opl(a, 0xb8, (u8)(shadow(a, 0xb8) & 0xdf));
    SD(a, 0x2320, 0xff);
}
static void engine_level_14c7(CaAsound *a) { opl(a, 0x55, (u8)(((shadow(a, 0x55) & 0xc0) | 1) + D(a, 0x2292))); }
static void engine2_level_14e0(CaAsound *a) { opl(a, 0x54, (u8)((shadow(a, 0x54) & 0xc0) | 0x17)); }

/* 135E: the engine instruments on channels 8 (and 7) */
static void engine_setup_135e(CaAsound *a) {
    SD(a, 0x2320, 0);
    SD(a, 0x23fc, 8);
    if (D(a, 0x2292) == 0x14) {
        instrument_061c(a, 0x19);
        SD(a, 0x23fc, 7);
        instrument_061c(a, 0x29);
    } else {
        instrument_061c(a, D(a, 0x2286) == 1 ? 0x12 : 0xb);
    }
    engine_pitch_1332(a);
    engine_level_14c7(a);
    engine_on_147f(a);
    if (D(a, 0x2292) == 0x14) {
        engine2_pitch_1353(a);
        engine2_level_14e0(a);
        engine2_on_1495(a);
    }
    SD(a, 0x2320, 0xff);
}

/* 13E2: slide direction towards DS:2290 */
static void engine_dir_13e2(CaAsound *a) {
    s16 cur = (s16)((D(a, 0x228c) << 8) | D(a, 0x228d)), target = (s16)DW(a, 0x2290);
    SDW(a, 0x228a, target > cur ? 4 : target < cur ? (u16)0xfffc : 0);
}

/* 140A: one slide step (from the music tick) */
static void engine_tick_140a(CaAsound *a) {
    SD(a, 0x2320, 0);
    u16 bx = (u16)((shadow(a, 0xb8) << 8) | shadow(a, 0xa8));
    bx = (u16)((bx + DW(a, 0x228a)) & 0x1fff);
    SD(a, 0x228c, (u8)(bx >> 8));
    SD(a, 0x228d, (u8)bx);
    opl(a, 0xa8, (u8)bx);
    u8 al = (u8)(shadow(a, 0xb8) & 0x20);
    opl(a, 0xb8, (u8)((bx >> 8) | al));
    if (bx == DW(a, 0x2290)) {
        SDW(a, 0x228a, 0);
        if (D(a, 0x2287) == 0 && (s16)DW(a, 0x2290) <= 0x1da1) opl(a, 0xb8, (u8)(shadow(a, 0xb8) & 0xdf));
    }
    SD(a, 0x2320, 0xff);
}

/* 1232 (first engine) / 123A (second): speed [bp+8] */
static void engine_speed_123f(CaAsound *a) {
    u8 sp = (u8)a->bp8;
#define SET_SPEED_AND_RETURN() do { engine_target_1346(a); engine_dir_13e2(a); SD(a, 0x2287, (u8)a->bp8); } while (0)
    if (D(a, 0x2286) == 0) goto start;
    if (D(a, 0x2286) == 1) {
        if (D(a, 0x2285) == 0xff) {
            SD(a, 0x2288, sp);
            if (D(a, 0x2287) == 0) goto start;
            SET_SPEED_AND_RETURN();
            return;
        }
        engine_off_14ab(a);
        SD(a, 0x2286, 2);
        SD(a, 0x2287, D(a, 0x2289));
        if ((D(a, 0x2289) | sp) == 0) goto start;
        engine_setup_135e(a);
        SD(a, 0x2289, sp);
        SET_SPEED_AND_RETURN();
        SD(a, 0x2320, 0xff);
        return;
    }
    if (D(a, 0x2285) == 0xff) {
        engine_off_14ab(a);
        SD(a, 0x2286, 1);
        SD(a, 0x2287, D(a, 0x2288));
        if ((D(a, 0x2288) | sp) == 0) goto start;
        engine_setup_135e(a);
        SD(a, 0x2288, sp);
        SET_SPEED_AND_RETURN();
        SD(a, 0x2320, 0xff);
        return;
    }
    SD(a, 0x2289, sp);
    if (D(a, 0x2287) == 0) goto start;
    SET_SPEED_AND_RETURN();
    return;
start:                                                          /* 1246 */
    if (sp == 0) return;
    if (D(a, 0x2285) == 0xff) {
        SD(a, 0x2286, 1);
        engine_setup_135e(a);
        SD(a, 0x2288, sp);
    } else {
        SD(a, 0x2286, 2);
        engine_setup_135e(a);
        SD(a, 0x2289, sp);
    }
    SET_SPEED_AND_RETURN();
#undef SET_SPEED_AND_RETURN
}

/* ---------------------------------------------------- tension music */
/* 1906: pseudo-random word. ADC: the carry the caller left counts. */
static u16 rand_1906(CaAsound *a, int cf) {
    u32 s = (u32)DW(a, 0x2283) + 0x7131 + (u32)cf;
    u32 t = (s & 0xffff) + ticks(a) + (s >> 16);
    SDW(a, 0x2283, (u16)t);
    return (u16)t;
}
static void hold_1984(CaAsound *a, u8 al) {
    SD(a, 0x1335, al);
    SD(a, 0x134d, al);
    SD(a, 0x1365, al);
    SD(a, 0x137d, al);
}
static void hold_1982(CaAsound *a) { hold_1984(a, 0x21); }
static void stop_1951(CaAsound *a) {
    SD(a, 0x2282, 0);
    SDW(a, 0x232e, 0x788);
    SDW(a, 0x2348, 0x788);
    SDW(a, 0x2362, 0x788);
    SDW(a, 0x227c, 0);
}
static void stop_bass_196d(CaAsound *a) { SDW(a, 0x232e, 0x788); }
static void stop_upper_1976(CaAsound *a) {
    SDW(a, 0x2348, 0x788);
    SDW(a, 0x2362, 0x788);
    hold_1982(a);
}
static void bass_1915(CaAsound *a) {
    u16 w = DW(a, 0x2322);
    if (w == 0) {
        SDW(a, 0x227a, 0x70);
        SDW(a, 0x2278, 0x72);
        hold_1982(a);
        voice_start_1066(a, 0x2322, 0x1332, 0);
        return;
    }
    if (w != 1) return;
    SDW(a, 0x232c, DW(a, (u16)(0x2305 + (DW(a, 0x2283) & 6))));
}
static void speed_1ab7(CaAsound *a, u16 ax) { SD(a, 0xf19, (u8)ax); }
static void speed_1a91(CaAsound *a) {
    u16 ax = (u16)((DW(a, 0x2283) & 0xff) + 1);
    ax = (u16)(ax / DW(a, 0x227e));
    u16 bx = (u16)(ax | 1);
    ax = (u16)(DW(a, 0x2280) * 0x14 + bx);
    if ((s16)ax > 0xff) ax = 0xff;
    speed_1ab7(a, ax);
}
static void melody_1a5c(CaAsound *a) {
    u16 bx = (u16)(DW(a, 0x227e) - 1);
    int cf = (bx >> 12) & 1;                            /* the bit the last SHL moved out */
    bx = (u16)(bx << 4);
    u16 ax = rand_1906(a, cf);
    u16 tab;
    if (DW(a, 0x227e) == 1) { ax = (u16)((ax & 0x1e) + bx); tab = 0x22a5; }
    else { ax = (u16)((ax & 0xe) + bx); tab = 0x22b5; }
    SDW(a, 0x2360, DW(a, (u16)(tab + ax)));
}
static void melody_1a48(CaAsound *a) {
    if (D(a, 0x2356) != 0) return;
    voice_start_1066(a, 0x2356, 0xf18, 0);
    melody_1a5c(a);
}
static void low_19b9(CaAsound *a) {
    if (DW(a, 0x227c) >= 4) {
        stop_bass_196d(a);
        if (DW(a, 0x227c) >= 4) stop_upper_1976(a);
    }
    melody_1a48(a);
    speed_1a91(a);
}
static void high_19d4(CaAsound *a) {
    bass_1915(a);
    if (DW(a, 0x2278) == 0) SDW(a, 0x2278, DW(a, 0x227a));
    SDW(a, 0x2278, (u16)(DW(a, 0x2278) - 1));
    if (DW(a, 0x227e) != 5) {
        if (DW(a, 0x227c) != 4 && DW(a, 0x227c) == 5) stop_upper_1976(a);
        melody_1a48(a);
        speed_1a91(a);
        return;
    }
    if (DW(a, 0x227c) != 5) {
        hold_1984(a, 0x2f);
        voice_start_1066(a, 0x233c, 0xf18, 0x12c6);
        voice_start_1066(a, 0x2356, 0xf18, 0);
        u16 ax = (u16)(DW(a, 0x2278) - 1);
        if ((s16)ax < 0) ax = DW(a, 0x227a);
        speed_1ab7(a, ax);
    }
    if (D(a, 0x2356) == 1) melody_1a5c(a);
}
/* 1991: from the music tick while DS:2282 is set */
static void tension_1991(CaAsound *a) {
    if (DW(a, 0x227e) == 0 || DW(a, 0x2280) == 0) { stop_1951(a); return; }
    rand_1906(a, 0);
    if (DW(a, 0x227e) < 4) low_19b9(a);
    else high_19d4(a);
    SDW(a, 0x227c, DW(a, 0x227e));
}

/* -------------------------------------------------- the music tick */
/* 0E86: 60 times a second */
static void music_tick_0e86(CaAsound *a) {
    if (D(a, 0x2320) == 0) return;
    u16 t = (u16)(ticks(a) + 1);
    a->cs[CS_TICKS] = (u8)t;
    a->cs[CS_TICKS + 1] = (u8)(t >> 8);
    if (D(a, 0x2282) != 0) tension_1991(a);
    if (DW(a, 0x228a) != 0) engine_tick_140a(a);
    sequencer_0b64(a);
    if ((D(a, 0x23f3) | D(a, 0x23f2)) == 0) { mode_a_0f49(a); return; }
    /* Wobble slots: when one runs out, its channel is keyed off. When the
     * other slot is idle, the original takes the channel number from AL,
     * which still holds the low byte of the slot's new base frequency. */
    if (D(a, 0x23f2) != 0) {
        u16 ax = (u16)(DW(a, 0x2316) + DW(a, 0x231a));
        SDW(a, 0x2316, ax);
        SD(a, 0x23f2, (u8)(D(a, 0x23f2) - 1));
        if (D(a, 0x23f2) == 0) {
            u8 al = (u8)ax;
            bool go = true;
            if (D(a, 0x23f3) != 0) {
                al = D(a, 0x23fd);
                if (al == D(a, 0x23fe)) go = false;
            }
            if (go) { opl(a, (u8)(al + 0xa0), 0); opl(a, (u8)(al + 0xb0), 0); }
        }
    }
    if (D(a, 0x23f3) != 0) {
        u16 ax = (u16)(DW(a, 0x2318) + DW(a, 0x231c));
        SDW(a, 0x2318, ax);
        SD(a, 0x23f3, (u8)(D(a, 0x23f3) - 1));
        if (D(a, 0x23f3) == 0) {
            u8 al = (u8)ax;
            bool go = true;
            if (D(a, 0x23f2) == 0) {
                al = D(a, 0x23fe);
                if (al == D(a, 0x23fd)) go = false;
            }
            if (go) { opl(a, (u8)(al + 0xa0), 0); opl(a, (u8)(al + 0xb0), 0); }
        }
    }
}

/* ------------------------------------------------------- interrupts */
bool asound_irq(CaAsound *a) {
    if (a->handler == 1) {                                      /* 1036 */
        music_tick_0e86(a);
        a->cs[CS_DIV]--;
        if (a->cs[CS_DIV] != 0) return false;
        a->cs[CS_DIV] = 3;
        return true;
    }
    if (a->handler == 2) {                                      /* 0F80 */
        u16 bx = (u16)(0x9248 + DW(a, 0x2026));
        bx = (u16)((bx >> 3) | (bx << 13));                     /* ROR 3 */
        SDW(a, 0x2026, bx);
        if (D(a, 0x23f2) != 0) {
            u16 f = (u16)((bx ^ 0xffff) & DW(a, 0x23f4));
            freq_0e74(a, D(a, 0x23fd), (u16)(f + DW(a, 0x2316)));
        }
        if (D(a, 0x23f3) != 0) {
            u16 f = (u16)(DW(a, 0x2026) & DW(a, 0x23f6));
            freq_0e74(a, D(a, 0x23fe), (u16)(f + DW(a, 0x2318)));
        }
        a->cs[CS_DIV]--;
        if (a->cs[CS_DIV] == 0) {
            a->cs[CS_DIV] = 5;
            music_tick_0e86(a);
        }
        a->cs[CS_CHAIN16]--;
        if (a->cs[CS_CHAIN16] != 0) return false;
        a->cs[CS_CHAIN16] = 0x10;
        return true;
    }
    return true;
}

u16 asound_pit_divisor(const CaAsound *a) { return a->pit; }
bool asound_handler_installed(const CaAsound *a) { return a->handler != 0; }

/* ------------------------------------------------------- the API */
/* 0BC6: hook INT 8 once, in music mode */
static void install_0bc6(CaAsound *a) {
    if (a->cs[CS_INIT] != 0) return;
    a->cs[CS_INIT] = 0xff;
    a->cs[CS_MODE] = 0;
    /* CS:0BB4 keeps the old vector; the port's BIOS handler is implicit */
    mode_a_0f49(a);
}
/* 0BF6: unhook, PIT back to 18.2 Hz */
static void uninstall_0bf6(CaAsound *a) {
    a->handler = 0;
    a->pit = 0;
    a->cs[CS_MODE] = 0;
    a->cs[CS_INIT] = 0;
}

/* 0C51: delay loops for the OPL write waits (DS:2274, 2276), from 16 timings
 * of a short loop with the PIT. The values only pace the real hardware;
 * the port uses what a 6000-cycle DOSBox measures (100 counts a loop). */
static void calibrate_0c51(CaAsound *a) {
    SDW(a, 0x2272, 0);
    for (int i = 0; i < 16; i++) SDW(a, 0x2272, (u16)(DW(a, 0x2272) + 100));
    u16 bx = (u16)(DW(a, 0x2272) >> 4);
    if ((s16)bx > 0xa28) bx = 0xa28;
    u16 ax = (u16)(0x5140 / bx + 1) & 0xff;
    SDW(a, 0x2274, ax);
    SDW(a, 0x2276, (u16)(((ax >> 3) + 1) & 0xff));
}

/* 0C93: AdLib detection with the timer flags (always found here), reset.
 * "MOV BL,80h; CALL 0E53" after a write leaves AL = the previous value,
 * so the timer reset meant for register 4 goes to register 60h. */
static u16 detect_0c93(CaAsound *a) {
    calibrate_0c51(a);
    opl(a, 4, 0x60);
    opl(a, 0x60, 0x80);
    opl(a, 2, 0xff);
    opl(a, 4, 0x21);
    opl(a, 4, 0x60);
    opl(a, 0x60, 0x80);
    reset_0ced(a);
    return 0;
}

static void stop_1832(CaAsound *a) {
    SD(a, 0x2286, 0);
    SD(a, 0x2287, 0);
    SD(a, 0x2288, 0);
    SD(a, 0x2289, 0);
    reset_0ced(a);
}

static void start7(CaAsound *a, const u16 seq[7]) {
    for (int i = 0; i < 7; i++) voice_start_1066(a, VOICE(i), seq[i], 0);
}

/* SND#1: sound n (0..2Eh); handler table at CS:1849 */
static void sound(CaAsound *a, u16 n) {
    static const struct { u8 voice; u16 seq; } fx[47] = {
        [3] = {3, 0x1ea2}, [4] = {4, 0x1eb0}, [5] = {3, 0x1ecc}, [6] = {3, 0x1ebe},
        [7] = {5, 0x1f1a}, [8] = {6, 0x1f22}, [9] = {3, 0x1ed4}, [10] = {3, 0x2016},
        [11] = {3, 0x1f50}, [12] = {3, 0x1f58}, [13] = {4, 0x1ede}, [14] = {4, 0x1ee6},
        [15] = {4, 0x1f64}, [16] = {3, 0x1f6c}, [17] = {3, 0x1f78}, [18] = {4, 0x1eee},
        [19] = {5, 0x1f2a}, [20] = {5, 0x1f32}, [21] = {5, 0x1f84}, [23] = {4, 0x1f02},
        [28] = {3, 0x1f8c}, [29] = {3, 0x1f3c}, [30] = {4, 0x1f96}, [31] = {3, 0x1fa2},
        [33] = {3, 0x1fae}, [34] = {4, 0x1fb6}, [45] = {4, 0x1fbe}, [46] = {4, 0x1fea},
    };
    static const u16 song2[7] = {0x79a, 0x818, 0x8ce, 0xa08, 0xa96, 0xb36, 0xbd2};
    static const u16 song39[7] = {0x1a7e, 0x1af0, 0x1b62, 0x1c22, 0x1c9c, 0x1d20, 0x1da4};
    static const u16 song40[7] = {0x1e28, 0x1e4c, 0x1e70, 0x1e8a, 0x794, 0x796, 0x798};
    static const u16 song41[7] = {0xc2a, 0xcfe, 0xd4c, 0xd8c, 0xdb8, 0xe4e, 0x790};
    static const u16 song42[7] = {0x1392, 0x13f8, 0x1454, 0x14a4, 0x14de, 0x150c, 0x792};
    static const u16 song43[7] = {0x153a, 0x1582, 0x1634, 0x1734, 0x17b0, 0x18ec, 0x19ce};
    switch (n) {
    case 0: stop_1832(a); return;
    case 1:                                                     /* 10A6: every voice to the rest at 788h */
        for (int i = 0; i < 7; i++) SDW(a, (u16)(VOICE(i) + 0xc), 0x788);
        return;
    case 2: start7(a, song2); return;
    case 22: case 24: case 25: return;
    case 26: SD(a, 0x2285, 0xff); engine_speed_123f(a); return;
    case 27: SD(a, 0x2285, 0); engine_speed_123f(a); return;
    case 32:
        voice_start_1066(a, VOICE(4), 0x200e, 0);
        voice_start_1066(a, VOICE(3), 0x200e, 0);
        return;
    case 35:                                                    /* 1577: both engines */
        SD(a, 0x2292, 0x14);
        SD(a, 0x2287, 5);
        SDW(a, 0x2290, 0x1ff0);
        engine_setup_135e(a);
        engine_dir_13e2(a);
        return;
    case 36:                                                    /* 158E: engines off */
        SDW(a, 0x2290, 0x1da0);
        engine_dir_13e2(a);
        SD(a, 0x2320, 0);
        opl(a, 0xb7, (u8)(shadow(a, 0xb7) & 0xdf));
        SD(a, 0x2320, 0xff);
        SD(a, 0x2287, 0);
        SD(a, 0x2286, 0);
        SD(a, 0x2292, 0);
        return;
    case 37: {                                                  /* 15C2: pause (mute, sequencer off) */
        SD(a, 0x2293, D(a, 0x23f2));
        SD(a, 0x23f2, 0);
        SD(a, 0x2294, D(a, 0x23f3));
        SD(a, 0x23f3, 0);
        SD(a, 0x2320, 0);
        static const u8 regs[9] = {0x43, 0x44, 0x45, 0x4b, 0x4c, 0x4d, 0x53, 0x54, 0x55};
        for (int i = 0; i < 9; i++) mute_0e28(a, regs[i]);
        return;
    }
    case 38: {                                                  /* 1610: resume */
        static const u8 regs[7] = {0x43, 0x44, 0x45, 0x4b, 0x4c, 0x4d, 0x53};
        for (int i = 0; i < 7; i++) level_0e36(a, regs[i], D(a, (u16)(VOICE(i) + 5)));
        level_0e36(a, 0x54, 0x28);
        level_0e36(a, 0x55, 0x3e);
        SD(a, 0x23f2, D(a, 0x2293));
        SD(a, 0x23f3, D(a, 0x2294));
        if ((D(a, 0x23f3) | D(a, 0x23f2)) != 0) mode_b_0fff(a);
        SD(a, 0x2320, 0xff);
        return;
    }
    case 39: start7(a, song39); return;
    case 40: start7(a, song40); return;
    case 41: start7(a, song41); return;
    case 42: start7(a, song42); return;
    case 43: start7(a, song43); return;
    case 44:                                                    /* 172F: tension level, intensity */
        SDW(a, 0x227e, a->bp8);
        SDW(a, 0x2280, a->bp10);
        SD(a, 0x2282, 0xff);
        return;
    default:
        if (n < 47 && fx[n].seq) voice_start_1066(a, VOICE(fx[n].voice), fx[n].seq, 0);
        return;
    }
}

u16 asound_call(CaAsound *a, int routine, s16 arg1, s16 arg2, s16 arg3) {
    switch (routine) {
    case 0:                                                     /* 18A7 */
        SDW(a, 0x2270, (u16)arg1);
        install_0bc6(a);
        return detect_0c93(a);
    case 1:                                                     /* 18C4 */
        if (arg1 > 0x2e) return 0;
        a->bp8 = (u16)arg2;
        a->bp10 = (u16)arg3;
        sound(a, (u16)arg1);
        return 0;
    case 2: {                                                   /* 18DF */
        stop_1832(a);
        uninstall_0bf6(a);
        u16 ax = DW(a, 0x226c);
        SDW(a, 0x226c, 0);
        return ax;
    }
    case 5: return ticks(a);                                    /* 18FC */
    default: return 0;
    }
}

/* ------------------------------------------------------------ setup */
CaAsound *asound_create(const u8 *file, size_t len) {
    if (!file || len < 0x40) return NULL;
    size_t hdr = (size_t)(file[8] | file[9] << 8) * 16;
    if (hdr >= len || len - hdr < IMAGE_DS + 0x2000) return NULL;
    const u8 *img = file + hdr;
    size_t ilen = len - hdr;
    if (memcmp(img + 0x10, "Covert Adlib10-18-90", 20) != 0) return NULL;
    CaAsound *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    memcpy(a->d, img + IMAGE_DS, ilen - IMAGE_DS);
    return a;
}

void asound_destroy(CaAsound *a) { free(a); }
void asound_set_writer(CaAsound *a, CaOplWriteFn fn, void *ctx) { a->write = fn; a->ctx = ctx; }
u8 *asound_ds(CaAsound *a) { return a->d; }
u8 *asound_cs_vars(CaAsound *a) { return a->cs; }
