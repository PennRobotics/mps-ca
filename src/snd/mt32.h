/* The Roland MT-32 behind RSOUND.CA's MPU-401, emulated by Munt (libmt32emu,
 * third_party/munt). Munt needs the ROMs of a real unit, which the user
 * supplies: a control ROM and a PCM ROM (full images such as
 * MT32_CONTROL.ROM and MT32_PCM.ROM, or the chip halves), found by content
 * in a folder. An MT-32 with the old 1.0x firmware is preferred (what the
 * game was made for), then the later MT-32s, then the CM-32L family.
 *
 * Built without Munt (make MT32=0) mt32_open() always fails. */
#ifndef CA_MT32_H
#define CA_MT32_H
#include "../core/types.h"

typedef struct CaMt32 CaMt32;

/* the synth with the ROMs found in dir, rendering 48 kHz stereo. Without a
 * dir: the game folder, its mt32-roms folder, then where DOSBox Staging
 * keeps them ($XDG_DATA_HOME/dosbox/mt32-roms, $XDG_DATA_HOME/mt32-rom-data,
 * /usr/local/share and /usr/share/mt32-rom-data, $XDG_CONFIG_HOME/dosbox/
 * mt32-roms). NULL with a reason in why (on success: which ROMs, where). */
CaMt32 *mt32_open(const char *dir, const char *game_dir, char *why, size_t whylen);
void mt32_close(CaMt32 *m);
/* a byte from the MPU-401's MIDI out, played as soon as it has arrived */
void mt32_byte(CaMt32 *m, u8 b);
/* the next frames of output (interleaved stereo) */
void mt32_render(CaMt32 *m, s16 *out, u32 frames);

#endif
