/* covert: runs Covert Action from the user's own install, the way
 * COVERT.EXE does: it keeps the shared block, and runs the program for
 * the next state until a program asks to quit (state 0xFF).
 * Ported so far: FINAL.EXE's front end (state 11, first boot).
 * INTRO.EXE's text-mode hardware questions are replaced by options. */
#define _DEFAULT_SOURCE
#include "../src/core/crc32.h"
#include "../src/core/fileio.h"
#include "../src/core/version.h"
#include "../src/game/final/final.h"
#include "../src/game/game/game.h"
#include "../src/game/code/code.h"
#include "../src/game/bug/bug.h"
#include "../src/game/chase/chase.h"
#include "../src/game/tac/tac.h"
#include "../src/game/machine.h"
#include "../src/platform/platform.h"
#include "../src/snd/sound.h"
#include <stdio.h>
#include <dirent.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Our own screen (not the game's) for programs that are not ported yet. */
static void show_notice(CaMachine *mc, const char *line1, const char *line2) {
    CaMgr *g = mc->gfx;
    CaView v = {0, 0, 0, 319, 199, 0, 15, 0, 1, 0, 0, 0};    /* page 0, transparent, white, font 1 */
    mgr_05_clear_page(g, 0, 0);
    const char *lines[3] = {line1, line2, "Press a key to leave."};
    for (int i = 0; i < 3; i++) {
        int w = 0;
        for (const char *c = lines[i]; *c; c++) w += mgr_04_char_advance(g, 1, (u8)*c);
        mgr_20_text(g, &v, (s16)((320 - w) / 2), (s16)(84 + 12 * i), lines[i]);
    }
    machine_present(mc);
    while (!machine_quit(mc) && !machine_key_waiting(mc)) {}
    if (!machine_quit(mc)) machine_key_read(mc);
}

static void usage(void) {
    fprintf(stderr,
        "usage: covert <gamedir> [options]\n"
        "  --scale N        window size multiplier (default 3)\n"
        "  --fullscreen     start full screen (Alt+Enter toggles)\n"
        "  --no-aspect      square pixels instead of 4:3\n"
        "  --combine-arrows in a building (TAC): the arrow keys walk and Shift+arrows\n"
        "                   jump, like the keypad and Shift+keypad; two arrows held\n"
        "                   go diagonally (not in the original)\n"
        "  --letter-pad     in a building (TAC): the keys I O P / K L ; / , . / (by\n"
        "                   place: ; is \303\226 and / is - on a German keyboard) are the\n"
        "                   keypad's 7 8 9 / 4 5 6 / 1 2 3: they walk, L sneaks, with\n"
        "                   Shift they jump (for keyboards without a keypad; not in\n"
        "                   the original)\n"
        "  --sound X        sound card: A AdLib (default), R Roland MT-32, I PC speaker\n"
        "                   (\"IBM sound\"), T Tandy 1000 (3 voices + noise), N none\n"
        "  --mt32-roms DIR  where the MT-32 (or CM-32L) control and PCM ROMs are, for\n"
        "                   --sound R (default: the game folder, its mt32-roms folder,\n"
        "                   then DOSBox Staging's ROM folders); found by content\n"
        "  --wav FILE       also record the sound card's output to FILE (48 kHz WAV)\n"
        "  --adlib-timing   with --sound N: still run the BIOS clock at the AdLib music\n"
        "                   rate (20.29 Hz); with AdLib the driver sets the timer itself\n"
        "  --joystick       answer \"Joystick and Keyboard\": the first game controller is\n"
        "                   the joystick (the stick or D-pad; the bottom face button\n"
        "                   the first button, the right one the second). Alt-J turns\n"
        "                   it on and off in the game, as in the original. A game\n"
        "                   controller's other buttons do what the keyboard did\n"
        "                   (README: Joystick), and in a building the first button\n"
        "                   does what the thing in front asks for: open, photograph,\n"
        "                   bug, the computer, search; a press counts at once\n"
        "  --pad classic    a game controller as the PC joystick only: two buttons (in a\n"
        "                   building the first one fires or searches, as in DOS), acted\n"
        "                   on when let go, the game held still while one is pressed\n"
        "  --pad smart      the port's use of the buttons even in tests (--test-keys)\n"
        "  --fixes on|off   the port's fixes of the original's bugs (README: Fixes); on\n"
        "                   by default, off in tests (--test-keys) unless asked\n"
        "  --fast           skip the load time of a period PC (splash screen)\n"
        "  --seed N         fixed random seed instead of the clock (A,B,..: one for\n"
        "                   each program's seeding in turn, the last one repeats)\n"
        "  --script FILE    scripted keys/screenshots/checks (see src/game/machine.h)\n"
        "  --virtual-clock  time passes only while the game waits: fast, repeatable runs\n"
        "  --record DIR     save every distinct frame to DIR (for comparisons)\n"
        "  --save-dir DIR   where the game writes saved games and FAME.DTA (default: game dir)\n"
        "  --state N        start in launcher state N instead of 11 (tests)\n"
        "  --env FILE       start with this shared block and state (block.bin, tests)\n"
        "  --test-keys K,.. deterministic test run (see tests/emu): keys by name\n"
        "  --capture DIR    with --test-keys: screens at each key release\n"
        "  --kbhit N        with --test-keys: kbhit() lets the next key come after N\n"
        "  --polls N        with --test-keys: a key comes after N empty polls (default 2)\n"
        "                   empty calls in a row (default: never; CODE's clock)\n"
        "  --test FILE      run a recorded comparison (tests/frontend/*.cap): keys, seed,\n"
        "                   the original's screens and state; exit status 1 on a mismatch\n");
}

