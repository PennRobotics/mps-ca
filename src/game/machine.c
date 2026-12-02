#include "machine.h"
#include "../core/crc32.h"
#include "../core/fileio.h"
#include "../core/png.h"
#include "../core/types.h"
#include "../platform/platform.h"
#include "../snd/sound.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>

static double now_s(void) { return ca_time_s(); }

/* ------------------------------------------------------------ scripting */
typedef struct CaScriptCmd { u32 ms; int op; u16 key; u32 crc; char arg[200]; } CaScriptCmd;
enum { SC_KEY, SC_SHOT, SC_QUIT, SC_EXPECT };

#define TEST_IDLE 0xFFFFu              /* test key "idle": released like a key, types nothing */
#define TEST_JOY  0xFFE0u              /* test keys jc..jb2u: the joystick, 0xFFE0 + index below */
static const char *const g_joy_names[] = {
    "jc", "jn", "jne", "je", "jse", "js", "jsw", "jw", "jnw", "jb1", "jb1u", "jb2", "jb2u",
};
#define TEST_PAD  0xFFC0u              /* test keys pad-...: a game controller's button (CA_PAD_*) */
static const char *const g_pad_names[] = {
    "pad-south", "pad-east", "pad-west", "pad-north", "pad-l1", "pad-r1", "pad-l2", "pad-r2",
    "pad-back", "pad-start", "pad-guide", "pad-l3", "pad-r3", "pad-up", "pad-down", "pad-left", "pad-right",
};
_Static_assert(CA_ARRAY_LEN(g_pad_names) == CA_PAD_COUNT, "a name for each button");
_Static_assert(CA_PAD_COUNT == CA_ARRAY_LEN(((CaMachine *)0)->pad_keys), "machine.h: pad_keys");

static u16 key_from_name(const char *n) {
    if (!strcasecmp(n, "idle")) return TEST_IDLE;
    for (size_t i = 0; i < CA_ARRAY_LEN(g_joy_names); i++)
        if (!strcasecmp(n, g_joy_names[i])) return (u16)(TEST_JOY + i);
    for (size_t i = 0; i < CA_ARRAY_LEN(g_pad_names); i++)
        if (!strcasecmp(n, g_pad_names[i])) return (u16)(TEST_PAD + i);
    static const struct { const char *name; u16 key; } names[] = {
        {"enter", 0x1C0D}, {"esc", 0x011B}, {"space", 0x3920}, {"up", 0x4800}, {"down", 0x5000},
        {"left", 0x4B00}, {"right", 0x4D00}, {"home", 0x4700}, {"end", 0x4F00}, {"pgup", 0x4900},
        {"pgdn", 0x5100}, {"backspace", 0x0E08}, {"tab", 0x0F09}, {"ins", 0x5200}, {"del", 0x5300},
    };
    for (size_t i = 0; i < CA_ARRAY_LEN(names); i++)
        if (!strcasecmp(n, names[i].name)) return names[i].key;
    if ((n[0] == 'f' || n[0] == 'F') && n[1] >= '1' && n[1] <= '9') {
        int k = atoi(n + 1);
        if (k >= 1 && k <= 10) return (u16)((0x3B + k - 1) << 8);
    }
    if (!strncasecmp(n, "alt-", 4) && n[4] && !n[5]) {
        static const char row[] = "qwertyuiop\0\0\0\0asdfghjkl\0\0\0\0\0zxcvbnm";
        char c = (char)(n[4] | 0x20);
        for (int i = 0; i < (int)sizeof row - 1; i++)
            if (row[i] == c) return (u16)((0x10 + i) << 8);
    }
    if (!strncmp(n, "0x", 2)) return (u16)strtoul(n, NULL, 16);
    if (n[0] && !n[1]) {
        static const char *rows[] = {"1234567890-=", "qwertyuiop[]", "asdfghjkl;'`", "\\zxcvbnm,./"};
        static const u8 base[] = {0x02, 0x10, 0x1E, 0x2B};
        char c = n[0];
        char lc = (c >= 'A' && c <= 'Z') ? (char)(c | 0x20) : c;
        for (int r = 0; r < 4; r++) {
            const char *p = strchr(rows[r], lc);
            if (p && lc) return (u16)(((base[r] + (p - rows[r])) << 8) | (u8)c);
        }
        if (c == ' ') return 0x3920;
        return (u8)c;
    }
    return 0;
}

