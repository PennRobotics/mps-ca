/* C port of TSOUND.CA, Covert Action's Tandy 1000 driver
 * ("Tandy Covert10-09-90"). An overlay with 11 routines (the programs' sound
 * slots 100-110) and a timer interrupt handler at 60.88 Hz (the BIOS clock
 * chained every 3rd interrupt, 20.29 Hz, as with ASOUND's music mode). It
 * plays five sequenced voices on the Tandy's SN76496-type chip at port C0h:
 * one for each tone generator and the noise, and an effects voice that
 * takes over any of them; sequences have loops, pitch slides, volume
 * envelopes and tremolo. It also makes the car engine sounds and generated
 * tension music.
 *
 * Model: as for the other drivers the data segment is a 64 KB array with the
 * original layout, read from the user's TSOUND.CA. The bytes it writes to the
 * sound chip go to a callback. Its random numbers start with ADC, so they
 * take in the carry flag of whatever code the timer interrupted; the port
 * takes that carry as clear. At start it asks the BIOS (INT 1Ah, AH=81h)
 * whether the machine has the Tandy 1000 SL/TL's sound DAC, and keeps the
 * answer without using it; the port answers as a BIOS without the call. */
#ifndef CA_TSOUND_H
#define CA_TSOUND_H
#include "../core/types.h"

typedef struct CaTsound CaTsound;
typedef void (*CaPsgWriteFn)(void *ctx, u8 val);      /* a byte to port C0h */

/* file = TSOUND.CA as read from disk; NULL if it is not the 10-09-90 build */
CaTsound *tsound_create(const u8 *file, size_t len);
void tsound_destroy(CaTsound *r);
void tsound_set_writer(CaTsound *r, CaPsgWriteFn fn, void *ctx);

/* a far call to sound slot 100 + routine, with up to three word arguments;
 * returns AX where the original sets it, else 0 */
u16 tsound_call(CaTsound *r, int routine, s16 arg1, s16 arg2, s16 arg3);

/* one IRQ 0; true when the BIOS handler runs too */
bool tsound_irq(CaTsound *r);
u16 tsound_pit_divisor(const CaTsound *r);       /* 0 = 65536 (18.2 Hz) */
bool tsound_handler_installed(const CaTsound *r);

/* tests: the data segment; CS:00F5 (tick count) and CS:096C (installed) */
u8 *tsound_ds(CaTsound *r);
u8 *tsound_cs_vars(CaTsound *r);

#endif
