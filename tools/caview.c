/* caview: SDL2 viewer for Covert Action assets, built on the engine's
 * platform layer and format code. Reads everything from the game folder.
 *
 *   caview <gamedir> [--scale N] [--fullscreen] [--no-aspect]
 *                    [--adlib-timing] [--mode images|anims|fonts|text]
 *                    [--item NAME] [--reg N=V]... [--shot FILE --after TICKS]
 */
#define _DEFAULT_SOURCE
#include "../src/core/fileio.h"
#include "../src/core/video.h"
#include "../src/formats/cat.h"
#include "../src/formats/driver.h"
#include "../src/formats/font.h"
#include "../src/formats/pan.h"
#include "../src/formats/pic.h"
#include "../src/formats/strtab.h"
#include "../src/platform/platform.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { M_IMAGES, M_ANIMS, M_FONTS, M_TEXT, M_COUNT };
static const char *mode_names[M_COUNT] = {"Images", "Animations", "Fonts", "Text"};

typedef struct { char name[64]; char cat[16]; int cat_index; } ImgItem;
typedef struct { char names[64]; } AnimItem;

static ImgItem *g_imgs; static int g_nimgs;
static AnimItem *g_anims; static int g_nanims;
static CaFonts g_fonts;
static const char *g_tab_files[4] = {"TEXT.DTA", "PROSE.DTA", "CLUES.TXT", "PLOT.TXT"};
static CaStrTab g_tabs[4];

static u8 g_page[CA_SCREEN_W * CA_SCREEN_H];
static CaPalette g_pal;
static u8 g_rgb[256][3];
static int g_mode, g_item[M_COUNT], g_table;
static bool g_driver_palette;            /* show images with the driver's raw table */
static int g_regs[CA_PAN_REGS]; static bool g_reg_set[CA_PAN_REGS];

/* animation state */
static CaPan g_pan[2];
static CaPanPlayer g_pl[2];
static int g_npan, g_cur;
static bool g_paused, g_anim_loaded;
static u32 g_next_tick;

static int cmp_str(const void *a, const void *b) { return strcasecmp(a, b); }
static bool has_ext(const char *n, const char *e) {
    size_t a = strlen(n), b = strlen(e);
    return a > b && !strcasecmp(n + a - b, e);
}

static void scan_assets(void) {
    DIR *d = opendir(ca_game_dir());
    struct dirent *e;
    char pics[128][64], cats[16][64], pans[64][64];
    int np = 0, nc = 0, nn = 0;
    while ((e = readdir(d)) != NULL) {
        if (has_ext(e->d_name, ".PIC") && np < 128) snprintf(pics[np++], 64, "%.63s", e->d_name);
        else if (has_ext(e->d_name, ".CAT") && nc < 16) snprintf(cats[nc++], 64, "%.63s", e->d_name);
        else if (has_ext(e->d_name, ".PAN") && nn < 64) snprintf(pans[nn++], 64, "%.63s", e->d_name);
    }
    closedir(d);
    qsort(pics, np, 64, cmp_str);
    qsort(cats, nc, 64, cmp_str);
    qsort(pans, nn, 64, cmp_str);
    g_imgs = calloc(np + 512, sizeof *g_imgs);
    for (int i = 0; i < np; i++) snprintf(g_imgs[g_nimgs++].name, 64, "%.63s", pics[i]);
    for (int c = 0; c < nc; c++) {
        CaCat cat;
        if (!ca_cat_open(cats[c], &cat)) continue;
        for (int i = 0; i < cat.count && g_nimgs < np + 512; i++) {
            ImgItem *it = &g_imgs[g_nimgs++];
            snprintf(it->name, 64, "%s", cat.entries[i].name);
            snprintf(it->cat, 16, "%.15s", cats[c]);
            it->cat_index = i;
        }
        ca_cat_close(&cat);
    }
    g_anims = calloc(nn + 1, sizeof *g_anims);
    bool have_title = false, have_credits = false;
    for (int i = 0; i < nn; i++) {
        if (!strcasecmp(pans[i], "TITLE2.PAN")) have_title = true;
        if (!strcasecmp(pans[i], "CREDITS.PAN")) have_credits = true;
    }
    if (have_title && have_credits) snprintf(g_anims[g_nanims++].names, 64, "TITLE2.PAN+CREDITS.PAN");
    for (int i = 0; i < nn; i++) snprintf(g_anims[g_nanims++].names, 64, "%.63s", pans[i]);
    ca_fonts_load(&g_fonts);
    for (int i = 0; i < 4; i++) ca_strtab_load(g_tab_files[i], &g_tabs[i]);
}