bool machine_load_script(CaMachine *m, const char *path) {
    size_t len;
    char *txt = (char *)ca_load_path(path, &len);
    if (!txt) return false;
    char *buf = realloc(txt, len + 1);
    if (!buf) { free(txt); return false; }
    buf[len] = 0;
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') continue;
        unsigned ms;
        char op[16] = {0}, arg[200] = {0};
        if (sscanf(line, "%u %15s %199[^\r\n]", &ms, op, arg) < 2) continue;
        CaScriptCmd c = {ms, -1, 0, 0, {0}};
        if (!strcmp(op, "key")) { c.op = SC_KEY; c.key = key_from_name(arg); if (!c.key) continue; }
        else if (!strcmp(op, "expect")) {
            unsigned crc;
            char name[150] = {0};
            if (sscanf(arg, "%x %149s", &crc, name) < 1) continue;
            c.op = SC_EXPECT; c.crc = crc; snprintf(c.arg, sizeof c.arg, "%s", name);
        }
        else if (!strcmp(op, "shot")) { c.op = SC_SHOT; snprintf(c.arg, sizeof c.arg, "%s", arg); }
        else if (!strcmp(op, "quit")) c.op = SC_QUIT;
        else continue;
        CaScriptCmd *n = realloc(m->script, (size_t)(m->nscript + 1) * sizeof *n);
        if (!n) break;
        m->script = n;
        m->script[m->nscript++] = c;
    }
    free(buf);
    return true;
}

static u8 g_screen[64000];
static u8 g_rgb[256][3];

static u32 screen_crc(void) {             /* CRC-32 of the screen as 8-bit RGB, row by row */
    u32 crc = 0;
    u8 row[320 * 3];
    for (int y = 0; y < 200; y++) {
        for (int x = 0; x < 320; x++) memcpy(row + 3 * x, g_rgb[g_screen[y * 320 + x]], 3);
        crc = ca_crc32(crc, row, sizeof row);
    }
    return crc;
}

static void script_poll(CaMachine *m) {
    u32 ms = (u32)((now_s() - m->t0) * 1000.0);
    if (m->script_pos >= m->nscript) {
        /* a scripted run must end by itself soon after its last command */
        if (m->nscript && ms > m->script[m->nscript - 1].ms + 10000 && !m->script_overrun) {
            fprintf(stderr, "FAIL the program was still running 10 s after the script ended\n");
            m->script_overrun = true;
            m->expect_failed++;
            ca_plat_request_quit();
        }
        return;
    }
    while (m->script_pos < m->nscript && m->script[m->script_pos].ms <= ms) {
        CaScriptCmd *c = &m->script[m->script_pos++];
        if (c->op == SC_KEY) ca_kb_push(c->key);
        else if (c->op == SC_SHOT) { machine_present(m); ca_plat_screenshot(c->arg); }
        else if (c->op == SC_QUIT) ca_plat_request_quit();
        else if (c->op == SC_EXPECT) {
            machine_present(m);
            u32 got = screen_crc();
            bool ok = got == c->crc;
            if (!ok) m->expect_failed++;
            m->expect_count++;
            fprintf(stderr, "%s %-10s at %6u ms: screen %08x, expected %08x\n", ok ? "PASS" : "FAIL",
                    c->arg[0] ? c->arg : "-", c->ms, got, c->crc);
        }
    }
}

/* seconds until the next scripted event (virtual clock steps stop there) */
static double script_next(CaMachine *m) {
    if (m->script_pos >= m->nscript) return 1e9;
    return m->t0 + m->script[m->script_pos].ms / 1000.0 - now_s();
}

void machine_record(CaMachine *m, const char *dir) { m->record_dir = dir; m->nrecorded = 0; m->last_hash = 0; }

/* ------------------------------------------------------------ test mode */
void machine_test_keys(CaMachine *m, const char *keys, const char *dir) {
    m->test = true;
    m->tdir = dir;
    size_t len = strlen(keys) + 1;
    char *buf = malloc(len);
    if (buf) memcpy(buf, keys, len);
    for (char *t = buf ? strtok(buf, ",") : NULL; t; t = strtok(NULL, ",")) {
        u16 k = key_from_name(t);
        if (!k) fprintf(stderr, "unknown key name '%s'\n", t);
        else if (m->tnkeys < (int)CA_ARRAY_LEN(m->tkeys)) m->tkeys[m->tnkeys++] = k;
        else { fprintf(stderr, "more than %d test keys\n", (int)CA_ARRAY_LEN(m->tkeys)); exit(2); }
    }
    free(buf);
    if (dir) {
        char path[1024];
        snprintf(path, sizeof path, "%s/captures.txt", dir);
        FILE *f = fopen(path, "w");
        if (f) fclose(f);
    }
}

