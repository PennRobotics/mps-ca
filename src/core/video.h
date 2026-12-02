/* Model of the MCGA/VGA mode 13h state the game sees through MGRAPHIC:
 * a 320x200 page of 8-bit indices plus the 256-entry DAC (6-bit RGB). */
#ifndef CA_VIDEO_H
#define CA_VIDEO_H
#include "types.h"
#include "../formats/driver.h"

#define CA_SCREEN_W 320
#define CA_SCREEN_H 200

typedef struct {
    u8 dac[256][3];     /* 6-bit values, as programmed through INT 10h/1012h */
    u8 overscan;        /* attribute controller overscan index */
    u8 std[128][3];     /* driver's standard-colour table */
} CaPalette;

/* Mode set: DAC 0..127 <- driver table (driver routine 0x171). */
void ca_palette_init(CaPalette *p, const CaVgaDriver *drv);
/* 17-byte colour block: DAC c <- std[block[c]], overscan <- first index
 * (searching 15..0) whose block value equals block[16] (driver 0x118). */
void ca_palette_apply_block(CaPalette *p, const u8 block[17]);
/* The block the game uses almost everywhere: identity, colour 5 -> black. */
void ca_palette_default_block(u8 block[17]);
/* 6-bit -> 8-bit expansion as done by VGA-to-RGB conversion in DOSBox. */
void ca_palette_rgb8(const CaPalette *p, u8 out[256][3]);

#endif
