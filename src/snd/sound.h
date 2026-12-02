/* The sound hardware and resident sound driver, as COVERT.EXE sets them up
 * for every program: the driver port (ASOUND.CA for AdLib, RSOUND.CA for
 * Roland, ISOUND.CA for the PC speaker, TSOUND.CA for Tandy), the PC timer
 * it reprograms (PIT channel 0 / IRQ 0, and the BIOS clock it chains to)
 * and the card itself: an OPL2 (Nuked OPL3 in OPL2 mode), an MPU-401 in
 * UART mode with an MT-32 behind it (Munt, with the user's ROMs; without
 * them the driver runs silently), the PC speaker (PIT channel 2) or the
 * Tandy 1000's SN76496-type chip.
 *
 * Time is the caller's clock in seconds. sound_advance() runs every timer
 * interrupt due by then, rendering the card's output up to each one, so
 * register writes land on the right sample. The BIOS tick count (what the
 * game paces itself by) comes out of the same interrupts. */
#ifndef CA_SOUND_H
#define CA_SOUND_H
#include "../core/types.h"

typedef struct CaSound CaSound;

/* letter 'A', 'R', 'I' or 'T' with the bytes of ASOUND.CA, RSOUND.CA,
 * ISOUND.CA or TSOUND.CA; NULL if not supported. audio: play through the platform's audio device (false: run
 * silently, e.g. tests); wav: the output will be recorded (the MT-32 is
 * only started when its output goes somewhere) */
CaSound *sound_create(char letter, const u8 *driver_file, size_t len, bool audio, bool wav, double now);
/* where the MT-32 ROMs are (default: the game folder) */
void sound_set_mt32_roms(const char *dir);
void sound_destroy(CaSound *s);

/* sound slot 100 + routine, at time now */
u16 sound_call(CaSound *s, double now, int routine, s16 a1, s16 a2, s16 a3);
void sound_advance(CaSound *s, double now);
u32 sound_bios_ticks(const CaSound *s);
/* the last request has not returned yet: the PC speaker driver's sound 28
 * plays to its end first (with the timer running: keep advancing time) */
bool sound_busy(const CaSound *s);
/* also write everything the card plays to a WAV file (48 kHz stereo) */
bool sound_record_wav(CaSound *s, const char *path);
double sound_tick_hz(const CaSound *s);   /* current BIOS tick rate */

#endif