void machine_test_capture(CaMachine *m, const char *why) {
    const u8 *vram = mgr_page(m->gfx, 0);
    const u8 (*dac)[3] = mgr_dac(m->gfx);
    u8 pal[256][3];
    for (int i = 0; i < 256; i++)
        for (int k = 0; k < 3; k++) { u8 v = dac[i][k] & 0x3F; pal[i][k] = (u8)((v << 2) | (v >> 4)); }
    u32 crc = 0;
    u8 row[320 * 3];
    for (int y = 0; y < 200; y++) {
        for (int x = 0; x < 320; x++) memcpy(row + 3 * x, pal[vram[y * 320 + x]], 3);
        crc = ca_crc32(crc, row, sizeof row);
    }
    if (m->tnexpect) {
        bool ok = m->tncap < m->tnexpect && m->texpect[m->tncap] == crc;
        if (!ok) {
            m->tfail++;
            fprintf(stderr, "FAIL capture %03d (%s): screen %08x, expected %08x\n", m->tncap, why, crc,
                    m->tncap < m->tnexpect ? m->texpect[m->tncap] : 0);
        }
    }
    if (m->tdir) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%03d.png", m->tdir, m->tncap);
        ca_png_write_indexed(path, vram, 320, 200, (const u8 (*)[3])pal, 256);
        snprintf(path, sizeof path, "%s/captures.txt", m->tdir);
        FILE *f = fopen(path, "a");
        if (f) { fprintf(f, "%03d %08x %s\n", m->tncap, crc, why); fclose(f); }
        if (m->dgroup) {
            snprintf(path, sizeof path, "%s/%03d.ds", m->tdir, m->tncap);
            f = fopen(path, "wb");
            if (f) { fwrite(m->dgroup, 1, 0x10000, f); fclose(f); }
        }
    }
    m->tncap++;
}

void machine_test_expect(CaMachine *m, const u32 *crcs, int n) {
    if (n > (int)CA_ARRAY_LEN(m->texpect)) n = (int)CA_ARRAY_LEN(m->texpect);
    memcpy(m->texpect, crcs, (size_t)n * sizeof *crcs);
    m->tnexpect = n;
}

static void test_release(CaMachine *m, const char *why) {
    if (m->tdone) return;
    if (m->tpos >= m->tnkeys) {
        char w[64];
        snprintf(w, sizeof w, "end: keys used up (%s)", why);
        machine_test_capture(m, w);
        m->tdone = true;                     /* the program is stopped like a closed window */
        return;
    }
    machine_test_capture(m, why);
    u16 k = m->tkeys[m->tpos];
    if (k >= TEST_JOY && k < TEST_JOY + CA_ARRAY_LEN(g_joy_names)) {       /* the joystick */
        static const s8 dir[9][2] = { {0, 0}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1} };
        int j = k - TEST_JOY;
        if (j < 9) { m->tjx = (s16)(dir[j][0] * 32767); m->tjy = (s16)(dir[j][1] * 32767); }
        else if (j == 9) m->tjb |= 1;
        else if (j == 10) m->tjb &= (u8)~1;
        else if (j == 11) m->tjb |= 2;
        else m->tjb &= (u8)~2;
    } else if (k >= TEST_PAD && k < TEST_PAD + CA_PAD_COUNT) {               /* what the button types */
        u16 key = m->pad_keys[k - TEST_PAD];
        if (key && m->tnbuf < (int)CA_ARRAY_LEN(m->tbuf)) m->tbuf[m->tnbuf++] = key;
    } else if (k != TEST_IDLE && m->tnbuf < (int)CA_ARRAY_LEN(m->tbuf)) m->tbuf[m->tnbuf++] = k;
    m->tpos++;
    m->tempty = 0;
    m->tkbhit_polls = 0;
    m->tjpolls = 0;
}

