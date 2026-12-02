#include "sound.h"
#include "asound.h"
#include "rsound.h"
#include "isound.h"
#include "tsound.h"
#include "pcspeaker.h"
#include "sn76496.h"
#include "mt32.h"
#include "../core/fileio.h"
#include "../platform/platform.h"
#include "../../third_party/nuked-opl3/opl3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 48000
#define PIT_HZ 1193182u
#define LATENCY (RATE / 25)               /* 40 ms of audio kept queued */
#define MAX_QUEUED (RATE / 4)             /* beyond this the clock ran ahead: drop */

struct CaSound {
    CaAsound *adlib;                      /* 'A': ASOUND.CA and an OPL2 */
    opl3_chip opl;
    CaRsound *roland;                     /* 'R': RSOUND.CA, an MPU-401 and an MT-32 */
    CaMt32 *mt32;                         /* NULL: no ROMs (silent) or not rendering */
    bool uart;                            /* the MPU-401 passes data bytes on as MIDI */
    CaIsound *speaker;                    /* 'I': ISOUND.CA and the PC speaker */
    CaPcSpeaker spk;
    CaTsound *tandy;                      /* 'T': TSOUND.CA and the Tandy sound chip */
    CaSn76496 psg;
    double dc_in[2], dc_out[2];           /* the card's output coupling (a DC blocker) */
    double lp;                            /* the PC speaker's low-pass */
    bool audio;
    double t0;
    u64 clk_next;                         /* PIT input clock of the next IRQ 0 */
    u64 clk_done;
    u64 frames;                           /* audio frames rendered so far */
    u32 bios;                             /* BIOS INT 8 runs */
    int nbuf;
    s16 buf[2 * 2048];
    FILE *wav;
    u32 wav_frames;
};

static char g_rom_dir[1024];
void sound_set_mt32_roms(const char *dir) { snprintf(g_rom_dir, sizeof g_rom_dir, "%s", dir ? dir : ""); }

/* the driver, whichever it is */
static bool drv_irq(CaSound *s) {
    if (s->adlib) return asound_irq(s->adlib);
    if (s->roland) return rsound_irq(s->roland);
    if (s->speaker) return isound_irq(s->speaker);
    return tsound_irq(s->tandy);
}
static u16 drv_pit(const CaSound *s) {
    if (s->adlib) return asound_pit_divisor(s->adlib);
    if (s->roland) return rsound_pit_divisor(s->roland);
    if (s->speaker) return isound_pit_divisor(s->speaker);
    return tsound_pit_divisor(s->tandy);
}
static bool drv_hooked(const CaSound *s) {
    if (s->adlib) return asound_handler_installed(s->adlib);
    if (s->roland) return rsound_handler_installed(s->roland);
    if (s->speaker) return isound_handler_installed(s->speaker);
    return tsound_handler_installed(s->tandy);
}
static u16 drv_call(CaSound *s, int routine, s16 a1, s16 a2, s16 a3) {
    if (s->adlib) return asound_call(s->adlib, routine, a1, a2, a3);
    if (s->roland) return rsound_call(s->roland, routine, a1, a2, a3);
    if (s->speaker) return isound_call(s->speaker, routine, a1, a2, a3);
    return tsound_call(s->tandy, routine, a1, a2, a3);
}

static void put32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void wav_header(CaSound *s) {
    u8 h[44] = "RIFF....WAVEfmt \x10\0\0\0\x01\0\x02\0........\x04\0\x10\0data....";
    put32(h + 4, 36 + s->wav_frames * 4);
    put32(h + 24, RATE);
    put32(h + 28, RATE * 4);
    put32(h + 40, s->wav_frames * 4);
    fseek(s->wav, 0, SEEK_SET);
    fwrite(h, 1, 44, s->wav);
    fseek(s->wav, 0, SEEK_END);
}
bool sound_record_wav(CaSound *s, const char *path) {
    s->wav = fopen(path, "wb");
    if (!s->wav) return false;
    wav_header(s);
    return true;
}

static void opl_write(void *ctx, u8 reg, u8 val) {
    CaSound *s = ctx;
    OPL3_WriteReg(&s->opl, reg, val);
}

static void flush(CaSound *s) {
    if (!s->nbuf) return;
    if (s->wav) {
        fwrite(s->buf, 4, (size_t)s->nbuf, s->wav);          /* little-endian hosts */
        s->wav_frames += (u32)s->nbuf;
    }
    if (!s->audio) { s->nbuf = 0; return; }
    int queued = ca_audio_queued();
    if (queued == 0) {                    /* ran dry (a stall): restore the cushion */
        static const s16 silence[2 * 512];
        for (int n = 0; n < LATENCY; n += 512) ca_audio_queue(silence, 512);
    }
    if (queued < MAX_QUEUED) ca_audio_queue(s->buf, s->nbuf);
    s->nbuf = 0;
}

static void speaker_write(void *ctx, u16 port, u8 val) { pcspk_write(&((CaSound *)ctx)->spk, port, val); }
static void psg_write(void *ctx, u8 val) { sn_write(&((CaSound *)ctx)->psg, val); }

static void mpu_write(void *ctx, int port, u8 val) {
    CaSound *s = ctx;
    if (port == 1) {                      /* commands: reset leaves UART mode, 3Fh enters it */
        if (val == 0xff) s->uart = false;
        else if (val == 0x3f) s->uart = true;
        return;
    }
    if (s->uart && s->mt32) mt32_byte(s->mt32, val);
}