static void set_palette_block(const u8 *pal16) {
    u8 blk[17];
    if (pal16) { memcpy(blk, pal16, 16); blk[16] = 0; }
    else ca_palette_default_block(blk);
    ca_palette_apply_block(&g_pal, blk);
    ca_palette_rgb8(&g_pal, g_rgb);
}

/* ------------------------------------------------------------- drawing */

static void blit(const CaImage *im, int x, int y) {
    for (int py = 0; py < im->h; py++)
        for (int px = 0; px < im->w; px++) {
            int tx = x + px, ty = y + py;
            if (tx >= 0 && tx < CA_SCREEN_W && ty >= 0 && ty < CA_SCREEN_H)
                g_page[ty * CA_SCREEN_W + tx] = im->pixels[py * im->w + px];
        }
}

static int draw_wrapped(const CaFont *f, int x, int y, int maxw, const char *s, u8 col) {
    char word[256];
    int cx = x, line_h = f->height + f->vpad;
    while (*s && y < CA_SCREEN_H) {
        if (*s == '\r') { s++; continue; }
        if (*s == '\n') { cx = x; y += line_h; s++; continue; }
        if (*s == ' ') { cx += ca_font_text_width(f, " "); s++; continue; }
        int n = 0;
        while (s[n] && s[n] != ' ' && s[n] != '\r' && s[n] != '\n' && n < 255) n++;
        memcpy(word, s, n);
        word[n] = 0;
        int w = ca_font_text_width(f, word);
        if (cx + w > x + maxw && cx > x) { cx = x; y += line_h; }
        ca_font_draw(f, g_page, CA_SCREEN_W, CA_SCREEN_H, cx, y, word, col);
        cx += w;
        s += n;
    }
    return y + line_h;
}

static char g_title[256];

static void render_image(void) {
    memset(g_page, 0, sizeof g_page);
    if (!g_nimgs) { snprintf(g_title, sizeof g_title, "no images found"); return; }
    ImgItem *it = &g_imgs[g_item[M_IMAGES]];
    CaImage im;
    bool ok;
    if (it->cat[0]) {
        CaCat cat;
        ok = ca_cat_open(it->cat, &cat) && ca_cat_image(&cat, it->cat_index, &im);
        ca_cat_close(&cat);
    } else {
        ok = ca_pic_load(it->name, &im);
    }
    if (g_driver_palette) { CaVgaDriver drv; ca_vga_driver_load(&drv); ca_palette_init(&g_pal, &drv); ca_palette_rgb8(&g_pal, g_rgb); }
    else set_palette_block(NULL);
    if (!ok) { snprintf(g_title, sizeof g_title, "%s: %s", it->name, ca_last_error()); return; }
    blit(&im, (CA_SCREEN_W - im.w) / 2, (CA_SCREEN_H - im.h) / 2);
    snprintf(g_title, sizeof g_title, "Images %d/%d: %s%s%s  %dx%d fmt 0x%02X  palette: %s",
             g_item[M_IMAGES] + 1, g_nimgs, it->cat, it->cat[0] ? "/" : "", it->name, im.w, im.h,
             im.format, g_driver_palette ? "driver table" : "game (5=black)");
    ca_image_free(&im);
}

