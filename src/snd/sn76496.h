/* The Tandy 1000's sound chip (TI SN76496 family, port C0h): three square
 * wave tone generators with 10-bit periods and a noise generator, each with
 * a 4-bit attenuation (2 dB steps, 15 = off). Clock 3.579545 MHz; the
 * counters step at clock/16, so a tone of period N is clock / (32 N). The
 * noise is a 16-bit shift register (taps of the NCR 8496 in Tandy 1000s),
 * shifted at clock/512, /1024, /2048 or at tone 3's rate, reset by every
 * write of its control register. Rendering averages the chip's output over
 * each output sample. */
#ifndef CA_SN76496_H
#define CA_SN76496_H
#include "../core/types.h"

typedef struct {
    u16 reg[8];                 /* tone 0 period, attenuation 0, tone 1, att 1, tone 2, att 2, noise, att 3 */
    int last;                   /* the latched register */
    u16 count[4];
    bool out[4];
    u16 lfsr;
    bool noise_ff;
    double phase;               /* fractional chip steps owed */
} CaSn76496;

void sn_reset(CaSn76496 *s);
void sn_write(CaSn76496 *s, u8 val);
/* the mean output (0..1 per channel, summed: 0..4) over the next
 * `steps` chip steps (clock/16) */
double sn_level(CaSn76496 *s, double steps);

#define SN_CLOCK 3579545.0

#endif
