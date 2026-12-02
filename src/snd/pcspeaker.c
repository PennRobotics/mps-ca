#include "pcspeaker.h"
#include <string.h>

void pcspk_reset(CaPcSpeaker *p) {
    memset(p, 0, sizeof *p);
    p->count = 0x10000;
    p->out = true;
}

/* mode 3: high for the first (larger) half of the count, low for the rest */
static double half(const CaPcSpeaker *p, bool high) {
    u32 n = p->count;
    return high ? (double)((n + 1) / 2) : (double)(n / 2 ? n / 2 : 1);
}

void pcspk_write(CaPcSpeaker *p, u16 port, u8 val) {
    switch (port) {
    case 0x43:
        if ((val & 0xc0) != 0x80) return;                /* another counter */
        p->counting = false;                             /* new mode: output high, wait for a count */
        p->out = true;
        p->hi_next = false;
        p->has_next = false;
        return;
    case 0x42:
        if (!p->hi_next) { p->latch_lo = val; p->hi_next = true; return; }
        p->hi_next = false;
        {
            u32 n = (u32)(p->latch_lo | val << 8);
            if (n == 0) n = 0x10000;
            if (!p->counting) {                          /* the count starts the wave */
                p->count = n;
                p->counting = true;
                p->out = true;
                p->left = half(p, true);
            } else {                                     /* taken at the end of this half */
                p->next = n;
                p->has_next = true;
            }
        }
        return;
    case 0x61:
        if ((val & 1) && !(p->p61 & 1) && p->counting) { /* gate rising: the count restarts */
            p->out = true;
            p->left = half(p, true);
        }
        p->p61 = val;
        return;
    }
}

double pcspk_level(CaPcSpeaker *p, double clocks) {
    bool gate = p->p61 & 1, data = (p->p61 & 2) != 0;
    if (!p->counting || !gate) return data && p->out ? 1.0 : 0.0;   /* held high when stopped */
    double high = 0, t = clocks;
    while (t > 0) {
        double step = t < p->left ? t : p->left;
        if (p->out) high += step;
        t -= step;
        p->left -= step;
        if (p->left <= 0) {
            if (p->has_next) { p->count = p->next; p->has_next = false; }
            p->out = !p->out;
            p->left += half(p, p->out);
            if (p->left <= 0) p->left = 1;
        }
    }
    return data ? high / clocks : 0.0;
}