/* ------------------------------------------------------------ running */
/* What COVERT.EXE does: run the program for each state until one asks to
 * quit (state 0xFF). Returns -1 if a ported program could not start. */
static int run_states(CaMachine *mc, u8 *state) {
    while (*state != 0xFF && !(mc->test ? mc->tdone : machine_quit(mc))) {
        const char *prog = machine_program_for_state(mc, *state);
        mc->env[ENV_STATE] = *state;
        machine_program_start(mc, prog ? prog : "");     /* its memory, freed when it exits */
        if (prog && !strcasecmp(prog, "final.exe")) {
            int next = final_run(mc);
            if (next == -2) break;                       /* reached code not ported yet */
            if (next < 0) { fprintf(stderr, "FINAL.EXE: %s\n", ca_last_error()); return -1; }
            *state = (u8)next;
        } else if (prog && !strcasecmp(prog, "game.exe")) {
            int next = game_run(mc);
            if (next == -2) break;                       /* reached code not ported yet */
            if (next < 0) { fprintf(stderr, "GAME.EXE: %s\n", ca_last_error()); return -1; }
            *state = (u8)next;
        } else if (prog && !strcasecmp(prog, "code.exe")) {
            int next = code_run(mc);
            if (next < 0) { fprintf(stderr, "CODE.EXE: %s\n", ca_last_error()); return -1; }
            *state = (u8)next;
        } else if (prog && !strcasecmp(prog, "bug.exe")) {
            int next = bug_run(mc);
            if (next == -2) break;                       /* reached code not ported yet */
            if (next < 0) { fprintf(stderr, "BUG.EXE: %s\n", ca_last_error()); return -1; }
            *state = (u8)next;
        } else if (prog && !strcasecmp(prog, "tac.exe")) {
            int next = tac_run(mc);
            if (next == -2) break;                       /* reached code not ported yet */
            if (next < 0) { fprintf(stderr, "TAC.EXE: %s\n", ca_last_error()); return -1; }
            *state = (u8)next;
        } else if (prog && !strcasecmp(prog, "chase.exe")) {
            int next = chase_run(mc);
            if (next == -2) break;                       /* reached code not ported yet */
            if (next < 0) { fprintf(stderr, "CHASE.EXE: %s\n", ca_last_error()); return -1; }
            *state = (u8)next;
        } else {
            char a[80], b[80];
            snprintf(a, sizeof a, "Next: %s", prog ? prog : "(unknown program)");
            snprintf(b, sizeof b, "That program is not ported yet.");
            fprintf(stderr, "state %u runs %s, which is not ported yet\n", *state, prog ? prog : "?");
            if (!mc->nscript && !mc->test) show_notice(mc, a, b);
            break;
        }
        machine_program_end(mc);
        if (mc->test) break;     /* tests compare one program, as tests/emu/dosrun.py runs it */
    }
    if (mc->test && !mc->tdone) {
        char w[64];
        snprintf(w, sizeof w, "end: exit, next state %u", *state);
        machine_test_capture(mc, w);
    }
    return 0;
}

