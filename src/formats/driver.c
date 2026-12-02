#include "driver.h"
#include "../core/fileio.h"
#include <stdlib.h>
#include <string.h>

/* Offsets for the only known build of MGRAPHIC.EXE (Covert Action 447.01).
 * The driver's data segment is paragraph 0x124 of its load image. */
#define MGR_SIG_OFS   0x10
#define MGR_DATA_OFS  0x1240
#define MGR_TABLE_OFS (MGR_DATA_OFS + 0x80)

bool ca_vga_driver_load(CaVgaDriver *drv) {
    size_t len;
    u8 *f = ca_load("MGRAPHIC.EXE", &len);
    if (!f) return false;
    bool ok = false;
    if (len < 0x20 || f[0] != 'M' || f[1] != 'Z') {
        ca_set_error("MGRAPHIC.EXE: not an MZ executable");
        goto out;
    }
    size_t hdr = (size_t)rd16(f + 8) * 16;
    const u8 *img = f + hdr;
    size_t imglen = len - hdr;
    if (imglen < MGR_TABLE_OFS + 384 ||
        memcmp(img + MGR_SIG_OFS, "MGRAPHIC.EXE02-20-89", 20) != 0) {
        ca_set_error("MGRAPHIC.EXE: unknown driver build (expected 02-20-89)");
        goto out;
    }
    memcpy(drv->std_rgb6, img + MGR_TABLE_OFS, 384);
    ok = true;
out:
    free(f);
    return ok;
}
