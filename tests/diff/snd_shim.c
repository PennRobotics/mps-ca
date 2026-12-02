/* ctypes shim for tests/diff/test_snd.py: the C port of ASOUND.CA with
 * its OPL writes logged. */
#include "../../src/snd/asound.h"
#include <stdlib.h>
#include <string.h>

typedef struct { CaAsound *a; u8 log[1 << 20]; int n; } Shim;

static void logw(void *ctx, u8 reg, u8 val) {
    Shim *s = ctx;
    if (s->n + 2 <= (int)sizeof s->log) { s->log[s->n++] = reg; s->log[s->n++] = val; }
}

void *shim_create(const u8 *file, size_t len) {
    Shim *s = calloc(1, sizeof *s);
    s->a = asound_create(file, len);
    if (!s->a) { free(s); return NULL; }
    asound_set_writer(s->a, logw, s);
    return s;
}
void shim_destroy(void *p) { Shim *s = p; asound_destroy(s->a); free(s); }
int shim_call(void *p, int routine, int a1, int a2, int a3) { Shim *s = p; return asound_call(s->a, routine, (s16)a1, (s16)a2, (s16)a3); }
int shim_irq(void *p) { Shim *s = p; return asound_irq(s->a); }
int shim_divisor(void *p) { Shim *s = p; return asound_pit_divisor(s->a); }
int shim_handler(void *p) { Shim *s = p; return asound_handler_installed(s->a) ? (asound_pit_divisor(s->a) == 0x4c90 ? 1 : 2) : 0; }
u8 *shim_ds(void *p) { Shim *s = p; return asound_ds(s->a); }
u8 *shim_cs(void *p) { Shim *s = p; return asound_cs_vars(s->a); }
int shim_log(void *p, u8 *out, int max) {
    Shim *s = p;
    int n = s->n < max ? s->n : max;
    memcpy(out, s->log, (size_t)n);
    s->n = 0;
    return n;
}