/* start with the shared block an earlier run left; this machine keeps its
 * own graphics/sound/joystick letters and overlay segments */
static void apply_env(CaMachine *mc, const u8 *env) {
    u8 keep[5], seg[6];
    memcpy(keep, mc->env, 5);
    memcpy(seg, mc->env + 0x60, 6);
    memcpy(mc->env, env, ENV_SIZE);
    memcpy(mc->env + 2, keep + 2, 3);
    memcpy(mc->env + 0x60, seg, 6);
}

static u32 env_crc(const u8 *env) {
    static u8 blk[ENV_SIZE];
    memcpy(blk, env, ENV_SIZE);
    memset(blk + 0x60, 0, 6);                        /* overlay segments */
    return ca_crc32(0, blk, ENV_SIZE);
}

/* ------------------------------------------------------- recorded checks */
/* tests/frontend/NAME.cap, written by tests/emu/record.py from the original
 * running under the emulator:
 *   # keys: K,K,...         keys by name
 *   # seed: N               FINAL's random seed
 *   # state: N              launcher state to start in (default 11)
 *   # env: OTHER.cap [+OFF=WORD]...   start with the shared block OTHER.cap's
 *                           run leaves, with these words changed (hex: +3a=0002
 *                           is the difficulty, +4e the skills)
 *   # kbhit: N              kbhit() lets the next key come after N empty calls
 *   # polls: N              a key comes after N empty polls in a row (default 2)
 *   # joy: 1                "Joystick and Keyboard" (the keys jc, jn .. jnw,
 *                           jb1, jb1u, jb2, jb2u move the joystick)
 *   # fixes: on             the port's fixes of the original's bugs (tests/port)
 *   # pad: smart            a game controller's buttons as the port uses them
 *                           (the port's own checks, tests/port: TAC's first
 *                           button picks the action; pad-west, pad-l2 ..
 *                           press the other buttons)
 *   # file: NAME SRC        a file in the save folder, copied from SRC
 *   # save: NAME OTHER.cap [between]   a saved game made from the block
 *                           OTHER.cap's run leaves (between: between two cases)
 *   # reads: NAME crc       a game file the run reads, as it was when recorded:
 *                           if the player's differs (a fixed CRIME12.DTA, say),
 *                           the check is skipped, not failed
 *   NNN crc why             the screen at each key release
 *   block crc               the shared block and state at the end
 *   written NAME crc        a file the program wrote (saved games: without
 *                           the overlay segments at +0x50, the machine's own)
 * Paths are relative to the .cap file. */
