/* The "PC" the original programs ran on, as far as game code can tell:
 * the resident overlays COVERT.EXE loads once (graphics driver with its
 * pages and fonts), the shared block COVERT passes to every program through
 * the BIOS inter-application area at 0040:00F0, the BIOS keyboard and tick
 * counter, the VGA vertical-retrace clock and the sound driver interface.
 *
 * Presentation model: on real hardware VRAM is displayed continuously.
 * Here the screen is refreshed whenever game code waits (retrace waits,
 * keyboard polls, tick waits), which is when a DOS program yields anyway. */
#ifndef CA_MACHINE_H
#define CA_MACHINE_H
#include "../core/types.h"
#include "../gfx/mgraphic.h"

#define CA_RETRACE_HZ 70.086303     /* VGA mode 13h vertical refresh */

/* COVERT.EXE shared block (its DS:04C0); offsets used so far */
enum {
    ENV_STATE = 0x00,   /* next program, index into COVERT's table; 0xFF = quit */
    ENV_SUB = 0x01,
    ENV_GFX = 0x02,     /* 'M' MCGA/VGA, 'E', 'T', 'C' */
    ENV_SND = 0x03,     /* 'A' AdLib, 'I' IBM speaker, 'N' none, 'R' MT-32, 'T' Tandy */
    ENV_JOY = 0x04,     /* nonzero: joystick and keyboard */
    /* the block is 400h bytes; FINAL and GAME pass their state in the
     * memory that follows it ("ENV.SVE", see FUN_A2F6) */
    ENV_SIZE = 0x4000
};

typedef struct CaMachine {
    CaMgr *gfx;
    u16 psp;                 /* the running program's PSP in DOS memory (0: none) */
    u8 env[ENV_SIZE];
    u8 *covert_exe;          /* COVERT.EXE, for its program table */
    size_t covert_len;
    bool screen_dirty;
    double next_present;     /* seconds */
    int frames_presented;
    const char *shot_dir;    /* if set, F12 / auto screenshots go here */
    int autoshot_every;      /* debug: save a screenshot every N presents (0 = off) */
    double t0;               /* machine start, seconds */
    /* testing: scripted input and recording of every distinct frame */
    struct CaScriptCmd *script;
    int nscript, script_pos;
    const char *record_dir;
    int nrecorded;
    u32 last_hash;
    int expect_count, expect_failed;
    bool script_overrun;
    /* deterministic test mode (see machine_test_keys) */
    bool test;
    u16 tkeys[65536];
    int tnkeys, tpos;
    u16 tbuf[16];
    int tnbuf, tempty;
    int tpolls_total;                /* debugging (CAE_POLLLOG) */
    int tkbhit, tkbhit_polls; /* kbhit() releases a key after tkbhit empty calls in a row (0: never) */
    int tpolls;                /* a key comes after this many empty polls in a row (0: 2) */
    u32 tticks;
    const char *tdir;
    int tncap;
    bool tdone;
    const u8 *dgroup;        /* data segment of the running program (test captures dump it) */
    struct CaSound *snd;     /* the resident sound driver and the timer it drives (NULL: none) */
    u32 texpect[65536];      /* expected capture CRCs (machine_test_expect) */
    char *tsnd;              /* sound requests "capture slot argument" lines, as dosrun.py logs them */
    size_t tsnd_len, tsnd_cap;
    int tnexpect, tfail;
    /* the joystick: position -32767..32767 a stick, buttons bit 0/1; in
     * test mode set by the "j..." keys (machine_test_keys), else read from
     * the platform's game controller */
    s16 tjx, tjy;
    u8 tjb;
    int tjpolls;             /* button reads since a keyboard poll (4: the next joystick key comes) */
    /* MISC.EXE's joystick state (its DS:0050..0081; resident like the
     * overlay): ranges below and above the centre, the extremes seen, the
     * centre, the last counts, the last result */
    u16 jrange_lo[2], jrange_hi[2], jmin[2], jmax[2], jcentre[2], jcount[2];
    u8 jresult[2];
    /* a game controller beyond the PC joystick (the port's, not the
     * original's): the keys its other buttons type in the running program
     * (by CA_PAD_*, platform.h), and how TAC's first button works: 0 picks
     * what the furniture in front asks for when a game controller is
     * connected (never in tests), 1 always (tests: "# pad: smart"), 2 never
     * (--pad classic: the PC joystick's two buttons only) */
    u16 pad_keys[17];
    int pad_mode;
    u8 jlatch;               /* buttons a press has been taken from (machine_joy_latch) */
    /* the port's fixes of the original's bugs (README: Fixes): on when
     * playing (--fixes off: as the original), off in tests unless a check
     * asks ("# fixes: on") */
    bool fixes;
} CaMachine;

