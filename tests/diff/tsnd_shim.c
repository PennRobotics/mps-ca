/* ctypes shim for tests/diff/test_tsnd.py: the C port of TSOUND.CA with the
 * bytes it writes to the sound chip logged. */
#include "../../src/snd/tsound.h"
#include <stdlib.h>
#include <string.h>

typedef struct { CaTsound *r; u8 log[1 << 20]; int n; } Shim;

static void logw(void *ctx, u8 val) {
    Shim *s = ctx;
    if (s->n < (int)sizeof s->log) s->log[s->n++] = val;
}

void *shim_create(const u8 *file, size_t len) {
    Shim *s = calloc(1, sizeof *s);
    s->r = tsound_create(file, len);
    if (!s->r) { free(s); return NULL; }
    tsound_set_writer(s->r, logw, s);
    return s;
}
void shim_destroy(void *p) { Shim *s = p; tsound_destroy(s->r); free(s); }
int shim_call(void *p, int routine, int a1, int a2, int a3) { Shim *s = p; return tsound_call(s->r, routine, (s16)a1, (s16)a2, (s16)a3); }
int shim_irq(void *p) { Shim *s = p; return tsound_irq(s->r); }
int shim_divisor(void *p) { Shim *s = p; return tsound_pit_divisor(s->r); }
int shim_handler(void *p) { Shim *s = p; return tsound_handler_installed(s->r) ? 1 : 0; }
u8 *shim_ds(void *p) { Shim *s = p; return tsound_ds(s->r); }
u8 *shim_cs(void *p) { Shim *s = p; return tsound_cs_vars(s->r); }
int shim_log(void *p, u8 *out, int max) {
    Shim *s = p;
    int n = s->n < max ? s->n : max;
    memcpy(out, s->log, (size_t)n);
    s->n = 0;
    return n;
}