#define CAP_MAXFILES 8
typedef struct {
    char dir[1024], seed[32], env[4096];
    char *keys;                 /* malloc'd; a check can have tens of thousands of keys */
    int state, kbhit, polls;
    char sound;                 /* the card the game is told about ('N' unless "# sound:") */
    bool joy;                   /* "# joy: 1": "Joystick and Keyboard" */
    bool pad;                   /* "# pad: smart" */
    bool fixes;                 /* "# fixes: on": the port's fixes of the original's bugs (tests/port) */
    bool port;                  /* "# Recorded from the port": a check of the port's own (tests/port) */
    u32 sound_crc;              /* CRC of the sound requests ("sound crc") */
    bool have_sound_crc;
    struct { char name[16], src[256]; bool save, between; } file[CAP_MAXFILES];
    int nfiles;
    u32 exp[65536];
    int nexp;
    u32 block;
    bool have_block;
    struct { char name[16]; u32 crc; } written[CAP_MAXFILES];
    int nwritten;
    struct { char name[16]; u32 crc; } reads[CAP_MAXFILES];
    int nreads;
} CapTest;
#define CAP_SKIPPED 0x7fff         /* cap_run: a game file differs from the recording's */

static void trim(char *s) { s[strcspn(s, "\r\n")] = 0; }

/* the next line of f, whatever its length (NULL at the end) */
static char *read_line(FILE *f) {
    static char *buf;
    static size_t cap;
    size_t len = 0;
    if (!buf) { cap = 4096; buf = malloc(cap); if (!buf) return NULL; }
    for (;;) {
        if (!fgets(buf + len, (int)(cap - len), f)) return len ? buf : NULL;
        len += strlen(buf + len);
        if (len && buf[len - 1] == '\n') return buf;
        if (len + 1 < cap) return buf;                      /* the last line, no newline */
        char *nb = realloc(buf, cap * 2);
        if (!nb) return NULL;
        buf = nb;
        cap *= 2;
    }
}

static bool cap_read(const char *path, CapTest *t) {
    free(t->keys);
    memset(t, 0, sizeof *t);
    t->state = 11;
    t->sound = 'N';
    snprintf(t->dir, sizeof t->dir, "%s", path);
    char *slash = strrchr(t->dir, '/');
    if (slash) slash[1] = 0; else t->dir[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "%s: cannot read\n", path); return false; }
    char *line;
    while ((line = read_line(f)) != NULL) {
        unsigned n, crc;
        trim(line);
        if (!strncmp(line, "# keys: ", 8)) {
            free(t->keys);
            size_t kl = strlen(line + 8) + 1;
            t->keys = malloc(kl);
            if (!t->keys) { fclose(f); return false; }
            memcpy(t->keys, line + 8, kl);
        }
        else if (!strncmp(line, "# seed: ", 8)) snprintf(t->seed, sizeof t->seed, "%.31s", line + 8);
        else if (!strncmp(line, "# state: ", 9)) t->state = atoi(line + 9);
        else if (!strncmp(line, "# kbhit: ", 9)) t->kbhit = atoi(line + 9);
        else if (!strncmp(line, "# polls: ", 9)) t->polls = atoi(line + 9);
        else if (!strncmp(line, "# sound: ", 9)) t->sound = (char)(line[9] & ~0x20);
        else if (!strncmp(line, "# joy: ", 7)) t->joy = atoi(line + 7) != 0;
        else if (!strncmp(line, "# pad: ", 7)) t->pad = !strncmp(line + 7, "smart", 5);
        else if (!strncmp(line, "# fixes: ", 9)) t->fixes = !strncmp(line + 9, "on", 2);
        else if (!strncmp(line, "# Recorded from the port", 24)) t->port = true;
        else if (!strncmp(line, "# env: ", 7)) snprintf(t->env, sizeof t->env, "%.4095s", line + 7);
        else if ((!strncmp(line, "# file: ", 8) || !strncmp(line, "# save: ", 8)) && t->nfiles < CAP_MAXFILES) {
            char name[16], src[256], opt[16] = "";
            if (sscanf(line + 8, "%15s %255s %15s", name, src, opt) >= 2) {
                snprintf(t->file[t->nfiles].name, sizeof t->file[0].name, "%s", name);
                snprintf(t->file[t->nfiles].src, sizeof t->file[0].src, "%s", src);
                t->file[t->nfiles].save = line[2] == 's';
                t->file[t->nfiles].between = !strcmp(opt, "between");
                t->nfiles++;
            }
        }
        else if (!strncmp(line, "# reads: ", 9) && t->nreads < CAP_MAXFILES) {
            char name[16];
            if (sscanf(line + 9, "%15s %x", name, &crc) == 2) {
                snprintf(t->reads[t->nreads].name, sizeof t->reads[0].name, "%s", name);
                t->reads[t->nreads++].crc = crc;
            }
        }
        else if (line[0] == '#') continue;
        else if (sscanf(line, "block %x", &crc) == 1) { t->block = crc; t->have_block = true; }
        else if (sscanf(line, "sound %x", &crc) == 1) { t->sound_crc = crc; t->have_sound_crc = true; }
        else if (!strncmp(line, "written ", 8) && t->nwritten < CAP_MAXFILES) {
            char name[16];
            if (sscanf(line + 8, "%15s %x", name, &crc) == 2) {
                snprintf(t->written[t->nwritten].name, sizeof t->written[0].name, "%s", name);
                t->written[t->nwritten++].crc = crc;
            }
        }
        else if (sscanf(line, "%u %x", &n, &crc) == 2) {
            if (t->nexp == (int)CA_ARRAY_LEN(t->exp)) { fprintf(stderr, "%s: too many captures\n", path); fclose(f); return false; }
            t->exp[t->nexp++] = crc;
        }
    }
    fclose(f);
    if (!t->keys || !t->keys[0]) { fprintf(stderr, "%s: no keys\n", path); return false; }
    return true;
}

