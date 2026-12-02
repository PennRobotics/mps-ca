/* Identification of the user's install. Offsets into the executables are
 * build-specific, so the engine checks which release it is looking at. */
#ifndef CA_VERSION_H
#define CA_VERSION_H
#include "types.h"

typedef struct { const char *name; u32 size, crc; } CaKnownFile;

/* Returns the number of known files that matched; *missing / *different
 * receive counts. Prints a report when verbose. */
int ca_version_check(bool verbose, int *missing, int *different);
const char *ca_version_name(void);

#endif
