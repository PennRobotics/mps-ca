#include "sn76496.h"
#include <math.h>
#include <string.h>

#define LFSR_TOP 0x8000u        /* NCR 8496: 16-bit register, white noise taps bits 1 and 5 */
#define TAP1 0x0002u
#define TAP2 0x0020u

static double g_vol[16];

void sn_reset(CaSn76496 *s) {
    memset(s, 0, sizeof *s);
    for (int i = 1; i < 8; i += 2) s->reg[i] = 0xf;          /* silent */
    s->lfsr = LFSR_TOP;
    if (g_vol[0] == 0) {
        for (int i = 0; i < 15; i++) g_vol[i] = pow(10.0, -0.1 * i);   /* 2 dB a step */
        g_vol[15] = 0;
    }
}

static u16 period(const CaSn76496 *s, int ch) {
    if (ch < 3) return s->reg[2 * ch] ? s->reg[2 * ch] : 0x400;
    int rate = s->reg[6] & 3;
    return rate == 3 ? (u16)(period(s, 2) * 2) : (u16)(0x20 << rate);   /* shifts every other expiry */
}

void sn_write(CaSn76496 *s, u8 val) {
    int r;
    if (val & 0x80) {
        r = (val >> 4) & 7;
        s->last = r;
        s->reg[r] = (u16)((s->reg[r] & 0x3f0) | (val & 0x0f));
    } else {
        r = s->last;
        if (!(r & 1) && r != 6) s->reg[r] = (u16)((s->reg[r] & 0x0f) | (val & 0x3f) << 4);
        else s->reg[r] = (u16)((s->reg[r] & 0x3f0) | (val & 0x0f));
    }
    if (r & 1) s->reg[r] &= 0xf;
    if (r == 6) {                                            /* noise control: the register restarts */
        s->reg[6] &= 7;
        s->lfsr = LFSR_TOP;
    }
}

static void step(CaSn76496 *s) {
    for (int ch = 0; ch < 3; ch++)
        if (s->count[ch] == 0 || --s->count[ch] == 0) {
            s->count[ch] = period(s, ch);
            s->out[ch] = !s->out[ch];
        }
    if (s->count[3] == 0 || --s->count[3] == 0) {
        s->count[3] = (u16)(period(s, 3) / 2);
        s->noise_ff = !s->noise_ff;
        if (s->noise_ff) {                                   /* shift on the rising edge */
            bool white = (s->reg[6] & 4) != 0;
            bool fb = ((s->lfsr & TAP1) != 0) ^ (white && (s->lfsr & TAP2) != 0);
            s->lfsr = (u16)(s->lfsr >> 1 | (fb ? LFSR_TOP : 0));
            s->out[3] = s->lfsr & 1;
        }
    }
}

double sn_level(CaSn76496 *s, double steps) {
    double sum = 0;
    s->phase += steps;
    int n = 0;
    while (s->phase >= 1.0) {
        step(s);
        for (int ch = 0; ch < 4; ch++)
            if (s->out[ch]) sum += g_vol[s->reg[2 * ch + 1] & 0xf];
        s->phase -= 1.0;
        n++;
    }
    if (n == 0) {
        for (int ch = 0; ch < 4; ch++)
            if (s->out[ch]) sum += g_vol[s->reg[2 * ch + 1] & 0xf];
        return sum;
    }
    return sum / n;
}
