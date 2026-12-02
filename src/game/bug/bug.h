/* Port of BUG.EXE (electronics): the circuit board behind a phone line or a
 * car's electronics. GAME.EXE (state 4: tap the phones, state 12: install
 * a car tracer) or FINAL.EXE's practice menu (state 16) start it. Tiles
 * switch ten signal lines through six columns to the phones (or the car
 * tracer) and the alarms at the right; the player swaps tiles against a
 * clock. Tapped phones give clues (GAME's clue code, shared).
 *
 * Like GAME, BUG keeps its data segment as a 64 KB array with the
 * original layout; its own functions use its offsets directly, the
 * library it shares with FINAL runs through K() (see prog.h). Functions
 * are named after their addresses in BUG.EXE's code segment (10E8:xxxx in
 * the disassembly). */
#ifndef CA_BUG_H
#define CA_BUG_H
#include "../prog.h"

/* Run BUG.EXE's main(). Returns the next launcher state (-2: reached code
 * not ported yet). */
int bug_run(CaMachine *mc);

#endif