CaMachine *machine_create(void) {
    size_t elen, flen;
    u8 *exe = ca_load("MGRAPHIC.EXE", &elen);
    u8 *fonts = ca_load("FONTS.CV", &flen);
    if (!exe || !fonts) { free(exe); free(fonts); return NULL; }
    CaMachine *m = calloc(1, sizeof *m);
    m->gfx = mgr_create(exe, elen, fonts, flen);
    free(exe);
    free(fonts);
    if (!m->gfx) { ca_set_error("MGRAPHIC.EXE: unsupported build"); free(m); return NULL; }
    mgr_36_set_mode(m->gfx, 0);              /* COVERT.EXE: GFX#36(0), the standard colours in the DAC */
    machine_dos_setup(m, 'N');
    m->covert_exe = ca_load("COVERT.EXE", &m->covert_len);
    m->t0 = now_s();
    m->env[ENV_GFX] = 'M';
    m->env[ENV_SND] = 'N';
    m->env[ENV_JOY] = 0;
    /* where COVERT.EXE loaded MGRAPHIC, MISC and the sound driver in DOSBox (block
     * +0x60/+0x62/+0x64; saved games carry them at file +0x50, loading ignores them) */
    static const u8 ovl[6] = {0x1d, 0x13, 0x5a, 0x15, 0x81, 0x15};
    memcpy(m->env + 0x60, ovl, sizeof ovl);
    return m;
}

void machine_destroy(CaMachine *m) {
    if (!m) return;
    if (m->test && m->tdir) {                /* the sound requests of a test run */
        char path[1024];
        snprintf(path, sizeof path, "%s/sound.txt", m->tdir);
        FILE *f = fopen(path, "w");
        if (f) { if (m->tsnd_len) fwrite(m->tsnd, 1, m->tsnd_len, f); fclose(f); }
    }
    free(m->tsnd);
    sound_destroy(m->snd);
    mgr_destroy(m->gfx);
    free(m->covert_exe);
    free(m->script);
    free(m);
}

void machine_present(CaMachine *m) {
    u8 (*rgb)[3] = g_rgb;
    const u8 (*dac)[3] = mgr_dac(m->gfx);
    for (int i = 0; i < 256; i++)
        for (int k = 0; k < 3; k++) {
            u8 v = dac[i][k] & 0x3F;
            rgb[i][k] = (u8)((v << 2) | (v >> 4));
        }
    u8 *screen = g_screen;
    const u8 *vram = mgr_page(m->gfx, 0);
    if (!mgr_screen_enabled(m->gfx)) {
        memset(screen, 0, sizeof g_screen);
        memset(rgb[0], 0, 3);
    } else {
        u16 start = mgr_crtc_start(m->gfx);     /* CRTC start address (screen shake) */
        for (u32 i = 0; i < 64000; i++) screen[i] = vram[(u16)(i + start)];
    }
    ca_plat_present(screen, (const u8 (*)[3])rgb);
    m->frames_presented++;
    if (m->record_dir) {
        u32 h = ca_crc32(ca_crc32(0, screen, sizeof g_screen), rgb, sizeof g_rgb);
        if (m->nrecorded == 0 || h != m->last_hash) {
            char path[1024];
            snprintf(path, sizeof path, "%s/%05d.png", m->record_dir, m->nrecorded);
            ca_png_write_indexed(path, screen, 320, 200, (const u8 (*)[3])rgb, 256);
            snprintf(path, sizeof path, "%s/index.txt", m->record_dir);
            FILE *f = fopen(path, m->nrecorded ? "a" : "w");
            if (f) { fprintf(f, "%05d %.1f\n", m->nrecorded, (now_s() - m->t0) * 1000.0); fclose(f); }
            m->nrecorded++;
            m->last_hash = h;
        }
    }
    if (m->shot_dir && m->autoshot_every && m->frames_presented % m->autoshot_every == 0) {
        char path[1024];
        snprintf(path, sizeof path, "%s/auto_%06d.png", m->shot_dir, m->frames_presented);
        ca_plat_screenshot(path);
    }
}

void machine_idle(CaMachine *m) {
    if (m->test) { ca_plat_pump(); return; }
    ca_plat_pump();
    if (m->snd) sound_advance(m->snd, now_s());
    script_poll(m);
    double t = now_s();
    if (t >= m->next_present) {
        machine_present(m);
        m->next_present = t + 1.0 / CA_RETRACE_HZ;
    } else {
        ca_plat_sleep_ms(1);                 /* virtual clock: one polling step */
    }
}

