#include "strtab.h"
#include "../core/fileio.h"
#include <stdlib.h>
#include <string.h>

bool ca_strtab_load(const char *dosname, CaStrTab *t) {
    memset(t, 0, sizeof *t);
    size_t len;
    u8 *raw = ca_load(dosname, &len);
    if (!raw) return false;
    char *eof = memchr(raw, 0x1A, len);
    if (eof) len = (size_t)(eof - (char *)raw);
    t->buf = malloc(len + 1);
    memcpy(t->buf, raw, len);
    t->buf[len] = 0;
    free(raw);
    /* entry starts: '*' at the start of a line */
    size_t n = 0;
    for (size_t i = 0; i < len; i++)
        if (t->buf[i] == '*' && (i == 0 || t->buf[i - 1] == '\n')) n++;
    size_t *starts = malloc((n + 1) * sizeof *starts);
    n = 0;
    for (size_t i = 0; i < len; i++)
        if (t->buf[i] == '*' && (i == 0 || t->buf[i - 1] == '\n')) starts[n++] = i;
    starts[n] = len;
    t->items = calloc(n + 1, sizeof *t->items);
    for (size_t k = 0; k < n; k++) {
        size_t s = starts[k] + 1, e = starts[k + 1];
        size_t ke = s;
        while (ke < e && t->buf[ke] != '\r' && t->buf[ke] != '\n') ke++;
        size_t b = ke;
        if (b < e && t->buf[b] == '\r') b++;
        if (b < e && t->buf[b] == '\n') b++;
        size_t be = e;
        if (be >= b + 2 && t->buf[be - 2] == '\r' && t->buf[be - 1] == '\n') be -= 2;
        else if (be >= b + 1 && t->buf[be - 1] == '\n') be -= 1;
        t->buf[ke] = 0;
        t->buf[be] = 0;
        char *key = t->buf + s;
        if (!*key || !strcmp(key, "END") || !strcmp(key, "end")) continue;
        t->items[t->count].key = key;
        t->items[t->count].text = be > b ? t->buf + b : NULL;
        t->count++;
    }
    free(starts);
    /* body-less entries share the next entry's text */
    for (int i = t->count - 1, j = -1; i >= 0; i--) {
        if (t->items[i].text) j = i;
        else if (j >= 0) t->items[i].text = t->items[j].text;
    }
    return true;
}

const char *ca_strtab_get(const CaStrTab *t, const char *key) {
    for (int i = 0; i < t->count; i++)
        if (!strcmp(t->items[i].key, key)) return t->items[i].text;
    return NULL;
}

void ca_strtab_free(CaStrTab *t) {
    free(t->buf);
    free(t->items);
    memset(t, 0, sizeof *t);
}
