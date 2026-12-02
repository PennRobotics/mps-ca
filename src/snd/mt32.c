/* See mt32.h. */
#include "mt32.h"
#include <stdio.h>
#include <string.h>

#ifdef CA_NO_MT32

CaMt32 *mt32_open(const char *dir, const char *game_dir, char *why, size_t whylen) {
    (void)dir;
    (void)game_dir;
    snprintf(why, whylen, "this build has no MT-32 emulator (built with MT32=0)");
    return NULL;
}
void mt32_close(CaMt32 *m) { (void)m; }
void mt32_byte(CaMt32 *m, u8 b) { (void)m; (void)b; }
void mt32_render(CaMt32 *m, s16 *out, u32 frames) { (void)m; memset(out, 0, (size_t)frames * 4); }

#else

#include "../../third_party/munt/src/c_interface/c_interface.h"
#include <dirent.h>
#include <stdlib.h>
#include <sys/stat.h>

#define RATE 48000

struct CaMt32 { mt32emu_context ctx; };

/* Munt prints its debug messages and the LCD text to stdout by default */
static mt32emu_report_handler_version handler_version(mt32emu_report_handler_i i) {
    (void)i;
    return MT32EMU_REPORT_HANDLER_VERSION_0;
}
static void quiet_debug(void *d, const char *fmt, va_list ap) { (void)d; (void)fmt; (void)ap; }
static void quiet_lcd(void *d, const char *msg) { (void)d; (void)msg; }
static const mt32emu_report_handler_i_v0 HANDLER = {
    .getVersionID = handler_version,
    .printDebug = quiet_debug,
    .showLCDMessage = quiet_lcd,
};

/* preferred machines: the game is from 1990, the MT-32's old firmware days */
static const char *const MACHINES[] = {
    "mt32_1_07", "mt32_1_06", "mt32_1_05", "mt32_1_04", "mt32_bluer",
    "mt32_2_07", "mt32_2_06", "mt32_2_04", "mt32_2_03",
    "cm32l_1_02", "cm32l_1_00", "cm32ln_1_00",
};

#define MAX_FILES 32

/* the files in dir that hold some MT-32 ROM image (full or partial) */
static int rom_files(const char *dir, char paths[MAX_FILES][1024]) {
    DIR *d = opendir(dir && dir[0] ? dir : ".");
    if (!d) return -1;
    if (!paths) { closedir(d); return 0; }
    int n = 0;
    struct dirent *e;
    while (n < MAX_FILES && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char path[1024];
        if (snprintf(path, sizeof path, "%s/%s", dir && dir[0] ? dir : ".", e->d_name) >= (int)sizeof path) continue;
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (st.st_size < 32768 || st.st_size > 1048576) continue;         /* ROM images are 32 KB .. 1 MB */
        mt32emu_rom_info info;
        if (mt32emu_identify_rom_file(&info, path, NULL) != MT32EMU_RC_OK) continue;
        if (!info.control_rom_id && !info.pcm_rom_id) continue;
        memcpy(paths[n++], path, sizeof path);
    }
    closedir(d);
    return n;
}

/* the synth with the first pair of ROMs in dir (NULL: none; *had: some ROMs
 * were there) */
