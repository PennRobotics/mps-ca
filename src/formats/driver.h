/* Data pulled out of the original graphics driver at runtime.
 * MGRAPHIC.EXE (MCGA/VGA driver, header "MGRAPHIC.EXE02-20-89") holds a
 * 128-entry table of 6-bit RGB "standard colours". On mode set the driver
 * loads it into DAC 0..127; colour blocks then map the 16 logical colours
 * onto entries of this table (driver routines at 0x171 and 0x118). */
#ifndef CA_DRIVER_H
#define CA_DRIVER_H
#include "../core/types.h"

typedef struct {
    u8 std_rgb6[128][3];
} CaVgaDriver;

bool ca_vga_driver_load(CaVgaDriver *drv);

#endif