bool machine_quit(CaMachine *m) { return (m->test && m->tdone) || ca_plat_quit_requested(); }

void machine_wait_retraces(CaMachine *m, int n) {
    if (n <= 0 || m->test) return;
    double period = 1.0 / CA_RETRACE_HZ;
    double t = now_s();
    /* the retrace we are in (+1e-6: on the virtual clock a wait ends exactly
     * on a retrace, and t / period may round to just below it) */
    double target = ((double)(long long)(t / period + 1e-6) + n) * period;
    machine_present(m);                  /* VRAM stays on screen while the program waits */
    while (!machine_quit(m)) {
        ca_plat_pump();
        script_poll(m);
        if (m->snd) sound_advance(m->snd, now_s());
        double left = target - now_s();
        if (left <= 0) break;
        if (ca_time_is_virtual()) {
            double ev = script_next(m);
            ca_time_advance(ev > 0 && ev < left ? ev : left);
        } else {
            SDL_Delay(1);
        }
    }
    machine_present(m);
    m->next_present = now_s() + period;
}

/* the BIOS tick count: counted from the timer interrupts when a sound
 * driver has reprogrammed the PIT, else the platform's 18.2 Hz clock */
static u32 bios_ticks(CaMachine *m) {
    if (m->snd) {
        sound_advance(m->snd, now_s());
        return sound_bios_ticks(m->snd);
    }
    return ca_ticks();
}

u32 machine_ticks(CaMachine *m) { return m->test ? ++m->tticks : bios_ticks(m); }

void machine_wait_tick_change(CaMachine *m) {
    u32 t0 = bios_ticks(m);
    while (bios_ticks(m) == t0 && !machine_quit(m)) machine_idle(m);
}

/* debugging (test mode, CAE_POLLLOG set): keyboard polls and the events the
 * programs report (machine_hook), numbered as tests/emu/dosrun.py numbers the
 * original's (DOSRUN_POLLLOG, DOSRUN_HOOKS) */
static bool poll_log(void) {
    static int on = -1;
    if (on < 0) on = getenv("CAE_POLLLOG") != NULL;
    return on;
}

void machine_hook(CaMachine *m, const char *name) {
    if (m->test && poll_log())
        fprintf(stderr, "hook %s polls %d ticks %u\n", name, m->tpolls_total, (unsigned)m->tticks);
}

bool machine_key_waiting(CaMachine *m) {
    m->tjpolls = 0;
    if (m->test) m->tpolls_total++;
    if (m->test && poll_log()) fprintf(stderr, "poll %d kbuf %d\n", m->tpolls_total, m->tnbuf);
    if (m->test) {
        if (m->tnbuf == 0 && ++m->tempty >= (m->tpolls ? m->tpolls : 2)) test_release(m, "poll");
        return m->tnbuf > 0;
    }
    machine_idle(m);
    return ca_kb_hit();
}

void machine_numlock(CaMachine *m, bool on) {
    if (!m->test) ca_kb_set_numlock(on, on);   /* test keys come by name: no keypad */
}

bool machine_key_typed(CaMachine *m) {
    m->tjpolls = 0;
    if (m->test) {
        /* kbhit(): a key already typed; with tkbhit set, the player types
         * the next one after that many calls (CODE's clock runs meanwhile) */
        if (m->tnbuf == 0 && m->tkbhit && ++m->tkbhit_polls >= m->tkbhit) test_release(m, "kbhit");
        return m->tnbuf > 0;
    }
    machine_idle(m);
    return ca_kb_hit();
}

u16 machine_key_read(CaMachine *m) {
    m->tjpolls = 0;
    if (m->test) {
        while (m->tnbuf == 0 && !m->tdone) test_release(m, "read");
        if (m->tnbuf == 0) return 0;
        u16 k = m->tbuf[0];
        memmove(m->tbuf, m->tbuf + 1, (size_t)--m->tnbuf * sizeof m->tbuf[0]);
        m->tempty = 0;
        m->tkbhit_polls = 0;
        return k;
    }
    for (;;) {
        u16 k = ca_kb_get();
        if (k || machine_quit(m)) return k;
        machine_idle(m);
    }
}

