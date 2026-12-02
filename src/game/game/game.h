/* Port of GAME.EXE (447.01): the case itself. Cities, buildings, the
 * clues, travel, the enemy's plan as time passes, and the hand-offs to the
 * action programs (TAC, CHASE, CODE, BUG) and back.
 *
 * Like FINAL, GAME keeps its data segment (DGROUP) as a 64 KB array with
 * the original layout; GAME's own functions use its offsets directly, the
 * library it shares with FINAL runs through K() (see prog.h). Functions
 * are named after their addresses in GAME.EXE's code segment (10F7:xxxx
 * in the disassembly). */
#ifndef CA_GAME_H
#define CA_GAME_H
#include "../prog.h"

/* Run GAME.EXE's main(). Returns the next launcher state. */
int game_run(CaMachine *mc);

#endif