static CaMt32 *open_dir(const char *dir, bool *had, char *why, size_t whylen) {
    static char paths[MAX_FILES][1024];
    int n = rom_files(dir, paths);
    *had = n > 0;
    if (n <= 0) return NULL;
    mt32emu_report_handler_i handler = {.v0 = &HANDLER};
    bool failed = false;
    for (size_t k = 0; k < CA_ARRAY_LEN(MACHINES); k++) {
        mt32emu_context ctx = mt32emu_create_context(handler, NULL);
        if (!ctx) break;
        for (int i = 0; i < n; i++) mt32emu_add_machine_rom_file(ctx, MACHINES[k], paths[i]);
        mt32emu_rom_info info;
        mt32emu_get_rom_info(ctx, &info);
        if (!info.control_rom_id || !info.pcm_rom_id) { mt32emu_free_context(ctx); continue; }
        mt32emu_set_analog_output_mode(ctx, MT32EMU_AOM_ACCURATE);          /* 48 kHz */
        mt32emu_set_stereo_output_samplerate(ctx, RATE);
        mt32emu_set_midi_event_queue_size(ctx, 8192);
        if (mt32emu_open_synth(ctx) != MT32EMU_RC_OK) {     /* e.g. half of a chip pair: try the next model */
            if (!failed)
                snprintf(why, whylen, "the MT-32 emulator does not start with %s and %s in %s "
                         "(both halves of a split ROM are needed)",
                         info.control_rom_description, info.pcm_rom_description, dir);
            failed = true;
            mt32emu_free_context(ctx);
            continue;
        }
        CaMt32 *m = calloc(1, sizeof *m);
        if (!m) { mt32emu_free_context(ctx); return NULL; }
        m->ctx = ctx;
        snprintf(why, whylen, "%s, %s (in %s)", info.control_rom_description, info.pcm_rom_description, dir);
        return m;
    }
    if (!failed)
        snprintf(why, whylen, "the ROMs in %s are not a control ROM and a PCM ROM of one model", dir);
    return NULL;
}

/* $VAR/sub, or $HOME/fallback/sub */
static void xdg(char *out, size_t len, const char *var, const char *fallback, const char *sub) {
    const char *v = getenv(var), *home = getenv("HOME");
    if (v && v[0]) snprintf(out, len, "%s/%s", v, sub);
    else if (home && home[0]) snprintf(out, len, "%s/%s/%s", home, fallback, sub);
    else out[0] = 0;
}

CaMt32 *mt32_open(const char *dir, const char *game_dir, char *why, size_t whylen) {
    if (dir && dir[0]) {
        bool had;
        CaMt32 *m = open_dir(dir, &had, why, whylen);
        if (!m && !had) {
            if (rom_files(dir, NULL) < 0) snprintf(why, whylen, "cannot read the folder %s", dir);
            else snprintf(why, whylen, "no MT-32 ROMs in %s (a control and a PCM ROM, such as "
                          "MT32_CONTROL.ROM and MT32_PCM.ROM)", dir);
        }
        return m;
    }
    /* the game folder, then where DOSBox Staging looks */
    static char dirs[7][1024];
    const char *g = game_dir && game_dir[0] ? game_dir : ".";
    snprintf(dirs[0], sizeof dirs[0], "%.1000s", g);
    snprintf(dirs[1], sizeof dirs[1], "%.1000s/mt32-roms", g);
    xdg(dirs[2], sizeof dirs[2], "XDG_DATA_HOME", ".local/share", "dosbox/mt32-roms");
    xdg(dirs[3], sizeof dirs[3], "XDG_DATA_HOME", ".local/share", "mt32-rom-data");
    snprintf(dirs[4], sizeof dirs[4], "/usr/local/share/mt32-rom-data");
    snprintf(dirs[5], sizeof dirs[5], "/usr/share/mt32-rom-data");
    xdg(dirs[6], sizeof dirs[6], "XDG_CONFIG_HOME", ".config", "dosbox/mt32-roms");
    bool any = false;
    for (int i = 0; i < 7; i++) {
        if (!dirs[i][0]) continue;
        bool had;
        CaMt32 *m = open_dir(dirs[i], &had, why, whylen);
        if (m) return m;
        any |= had;
        if (had) return NULL;                 /* ROMs there, but no pair: say so */
    }
    if (!any)
        snprintf(why, whylen, "no MT-32 ROMs in the game folder or where DOSBox Staging keeps them "
                 "(a control and a PCM ROM, such as MT32_CONTROL.ROM and MT32_PCM.ROM; "
                 "--mt32-roms DIR says where they are)");
    return NULL;
}

void mt32_close(CaMt32 *m) {
    if (!m) return;
    mt32emu_close_synth(m->ctx);
    mt32emu_free_context(m->ctx);
    free(m);
}

void mt32_byte(CaMt32 *m, u8 b) { mt32emu_parse_stream(m->ctx, &b, 1); }

void mt32_render(CaMt32 *m, s16 *out, u32 frames) { mt32emu_render_bit16s(m->ctx, out, frames); }

#endif
