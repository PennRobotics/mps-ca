/* Internal interface of the FINAL.EXE port, shared by its source files.
 * DGROUP accessors use the original DS offsets. */
#ifndef CA_FINAL_INT_H
#define CA_FINAL_INT_H
#include "final.h"
#include <string.h>

#define F P                      /* FINAL code calls the running program F */
#define G (P->g)

/* ---------------------------------------------------------- DGROUP */
static inline s16 W(u16 o) { s16 v; memcpy(&v, F->ds + o, 2); return v; }
static inline u16 UW(u16 o) { return (u16)W(o); }
static inline void SW(u16 o, s16 v) { memcpy(F->ds + o, &v, 2); }
static inline u8 B(u16 o) { return F->ds[o]; }
static inline void SB(u16 o, u8 v) { F->ds[o] = v; }
static inline char *STR(u16 o) { return (char *)F->ds + o; }
static inline CaView *VIEW_AT(u16 o) { return (CaView *)(F->ds + o); }
static inline CaView *VIEWP(u16 ptr) { return VIEW_AT(UW(ptr)); }   /* near pointer stored at ptr */
#define SCREEN_VIEW VIEWP(K(0x4b58))  /* DS:4B58 -> view on page 0 (DS:4B46) */
#define PAGE1_VIEW  VIEWP(K(0x1570))  /* DS:1570 -> view on page 1 (DS:155E) */
/* the shared block (COVERT.EXE's, its address at 0000:04F0) */
#define ENV (P->mc->env)
static inline s16 ENVW(int o) { s16 v; memcpy(&v, ENV + o, 2); return v; }
static inline void ENVSW(int o, s16 v) { memcpy(ENV + o, &v, 2); }
static inline u16 DSOFF(const void *p) { return (u16)((const u8 *)p - F->ds); }
/* 16-bit shl by CL (386+: count masked to 5 bits) */
static inline u16 shl16(u16 v, int n) { n &= 31; return n >= 16 ? 0 : (u16)(v << n); }

/* world tables: cities, organisations, participants, sites (FINAL offsets, K-mapped) */
#define CITY(c, f) ((u16)(0x22 * (c) + K(0x8294) + (f)))
#define ORG(o, f)  ((u16)(0x24 * (o) + K(0xa7be) + (f)))
#define PART(p, f) ((u16)(0x30 * (p) + K(0x9fa6) + (f)))
#define SITE(s, f) ((u16)(0x10 * (s) + K(0x188) + (f)))
#define EVT(e, f)  ((u16)(0x2c * (e) + K(0x8bca) + (f)))   /* plan events, 0x2C bytes */

/* ------------------------------------------------- functions (final.c) */
bool f_ac20_should_stop(void);
bool f_ac84_start(u16 args);
s16 f_0c40_practice(void);
s16 f_8f74_dialog(u16 text, s16 x, s16 y);
s16 f_9443_dialog_draw(u16 text, s16 x, s16 y, s16 sel);
s16 f_99b8_get_key(void);
s16 f_9b45_joystick_menu(void);
s16 f_9bc2_direction(s16 *x, s16 *y);
s16 f_9c3e_button(s16 b);
s16 f_add0_step(void);
s16 f_ae33_frame(void);
s16 f_c169_random(s16 n);
s16 f_c182_clamp(s16 v, s16 lo, s16 hi);
s16 f_e8b2_abs(s16 v);
u16 misc0_no_key(void);
u16 misc1_get_key(void);
u8 f1000_09c4_region(s16 x, s16 y);
void check_quit(void);
void ds_sprintf(u16 dst, const char *fmt, ...);
void msc_srand(u16 s);
s16 msc_rand(void);
void ds_strcat(u16 dst, u16 src);
static inline void ds_strcpy(u16 dst, u16 src) { memmove(F->ds + dst, F->ds + src, strlen(STR(src)) + 1); }
void f1000_0602_fill(CaView *v, s16 x, s16 y, s16 w, s16 h, s16 colour);
void f1000_068a_span_reset(void);
void f1000_0838_clip_line(void);
void f1000_0a06_line(CaView *v, s16 x0, s16 y0, s16 x1, s16 y1, s16 colour);
void f_041d_sound(s16 n);
void f_0434_play_anim(u16 name, s16 x, s16 y);
void f_04a7_start_practice(s16 skill);
void f_795d_random_text(u16 file, u16 key, s16 n);
void f_053a_practice_message(void);
void f_7a8e_init_sprites(void);
void f_7e77_grab_faces(void);
void f_97f4_box(s16 x, s16 y, s16 w, s16 h, s16 colour);
void f_984c_frame(s16 x, s16 y, s16 w, s16 h, s16 c);
void f_9b17_flush(void);
s16 f_aaa0_disk_check(s16 n, s16 flag);
void f_abd2_play(u16 name, s16 duration, s16 x, s16 y);
void f_ad42_end(void);
void f_ae96_pace(void);
void f_c018_line(s16 x0, s16 y0, s16 x1, s16 y1, s16 c);
void f_c038_text(const char *s, s16 x, s16 y, s16 colour);
void f_c059_text_transparent(const char *s, s16 x, s16 y, s16 colour);
void f_c082_delay(s16 n);
void f_c0f4_fill_xyxy(s16 x1, s16 y1, s16 x2, s16 y2, s16 colour);
void f_c31a_load_pic(s16 page, u16 name);
void f_c42a_load_pic(u16 name, s16 page);
void final_exit(void);
void final_main(void);
void highlight(s16 x, s16 y, s16 option, s16 h, s16 from, s16 to);
void notice_not_ported(const char *what);

