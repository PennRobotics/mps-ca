/* What every ported program shares. The game's programs (FINAL, GAME, TAC,
 * BUG, CHASE, CODE) were linked from one MicroProse library: dialogs,
 * text, animations, pictures, faces, the state hand-off. The port has that
 * library once, written against FINAL.EXE's data segment, and runs it on
 * whichever program is active (P).
 *
 * Each program keeps its data segment (DGROUP) as a 64 KB array with its
 * own layout. Library code names its variables, strings and tables by
 * their FINAL offsets wrapped in K(); for another program, K() looks the
 * offset up in that program's map (built from the two executables: the
 * same instructions, different addresses). Values read from the data
 * segment (pointers) are already the running program's and are used as
 * they are.
 *
 * GAME.EXE's own clue code is linked into BUG (and TAC) too. The GAME port
 * functions that are shared name GAME offsets wrapped in J(), which looks
 * them up in the running program's GAME map (identity for GAME). */
#ifndef CA_PROG_H
#define CA_PROG_H
#include "machine.h"
#include "../formats/cat.h"
#include "../formats/pan.h"
#include <setjmp.h>

typedef struct { u16 final_off, off; } CaDsMapEntry;

typedef struct CaProg {
    const char *name;           /* "FINAL.EXE", "GAME.EXE" */
    CaMachine *mc;
    CaMgr *g;
    u8 *ds;                     /* DGROUP, 0x10000 bytes */
    const CaDsMapEntry *map;    /* FINAL offset -> this program's, sorted; NULL for FINAL */
    int nmap;
    const CaDsMapEntry *gmap;   /* GAME offset -> this program's (final_off = GAME's), sorted; NULL for GAME */
    int ngmap;
    /* the animation playing now (one at a time) */
    CaPan pan;
    CaPanPlayer pl;
    bool have_pan, have_pl;
    const CaImage *spr_img[CA_PAN_MAX_IMAGES];   /* the image each entry of the handle table
                                                    (FINAL's DS:A9FE) stands for; NULL: none */
    CaPan *kept[8];             /* files failed loads left images of in that table */
    int nkept;
    CaCat cat;                  /* the CAT archive open for PIC loads (DS:4C84 in FINAL) */
    bool have_cat;
    bool not_ported;            /* set when a branch leads into code not ported yet */
    bool face_check_patched;    /* FINAL.EXE accepts any face (1100:172E is NOP NOP) */
    /* where the programs' copies of the library differ */
    void (*dialog_redraw)(void);  /* a dialog clearing the left of the screen redraws this (GAME: FUN_9680) */
    void (*event_text)(s16 e);    /* the dossier's event text; NULL: FUN_7992 (GAME: FUN_801E, which also marks the organisation) */
    s16 (*dialog)(u16 text, s16 x, s16 y);  /* the dialog the save/load code uses; NULL: FUN_8F74
                                               (GAME: FUN_3C87, which first tidies up after a scene) */
    void (*clue_shown)(void);     /* GAME's clue code, a clue to show: GAME's FUN_03EA is empty, BUG
                                     draws the camera (FUN_1613); NULL: nothing */
    jmp_buf exit_jb;            /* exit(): back to the program's run function */
} CaProg;

extern CaProg *P;

void prog_anim_release(CaProg *g);          /* host memory of the animation (and kept files) */
u16 prog_k_lookup(u16 final_off);           /* aborts on an offset missing from the map */
static inline u16 K(u16 final_off) { return P->map ? prog_k_lookup(final_off) : final_off; }
u16 prog_j_lookup(u16 game_off);            /* the same for the GAME map */
u16 prog_seed(void);                        /* time() & 0x7FFF, or CAE_SEED (A,B,..: one each) */
static inline u16 J(u16 game_off) { return P->gmap ? prog_j_lookup(game_off) : game_off; }

#endif