static void unload_anim(void) {
    for (int i = 0; i < g_npan; i++) { ca_pan_player_free(&g_pl[i]); ca_pan_free(&g_pan[i]); }
    g_npan = 0;
    g_anim_loaded = false;
}

static bool start_player(int i) {
    if (!ca_pan_player_init(&g_pl[i], &g_pan[i], i ? &g_pl[i - 1] : NULL)) return false;
    for (int r = 0; r < CA_PAN_REGS; r++) if (g_reg_set[r]) g_pl[i].regs[r] = (s16)g_regs[r];
    g_cur = i;
    g_next_tick = ca_ticks();
    return true;
}

static void load_anim(void) {
    unload_anim();
    if (!g_nanims) return;
    char names[64];
    snprintf(names, sizeof names, "%s", g_anims[g_item[M_ANIMS]].names);
    for (char *t = strtok(names, "+"); t && g_npan < 2; t = strtok(NULL, "+")) {
        if (!ca_pan_load(t, &g_pan[g_npan])) { fprintf(stderr, "%s: %s\n", t, ca_last_error()); unload_anim(); return; }
        g_npan++;
    }
    g_anim_loaded = start_player(0);
}

static void step_anim(void) {
    CaPanPlayer *p = &g_pl[g_cur];
    if (!ca_pan_player_frame(p) && g_cur + 1 < g_npan) {
        start_player(g_cur + 1);
        ca_pan_player_frame(&g_pl[g_cur]);
    }
}

static void render_anim(void) {
    memset(g_page, 0, sizeof g_page);
    if (!g_anim_loaded) { snprintf(g_title, sizeof g_title, "Animations: failed to load"); return; }
    CaPanPlayer *p = &g_pl[g_cur];
    int ox = p->w < CA_SCREEN_W ? (CA_SCREEN_W - p->w) / 2 : 0;
    for (int y = 0; y < p->h && y < CA_SCREEN_H; y++)
        memcpy(g_page + y * CA_SCREEN_W + ox, p->frame + y * p->w, (size_t)p->w);
    set_palette_block(p->palette16);
    snprintf(g_title, sizeof g_title, "Animations %d/%d: %s  frame %d%s%s  %.2f Hz ticks%s%s",
             g_item[M_ANIMS] + 1, g_nanims, g_anims[g_item[M_ANIMS]].names, p->frame_no,
             p->ended && g_cur + 1 >= g_npan ? " (ended)" : "", g_paused ? " [paused]" : "",
             ca_timer_rate(), p->warn[0] ? "  warning: " : "", p->warn);
}

static void render_fonts(void) {
    memset(g_page, 0, sizeof g_page);
    set_palette_block(NULL);
    if (!g_fonts.count) { snprintf(g_title, sizeof g_title, "FONTS.CV: %s", ca_last_error()); return; }
    int fi = g_item[M_FONTS];
    const CaFont *f = &g_fonts.font[fi];
    char line[128];
    snprintf(line, sizeof line, "Font %d: chars %d-%d, %d px high", fi, f->first, f->last, f->height);
    ca_font_draw(&g_fonts.font[0], g_page, CA_SCREEN_W, CA_SCREEN_H, 4, 4, line, 14);
    int y = 20;
    for (int c = f->first; c <= f->last; c += 16) {
        char row[17];
        int n = 0;
        for (int k = 0; k < 16 && c + k <= f->last; k++) row[n++] = (char)(c + k);
        row[n] = 0;
        int x = 8;
        for (int k = 0; k < n; k++) {
            char one[2] = {row[k], 0};
            ca_font_draw(f, g_page, CA_SCREEN_W, CA_SCREEN_H, x, y, one, 15);
            x += 18;
        }
        y += f->height + 6;
    }
    draw_wrapped(f, 8, y + 6, 304, "Sphinx of black quartz, judge my vow. 0123456789", 11);
    snprintf(g_title, sizeof g_title, "Fonts %d/%d", fi + 1, g_fonts.count);
}