static bool copy_file(const char *src, const char *dosname) {
    char path[1400];
    ca_resolve_write(dosname, path, sizeof path);
    FILE *in = fopen(src, "rb"), *out = in ? fopen(path, "wb") : NULL;
    bool ok = in && out;
    char buf[4096];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) ok = fwrite(buf, 1, n, out) == n;
    if (in) fclose(in);
    if (out && fclose(out) != 0) ok = false;
    return ok;
}

/* Run a recorded check (after the checks it builds on). Returns the number
 * of failures, or -1 if it could not run. env_out gets the final block. */
static int cap_run_in(const char *path, const char *capdir, u8 *env_out, int depth);

/* Each check runs with a save folder of its own, holding only the files it
 * names (as tests/emu/record.py runs the original), also when another check
 * runs first to make its start. */
static int cap_run(const char *path, const char *capdir, u8 *env_out, int depth) {
    char prev[1024], tmp[] = "/tmp/cae_checkXXXXXX";
    snprintf(prev, sizeof prev, "%s", ca_save_dir_setting());
    if (!mkdtemp(tmp) || !ca_set_save_dir(tmp)) { fprintf(stderr, "%s: no save folder\n", path); return -1; }
    int r = cap_run_in(path, capdir, env_out, depth);
    DIR *d = opendir(tmp);
    for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
        if (e->d_name[0] == '.') continue;
        char f[1100];
        snprintf(f, sizeof f, "%s/%s", tmp, e->d_name);
        remove(f);
    }
    if (d) closedir(d);
    rmdir(tmp);
    if (prev[0]) ca_set_save_dir(prev);
    else ca_clear_save_dir();
    return r;
}