/* ------------------------------------------------- create.c */
s16 f_8b3b_text_width(const char *s);
void f_8bf1_text_centered(const char *s, s16 cx, s16 y, s16 colour);
void f_173c_clear_text_area(void);
void ds_sprintf_noargs(u16 dst, u16 fmt);
void f_0ed2_input(s16 x, s16 y, s16 n);
void f_10fb_draw_field(s16 x, s16 y, s16 n);   /* the input field, DS:79E2 (K) */
s16 f_0c70_skills(s16 practice);
void f_067e_new_character(void);
void f_4c2c_load_world(s16 n);
s16 f_11b7_face_bits(s16 p);
s16 f_750d_read_text(u16 file, u16 key, u16 names, u16 values, s16 n);
s16 f_74f0_read_text(u16 file, u16 key);
void f_8060_wrap(s16 n);
void f_2c60_sprite(s16 idx, s16 x, s16 y);
void f_7afe_face(s16 bits, s16 x, s16 y);
s16 f_98a5_advisor(u16 name, s16 x, s16 y);
void f_9966_keep_dialog(void);
void f_0734_first_briefing(void);

/* ------------------------------------------------- case.c */
s16 f_8327_distance(u16 a, u16 b);
s16 f_8467_presence(s16 o, s16 c);
s16 f_82b3_near(s16 a, s16 o, s16 c);
void f_1214_portrait(s16 p, s16 x, s16 y);
void f_8562_name(s16 s);
void f_851a_name(s16 s);
s16 f_80e4_text(s16 cols, s16 x, s16 y, s16 colour);
void f_7c67_face_card(u16 bits, s16 x, s16 y);
/* dossier.c: the dossier family, shared with GAME */
s16 lib_dialog(u16 text, s16 x, s16 y);
void f_7a37_msg_key(s16 a, s16 b);
void f_7992_event_text(s16 e);
s16 f_8383_city_distance(s16 a, s16 b);
void f_81cf_partial(u16 mask, s16 n);
void f_71c7_report_text(s16 r);
void f_6b82_dossier(s16 s, s16 x, s16 y);
void f_5caa_new_site(s16 s, u16 old);
s16 f_5b3f_site(s16 o, s16 c, u16 flags, s16 announce, s16 unused);
void f_0906_next_phase(void);
void f_3f4c_generate(void);
void f_a2f6_save_state(u16 name);
typedef struct { u16 off, var; } StateField;
typedef struct { u16 off; s16 n; } StatePart;
#define STATE_NFIELDS 23
#define STATE_NPARTS 12
extern const StateField STATE_FIELDS[STATE_NFIELDS];
extern const StatePart STATE_PARTS[STATE_NPARTS];
u16 state_part_len(int i);

/* ------------------------------------------------- fame.c */
void f_4caa_clear_fame(void);
void f_4cd0_load_fame(void);
void f_4d1d_save_fame(void);
void f_89f3_tab(s16 x, s16 y, s16 colour);
void f_88ac_window(u16 title, s16 colour);
void f_8b80_sheet(s16 x, s16 y);
s16 f_5f98_wait_key(void);
s16 f_4d67_hall_of_fame(s16 p);
s16 f_c5d8_open_cat(u16 name);
void f_c608_close_cat(void);
void f_3bcc_time_off(s16 row, s16 text);
void f_dissolve(s16 page);   /* GFX#9 to the end, a retrace a step */

/* ------------------------------------------------- load.c */
s16 f_a295_disk_ready(s16 drive);
s16 f_a12e_choose_drive(void);
s16 f_9d3b_slot(u16 name, s16 list);
s16 f_9c60_load_menu(void);
void f_9f20_save_menu(void);
void f_175e_after_case(void);
s16 f_a6dd_load_state(u16 name);
s16 f_60f5_link(s16 o, s16 c, u16 flags);

/* ------------------------------------------------- crt.c */
typedef struct MscFile MscFile;
MscFile *msc_fopen_rt(const char *name);
void msc_fclose(MscFile *f);
int msc_fscanf_line(MscFile *f, char *buf, size_t size);
int msc_fseek(MscFile *f, long off, int whence);
int msc_fscanf_word(MscFile *f, char *buf, int width);
int msc_open(const char *name, u16 flags);
int msc_read(int h, void *buf, u16 n);
int msc_write(int h, const void *buf, u16 n);
int msc_close(int h);
int msc_access(const char *name, int mode);
long msc_lseek(int h, long off, int whence);
char *msc_strstr(char *s, const char *t);
s16 msc_dos_getdrive(void);
u16 f_e190_itoa(s16 v, u16 buf, s16 radix);

#endif