static void render_text(void) {
    memset(g_page, 0, sizeof g_page);
    set_palette_block(NULL);
    CaStrTab *t = &g_tabs[g_table];
    if (!t->count) { snprintf(g_title, sizeof g_title, "%s: not loaded", g_tab_files[g_table]); return; }
    if (g_item[M_TEXT] >= t->count) g_item[M_TEXT] = t->count - 1;
    const CaString *s = &t->items[g_item[M_TEXT]];
    char head[96];
    snprintf(head, sizeof head, "%s  *%s", g_tab_files[g_table], s->key);
    const CaFont *f = &g_fonts.font[0];
    if (!g_fonts.count) return;
    ca_font_draw(f, g_page, CA_SCREEN_W, CA_SCREEN_H, 4, 4, head, 14);
    draw_wrapped(f, 4, 20, 312, s->text ? s->text : "", 15);
    snprintf(g_title, sizeof g_title, "Text: %s entry %d/%d *%s  (PgUp/PgDn: table)",
             g_tab_files[g_table], g_item[M_TEXT] + 1, t->count, s->key);
}

static int mode_count(int m) {
    switch (m) {
    case M_IMAGES: return g_nimgs;
    case M_ANIMS: return g_nanims;
    case M_FONTS: return g_fonts.count;
    default: return g_tabs[g_table].count;
    }
}

static void render(void) {
    switch (g_mode) {
    case M_IMAGES: render_image(); break;
    case M_ANIMS: render_anim(); break;
    case M_FONTS: render_fonts(); break;
    default: render_text(); break;
    }
    char full[300];
    snprintf(full, sizeof full, "caview [%s] %s", mode_names[g_mode], g_title);
    ca_plat_set_title(full);
}

static void select_item(int m, int i) {
    int n = mode_count(m);
    if (n <= 0) return;
    if (i < 0) i = n - 1;
    if (i >= n) i = 0;
    g_item[m] = i;
    if (m == M_ANIMS) load_anim();
}