static int cap_run_in(const char *path, const char *capdir, u8 *env_out, int depth) {
    static CapTest tests[8];
    if (depth >= 8) { fprintf(stderr, "%s: checks nested too deeply\n", path); return -1; }
    CapTest *t = &tests[depth];
    if (!cap_read(path, t)) return -1;
    for (int i = 0; i < t->nreads; i++) {            /* recorded with other game files: nothing to compare */
        size_t len = 0;
        u8 *d = ca_load(t->reads[i].name, &len);
        u32 crc = d ? ca_crc32(0, d, len) : 0;
        free(d);
        if (!d || crc != t->reads[i].crc) {
            printf("%s: skipped: the run reads %s, and yours is not the one it was recorded with "
                   "(crc %08x, recorded %08x)\n", path, t->reads[i].name, crc, t->reads[i].crc);
            return CAP_SKIPPED;
        }
    }
    static u8 envs[8][ENV_SIZE];
    u8 *env = envs[depth];
    char sub[1400];
    if (t->env[0]) {
        char name[4096];                            /* the check, then its block changes */
        if (strlen(t->env) >= sizeof name - 1) { fprintf(stderr, "%s: env line too long\n", path); return -1; }
        snprintf(name, sizeof name, "%s", t->env);
        char *patch = strchr(name, ' ');
        if (patch) *patch++ = 0;
        snprintf(sub, sizeof sub, "%.1023s%.255s", t->dir, name);
        int r = cap_run(sub, NULL, env, depth + 1);
        if (r == CAP_SKIPPED) return CAP_SKIPPED;
        if (r != 0) {
            fprintf(stderr, "%s: the check it starts from (%s) failed\n", path, name);
            return -1;
        }
        for (char *tok = patch ? strtok(patch, " ") : NULL; tok; tok = strtok(NULL, " ")) {
            unsigned off, val;
            if (sscanf(tok, "+%x=%x", &off, &val) != 2 || off + 1 >= ENV_SIZE) {
                fprintf(stderr, "%s: bad block change %s\n", path, tok);
                return -1;
            }
            env[off] = (u8)val;
            env[off + 1] = (u8)(val >> 8);
        }
    }
    for (int i = 0; i < t->nfiles; i++) {
        snprintf(sub, sizeof sub, "%s%s", t->dir, t->file[i].src);
        bool ok;
        if (t->file[i].save) {
            static u8 blk[ENV_SIZE];
            int r = cap_run(sub, NULL, blk, depth + 1);
            if (r == CAP_SKIPPED) return CAP_SKIPPED;
            ok = r == 0;
            if (ok && t->file[i].between) blk[0x24] |= 0x40;     /* DS:8090 bit 6 */
            ok = ok && final_save_from_env(blk, t->file[i].name);
        } else {
            ok = copy_file(sub, t->file[i].name);
        }
        if (!ok) { fprintf(stderr, "%s: cannot make %s from %s\n", path, t->file[i].name, t->file[i].src); return -1; }
    }
    setenv("CAE_SEED", t->seed, 1);
    CaMachine *mc = machine_create();
    if (!mc) { fprintf(stderr, "cannot start: %s\n", ca_last_error()); return -1; }
    machine_test_keys(mc, t->keys, capdir);
    mc->tkbhit = t->kbhit;
    mc->tpolls = t->polls;
    machine_test_expect(mc, t->exp, t->nexp);
    machine_set_sound(mc, t->sound, false, NULL);    /* test mode: only the letter */
    mc->env[ENV_JOY] = t->joy;
    if (t->pad) mc->pad_mode = 1;
    mc->fixes = t->fixes;
    if (t->env[0]) apply_env(mc, env);
    u8 state = (u8)t->state;
    if (run_states(mc, &state) < 0) { machine_destroy(mc); return -1; }
    if (mc->tncap != t->nexp) {
        fprintf(stderr, "FAIL %d captures, expected %d\n", mc->tncap, t->nexp);
        mc->tfail++;
    }
    u32 crc = env_crc(mc->env);
    if (t->have_block && crc != t->block) {
        fprintf(stderr, "FAIL shared block and state: %08x, expected %08x\n", crc, t->block);
        mc->tfail++;
    }
    for (int i = 0; i < t->nwritten; i++) {          /* the files it wrote */
        char path[1400];
        ca_resolve_write(t->written[i].name, path, sizeof path);
        FILE *f = fopen(path, "rb");
        static u8 buf[0x20000];
        size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
        if (f) fclose(f);
        size_t len = strlen(t->written[i].name);
        if (len > 4 && !strcasecmp(t->written[i].name + len - 4, ".SVE") && n >= 0x56) memset(buf + 0x50, 0, 6);
        u32 fc = ca_crc32(0, buf, n);
        if (!f || fc != t->written[i].crc) {
            fprintf(stderr, "FAIL file %s: %s %08x, expected %08x\n", t->written[i].name, f ? "crc" : "missing,", fc, t->written[i].crc);
            mc->tfail++;
        }
    }
    if (t->have_sound_crc) {
        u32 sc = ca_crc32(0, (const u8 *)(mc->tsnd ? mc->tsnd : ""), mc->tsnd_len);
        if (sc != t->sound_crc) {
            fprintf(stderr, "FAIL sound requests: %08x, expected %08x\n", sc, t->sound_crc);
            mc->tfail++;
        }
    }
    if (depth == 0)
        fprintf(stderr, "%s: %d captures, %s\n", path, mc->tncap, mc->tfail ? "FAILED" :
                t->port ? "all identical to the port's recording" : "all identical to the original");
    else if (mc->tfail) fprintf(stderr, "%s (needed by another check): FAILED\n", path);
    if (depth == 0 && capdir) {                     /* the block it leaves (tests/port/record_port.py) */
        char bp[1400];
        snprintf(bp, sizeof bp, "%s/block.bin", capdir);
        FILE *bf = fopen(bp, "wb");
        if (bf) { fwrite(mc->env, 1, ENV_SIZE, bf); fclose(bf); }
    }
    if (env_out) memcpy(env_out, mc->env, ENV_SIZE);
    int fails = mc->tfail;
    machine_destroy(mc);
    return fails;
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    if (!ca_set_game_dir(argv[1])) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    CaPlatConfig cfg = {3, false, true, false, false};
    char snd = 'A';
    bool joy = false, adlib = false, vclock = false;
    int pad = 0, fixes = -1;
    const char *script = NULL, *record = NULL, *tkeys = NULL, *capdir = NULL, *testfile = NULL;
    const char *envfile = NULL, *wavfile = NULL;
    int start_state = -1, kbhit = 0, polls = 0;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--scale") && i + 1 < argc) cfg.scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fullscreen")) cfg.fullscreen = true;
        else if (!strcmp(argv[i], "--no-aspect")) cfg.aspect = false;
        else if (!strcmp(argv[i], "--combine-arrows")) cfg.combine_arrows = true;
        else if (!strcmp(argv[i], "--letter-pad")) cfg.letter_pad = true;
        else if (!strcmp(argv[i], "--sound") && i + 1 < argc) snd = (char)(argv[++i][0] & ~0x20);
        else if (!strcmp(argv[i], "--mt32-roms") && i + 1 < argc) sound_set_mt32_roms(argv[++i]);
        else if (!strcmp(argv[i], "--adlib-timing")) adlib = true;
        else if (!strcmp(argv[i], "--joystick")) joy = true;
        else if (!strcmp(argv[i], "--pad") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "smart")) pad = 1;
            else if (!strcmp(v, "classic")) pad = 2;
            else { usage(); return 2; }
        }
        else if (!strcmp(argv[i], "--fixes") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "on")) fixes = 1;
            else if (!strcmp(v, "off")) fixes = 0;
            else { usage(); return 2; }
        }
        else if (!strcmp(argv[i], "--fast")) setenv("CAE_FAST", "1", 1);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) setenv("CAE_SEED", argv[++i], 1);
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) script = argv[++i];
        else if (!strcmp(argv[i], "--record") && i + 1 < argc) record = argv[++i];
        else if (!strcmp(argv[i], "--virtual-clock")) vclock = true;
        else if (!strcmp(argv[i], "--test-keys") && i + 1 < argc) tkeys = argv[++i];
        else if (!strcmp(argv[i], "--capture") && i + 1 < argc) capdir = argv[++i];
        else if (!strcmp(argv[i], "--kbhit") && i + 1 < argc) kbhit = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--polls") && i + 1 < argc) polls = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--test") && i + 1 < argc) testfile = argv[++i];
        else if (!strcmp(argv[i], "--state") && i + 1 < argc) start_state = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--env") && i + 1 < argc) envfile = argv[++i];
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wavfile = argv[++i];
        else if (!strcmp(argv[i], "--save-dir") && i + 1 < argc) {
            if (!ca_set_save_dir(argv[++i])) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
        }
        else { usage(); return 2; }
    }
    if (!strchr("NARTI", snd)) { usage(); return 2; }
    int missing = 0, different = 0;
    ca_version_check(false, &missing, &different);
    if (different)
        fprintf(stderr, "warning: %d file(s) differ from version 447.01; ported code checks the "
                        "executables it uses and stops if they do not match\n", different);
    if (!ca_plat_init("Covert Action", &cfg)) return 1;
    if (vclock) ca_time_set_virtual(true);
    ca_timer_set_rate(adlib ? CA_TICK_HZ_ADLIB : CA_TICK_HZ_BIOS);
    if (testfile) {
        int fails = cap_run(testfile, capdir, NULL, 0);
        ca_plat_shutdown();
        return fails == 0 || fails == CAP_SKIPPED ? 0 : fails < 0 ? 2 : 1;
    }
    CaMachine *mc = machine_create();
    if (!mc) {
        fprintf(stderr, "cannot start: %s\n", ca_last_error());
        ca_plat_shutdown();
        return 1;
    }
    if (script && !machine_load_script(mc, script)) fprintf(stderr, "%s: cannot read\n", script);
    if (record) machine_record(mc, record);
    if (tkeys) machine_test_keys(mc, tkeys, capdir);
    mc->tkbhit = kbhit;
    mc->tpolls = polls;
    machine_set_sound(mc, snd, !mc->test && !vclock, wavfile);   /* COVERT.EXE loads xSOUND.CA, inits it */
    mc->env[ENV_JOY] = joy;
    mc->pad_mode = pad;
    mc->fixes = fixes >= 0 ? fixes != 0 : !mc->test;     /* tests are the original's, unless asked */
    if (envfile) {
        static u8 env[ENV_SIZE];
        FILE *f = fopen(envfile, "rb");
        if (!f || fread(env, 1, ENV_SIZE, f) == 0) fprintf(stderr, "%s: cannot read\n", envfile);
        else apply_env(mc, env);
        if (f) fclose(f);
    }
    /* COVERT.EXE runs INTRO.EXE first; it ends by choosing state 11. A
     * shared block from a file comes with its own state. */
    if (start_state < 0) start_state = envfile ? mc->env[ENV_STATE] : 11;
    u8 state = (u8)start_state;
    int rc = run_states(mc, &state) < 0 ? 1 : 0;
    if (mc->test && capdir) {                    /* the shared block and the state after it */
        char path[1024];
        snprintf(path, sizeof path, "%s/block.bin", capdir);
        FILE *f = fopen(path, "wb");
        if (f) { fwrite(mc->env, 1, ENV_SIZE, f); fclose(f); }
    }
    if (mc->expect_count) {
        fprintf(stderr, "%d of %d screen checks passed\n", mc->expect_count - mc->expect_failed, mc->expect_count);
        if (mc->expect_failed || mc->script_pos < mc->nscript) rc = 1;
        if (mc->script_pos < mc->nscript) fprintf(stderr, "script ended early at line %d of %d\n", mc->script_pos, mc->nscript);
    }
    machine_destroy(mc);
    ca_plat_shutdown();
    return rc;
}
