#include "version.h"
#include "crc32.h"
#include "fileio.h"
#include <stdio.h>
#include <stdlib.h>

/* Covert Action, DOS, "Version 447.01" (README.DOC dated 10/20/90).
 * Sizes and CRC-32s of the shipped executables and drivers. */
static const CaKnownFile k_447_01[] = {
    {"COVERT.EXE", 7761, 0xc4c66a3d},  {"INTRO.EXE", 7325, 0x281335b1},
    {"FINAL.EXE", 80589, 0x2d7c5500},  {"GAME.EXE", 83589, 0xb50510f7},
    {"TAC.EXE", 80431, 0x03ddb8db},    {"CHASE.EXE", 29813, 0xba3ef91e},
    {"CODE.EXE", 20247, 0x6ae1ddac},   {"BUG.EXE", 51575, 0xa8261e2f},
    {"MISC.EXE", 980, 0xd3028214},     {"MGRAPHIC.EXE", 6756, 0x6174234d},
    {"EGRAPHIC.EXE", 10390, 0x2694ab9f}, {"TGRAPHIC.EXE", 8852, 0x47f033f2},
    {"CGRAPHIC.EXE", 9428, 0x5c38203b}, {"ASOUND.CA", 16333, 0x58ee637d},
    {"ISOUND.CA", 6331, 0x646782dd},   {"NSOUND.CA", 672, 0xfd79c30b},
    {"RSOUND.CA", 18207, 0xdec09eab},  {"TSOUND.CA", 9360, 0x0c29b601},
};

const char *ca_version_name(void) { return "Covert Action (DOS) 447.01"; }

int ca_version_check(bool verbose, int *missing, int *different) {
    int ok = 0, miss = 0, diff = 0;
    for (size_t i = 0; i < CA_ARRAY_LEN(k_447_01); i++) {
        size_t len;
        u8 *d = ca_load(k_447_01[i].name, &len);
        if (!d) { miss++; if (verbose) printf("  %-13s missing\n", k_447_01[i].name); continue; }
        u32 crc = ca_crc32(0, d, len);
        free(d);
        bool match = len == k_447_01[i].size && crc == k_447_01[i].crc;
        if (match) ok++; else diff++;
        if (verbose) printf("  %-13s %6zu bytes crc %08x  %s\n", k_447_01[i].name, len, crc,
                            match ? "ok" : "DIFFERENT from 447.01");
    }
    if (missing) *missing = miss;
    if (different) *different = diff;
    return ok;
}