/* DOS memory as DOSBox 0.74-3 has it when COVERT.EXE starts its loop (graphics
 * "MCGA"; measured with a probe in place of FINAL.EXE): DOS, COVERT.EXE (PSP 0192)
 * and its MGRAPHIC and MISC blocks, then the sound driver's block from MCB 1580,
 * then the two pages COVERT.EXE allocates. */
#define COVERT_PSP 0x0192
#define SND_MCB    0x1580
static u16 snd_paras(char letter) {
    switch (letter) {
    case 'N': return 0x12;
    case 'I': return 0x174;
    case 'T': return 0x231;
    case 'R': return 0x470;
    default: return 0x40B;                   /* 'A' */
    }
}

/* ------------------------------------------------------------ joystick */
static void joy_state(CaMachine *m, s16 *x, s16 *y, u8 *b) {
    if (m->test) { *x = m->tjx; *y = m->tjy; *b = m->tjb; return; }
    if (!ca_joy_state(x, y, b)) { *x = *y = 0; *b = 0; }
}

u8 machine_joy_port(CaMachine *m) {
    if (m->test && ++m->tjpolls >= 4) {        /* spinning on the buttons: the next joystick key */
        u16 k = m->tpos < m->tnkeys ? m->tkeys[m->tpos] : TEST_JOY;
        if (k == TEST_IDLE || (k >= TEST_JOY && k < TEST_JOY + CA_ARRAY_LEN(g_joy_names))) test_release(m, "joy");
    }
    s16 x, y;
    u8 b;
    joy_state(m, &x, &y, &b);
    m->jlatch &= b;                         /* let go: the next press counts */
    b &= (u8)~m->jlatch;
    return (u8)(0xf0 & ~(b << 4));          /* the timers' bits have run out */
}

void machine_joy_latch(CaMachine *m) {
    s16 x, y;
    u8 b;
    joy_state(m, &x, &y, &b);
    m->jlatch |= b;
}

/* MISC.EXE 00C4: the timing loop's counts for the stick's two axes */
static void misc_counts_00c4(CaMachine *m) {
    s16 x, y;
    u8 b;
    joy_state(m, &x, &y, &b);
    m->jcount[0] = (u16)(512 + (s32)x * 480 / 32767);
    m->jcount[1] = (u16)(512 + (s32)y * 480 / 32767);
}

/* MISC.EXE 00F1: one axis, scaled by the furthest count seen on that side */
static void misc_axis_00f1(CaMachine *m, int i) {
    u16 ax = m->jcount[i];
    u8 ah;
    if (ax == m->jcentre[i]) ah = 0;
    else if (ax < m->jcentre[i]) {
        u16 dx = (u16)(m->jcentre[i] - ax);
        if (ax > m->jmin[i]) {                     /* DIV: DX:0 by the range (DX is below it) */
            u16 q = (u16)(((u32)dx << 16) / m->jrange_lo[i]);
            ah = (u8)((u16)-(u16)(q >> 1) >> 8);
        } else {
            m->jmin[i] = ax;
            m->jrange_lo[i] = dx;
            ah = 0x81;
        }
    } else {
        u16 dx = (u16)(ax - m->jcentre[i]);
        if (ax < m->jmax[i]) {
            u16 q = (u16)(((u32)dx << 16) / m->jrange_hi[i]);
            ah = (u8)((q >> 1) >> 8);
        } else {
            m->jmax[i] = ax;
            m->jrange_hi[i] = dx;
            ah = 0x7f;
        }
    }
    m->jresult[i] = ah;
}

u16 machine_misc6(CaMachine *m) {                 /* MISC#6 (0080): the centre is here */
    misc_counts_00c4(m);
    for (int i = 0; i < 2; i++) m->jcentre[i] = m->jmin[i] = m->jmax[i] = m->jcount[i];
    return m->jcount[1];
}

u16 machine_misc7(CaMachine *m) {                 /* MISC#7 (00AA): where the stick is */
    misc_counts_00c4(m);
    misc_axis_00f1(m, 0);
    misc_axis_00f1(m, 1);
    return (u16)(m->jresult[0] | m->jresult[1] << 8);
}

void machine_dos_setup(CaMachine *m, char snd) {
    CaDosMem *d = mgr_dos(m->gfx);
    dos_init(d, d->mem, d->mem_len, (u16)(SND_MCB + 1 + snd_paras(snd)), 0x9FFF);
    d->psp = COVERT_PSP;
    /* COVERT.EXE: for (i = 0; i < 3; i++) set_page(i, alloc_page(i)) */
    for (s16 i = 0; i < 3; i++) mgr_24_set_page(m->gfx, i, mgr_00_alloc_page(m->gfx, i));
}

