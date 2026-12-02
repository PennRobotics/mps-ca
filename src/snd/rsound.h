/* C port of RSOUND.CA, Covert Action's Roland MT-32 driver
 * ("RolandMT-32g15-10-90"). Like ASOUND.CA it is an overlay with 11 routines
 * (the programs' sound slots 100-110) and its own timer interrupt handler.
 * At start it resets an MPU-401 at port 330h, puts it in UART mode and
 * uploads its sounds to the MT-32 (42 SysEx messages: timbres, patches,
 * rhythm setup and the "Covert Action" display). Then it plays up to 8
 * sequenced voices on MIDI channels 2-8 and 10, the car engine on
 * channel 8 and generated tension music.
 *
 * Model: as for ASOUND (see asound.h) the data segment is a 64 KB array with
 * the original layout, read from the user's RSOUND.CA (BSS zeroed). What the
 * driver sends to the MPU-401 goes to a callback: MIDI bytes to the data
 * port, and the reset (FFh) and UART mode (3Fh) commands to the command
 * port. The MPU-401 is taken to be present and to acknowledge every command. */
#ifndef CA_RSOUND_H
#define CA_RSOUND_H
#include "../core/types.h"

typedef struct CaRsound CaRsound;
/* port 0: data (MIDI byte), port 1: command */
typedef void (*CaMpuWriteFn)(void *ctx, int port, u8 val);

/* file = RSOUND.CA as read from disk; NULL if it is not the 10-15-90 build */
CaRsound *rsound_create(const u8 *file, size_t len);
void rsound_destroy(CaRsound *r);
void rsound_set_writer(CaRsound *r, CaMpuWriteFn fn, void *ctx);

/* a far call to sound slot 100 + routine, with up to three word arguments;
 * returns AX (for slot 1 the original leaves whatever the sound routine
 * had in AX, which no program reads; the port returns 0) */
u16 rsound_call(CaRsound *r, int routine, s16 arg1, s16 arg2, s16 arg3);

/* one IRQ 0; true when the BIOS handler runs too (every 3rd interrupt).
 * Without the driver's handler installed every interrupt is the BIOS's. */
bool rsound_irq(CaRsound *r);
u16 rsound_pit_divisor(const CaRsound *r);       /* 0 = 65536 (18.2 Hz) */
bool rsound_handler_installed(const CaRsound *r);

/* tests: the data segment, and the code-segment variables at CS:0048..005A */
u8 *rsound_ds(CaRsound *r);
u8 *rsound_cs_vars(CaRsound *r);

#endif
