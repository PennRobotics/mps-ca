/* Port of CODE.EXE (the crypto workstation): breaking an intercepted
 * message. GAME.EXE (state 2) or FINAL.EXE's practice menu (state 15)
 * leave the message in the shared block (+0x200); CODE.EXE scrambles it
 * with a random substitution, lets the player guess letters against a
 * clock and hands back whether it was decoded and the minutes it took.
 *
 * Like GAME, CODE keeps its data segment as a 64 KB array with the
 * original layout; its own functions use its offsets directly, the library
 * it shares with FINAL (dialogs, text, the disk check) runs through K()
 * (see prog.h). Functions are named after their addresses in CODE.EXE's
 * code segment (10B4:xxxx in the disassembly). */
#ifndef CA_CODE_H
#define CA_CODE_H
#include "../prog.h"

/* Run CODE.EXE's main(). Returns the next launcher state. */
int code_run(CaMachine *mc);

#endif