/* ----------------------------------------------------- game controller */
/* A game controller's buttons beyond the PC joystick's two (the port's: in
 * DOS there were two) type keys, per program: where a program reads the
 * joystick, its stick and first two buttons (SOUTH, EAST) stay the
 * joystick's, and the others do what the keyboard alone did. TAC: X (by
 * place: the top face button) fires, the triggers throw a grenade near and
 * far, L1 lays a trap at Max's feet and R1 sets the traps off, Select the
 * next kind of grenade, the left stick's button sneaks, Start (or Guide)
 * pauses (Alt-P, the original's: "PAUSED" until a key). CHASE,
 * which never read the joystick: the D-pad or stick turns at the next
 * corner, the bottom button arrests face to face (else the suspect at a
 * site, F1), the left one is the other car (space), the top one the
 * autopilot (F10), the shoulders and triggers a gear down (left) and up
 * (right), Start pauses. BUG: the right button is done (Esc), Start
 * pauses. */
static void pad_profile(CaMachine *m, const char *name) {
    u16 *k = m->pad_keys;
    memset(m->pad_keys, 0, sizeof m->pad_keys);
    if (m->pad_mode == 2) {
        /* --pad classic: the PC joystick's two buttons only */
    } else if (!strcasecmp(name, "tac.exe")) {
        k[CA_PAD_NORTH] = 0x3920;                    /* space: fire */
        k[CA_PAD_L2] = 0x3f00;                       /* F5, F7: a grenade, near, far */
        k[CA_PAD_R2] = 0x4100;
        k[CA_PAD_L1] = 0x4300;                       /* F9: a trap */
        k[CA_PAD_R1] = 0x4200;                       /* F8: the traps go off */
        k[CA_PAD_BACK] = 0x4400;                     /* F10: the next kind of grenade */
        k[CA_PAD_L3] = 0x4c35;                       /* keypad 5: sneak on, off */
        k[CA_PAD_START] = k[CA_PAD_GUIDE] = 0x1900;  /* Alt-P: pause */
    } else if (!strcasecmp(name, "chase.exe")) {
        k[CA_PAD_UP] = 0x4800;                       /* the arrows: the way at the next corner */
        k[CA_PAD_DOWN] = 0x5000;
        k[CA_PAD_LEFT] = 0x4b00;
        k[CA_PAD_RIGHT] = 0x4d00;
        k[CA_PAD_SOUTH] = 0x3b00;                    /* F1: arrest, else the suspect at a site */
        k[CA_PAD_WEST] = 0x3920;                     /* space: the other car */
        k[CA_PAD_NORTH] = 0x4400;                    /* F10: autopilot */
        k[CA_PAD_L1] = k[CA_PAD_L2] = 0x0c2d;        /* -: a gear down */
        k[CA_PAD_R1] = k[CA_PAD_R2] = 0x0d3d;        /* =: a gear up */
        k[CA_PAD_START] = k[CA_PAD_GUIDE] = 0x1900;  /* Alt-P: pause */
    } else if (!strcasecmp(name, "bug.exe")) {
        k[CA_PAD_EAST] = 0x011b;                     /* Esc: done */
        k[CA_PAD_START] = k[CA_PAD_GUIDE] = 0x1900;  /* Alt-P: pause */
    }
    if (!m->test) ca_pad_set_keys(m->pad_keys);
}

bool machine_pad_smart(CaMachine *m) {
    if (m->pad_mode) return m->pad_mode == 1;
    return !m->test && ca_pad_is_controller();
}

/* What DOS (DOSBox) does when COVERT.EXE runs a program: a copy of the
 * environment, all the free memory for the program, which its C startup then
 * shrinks to what it needs (the sizes the original programs keep). */