static void usage(void) {
    fprintf(stderr,
        "usage: caview <gamedir> [--scale N] [--fullscreen] [--no-aspect] [--adlib-timing]\n"
        "              [--mode images|anims|fonts|text] [--item NAME] [--reg N=V]...\n"
        "              [--shot FILE --after TICKS]\n"
        "keys: Tab/1-4 mode  Left/Right item  Home/End  PgUp/PgDn (text table / jump 10)\n"
        "      Space pause  . step  R restart  T timer rate  P image palette  F12 screenshot  Esc quit\n");
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    if (!ca_set_game_dir(argv[1])) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    CaPlatConfig cfg = {3, false, true, false, false};
    const char *want_item = NULL, *shot = NULL;
    long shot_after = -1;
    double rate = CA_TICK_HZ_BIOS;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--scale") && i + 1 < argc) cfg.scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fullscreen")) cfg.fullscreen = true;
        else if (!strcmp(argv[i], "--no-aspect")) cfg.aspect = false;
        else if (!strcmp(argv[i], "--adlib-timing")) rate = CA_TICK_HZ_ADLIB;
        else if (!strcmp(argv[i], "--item") && i + 1 < argc) want_item = argv[++i];
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--after") && i + 1 < argc) shot_after = atol(argv[++i]);
        else if (!strcmp(argv[i], "--reg") && i + 1 < argc) {
            int r, v;
            if (sscanf(argv[++i], "%d=%d", &r, &v) == 2 && r >= 0 && r < CA_PAN_REGS) { g_regs[r] = v; g_reg_set[r] = true; }
        } else if (!strcmp(argv[i], "--mode") && i + 1 < argc) {
            const char *m = argv[++i];
            g_mode = !strcmp(m, "anims") ? M_ANIMS : !strcmp(m, "fonts") ? M_FONTS : !strcmp(m, "text") ? M_TEXT : M_IMAGES;
        } else { usage(); return 2; }
    }
    CaVgaDriver drv;
    if (!ca_vga_driver_load(&drv)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    ca_palette_init(&g_pal, &drv);
    scan_assets();
    if (!ca_plat_init("caview", &cfg)) return 1;
    ca_timer_set_rate(rate);
    if (want_item) {
        for (int i = 0; i < g_nimgs; i++) if (!strcasecmp(g_imgs[i].name, want_item)) { g_mode = M_IMAGES; g_item[M_IMAGES] = i; }
        for (int i = 0; i < g_nanims; i++) if (!strcasecmp(g_anims[i].names, want_item)) { g_mode = M_ANIMS; g_item[M_ANIMS] = i; }
    }
    if (g_nanims) load_anim();
    u32 start = ca_ticks();
    bool dirty = true;
    while (ca_plat_pump()) {
        u16 k;
        while ((k = ca_kb_get()) != 0) {
            u8 sc = k >> 8, ch = k & 0xFF;
            dirty = true;
            if (sc == CA_SC_ESC || ch == 'q' || ch == 'Q') goto done;
            else if (sc == 0x0F) g_mode = (g_mode + (ch ? 1 : M_COUNT - 1)) % M_COUNT;
            else if (ch >= '1' && ch <= '4') g_mode = ch - '1';
            else if (sc == CA_SC_RIGHT) select_item(g_mode, g_item[g_mode] + 1);
            else if (sc == CA_SC_LEFT) select_item(g_mode, g_item[g_mode] - 1);
            else if (sc == CA_SC_HOME) select_item(g_mode, 0);
            else if (sc == CA_SC_END) select_item(g_mode, mode_count(g_mode) - 1);
            else if (sc == CA_SC_PGDN || sc == CA_SC_PGUP) {
                int dir = sc == CA_SC_PGDN ? 1 : -1;
                if (g_mode == M_TEXT) { g_table = (g_table + 4 + dir) % 4; g_item[M_TEXT] = 0; }
                else {
                    int n = mode_count(g_mode), i = g_item[g_mode] + 10 * dir;
                    select_item(g_mode, i < 0 ? 0 : i >= n ? n - 1 : i);
                }
            }
            else if (ch == ' ') g_paused = !g_paused;
            else if (ch == '.' && g_mode == M_ANIMS && g_anim_loaded) { g_paused = true; step_anim(); }
            else if ((ch == 'r' || ch == 'R') && g_mode == M_ANIMS) load_anim();
            else if (ch == 't' || ch == 'T')
                ca_timer_set_rate(ca_timer_rate() == CA_TICK_HZ_BIOS ? CA_TICK_HZ_ADLIB : CA_TICK_HZ_BIOS);
            else if (ch == 'p' || ch == 'P') g_driver_palette = !g_driver_palette;
            else if (sc == CA_SC_F12) {
                static int n;
                char path[64];
                snprintf(path, sizeof path, "caview_%03d.png", n++);
                if (ca_plat_screenshot(path)) fprintf(stderr, "saved %s\n", path);
            }
        }
        if (g_mode == M_ANIMS && g_anim_loaded && !g_paused) {
            u32 now = ca_ticks();
            if ((s32)(now - g_next_tick) >= 0) {
                step_anim();
                int delay = g_pan[g_cur].frame_delay > 0 ? g_pan[g_cur].frame_delay : 1;
                g_next_tick = now + (u32)delay;   /* game: target = now + delay */
                dirty = true;
            }
        }
        if (dirty) { render(); ca_plat_present(g_page, (const u8 (*)[3])g_rgb); dirty = false; }
        if (shot && shot_after >= 0 && ca_ticks() - start >= (u32)shot_after) {
            ca_plat_screenshot(shot);
            break;
        }
        ca_plat_sleep_ms(2);
    }
done:
    unload_anim();
    ca_plat_shutdown();
    return 0;
}
