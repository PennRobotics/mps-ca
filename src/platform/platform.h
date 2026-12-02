/* Platform layer: the only code that talks to SDL2. It models the DOS
 * services the original program uses, so ported game code can keep its
 * shape:
 *   - video:    mode 13h page (320x200, 8-bit indices) + VGA DAC palette
 *   - keyboard: BIOS INT 16h queue of (scan << 8 | ascii) words; the game
 *               reads keys through MISC.EXE, which uses INT 16h
 *   - mouse:    INT 33h state (in mode 13h, X runs 0..638 in steps of 2)
 *   - timer:    BIOS tick counter (0040:006C). Its rate is NOT always
 *               18.2 Hz: the AdLib driver reprograms the PIT and chains to
 *               the BIOS every 3rd interrupt of 60.88 Hz, so ticks run at
 *               20.29 Hz while music plays. Game pacing uses these ticks. */
#ifndef CA_PLATFORM_H
#define CA_PLATFORM_H
#include "../core/types.h"

#define CA_PIT_HZ        1193181.8181818
#define CA_TICK_HZ_BIOS  (CA_PIT_HZ / 65536.0)        /* 18.2065 */
#define CA_TICK_HZ_ADLIB (CA_PIT_HZ / 0x4C90 / 3.0)   /* 20.2919: ASOUND music mode */
#define CA_TICK_HZ_SFX   (CA_PIT_HZ / 0x0F88 / 16.0)  /* 18.7562: ASOUND effects mode */

typedef struct {
    int scale;          /* window size multiplier (default 3) */
    bool fullscreen;
    bool aspect;        /* stretch 320x200 to 4:3 like a CRT (default on) */
    bool combine_arrows;/* TAC's movement: arrows walk, Shift+arrows jump, two held = diagonal */
    bool letter_pad;    /* TAC's movement: the keys I O P / K L ; / , . / are the keypad */
} CaPlatConfig;

bool ca_plat_init(const char *title, const CaPlatConfig *cfg);
void ca_plat_shutdown(void);
void ca_plat_set_title(const char *title);

/* Present a 320x200 page through an 8-bit RGB palette. */
void ca_plat_present(const u8 *page, const u8 pal[256][3]);
/* Write the last presented frame as an indexed 320x200 PNG (same layout as
 * a DOSBox screenshot, so the two can be compared pixel for pixel). */
bool ca_plat_screenshot(const char *path);

/* Pump OS events. Returns false once the user closed the window. */
bool ca_plat_pump(void);
bool ca_plat_quit_requested(void);

/* BIOS keyboard */
bool ca_kb_hit(void);         /* INT 16h AH=01h */
u16  ca_kb_get(void);         /* INT 16h AH=00h but non-blocking: 0 if empty */
u16  ca_kb_wait(void);        /* blocking; returns 0 if the window closes */
u8   ca_kb_shift_flags(void); /* INT 16h AH=02h */
void ca_kb_flush(void);
void ca_kb_push(u16 key);     /* inject a BIOS key word (scripted input) */
/* the BIOS NumLock flag (0040:0017 bit 5): the keypad gives digits when it
 * differs from Shift; the NumLock key toggles it, TAC sets it. While it is
 * set by TAC for its movement (moves), --combine-arrows applies. */
void ca_kb_set_numlock(bool on, bool moves);
bool ca_kb_numlock(void);
/* --combine-arrows: the key word for the grey arrows held now (walk, or jump
 * with Shift; two held = diagonal), 0 if none: dx, dy -1..1 */
u16  ca_kb_arrow_code(int dx, int dy, bool shift);
void ca_plat_request_quit(void);

/* INT 33h mouse (AX=0003h): x 0..638, y 0..199, buttons bit0 L, bit1 R */
void ca_mouse_state(int *x, int *y, int *buttons);

/* The first game controller (or joystick) connected, as a PC joystick: the
 * left stick or the D-pad as x, y (-32767, 0 or 32767: the stick in eight
 * directions, see platform_sdl.c; the D-pad wins while pressed) and two
 * buttons: bit 0 the bottom face button (SDL's A; B on a Nintendo-style pad
 * such as the 8BitDo SN30 Pro), bit 1 the right one (SDL's B; A there). A
 * joystick without a controller mapping: axes 0 and 1, hat 0, buttons 0/2
 * and 1/3. false: none connected. */
bool ca_joy_state(s16 *x, s16 *y, u8 *buttons);

/* A game controller's other buttons (the port's, not the original's: the
 * PC joystick had two), by place - SDL's names are an Xbox pad's; on a
 * Nintendo-style one SOUTH is labelled B, EAST A, WEST Y, NORTH X - and the
 * D-pad's or stick's four directions. A press types the key set for it
 * (a BIOS key word; 0: nothing), as the machine sets them for the program
 * that runs. */
enum {
    CA_PAD_SOUTH, CA_PAD_EAST, CA_PAD_WEST, CA_PAD_NORTH, CA_PAD_L1, CA_PAD_R1, CA_PAD_L2, CA_PAD_R2,
    CA_PAD_BACK, CA_PAD_START, CA_PAD_GUIDE, CA_PAD_L3, CA_PAD_R3,
    CA_PAD_UP, CA_PAD_DOWN, CA_PAD_LEFT, CA_PAD_RIGHT, CA_PAD_COUNT
};
void ca_pad_set_keys(const u16 keys[CA_PAD_COUNT]);
bool ca_pad_is_controller(void);  /* a game controller SDL knows (all its buttons) is connected */

/* Clock. Normally real time; in virtual mode time only moves when the
 * program waits or sleeps, which makes runs fast and exactly repeatable
 * (tests, frame-by-frame comparisons). */
double ca_time_s(void);
void   ca_time_set_virtual(bool on);
bool   ca_time_is_virtual(void);
void   ca_time_advance(double seconds);    /* virtual mode only */

/* BIOS tick counter */
void   ca_timer_set_rate(double ticks_per_second);
double ca_timer_rate(void);
u32    ca_ticks(void);
/* Sleep until ca_ticks() >= target, pumping events. false if quit. */
bool   ca_wait_until_tick(u32 target);

void   ca_plat_sleep_ms(int ms);

/* audio: a push stream of 16-bit stereo frames (SDL's queue). open returns
 * false if there is no audio device; the rest are no-ops then. */
bool   ca_audio_open(int rate);
void   ca_audio_close(void);
void   ca_audio_queue(const s16 *frames, int nframes);
int    ca_audio_queued(void);              /* frames waiting to be played */

/* Common scan codes (high byte of the BIOS key word) */
enum {
    CA_SC_ESC = 0x01, CA_SC_ENTER = 0x1C, CA_SC_SPACE = 0x39,
    CA_SC_F1 = 0x3B, CA_SC_F10 = 0x44,
    CA_SC_HOME = 0x47, CA_SC_UP = 0x48, CA_SC_PGUP = 0x49, CA_SC_LEFT = 0x4B,
    CA_SC_RIGHT = 0x4D, CA_SC_END = 0x4F, CA_SC_DOWN = 0x50, CA_SC_PGDN = 0x51,
    CA_SC_INS = 0x52, CA_SC_DEL = 0x53,
    CA_SC_F11 = 0x85, CA_SC_F12 = 0x86
};

#endif
