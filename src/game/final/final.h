/* Port of FINAL.EXE (447.01): the front end. Intro, main menu and the
 * dialogs that FINAL shares with the other programs.
 *
 * FINAL's data segment (DGROUP, 64 KB) is kept as a byte array with the
 * original layout: the initialised part is read from the user's FINAL.EXE
 * and the rest (BSS) is zeroed, as the C runtime does. Ported functions
 * address globals, views, tables and strings by their original DS offsets,
 * named in the code; functions are named after their original addresses. */
#ifndef CA_FINAL_H
#define CA_FINAL_H
#include "../prog.h"

typedef CaProg Final;      /* FINAL needs nothing beyond the common context */

/* Run FINAL.EXE's main(). Returns the next launcher state written to the
 * shared block (machine->env[ENV_STATE]). */
int final_run(CaMachine *mc);

/* exposed for tests */
bool final_load(Final *F, CaMachine *mc);
void final_free(Final *F);
s16 final_dialog(Final *F, u16 text_off, s16 x, s16 y);   /* FUN_1100_2C80 */
/* write the saved game (CVn.SVE) that matches a shared block handed over
 * in memory, e.g. the one a new game leaves for GAME.EXE (tests) */
bool final_save_from_env(const u8 *env, const char *dosname);

#endif
