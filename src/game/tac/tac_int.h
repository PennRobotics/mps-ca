/* Internal interface of the TAC.EXE port: the data segment's names (TAC
 * offsets; docs/TAC_PORT.md) and the functions the files share. */
#ifndef CA_TAC_INT_H
#define CA_TAC_INT_H
#include "tac.h"
#include "../final/final_int.h"   /* DGROUP accessors, the shared library */
#include "../game/game_int.h"     /* GAME's clue code, through J() */

extern const CaDsMapEntry tac_dsmap[];
extern const int tac_ndsmap;
extern const CaDsMapEntry tac_gmap[];
extern const int tac_ngmap;

/* ---------------------------------------------------------------- data */
#define MODE      0xa1e4   /* 0 break-in (state 1) and practice (13), 1 state 7, 2 state 8, 3 state 10 */
#define FLAGS     0x9b68   /* option flags (FINAL 8090): 2 female, 4 sound, 0x10 joystick, 0x20 practice */
#define CGA       0x9b6c   /* FINAL 8092 */
#define EQUIP     0x9b72   /* what the player takes: 1 pistol, 2 UZI, 4 camera, 8 bugs, 0x20 gas mask,
                            * 0x40 vest, 0x80 motion detector (the plan shows guards further off),
                            * 0x100 << i grenades, 0x800 assorted grenades, 0x8000 the floor plan */
#define SPEED     0x1bc8   /* game speed (block +4E bits 8-9 here) */
#define LEVEL     0x91e0   /* the guards' skill 0..4 */
#define DIFF      0xcf42   /* the difficulty the block gave */
#define ORGNO     0xd48a   /* the organisation (FINAL B374) */
#define CITYNO    0xcbba   /* the city (FINAL AE36) */
#define NSITES    0xa1e2
#define TSITE     0xbddc   /* the site this building is (-1 none) */
#define NIGHT     0x91de
#define HOUR      0xbb62
#define CLOCK     0x91e8   /* minutes (FINAL 7DF0) */
#define WORLDSEED 0xbb74   /* FINAL 9E8A */
#define NROOMS    0xb3fa
#define NDOORS    0xcf46
#define ENTRY     0xb912   /* the room the player starts in */
#define MSGBUF    0x8dda
#define PASSWORD  0xc846   /* the computer's password (a word from text.dta) */
#define PWDOTS    0xc98c   /* as many dots */

/* the map: 40 x 32 cells */
#define CELL(x, y) ((u16)((x) * 0x20 + (y)))
#define WALLS     0xcf8a   /* per cell: walls, bit d on side d (0 north, 1 east, 2 south, 3 west) */
#define RID       0xb40a   /* per cell: the room */
#define TILE      0x91ee   /* per cell: 0xFF floor, 0-7 walls, 8+d doors, 0xC.. furniture (0x14-byte records at DS:019A) */
#define ROOM(r, f) ((u16)((r) * 0xe + 0xa05e + (f)))  /* +0 x +1 y +2 w +3 h, +4/+6 rooms it opens on,
                                                        * +8 flags (1 empty, 2 known, 0x10 ...), +A type */
#define ROOMDOORS(r) ((u16)(0x4354 + 2 * (r)))
#define DOOR(i, f) ((u16)((i) * 5 + 0x96f8 + (f)))     /* +0 room, +1 room, +2 x, +3 y, +4 direction */
#define OBJ(t, f) ((u16)((t) * 0x14 + 0x19a + (f)))   /* +0 sprite x, +2 y, +4 flags (1 in the way, 2 opens,
                                                     * 4 bug, 8 photo, 0x10 door, 0x20 hides, 0x200 terminal),
                                                     * +6 room types; the name is the 12 bytes before */
#define DXT(d)    W((u16)(0x6ae + 2 * (d)))   /* d 0 north .. 3 west */
#define DYT(d)    W((u16)(0x6b8 + 2 * (d)))
/* steps for facing f (1 north .. 8 north-west): walking, and one pixel
 * (crouching, sneaking; also the unit vectors) */
#define PDX(f)    W((u16)(0x666 + 2 * (f)))
#define PDY(f)    W((u16)(0x678 + 2 * (f)))
#define SDX(f)    W((u16)(0x68a + 2 * (f)))
#define SDY(f)    W((u16)(0x69c + 2 * (f)))
/* the 16 grenades and traps: +0 x +2 y (pixels), +4 direction, +6 frames
 * to go (then -0x3F the bang .. 0; -9999 a remote-controlled trap, -9998 a
 * booby trap), +8 type (0-2, +0x80 the guards'; -1 free) */
#define MIS(k, f) ((u16)(0x9d78 + (k) * 10 + (f)))

/* the people: DS:C870 + 0x1C each (0 the player, then the guards 1-8): +0 flags
 * (0x80 in the building, 1 leaving the room, 2 hit, 4 crouching, 8 out of sight),
 * +2 x, +4 y (pixels: cell x 16 + 8), +6 +8 the cell he goes to (-1 none), +A sprite
 * frame, +C facing (1 north .. 8), +E doing, +10 shooting, +12 room, +14 waiting,
 * +16 has noticed the player for, +18 has seen him for, +1A out of it for (9999:
 * for good) */
#define MAN(i, f) ((u16)((i) * 0x1c + 0xc870 + (f)))

#define VIEW_PG2  VIEWP(0x6d4)
#define VIEW_PG3  VIEWP(0x6fc)

/* ----------------------------------------------------------- functions */
void tac_todo(const char *what);        /* reached code not ported yet: stop the run */
void tac_exit(void);                    /* exit(): back to tac_run */
void c_063d_leave(s16 quit);
s16 c_34c0_dialog(u16 text, s16 x, s16 y);
void c_6cb1_alarm(s16 r, s16 t);
void c_06f6_palette(s16 n);
void c_0bcb_turn(void);
void c_44a1_save_screen(void);
void c_44c2_restore_screen(void);
void c_5b0d_sprite(s16 n, s16 x, s16 y);
s16 c_5ab6_distance(s16 dx, s16 dy);
void c_2c73_dot(s16 x, s16 y, s16 c);
void c_2c8d_down(s16 i);
void c_5674_room(s16 r);
void c_d1ec_seed(void);
void c_44e4_building(void);
void c_38bb_password(void);
s16 c_0662_sound(s16 n);
void c_5b2d_sprites(void);
void c_79ea_equipment(s16 choose);
void c_7e72_kit(void);
void c_540c_plan(s16 x, s16 y);
void c_070e_enter(void);
void c_7155_guard(s16 i);
void tac_numlock(bool on);
/* guards.c */
s16 c_78b2_sector(s16 dx, s16 dy);
s16 c_792e_dir(s16 dx, s16 dy);
s16 c_7615_line(s16 x0, s16 y0, s16 x1, s16 y1);
s16 c_757f_sees(s16 i);
void c_5962_tile(s16 x, s16 y);
void c_5ca6_guard(s16 i);
void c_7e0c_film(void);
/* actions.c */
void c_2d10_search(void);
void c_3081_photo(void);
void c_4392_show(void);
void c_32e6_bug(void);
void c_33ca_computer(void);
/* view.c */
void c_2553_throw(s16 x, s16 y, s16 dir, s16 range, s16 type);
void c_225d_shot(s16 i, s16 fire);
void c_26b0_missiles(s16 boom);
void c_1b32_view(void);

#endif
