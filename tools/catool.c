/* catool: command-line inspection/export of Covert Action game data.
 * Every asset is read from the game directory given on the command line. */
#include "../src/core/fileio.h"
#include "../src/core/png.h"
#include "../src/core/video.h"
#include "../src/formats/pic.h"
#include "../src/formats/driver.h"
#include "../src/formats/cat.h"
#include "../src/formats/font.h"
#include "../src/formats/pan.h"
#include "../src/formats/strtab.h"
#include "../src/formats/exepack.h"
#include "../src/core/crc32.h"
#include "../src/core/version.h"
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static CaPalette g_pal;
static u8 g_rgb[256][3];

static int usage(void) {
    fprintf(stderr,
        "usage: catool <gamedir> <command> [args]\n"
        "  pic <NAME.PIC> <out.png>        decode a PIC with the in-game palette\n"
        "  picraw <NAME.PIC> <out.png>     decode with the driver's unmodified table\n"
        "  cat <NAME.CAT>                  list a CAT archive\n"
        "  catpic <NAME.CAT> <entry> <out.png>\n"
        "  export <outdir>                 decode every PIC and CAT image to PNG\n"
        "  fonts                           list fonts in FONTS.CV\n"
        "  text <font#> <colour> <text> <out.png>  render a string on colour 5\n"
        "  pan <NAME.PAN>                  header + program listing\n"
        "  panframes <A.PAN[+B.PAN...]> <outdir> [frames] [reg=val...]  render frames to PNG\n"
        "  strings <FILE> [key]            list a text table (TEXT.DTA, PROSE.DTA, CLUES.TXT, PLOT.TXT)\n"
        "  info                            identify the release (file sizes/CRCs)\n"
        "  unexe <NAME.EXE> <out.exe>      write an EXEPACK-free copy for disassemblers\n"
        "  selftest                        check decoders against values captured from the original\n");
    return 2;
}

static bool setup_palette(bool game_block) {
    CaVgaDriver drv;
    if (!ca_vga_driver_load(&drv)) return false;
    ca_palette_init(&g_pal, &drv);
    if (game_block) {
        u8 blk[17];
        ca_palette_default_block(blk);
        ca_palette_apply_block(&g_pal, blk);
    }
    ca_palette_rgb8(&g_pal, g_rgb);
    return true;
}

