/* ctypes shim for tests/diff/test_rsnd.py: the C port of RSOUND.CA with
 * what it writes to the MPU-401 logged as (port, value) pairs. */
#include "../../src/snd/rsound.h"
#include <stdlib.h>
#include <string.h>

typedef struct { CaRsound *r; u8 log[1 << 20]; int n; } Shim;

static void logw(void *ctx, int port, u8 val) {
    Shim *s = ctx;
    if (s->n + 2 <= (int)sizeof s->log) { s->log[s->n++] = (u8)port; s->log[s->n++] = val; }
}

void *shim_create(const u8 *file, size_t len) {
    Shim *s = calloc(1, sizeof *s);
    s->r = rsound_create(file, len);
    if (!s->r) { free(s); return NULL; }
    rsound_set_writer(s->r, logw, s);
    return s;
}
void shim_destroy(void *p) { Shim *s = p; rsound_destroy(s->r); free(s); }
int shim_call(void *p, int routine, int a1, int a2, int a3) { Shim *s = p; return rsound_call(s->r, routine, (s16)a1, (s16)a2, (s16)a3); }
int shim_irq(void *p) { Shim *s = p; return rsound_irq(s->r); }
int shim_divisor(void *p) { Shim *s = p; return rsound_pit_divisor(s->r); }
int shim_handler(void *p) { Shim *s = p; return rsound_handler_installed(s->r) ? 1 : 0; }
u8 *shim_ds(void *p) { Shim *s = p; return rsound_ds(s->r); }
u8 *shim_cs(void *p) { Shim *s = p; return rsound_cs_vars(s->r); }
int shim_log(void *p, u8 *out, int max) {
    Shim *s = p;
    int n = s->n < max ? s->n : max;
    memcpy(out, s->log, (size_t)n);
    s->n = 0;
    return n;
}
