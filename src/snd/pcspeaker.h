/* The PC speaker: PIT channel 2 (an 8254 counter, as the drivers use it:
 * mode 3, square wave, count written low byte then high byte) gated and
 * switched by port 61h (bit 0 the counter's gate, bit 1 the speaker data).
 * The output is the counter's square wave while both bits are set, else the
 * speaker rests. Rendering averages the wave over each output sample (a box
 * filter against aliasing). */
#ifndef CA_PCSPEAKER_H
#define CA_PCSPEAKER_H
#include "../core/types.h"

typedef struct {
    u32 count;                  /* reload value (1..65536) */
    u32 next;                   /* written while counting: taken at the next half-period */
    bool has_next;
    u8 latch_lo;                /* low byte written, high byte pending */
    bool hi_next;
    bool counting;              /* false between the mode write and the count */
    bool out;                   /* the counter's output */
    double left;                /* PIT clocks left in this half-period */
    u8 p61;
} CaPcSpeaker;

void pcspk_reset(CaPcSpeaker *p);
void pcspk_write(CaPcSpeaker *p, u16 port, u8 val);   /* 42h, 43h, 61h */
/* the mean speaker level (0..1) over the next `clocks` PIT clocks */
double pcspk_level(CaPcSpeaker *p, double clocks);

#endif
