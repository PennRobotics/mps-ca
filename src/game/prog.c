#include "prog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

CaProg *P;

u16 prog_k_lookup(u16 final_off) {
    int lo = 0, hi = P->nmap - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        u16 v = P->map[mid].final_off;
        if (v == final_off) return P->map[mid].off;
        if (v < final_off) lo = mid + 1; else hi = mid - 1;
    }
    fprintf(stderr, "%s: library data at FINAL DS:%04X has no address in this program (port bug)\n",
            P->name, final_off);
    abort();
}

u16 prog_j_lookup(u16 game_off) {
    int lo = 0, hi = P->ngmap - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        u16 v = P->gmap[mid].final_off;
        if (v == game_off) return P->gmap[mid].off;
        if (v < game_off) lo = mid + 1; else hi = mid - 1;
    }
    fprintf(stderr, "%s: GAME's data at DS:%04X has no address in this program (port bug)\n",
            P->name, game_off);
    abort();
}

/* The value a program seeds rand() with: time() & 0x7FFF, or --seed N
 * (CAE_SEED). CAE_SEED=A,B,C gives each seeding the next value in turn
 * (the last one repeats): FINAL, then the program it starts, then FINAL
 * again - to replay a DOSBox session whose clock gave each its own. MSC's
 * time() is local time + 8 h (TZ=PST8PDT); the port's time() is UTC. */
u16 prog_seed(void) {
    static int n;
    const char *e = getenv("CAE_SEED");
    u32 v = (u32)time(NULL);
    if (e && *e) {
        for (int i = 0; i < n && strchr(e, ','); i++) e = strchr(e, ',') + 1;
        v = (u32)strtoul(e, NULL, 0);
        n++;
    }
    return (u16)(v & 0x7fff);
}

void prog_anim_release(CaProg *g) {
    if (g->have_pl) { ca_pan_player_free(&g->pl); g->have_pl = false; }
    if (g->have_pan) { ca_pan_free(&g->pan); g->have_pan = false; }
    for (int i = 0; i < g->nkept; i++) { ca_pan_free(g->kept[i]); free(g->kept[i]); }
    g->nkept = 0;
    memset(g->spr_img, 0, sizeof g->spr_img);
}