void machine_program_start(CaMachine *m, const char *name) {
    static const struct { const char *name; u16 paras; } sizes[] = {
        {"FINAL.EXE", 0x20E8}, {"GAME.EXE", 0x2216}, {"TAC.EXE", 0x20F3},
        {"CODE.EXE", 0x137D}, {"CHASE.EXE", 0x1673}, {"BUG.EXE", 0x1A73},
    };
    pad_profile(m, name);
    CaDosMem *d = mgr_dos(m->gfx);
    d->psp = COVERT_PSP;
    u16 env = 0, psp = 0;
    if (!dos_alloc(d, 0xA, &env) || !dos_alloc(d, dos_largest(d), &psp)) { m->psp = 0; return; }
    dos_set_owner(d, env, psp);
    dos_set_owner(d, psp, psp);
    char stem[9] = {0};
    for (int i = 0; i < 8 && name[i] && name[i] != '.'; i++) stem[i] = (char)toupper((unsigned char)name[i]);
    dos_set_name(d, psp, stem);
    d->psp = m->psp = psp;
    for (size_t i = 0; i < CA_ARRAY_LEN(sizes); i++)
        if (!strcasecmp(name, sizes[i].name)) dos_resize(d, psp, sizes[i].paras, NULL);
}

void machine_program_end(CaMachine *m) {
    CaDosMem *d = mgr_dos(m->gfx);
    if (m->psp) dos_free_owner(d, m->psp);     /* DOS frees what the program had */
    d->psp = COVERT_PSP;
    m->psp = 0;
}

void machine_set_sound(CaMachine *m, char letter, bool audio, const char *wav) {
    m->env[ENV_SND] = (u8)letter;
    machine_dos_setup(m, letter);           /* COVERT.EXE loads the driver before it allocates pages */
    sound_destroy(m->snd);
    m->snd = NULL;
    if (m->test || !strchr("ARIT", letter)) return;
    const char *name = letter == 'A' ? "ASOUND.CA" : letter == 'R' ? "RSOUND.CA"
                     : letter == 'I' ? "ISOUND.CA" : "TSOUND.CA";
    size_t len;
    u8 *drv = ca_load(name, &len);
    if (!drv) return;
    m->snd = sound_create(letter, drv, len, audio, wav != NULL, now_s());
    free(drv);
    if (m->snd && wav && !sound_record_wav(m->snd, wav)) fprintf(stderr, "%s: cannot write\n", wav);
    if (m->snd) sound_call(m->snd, now_s(), 0, 0, 0, 0);    /* COVERT.EXE: init (slot 100) */
    else fprintf(stderr, "%s is not the %s driver; no sound\n", name, letter == 'A' ? "10-18-90"
                 : letter == 'R' ? "10-15-90" : letter == 'I' ? "10-12-90" : "10-09-90");
}

u16 machine_snd3(CaMachine *m, int routine, s16 a1, s16 a2, s16 a3) {
    if (m->test) {                           /* log the request; no driver runs in test mode */
        if (m->tdone) return 0;              /* the original is stopped at the last capture */
        char line[40];
        int n = snprintf(line, sizeof line, "%03d %d %d\n", m->tncap, routine, a1);
        if (m->tsnd_len + (size_t)n + 1 > m->tsnd_cap) {
            size_t cap = m->tsnd_cap ? m->tsnd_cap * 2 : 1024;
            char *p = realloc(m->tsnd, cap);
            if (!p) return 0;
            m->tsnd = p;
            m->tsnd_cap = cap;
        }
        memcpy(m->tsnd + m->tsnd_len, line, (size_t)n + 1);
        m->tsnd_len += (size_t)n;
        return 0;
    }
    if (!m->snd) return 0;
    u16 ax = sound_call(m->snd, now_s(), routine, a1, a2, a3);
    /* the PC speaker's sound 28 returns when it has played (the program
     * waits; the timer, the keyboard and the screen go on) */
    while (sound_busy(m->snd) && !machine_quit(m)) machine_idle(m);
    return ax;
}

u16 machine_snd(CaMachine *m, int routine, s16 arg) { return machine_snd3(m, routine, arg, 0, 0); }

const char *machine_program_for_state(CaMachine *m, u8 state) {
    /* COVERT.EXE 447.01: DGROUP at image offset 0x17A0, table at DS:0124 */
    if (!m->covert_exe || m->covert_len < 0x40 || state > 17) return NULL;
    size_t hdr = (size_t)rd16(m->covert_exe + 8) * 16;
    const u8 *img = m->covert_exe + hdr;
    size_t ds = 0x17A0, tab = ds + 0x124 + 2u * state;
    if (hdr + tab + 2 > m->covert_len) return NULL;
    size_t p = ds + rd16(img + tab);
    if (hdr + p >= m->covert_len) return NULL;
    return (const char *)img + p;
}
