/* Internal interface of the BUG.EXE port. */
#ifndef CA_BUG_INT_H
#define CA_BUG_INT_H
#include "bug.h"
#include "../final/final_int.h"   /* DGROUP accessors, the shared library */

extern const CaDsMapEntry bug_dsmap[];
extern const int bug_ndsmap;
extern const CaDsMapEntry bug_gmap[];   /* GAME offset -> BUG's, for GAME's clue code (gmap.c) */
extern const int bug_ngmap;

/* GAME's clue code, shared (src/game/game/clue.c, J()-wrapped) */
s16 g_3fa6_clue(s16 o, s16 c, s16 effort, s16 rumour, s16 unused);

#endif