/* Script lines: "<ms> key <name>", "<ms> shot <file.png>", "<ms> quit",
 * "<ms> expect <crc32> [label]" (CRC-32 of the screen as 8-bit RGB rows,
 * the same bytes as a DOSBox screenshot; failures set expect_failed).
 * Times count from machine start. Key names: enter esc space up down left
 * right home end pgup pgdn f1..f10 alt-<letter>, one character, or 0xNNNN
 * (a BIOS key word). */
bool machine_load_script(CaMachine *m, const char *path);
/* Deterministic test mode, the same rules as tests/emu/dosrun.py, which
 * runs the original programs: keys come from a list and are released when
 * the program polls an empty keyboard twice in a row (or reads it while it
 * is empty); the screen (VRAM + DAC) is captured at each release into
 * DIR/NNN.png and DIR/captures.txt. The BIOS clock advances one tick per
 * read and retrace waits take no time. kbhit() (machine_key_typed) only
 * reports a key already typed, unless tkbhit is set: then the next key
 * comes after that many calls in a row found none. When the keys run out
 * the program is stopped as if the window had been closed. */
void machine_test_keys(CaMachine *m, const char *keys, const char *dir);
void machine_test_capture(CaMachine *m, const char *why);
/* Expected capture CRCs, one per capture, in order (checked as they come). */
void machine_test_expect(CaMachine *m, const u32 *crcs, int n);

/* Save every distinct presented frame as DIR/NNNNN.png (and DIR/index.txt
 * with the present time in ms), for comparison with captures. */
void machine_record(CaMachine *m, const char *dir);

CaMachine *machine_create(void);           /* game dir must be set; loads drivers, pages 1-2 */
void machine_destroy(CaMachine *m);

/* video */
void machine_present(CaMachine *m);        /* VRAM + DAC to the window now */
void machine_idle(CaMachine *m);           /* pump events, refresh at most ~70 Hz */
bool machine_quit(CaMachine *m);           /* window closed */

/* VGA retrace clock: wait until the end of the n-th retrace from now (FUN_c082) */
void machine_wait_retraces(CaMachine *m, int n);

/* BIOS tick counter (0040:006C); its rate follows the sound driver */
u32 machine_ticks(CaMachine *m);
void machine_wait_tick_change(CaMachine *m);

/* BIOS keyboard */
bool machine_key_waiting(CaMachine *m);    /* INT 16h AH=01h */
/* DOS memory: the layout COVERT.EXE leaves for sound driver snd (and its two
 * pages); a program's blocks from its start to its exit (see machine.c) */
void machine_dos_setup(CaMachine *m, char snd);
void machine_program_start(CaMachine *m, const char *name);
void machine_program_end(CaMachine *m);
/* TAC's first joystick button picks the action for what is in front (the
 * port's game controller, see pad_mode and tac/play.c) */
bool machine_pad_smart(CaMachine *m);
/* The buttons held now count as let go until they are (the port's game
 * controller, in place of FINAL's 9B17 waiting for that: see final.c) */
void machine_joy_latch(CaMachine *m);
void machine_hook(CaMachine *m, const char *name);   /* debugging: CAE_POLLLOG */
bool machine_key_typed(CaMachine *m);      /* INT 21h AH=0Bh: a key already typed (tests: no release) */
void machine_numlock(CaMachine *m, bool on);  /* 0040:0017 bit 5 (TAC: on for its movement keys) */
u16 machine_key_read(CaMachine *m);        /* INT 16h AH=00h, blocking */

/* The joystick (a PC game port, port 201h). The programs read the buttons
 * themselves (machine_joy_port: bit 4 the first, bit 5 the second, 0 while
 * pressed) and the stick through MISC.EXE: MISC#6 takes the position now as
 * the centre, MISC#7 returns the position as two signed bytes (x low, y high,
 * -127..127), each side scaled by the furthest count seen so far. The
 * position becomes the counts MISC.EXE's timing loop would make (512
 * centred, 32..992); with no controller the stick is centred and no button
 * pressed. Test mode keys: jc (centre), jn jne je jse js jsw jw jnw (pushed
 * that way), jb1 jb2 (button down), jb1u jb2u (up): released like keys,
 * typing nothing, and also when the program reads the buttons four times
 * without polling the keyboard in between (it waits for a button to be let
 * go) and the next key is one of them or "idle". */
u8 machine_joy_port(CaMachine *m);
u16 machine_misc6(CaMachine *m);
u16 machine_misc7(CaMachine *m);

/* The sound card the game is told about (ENV_SND): COVERT.EXE loads its
 * driver once and calls its init (slot 100). AdLib ('A') and Roland ('R')
 * are ported; the other letters run without sound, and with the PIT at
 * 18.2 Hz. */
void machine_set_sound(CaMachine *m, char letter, bool audio, const char *wav);
/* sound driver slots 100..110 */
u16 machine_snd(CaMachine *m, int routine, s16 arg);
u16 machine_snd3(CaMachine *m, int routine, s16 a1, s16 a2, s16 a3);

/* launcher program table (COVERT.EXE DS:0124) */
const char *machine_program_for_state(CaMachine *m, u8 state);

#endif
