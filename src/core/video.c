#include "video.h"
#include <string.h>

void ca_palette_init(CaPalette *p, const CaVgaDriver *drv) {
    memset(p, 0, sizeof *p);
    memcpy(p->std, drv->std_rgb6, sizeof p->std);
    memcpy(p->dac, drv->std_rgb6, sizeof p->std);
}

void ca_palette_apply_block(CaPalette *p, const u8 block[17]) {
    for (int i = 15; i >= 0; i--) {
        if (block[i] == block[16]) { p->overscan = (u8)i; break; }
    }
    for (int c = 0; c < 16; c++) memcpy(p->dac[c], p->std[block[c] & 0x7F], 3);
}

void ca_palette_default_block(u8 block[17]) {
    for (int i = 0; i < 16; i++) block[i] = (u8)i;
    block[5] = 0;
    block[16] = 0;
}

void ca_palette_rgb8(const CaPalette *p, u8 out[256][3]) {
    for (int i = 0; i < 256; i++)
        for (int k = 0; k < 3; k++) {
            u8 v = p->dac[i][k] & 0x3F;
            out[i][k] = (u8)((v << 2) | (v >> 4));
        }
}