static int cmd_pic(int argc, char **argv, bool game_block) {
    if (argc < 2) return usage();
    if (!setup_palette(game_block)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    CaImage img;
    if (!ca_pic_load(argv[0], &img)) { fprintf(stderr, "%s: %s\n", argv[0], ca_last_error()); return 1; }
    bool ok = ca_png_write_indexed(argv[1], img.pixels, img.w, img.h, (const u8 (*)[3])g_rgb, 256);
    printf("%s: %dx%d format 0x%02X -> %s\n", argv[0], img.w, img.h, img.format, argv[1]);
    ca_image_free(&img);
    return ok ? 0 : 1;
}

static int cmd_cat(int argc, char **argv) {
    if (argc < 1) return usage();
    CaCat cat;
    if (!ca_cat_open(argv[0], &cat)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    printf("%s: %d entries\n", argv[0], cat.count);
    for (int i = 0; i < cat.count; i++) {
        CaImage img;
        bool ok = ca_cat_image(&cat, i, &img);
        printf("  %-12s len %6u ofs %6u chk %08X  %dx%d%s\n", cat.entries[i].name,
               cat.entries[i].length, cat.entries[i].offset, cat.entries[i].checksum,
               ok ? img.w : 0, ok ? img.h : 0, ok ? "" : "  DECODE FAILED");
        if (ok) ca_image_free(&img);
    }
    ca_cat_close(&cat);
    return 0;
}

static int cmd_catpic(int argc, char **argv) {
    if (argc < 3) return usage();
    if (!setup_palette(true)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    CaCat cat;
    if (!ca_cat_open(argv[0], &cat)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    int i = ca_cat_find(&cat, argv[1]);
    CaImage img;
    if (i < 0 || !ca_cat_image(&cat, i, &img)) { fprintf(stderr, "no image %s\n", argv[1]); return 1; }
    bool ok = ca_png_write_indexed(argv[2], img.pixels, img.w, img.h, (const u8 (*)[3])g_rgb, 256);
    ca_image_free(&img);
    ca_cat_close(&cat);
    return ok ? 0 : 1;
}

static bool has_ext(const char *n, const char *ext) {
    size_t a = strlen(n), b = strlen(ext);
    return a > b && strcasecmp(n + a - b, ext) == 0;
}

static int cmd_export(int argc, char **argv) {
    if (argc < 1) return usage();
    if (!setup_palette(true)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    mkdir(argv[0], 0755);
    DIR *d = opendir(ca_game_dir());
    struct dirent *e;
    int n = 0, bad = 0;
    char out[2048];
    while ((e = readdir(d)) != NULL) {
        if (has_ext(e->d_name, ".PIC")) {
            CaImage img;
            if (!ca_pic_load(e->d_name, &img)) { printf("FAIL %s: %s\n", e->d_name, ca_last_error()); bad++; continue; }
            snprintf(out, sizeof out, "%s/%s.png", argv[0], e->d_name);
            ca_png_write_indexed(out, img.pixels, img.w, img.h, (const u8 (*)[3])g_rgb, 256);
            ca_image_free(&img);
            n++;
        } else if (has_ext(e->d_name, ".CAT")) {
            CaCat cat;
            if (!ca_cat_open(e->d_name, &cat)) { printf("FAIL %s\n", e->d_name); bad++; continue; }
            for (int i = 0; i < cat.count; i++) {
                CaImage img;
                if (!ca_cat_image(&cat, i, &img)) { printf("FAIL %s/%s\n", e->d_name, cat.entries[i].name); bad++; continue; }
                snprintf(out, sizeof out, "%s/%s_%s.png", argv[0], e->d_name, cat.entries[i].name);
                ca_png_write_indexed(out, img.pixels, img.w, img.h, (const u8 (*)[3])g_rgb, 256);
                ca_image_free(&img);
                n++;
            }
            ca_cat_close(&cat);
        }
    }
    closedir(d);
    printf("exported %d images, %d failures\n", n, bad);
    return bad ? 1 : 0;
}

static int cmd_fonts(void) {
    CaFonts f;
    if (!ca_fonts_load(&f)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    for (int i = 0; i < f.count; i++) {
        CaFont *ft = &f.font[i];
        printf("font %d: chars %d-%d height %d (rows %d-%d) bpr %d hpad %d vpad %d\n", i,
               ft->first, ft->last, ft->height, ft->first_row, ft->last_row, ft->bpr, ft->hpad, ft->vpad);
    }
    ca_fonts_free(&f);
    return 0;
}

static int cmd_text(int argc, char **argv) {
    if (argc < 4) return usage();
    if (!setup_palette(true)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    CaFonts f;
    if (!ca_fonts_load(&f)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    int fi = atoi(argv[0]);
    if (fi < 0 || fi >= f.count) return usage();
    CaFont *ft = &f.font[fi];
    int w = ca_font_text_width(ft, argv[2]);
    if (w < 1) w = 1;
    u8 *page = malloc((size_t)w * ft->height);
    memset(page, 5, (size_t)w * ft->height);
    ca_font_draw(ft, page, w, ft->height, 0, 0, argv[2], (u8)atoi(argv[1]));
    bool ok = ca_png_write_indexed(argv[3], page, w, ft->height, (const u8 (*)[3])g_rgb, 256);
    free(page);
    ca_fonts_free(&f);
    return ok ? 0 : 1;
}

static int cmd_pan(int argc, char **argv) {
    if (argc < 1) return usage();
    CaPan pan;
    if (!ca_pan_load(argv[0], &pan)) { fprintf(stderr, "%s: %s\n", argv[0], ca_last_error()); return 1; }
    printf("%s: %dx%d at (%d,%d) delay %d bg %d colour-kind %d images %d data %zu bytes\n", argv[0],
           pan.width, pan.height, pan.pos_x, pan.pos_y, pan.frame_delay, pan.bg_type,
           pan.colour_kind, pan.image_count, pan.data_len);
    if (pan.colour_kind == CA_PAN_COL_BLOCK) {
        printf("  colour block:");
        for (int i = 0; i < 17; i++) printf(" %d", pan.colour_block[i]);
        printf("\n");
    }
    if (pan.has_bg_image) printf("  background image %dx%d\n", pan.bg_image.w, pan.bg_image.h);
    for (int id = 0; id < CA_PAN_MAX_IMAGES; id++) {
        const CaImage *im = ca_pan_image(&pan, id);
        if (im) printf("  image id %3d: %dx%d\n", id, im->w, im->h);
    }
    ca_pan_disasm(&pan, stdout);
    ca_pan_free(&pan);
    return 0;
}

static int cmd_panframes(int argc, char **argv) {
    if (argc < 2) return usage();
    if (!setup_palette(true)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    /* NAME.PAN or A.PAN+B.PAN+...: later animations start from the earlier
     * one's background page, as the game does for "previous" backgrounds. */
    char names[1024];
    snprintf(names, sizeof names, "%s", argv[0]);
    int frames = argc > 2 ? atoi(argv[2]) : 200;
    mkdir(argv[1], 0755);
    CaPan pans[8];
    CaPanPlayer players[8];
    int npan = 0, total = 0;
    for (char *tok = strtok(names, "+"); tok && npan < 8; tok = strtok(NULL, "+")) {
        CaPan *pan = &pans[npan];
        if (!ca_pan_load(tok, pan)) { fprintf(stderr, "%s: %s\n", tok, ca_last_error()); return 1; }
        CaPanPlayer *pl = &players[npan];
        ca_pan_player_init(pl, pan, npan ? &players[npan - 1] : NULL);
        for (int i = 3; i < argc; i++) {
            int r, v;
            if (sscanf(argv[i], "%d=%d", &r, &v) == 2 && r >= 0 && r < CA_PAN_REGS) pl->regs[r] = (s16)v;
        }
        char out[2048];
        int f;
        for (f = 0; f < frames; f++) {
            if (!ca_pan_player_frame(pl)) break;
            snprintf(out, sizeof out, "%s/%05d.png", argv[1], total++);
            ca_png_write_indexed(out, pl->frame, pl->w, pl->h, (const u8 (*)[3])g_rgb, 256);
        }
        printf("%s: %d frames%s%s\n", tok, f, pl->warn[0] ? ", warning: " : "", pl->warn);
        npan++;
    }
    for (int i = 0; i < npan; i++) { ca_pan_player_free(&players[i]); ca_pan_free(&pans[i]); }
    return 0;
}

static int cmd_strings(int argc, char **argv) {
    if (argc < 1) return usage();
    CaStrTab t;
    if (!ca_strtab_load(argv[0], &t)) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    if (argc > 1) {
        const char *s = ca_strtab_get(&t, argv[1]);
        printf("%s\n", s ? s : "(not found)");
    } else {
        int empty = 0;
        for (int i = 0; i < t.count; i++) if (!t.items[i].text) empty++;
        printf("%s: %d entries (%d without text)\n", argv[0], t.count, empty);
        for (int i = 0; i < t.count; i++) {
            const char *s = t.items[i].text ? t.items[i].text : "";
            printf("  %-10s %.60s%s\n", t.items[i].key, s, strlen(s) > 60 ? "..." : "");
        }
    }
    ca_strtab_free(&t);
    return 0;
}

static int cmd_info(void) {
    int miss, diff;
    printf("checking against %s:\n", ca_version_name());
    int ok = ca_version_check(true, &miss, &diff);
    printf("%d match, %d different, %d missing\n", ok, diff, miss);
    return diff || miss ? 1 : 0;
}

static int cmd_unexe(int argc, char **argv) {
    if (argc < 2) return usage();
    CaExe exe;
    if (!ca_exe_load(argv[0], &exe)) { fprintf(stderr, "%s: %s\n", argv[0], ca_last_error()); return 1; }
    printf("%s: %s, image %zu bytes, entry %04X:%04X, stack %04X:%04X, %d relocations\n", argv[0],
           exe.was_packed ? "EXEPACK" : "not packed", exe.image_len, exe.cs, exe.ip, exe.ss, exe.sp, exe.nrelocs);
    bool ok = ca_exe_write_mz(&exe, argv[1]);
    ca_exe_free(&exe);
    return ok ? 0 : 1;
}

/* Reference values measured on the original game (447.01, VGA, AdLib)
 * running in DOSBox 0.74-3: screenshots / ZMBV video capture, indexed. */
#define REF_LABS_CRC      0xe40f359eu   /* LABS.PIC as shown on screen */
#define REF_PAL16_CRC     0x00df0231u   /* DAC 0-15 as 8-bit RGB */
#define REF_INTRO_FRAMES  218           /* distinct frames, TITLE2 -> CREDITS */
#define REF_INTRO_CRC     0x5eb038ddu

static int g_fail;
static void check(bool ok, const char *what, const char *detail) {
    printf("  [%s] %s%s%s\n", ok ? " ok " : "FAIL", what, detail ? "  " : "", detail ? detail : "");
    if (!ok) g_fail++;
}

static int cmd_selftest(void) {
    char buf[160];
    int miss, diff;
    int known = ca_version_check(false, &miss, &diff);
    snprintf(buf, sizeof buf, "%d/18 files match 447.01", known);
    check(diff == 0 && miss == 0, "release identified", buf);

    bool palok = setup_palette(true);
    check(palok, "MGRAPHIC.EXE colour table", palok ? NULL : ca_last_error());
    if (palok) {
        u32 crc = ca_crc32(0, g_rgb, 48);
        snprintf(buf, sizeof buf, "crc %08x", crc);
        check(crc == REF_PAL16_CRC, "in-game palette equals original DAC", buf);
    }
    CaImage img;
    if (ca_pic_load("LABS.PIC", &img)) {
        u32 crc = ca_crc32(0, img.pixels, (size_t)img.w * img.h);
        snprintf(buf, sizeof buf, "crc %08x", crc);
        check(crc == REF_LABS_CRC, "LABS.PIC pixel-identical to original screen", buf);
        ca_image_free(&img);
    } else check(false, "LABS.PIC", ca_last_error());

    /* every image in every PIC and CAT */
    DIR *d = opendir(ca_game_dir());
    struct dirent *e;
    int nimg = 0, bad = 0, npan = 0, badpan = 0;
    while ((e = readdir(d)) != NULL) {
        if (has_ext(e->d_name, ".PIC")) {
            if (ca_pic_load(e->d_name, &img)) { nimg++; ca_image_free(&img); } else bad++;
        } else if (has_ext(e->d_name, ".CAT")) {
            CaCat cat;
            if (!ca_cat_open(e->d_name, &cat)) { bad++; continue; }
            for (int i = 0; i < cat.count; i++) {
                if (ca_cat_image(&cat, i, &img)) { nimg++; ca_image_free(&img); } else bad++;
            }
            ca_cat_close(&cat);
        } else if (has_ext(e->d_name, ".PAN")) {
            CaPan pan;
            if (ca_pan_load(e->d_name, &pan)) { npan++; ca_pan_free(&pan); } else badpan++;
        }
    }
    closedir(d);
    snprintf(buf, sizeof buf, "%d decoded, %d failed", nimg, bad);
    check(bad == 0 && nimg > 0, "all PIC/CAT images decode", buf);
    snprintf(buf, sizeof buf, "%d parsed, %d failed", npan, badpan);
    check(badpan == 0 && npan > 0, "all PAN animations parse", buf);

    /* intro: TITLE2 then CREDITS on its background, as FINAL.EXE plays them */
    CaPan t2, cr;
    if (ca_pan_load("TITLE2.PAN", &t2) && ca_pan_load("CREDITS.PAN", &cr)) {
        CaPanPlayer a, b;
        ca_pan_player_init(&a, &t2, NULL);
        u8 *last = calloc(64000, 1);
        u32 crc = 0;
        int distinct = 0;
        bool have = false;
        CaPanPlayer *cur = &a;
        bool second = false;
        for (int f = 0; f < 5000; f++) {
            if (!ca_pan_player_frame(cur)) {
                if (second) break;
                ca_pan_player_init(&b, &cr, &a);
                cur = &b;
                second = true;
                if (!ca_pan_player_frame(cur)) break;
            }
            if (!have || memcmp(last, cur->frame, 64000) != 0) {
                memcpy(last, cur->frame, 64000);
                crc = ca_crc32(crc, cur->frame, 64000);
                distinct++;
                have = true;
            }
        }
        snprintf(buf, sizeof buf, "%d distinct frames, crc %08x", distinct, crc);
        check(distinct == REF_INTRO_FRAMES && crc == REF_INTRO_CRC,
              "intro animation frame-identical to original", buf);
        free(last);
        ca_pan_player_free(&a);
        if (second) ca_pan_player_free(&b);
        ca_pan_free(&t2);
        ca_pan_free(&cr);
    } else check(false, "TITLE2.PAN/CREDITS.PAN", ca_last_error());

    CaFonts fonts;
    bool fok = ca_fonts_load(&fonts);
    snprintf(buf, sizeof buf, "%d fonts", fok ? fonts.count : 0);
    check(fok && fonts.count == 3, "FONTS.CV", buf);
    if (fok) ca_fonts_free(&fonts);

    static const char *tabs[] = {"TEXT.DTA", "PROSE.DTA", "CLUES.TXT", "PLOT.TXT"};
    for (int i = 0; i < 4; i++) {
        CaStrTab t;
        bool ok = ca_strtab_load(tabs[i], &t);
        snprintf(buf, sizeof buf, "%d entries", ok ? t.count : 0);
        check(ok && t.count > 0, tabs[i], buf);
        if (ok) ca_strtab_free(&t);
    }

    /* EXEPACK: cross-checked against an independent unpacker */
    static const struct { const char *n; size_t len; u32 crc; } exes[] = {
        {"BUG.EXE", 64368, 0x69bff784}, {"CHASE.EXE", 42160, 0xada8f954},
        {"CODE.EXE", 20800, 0xe8327bad}, {"FINAL.EXE", 100192, 0x85118776},
        {"GAME.EXE", 103008, 0x3d6c16f3}, {"TAC.EXE", 105472, 0xdaba5af1},
    };
    for (size_t i = 0; i < CA_ARRAY_LEN(exes); i++) {
        CaExe exe;
        bool ok = ca_exe_load(exes[i].n, &exe);
        u32 crc = ok ? ca_crc32(0, exe.image, exe.image_len) : 0;
        snprintf(buf, sizeof buf, "%s unpacked %zu bytes crc %08x", exes[i].n, ok ? exe.image_len : 0, crc);
        check(ok && exe.image_len == exes[i].len && crc == exes[i].crc, "EXEPACK", buf);
        if (ok) ca_exe_free(&exe);
    }
    printf("%s (%d failure%s)\n", g_fail ? "SELFTEST FAILED" : "selftest passed", g_fail, g_fail == 1 ? "" : "s");
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc < 3) return usage();
    if (!ca_set_game_dir(argv[1])) { fprintf(stderr, "%s\n", ca_last_error()); return 1; }
    const char *cmd = argv[2];
    if (!strcmp(cmd, "pic")) return cmd_pic(argc - 3, argv + 3, true);
    if (!strcmp(cmd, "picraw")) return cmd_pic(argc - 3, argv + 3, false);
    if (!strcmp(cmd, "cat")) return cmd_cat(argc - 3, argv + 3);
    if (!strcmp(cmd, "catpic")) return cmd_catpic(argc - 3, argv + 3);
    if (!strcmp(cmd, "export")) return cmd_export(argc - 3, argv + 3);
    if (!strcmp(cmd, "fonts")) return cmd_fonts();
    if (!strcmp(cmd, "text")) return cmd_text(argc - 3, argv + 3);
    if (!strcmp(cmd, "pan")) return cmd_pan(argc - 3, argv + 3);
    if (!strcmp(cmd, "panframes")) return cmd_panframes(argc - 3, argv + 3);
    if (!strcmp(cmd, "strings")) return cmd_strings(argc - 3, argv + 3);
    if (!strcmp(cmd, "info")) return cmd_info();
    if (!strcmp(cmd, "unexe")) return cmd_unexe(argc - 3, argv + 3);
    if (!strcmp(cmd, "selftest")) return cmd_selftest();
    return usage();
}
