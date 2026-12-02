/* Asterisk-keyed text tables: TEXT.DTA, PROSE.DTA, CLUES.TXT, PLOT.TXT.
 *   *KEY\r\n
 *   message text...\r\n
 * An entry with no body shares the body of the next entry that has one.
 * The file ends at 0x1A (and/or "*END"). */
#ifndef CA_STRTAB_H
#define CA_STRTAB_H
#include "../core/types.h"

typedef struct {
    char *key;
    char *text;      /* CR/LF kept as in the file except the framing ones */
} CaString;

typedef struct {
    char *buf;       /* owned copy of the file */
    int count;
    CaString *items;
} CaStrTab;

bool ca_strtab_load(const char *dosname, CaStrTab *t);
const char *ca_strtab_get(const CaStrTab *t, const char *key);   /* exact key */
void ca_strtab_free(CaStrTab *t);

#endif
