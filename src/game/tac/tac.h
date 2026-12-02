/* Port of TAC.EXE (the "tactical" part): breaking into a building - the
 * equipment, the rooms and the guards, searching furniture for clues,
 * photographing and bugging, the computer, fighting, arrests, getting out.
 * GAME.EXE starts it for a break-in (state 1) and in states 7, 8 and 10;
 * FINAL.EXE's practice menu in state 13 (combat).
 *
 * Like BUG, TAC keeps its data segment as a 64 KB array with the original
 * layout; its own functions use its offsets directly, the library it
 * shares with FINAL runs through K() and GAME's clue code through J()
 * (see prog.h). Functions are named after their addresses in TAC.EXE's
 * code segment (10E8:xxxx in the disassembly). */
#ifndef CA_TAC_H
#define CA_TAC_H
#include "../prog.h"

/* Run TAC.EXE's main(). Returns the next launcher state (-2: reached code
 * not ported yet). */
int tac_run(CaMachine *mc);

#endif