/* the card's output up to PIT clock clk */
static void render_to(CaSound *s, u64 clk) {
    u64 target = clk * RATE / PIT_HZ;
    if (!s->audio && !s->wav) { s->frames = target; return; }
    while (s->frames < target) {
        s16 *f = &s->buf[2 * s->nbuf];
        if (s->roland) {                  /* the MT-32 renders in blocks */
            u64 n = target - s->frames;
            if (n > (u64)(2048 - s->nbuf)) n = (u64)(2048 - s->nbuf);
            if (s->mt32) mt32_render(s->mt32, f, (u32)n);
            else memset(f, 0, (size_t)n * 4);
            s->frames += n;
            s->nbuf += (int)n;
            if (s->nbuf == 2048) flush(s);
            continue;
        }
        /* the PC speaker and the Tandy chip at the levels DOSBox plays them
         * at (relative to its AdLib); the speaker's cone rounds its edges
         * (a low-pass at about 6 kHz) */
        double mono = 0;
        if (s->speaker) {
            double x = 10000.0 * pcspk_level(&s->spk, (double)PIT_HZ / RATE);
            s->lp += 0.55 * (x - s->lp);
            mono = s->lp;
        } else if (s->tandy) mono = 8300.0 * sn_level(&s->psg, SN_CLOCK / 16.0 / RATE);
        else OPL3_GenerateResampled(&s->opl, f);
        for (int c = 0; c < 2; c++) {
            /* x2: the level DOSBox plays an AdLib at. Then the card's output
             * capacitor: a high-pass at about 5 Hz. The chip itself can sit
             * at a constant level - after the drivers' "stop everything",
             * which zeroes every register, a voice is left with a frequency
             * of 0 at full volume - which a real card never passes on; here
             * it would click whenever the audio stream hiccups. The PC
             * speaker and the Tandy chip put out one level (0 or positive):
             * the same high-pass centres it. */
            double x = s->adlib ? 2.0 * f[c] : mono;
            double y = x - s->dc_in[c] + 0.99935 * s->dc_out[c];
            s->dc_in[c] = x;
            s->dc_out[c] = y;
            s32 v = (s32)(y >= 0 ? y + 0.5 : y - 0.5);
            f[c] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        s->frames++;
        if (++s->nbuf == 2048) flush(s);
    }
}

static u64 clock_at(const CaSound *s, double now) {
    double t = now - s->t0;
    return t > 0 ? (u64)(t * PIT_HZ) : 0;
}

void sound_advance(CaSound *s, double now) {
    u64 clk = clock_at(s, now);
    if (clk <= s->clk_done) return;
    while (s->clk_next <= clk) {
        render_to(s, s->clk_next);
        if (drv_irq(s)) s->bios++;
        u16 div = drv_pit(s);
        s->clk_next += div ? div : 65536;
    }
    render_to(s, clk);
    flush(s);
    s->clk_done = clk;
}

u16 sound_call(CaSound *s, double now, int routine, s16 a1, s16 a2, s16 a3) {
    sound_advance(s, now);
    u16 div = drv_pit(s);
    u16 ax = drv_call(s, routine, a1, a2, a3);
    if (drv_pit(s) != div) {                     /* reprogrammed: the new count starts now */
        u16 d = drv_pit(s);
        s->clk_next = s->clk_done + (d ? d : 65536);
    }
    return ax;
}

u32 sound_bios_ticks(const CaSound *s) { return s->bios; }
bool sound_busy(const CaSound *s) { return s->speaker && isound_waiting(s->speaker); }

double sound_tick_hz(const CaSound *s) {
    u16 d = drv_pit(s);
    if (!drv_hooked(s)) return PIT_HZ / 65536.0;
    return d == 0x4c90 ? PIT_HZ / (double)d / 3.0 : PIT_HZ / (double)d / 16.0;
}

CaSound *sound_create(char letter, const u8 *file, size_t len, bool audio, bool wav, double now) {
    if (letter != 'A' && letter != 'R' && letter != 'I' && letter != 'T') return NULL;
    CaSound *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    if (letter == 'I') {
        s->speaker = isound_create(file, len);
        if (!s->speaker) { free(s); return NULL; }
        pcspk_reset(&s->spk);
        isound_set_writer(s->speaker, speaker_write, s);
    } else if (letter == 'T') {
        s->tandy = tsound_create(file, len);
        if (!s->tandy) { free(s); return NULL; }
        sn_reset(&s->psg);
        tsound_set_writer(s->tandy, psg_write, s);
    } else if (letter == 'A') {
        s->adlib = asound_create(file, len);
        if (!s->adlib) { free(s); return NULL; }
        OPL3_Reset(&s->opl, RATE);
        asound_set_writer(s->adlib, opl_write, s);
    } else {
        s->roland = rsound_create(file, len);
        if (!s->roland) { free(s); return NULL; }
        rsound_set_writer(s->roland, mpu_write, s);
        if (audio || wav) {               /* the synth only when its output goes somewhere */
            char why[1400];
            s->mt32 = mt32_open(g_rom_dir, ca_game_dir(), why, sizeof why);
            if (s->mt32) fprintf(stderr, "Roland MT-32: %s\n", why);
            else fprintf(stderr, "Roland MT-32: %s; playing without sound\n", why);
        }
    }
    s->t0 = now;
    s->clk_next = 65536;
    s->audio = audio && ca_audio_open(RATE);
    return s;
}

void sound_destroy(CaSound *s) {
    if (!s) return;
    if (s->wav) { flush(s); wav_header(s); fclose(s->wav); }
    if (s->audio) ca_audio_close();
    asound_destroy(s->adlib);
    rsound_destroy(s->roland);
    isound_destroy(s->speaker);
    tsound_destroy(s->tandy);
    mt32_close(s->mt32);
    free(s);
}
