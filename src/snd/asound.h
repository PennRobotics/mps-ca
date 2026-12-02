/* C port of ASOUND.CA, Covert Action's AdLib driver ("Covert Adlib10-18-90").
 * The original is an overlay with 11 routines (the programs' sound slots
 * 100-110) and a timer interrupt handler that it installs itself. It runs
 * up to 7 sequenced voices (music and effects, data in its own segment),
 * pitch wobble on two channels, a car engine sound and generated tension
 * music.
 *
 * Model: the driver's data segment is kept as a 64 KB array with the
 * original layout (read from the user's ASOUND.CA, BSS zeroed), so the
 * code reads like the original and tests can compare it byte by byte with
 * the real driver run under an emulator (tests/diff/test_snd.py).
 * OPL2 register writes go to a callback. The caller emulates the timer:
 * asound_pit_divisor() says how fast IRQ 0 fires, asound_irq() runs one
 * interrupt and says whether the BIOS handler (the 18.2 Hz clock) runs. */
#ifndef CA_ASOUND_H
#define CA_ASOUND_H
#include "../core/types.h"

typedef struct CaAsound CaAsound;
typedef void (*CaOplWriteFn)(void *ctx, u8 reg, u8 val);

/* image = ASOUND.CA as read from disk; NULL if it is not the 10-18-90 build */
CaAsound *asound_create(const u8 *file, size_t len);
void asound_destroy(CaAsound *a);
void asound_set_writer(CaAsound *a, CaOplWriteFn fn, void *ctx);

/* a far call to sound slot 100 + routine, with up to three word arguments;
 * returns AX */
u16 asound_call(CaAsound *a, int routine, s16 arg1, s16 arg2, s16 arg3);

/* one IRQ 0. Returns true when the original BIOS handler runs too (the
 * driver chains to it every 3rd or 16th interrupt). Without the driver's
 * handler installed every interrupt is the BIOS's. */
bool asound_irq(CaAsound *a);
u16 asound_pit_divisor(const CaAsound *a);       /* 0 = 65536 (18.2 Hz) */
bool asound_handler_installed(const CaAsound *a);

/* tests: the data segment, and the code-segment variables at CS:0BB4..0BC5 */
u8 *asound_ds(CaAsound *a);
u8 *asound_cs_vars(CaAsound *a);

#endif
