/* C port of ISOUND.CA, Covert Action's PC speaker driver
 * ("CovertActIBM10-12-90"). Like the other drivers it is an overlay with 11
 * routines (the programs' sound slots 100-110) and its own timer interrupt
 * handlers. It plays one sound at a time on PIT channel 2, of two kinds:
 * tones that alternate between two pitches (a trill) and slide, and noise
 * (a random pitch around a sliding base). The timer runs at 60.88 Hz while
 * nothing needs more, and at 300.11 Hz (a tick every 5th interrupt, noise or
 * trill updates in between) while a sound plays; the BIOS clock is chained
 * every 3rd or 16th interrupt, as with ASOUND.
 *
 * Model: as for ASOUND (see asound.h) the data segment is a 64 KB array with
 * the original layout, read from the user's ISOUND.CA. Writes to the PC
 * speaker's ports go to a callback: PIT channel 2's count (42h, low byte then
 * high byte), its mode (43h, only channel 2's) and the speaker gate (61h,
 * which the driver reads, changes and writes back; the port keeps the value).
 *
 * Sound 28 waits in the driver until the sound has played, with the timer
 * running. isound_call() returns at once; isound_waiting() then stays true
 * until the interrupts have run it out, and the caller lets them run before
 * the program goes on. */
#ifndef CA_ISOUND_H
#define CA_ISOUND_H
#include "../core/types.h"

typedef struct CaIsound CaIsound;
/* port 42h, 43h or 61h */
typedef void (*CaSpeakerWriteFn)(void *ctx, u16 port, u8 val);

/* file = ISOUND.CA as read from disk; NULL if it is not the 10-12-90 build */
CaIsound *isound_create(const u8 *file, size_t len);
void isound_destroy(CaIsound *r);
void isound_set_writer(CaIsound *r, CaSpeakerWriteFn fn, void *ctx);

/* a far call to sound slot 100 + routine, with up to three word arguments;
 * returns AX where the original sets it (init, the tick count), else 0 */
u16 isound_call(CaIsound *r, int routine, s16 arg1, s16 arg2, s16 arg3);
/* sound 28's wait: the call has not returned yet */
bool isound_waiting(const CaIsound *r);

/* one IRQ 0; true when the BIOS handler runs too */
bool isound_irq(CaIsound *r);
u16 isound_pit_divisor(const CaIsound *r);       /* 0 = 65536 (18.2 Hz) */
bool isound_handler_installed(const CaIsound *r);

/* tests: the data segment; the code-segment tick count (CS:01A6, 2 bytes) */
u8 *isound_ds(CaIsound *r);
u8 *isound_cs_vars(CaIsound *r);
u8 isound_port61(const CaIsound *r);

#endif
