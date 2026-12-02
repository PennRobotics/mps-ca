/* Port of CHASE.EXE (driving): a street map of the city, the view from
 * the driver's seat and a close-up of the map. GAME.EXE starts it to
 * follow a suspect's car (state 3; the player has two cars, his and
 * Max's), in state 5, and to shake off pursuers (state 6); FINAL.EXE's
 * practice menu starts it in state 14 (following).
 *
 * Like BUG, CHASE keeps its data segment as a 64 KB array with the
 * original layout; its own functions use its offsets directly, the
 * library it shares with FINAL runs through K() (see prog.h). Functions
 * are named after their addresses in CHASE.EXE's code segment (10DF:xxxx
 * in the disassembly). */
#ifndef CA_CHASE_H
#define CA_CHASE_H
#include "../prog.h"

/* Run CHASE.EXE's main(). Returns the next launcher state (-2: reached
 * code not ported yet). */
int chase_run(CaMachine *mc);

#endif
