/* ctypes shim for tests/diff/test_isnd.py: the C port of ISOUND.CA with what
 * it writes to the PC speaker's ports logged as (port - 40h, value) pairs. */
#include "../../src/snd/isound.h"
#include <stdlib.h>
#include <string.h>

typedef struct { CaIsound *r; u8 log[1 << 20]; int n; } Shim;

static void logw(void *ctx, u16 port, u8 val) {
    Shim *s = ctx;
    if (s->n + 2 <= (int)sizeof s->log) { s->log[s->n++] = (u8)(port - 0x40); s->log[s->n++] = val; }
}

void *shim_create(const u8 *file, size_t len) {
    Shim *s = calloc(1, sizeof *s);
    s->r = isound_create(file, len);
    if (!s->r) { free(s); return NULL; }
    isound_set_writer(s->r, logw, s);
    return s;
}
void shim_destroy(void *p) { Shim *s = p; isound_destroy(s->r); free(s); }
int shim_call(void *p, int routine, int a1, int a2, int a3) { Shim *s = p; return isound_call(s->r, routine, (s16)a1, (s16)a2, (s16)a3); }
int shim_waiting(void *p) { Shim *s = p; return isound_waiting(s->r) ? 1 : 0; }
int shim_irq(void *p) { Shim *s = p; return isound_irq(s->r); }
int shim_divisor(void *p) { Shim *s = p; return isound_pit_divisor(s->r); }
int shim_handler(void *p) { Shim *s = p; return isound_handler_installed(s->r) ? 1 : 0; }
u8 *shim_ds(void *p) { Shim *s = p; return isound_ds(s->r); }
u8 *shim_cs(void *p) { Shim *s = p; return isound_cs_vars(s->r); }
int shim_log(void *p, u8 *out, int max) {
    Shim *s = p;
    int n = s->n < max ? s->n : max;
    memcpy(out, s->log, (size_t)n);
    s->n = 0;
    return n;
}
