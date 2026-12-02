/* Internal interface of the GAME.EXE port. */
#ifndef CA_GAME_INT_H
#define CA_GAME_INT_H
#include "game.h"
#include "../final/final_int.h"   /* DGROUP accessors, the shared library */

extern const CaDsMapEntry game_dsmap[];
extern const int game_ndsmap;



/* GAME's world tables (GAME offsets) */
#define GSITE(s, f)  ((u16)(0x10 * (s) + J(0x94) + (f)))     /* sites, 0x10 bytes */
#define GCITY(c, f)  ((u16)(0x22 * (c) + J(0x7a9e) + (f)))   /* cities, 0x22 bytes */
#define GORG(o, f)   ((u16)(0x24 * (o) + J(0x9fb4) + (f)))   /* organisations, 0x24 bytes; +6 name */
#define GPART(p, f)  ((u16)(0x30 * (p) + J(0x97a6) + (f)))   /* participants, 0x30 bytes */
#define PAGE2_VIEW VIEWP(0x1468)                          /* DS:1468 -> DS:1456 */
#define GEVT(e, f)   ((u16)(0x2c * (e) + J(0x83c6) + (f)))   /* plan events, 0x2C bytes */

/* game.c */
void game_exit(void);
void g_034e_leave(void);
s16 g_3c87_dialog(u16 text, s16 x, s16 y);
void g_3cb4_clear(void);
void g_8708_pass_time(s16 minutes);
void g_d4d4_seed(void);
void g_3b76_case_start(void);

/* time.c */
void g_8755_tick(s16 minutes, s16 force);
void g_9680_clock(void);

/* not ported yet: stops the run with a message */
void game_todo(const char *what);

/* plan.c */
s16 g_92b9_event_ready(s16 e);
void g_7834_log(s16 type, s16 arg);
s16 g_4e4f_building(s16 o, s16 c, u16 flags);

/* world.c */
s16 g_4899_site(s16 o, s16 c, u16 flags, s16 announce, s16 unused);
void g_49d1_clear_site(s16 s);
void g_91fa_move(s16 p, u16 flags);
void g_08a6_name(s16 p);
void g_0978_document(s16 o, s16 reveal);
void g_08ee_name(s16 p);
s16 g_07f3_presence(s16 c, s16 o);

/* game.c */
u16 g_95ab_time_text(u16 t);
void game_probe(const char *fn);

/* clue.c */
s16 g_3fa6_clue(s16 o, s16 c, s16 effort, s16 rumour, s16 unused);
s16 g_4f52_fact(s16 p, s16 o, s16 c);
s16 g_0470_text(s16 cols, s16 x, s16 y, s16 colour);
void g_830f_face_card(u16 bits, s16 x, s16 y);
void g_5513_clue_line(s16 i);
void g_56ed_clue_text(s16 i);
s16 g_0774_presence_text(s16 c, s16 o);

/* report.c */
void g_58dc_dossier(s16 s, s16 x, s16 y);
void g_5f21_report_text(s16 r);
void g_801e_event_text(s16 e);
void g_80df_msg_key(s16 a, s16 b);
void g_055b_partial(u16 mask, s16 n);
void g_10c7_report(u16 source);
void g_147d_drawing(u16 table);

/* city.c */
void g_1608_city(s16 city);
void g_1e5a_building(void);
void g_d223_clear_left(void);
void g_4ef0_forget_building(s16 o, s16 c);
s16 g_3a95_suspicion(s16 o, s16 c);
void g_39bb_alert(s16 o, s16 c, s16 effort);
void g_2eb9_prose(u16 key, s16 width, u16 rplc, s16 digit);
void g_5668_activity(u16 key2);
s16 g_5446_activity(s16 p, s16 full);

/* cia.c */
void g_6458_cia(void);

/* field.c */
void g_023e_play_anim(u16 name, s16 x, s16 y);

/* travel.c */
void g_33aa_travel(void);
void g_6275_hotel(void);

/* not ported yet (stubs.c) */
void g_4a04_new_site(s16 s, u16 old);
void g_9e58_sam(void);
void g_23c9_watch(s16 o, s16 c);
void g_2728_break_in(s16 o, s16 c);
void g_28a4_captured(s16 p);
void g_3077_arrest(void);
void g_3cfd_city_picture(s16 c, s16 x, s16 y);
void g_736f_messages(void);
void g_7554_decoded(s16 r);
void g_692a_wiretaps(void);
void g_98c8_review_clues(s16 p);
void g_63ad_check_data(void);
void g_7129_review_suspects(void);
void g_704a_inside_information(void);
void g_790c_bulletins(s16 a, s16 b);
void g_6a18_organizations(void);
void g_6cfa_cities(void);
void g_6801_activity_reports(void);
#endif
