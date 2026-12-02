/* GAME.EXE: main(), leaving for the next program, the clock. */
#include "game_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../../core/crc32.h"
#include "../../core/fileio.h"
#include "../../formats/exepack.h"

#define GAME_IMAGE_CRC 0x3d6c16f3u   /* unpacked GAME.EXE, 447.01 */
#define GAME_IMAGE_LEN 0x19260u
#define GAME_DGROUP    0x12060u      /* image offset of DGROUP (paragraph 0x1206) */

void game_exit(void) { longjmp(P->exit_jb, 1); }

void game_todo(const char *what) {
    fprintf(stderr, "GAME.EXE: %s is not ported yet\n", what);
    P->not_ported = true;
    P->mc->env[ENV_STATE] = 0xFF;
    if (!P->mc->test) notice_not_ported(what);
    game_exit();
}

/* ------------------------------------------------------------ probes */
/* Debugging aid: CAE_PROBE=FUN_10f7_8755[,...] and CAE_PROBE_DIR=dir dump
 * the data segment at each entry of the named functions, numbered in call
 * order, as work/scripts/gtrace.py --probe does under the emulator. */
void game_probe(const char *fn) {
    static const char *list, *dir;
    static int init, n;
    if (!init) { list = getenv("CAE_PROBE"); dir = getenv("CAE_PROBE_DIR"); init = 1; }
    if (!list || !dir) return;
    const char *p = strstr(list, fn);
    if (!p) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/%04d_%s.ds", dir, n++, fn);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(P->ds, 1, 0x10000, f); fclose(f); }
}

/* ------------------------------------------------------------ helpers */
/* 10F7:3CB4 - clear the screen to the background colour (5) */
void g_3cb4_clear(void) {
    CaView *v = SCREEN_VIEW;
    v->bg = 5;
    f1000_0602_fill(v, 0, 0, 320, 200, 5);
}

/* 10F7:3C87 - a dialog; after a scene (DS:93EE set) the screen is cleared
 * and the status box redrawn first */
s16 g_3c87_dialog(u16 text, s16 x, s16 y) {
    if (W(0x93ee) != -1) {
        g_3cb4_clear();
        g_8708_pass_time(0);
        SW(0x93ee, -1);
    }
    return f_8f74_dialog(text, x, y);
}

/* 10F7:D4D4 - seed rand() from the clock (DS:7898) */
void g_d4d4_seed(void) {
    game_probe("FUN_10f7_d4d4");
    u16 seed = prog_seed();
    SW(0x7898, (s16)seed);
    msc_srand(seed);
}

/* ------------------------------------------------------------ clock */
/* 10F7:95AB - "hh:mm AM Mon dd" for a time in minutes (DS:3CF8); sets the
 * hour (DS:9682) and the day (DS:7606) */
u16 g_95ab_time_text(u16 t) {
    u16 mm = t % 60;
    SW(0x93ea, (s16)mm);
    SB(0x3cfb, (u8)((s16)mm / 10 + '0'));
    SB(0x3cfc, (u8)(W(0x93ea) % 10 + '0'));
    u16 hours = t / 60;
    SW(0x9682, (s16)(hours % 24));
    s16 h12 = (s16)((W(0x9682) + 11) % 12 + 1);
    SB(0x3cf8, (u8)(h12 / 10 + '0'));
    SB(0x3cf9, (u8)(h12 % 10 + '0'));
    SB(0x3cfe, W(0x9682) > 11 ? 'P' : 'A');
    ds_strcpy(0x3d01, UW((u16)(0x2bbe + 2 * (W(0x7620) % 12))));   /* month; ends the text there */
    ds_strcat(0x3cf8, 0x3cf4);                                       /* " 10": the day's place */
    SW(0x7606, (s16)(hours / 24 + 1));
    SB(0x3d05, (u8)(W(0x7606) / 10 + '0'));
    SB(0x3d06, (u8)(W(0x7606) % 10 + '0'));
    return 0x3cf8;
}

/* 10F7:9680 - the status box: city, country, time (at y = DS:3D0C) */
void g_9680_clock(void) {
    s16 y = W(0x3d0c);
    char s[0x20];
    /* GFX#27(0x152E, 0x152E): EGA palette, nothing on MCGA */
    f1000_0602_fill(SCREEN_VIEW, 0, y, 0xa0, 0x1a, 8);
    f_c018_line(1, (s16)(y + 1), 1, (s16)(y + 0x18), 5);
    f_c018_line(2, (s16)(y + 2), 2, (s16)(y + 0x18), 7);
    f_c018_line(2, (s16)(y + 1), 0x9e, (s16)(y + 1), 7);
    f_c018_line(0x9e, (s16)(y + 2), 0x9e, (s16)(y + 0x18), 5);
    f_c018_line(2, (s16)(y + 0x18), 0x9e, (s16)(y + 0x18), 5);
    f1000_0602_fill(SCREEN_VIEW, 5, (s16)(y + 3), 0x96, 9, 5);
    f_c018_line(3, (s16)(y + 3), 5, (s16)(y + 3), 5);
    f_c018_line(6, (s16)(y + 4), 6, (s16)(y + 0xb), 7);
    f_c018_line(0x9c, (s16)(y + 3), 0x9c, (s16)(y + 0xb), 5);
    snprintf(s, sizeof s, "%s%s%s", STR(GCITY(W(0xa626), 0)), STR(0x3d08), STR(GCITY(W(0xa626), 0xc)));
    f_8bf1_text_centered(s, 0x50, (s16)(y + 4), 10);
    f1000_0602_fill(SCREEN_VIEW, 0xf, (s16)(y + 0xe), 0x82, 9, 5);
    f_c018_line(0xd, (s16)(y + 0xe), 0xf, (s16)(y + 0xe), 5);
    f_c018_line(0x10, (s16)(y + 0xf), 0x10, (s16)(y + 0x16), 7);
    f_c018_line(0x92, (s16)(y + 0xe), 0x92, (s16)(y + 0x16), 5);
    f_8bf1_text_centered(STR(g_95ab_time_text(UW(0x7608))), 0x50, (s16)(y + 0xf), 10);
    /* GFX#27(0x149E, 0x14AE) */
    SW(0x3d0c, 0xae);
}

/* 10F7:8708 - let time pass: hours one by one (the plan may advance at
 * each), and what is left as half an hour */
void g_8708_pass_time(s16 minutes) {
    if (minutes == 0) g_9680_clock();
    while (minutes > 0x3b) {
        g_8755_tick(0x3c, 0);
        minutes -= 0x3c;
        if (W(0x8ec6) > 5) f_c082_delay(0x1e);
    }
    if (minutes != 0) g_8755_tick(0x1e, 0);
}

/* ------------------------------------------------------------ start, end */
/* 10F7:3B76 - a new case: the first clues come in, then the chief's
 * briefing */
void g_3b76_case_start(void) {
    s16 got = 0;
    SW(0x8ed0, -1);
    for (;;) {
        if (W(0x8ec6) < 6) {
            g_8708_pass_time(0xb4);
        } else {
            s16 c;
            do c = f_c169_random(0x10); while (UW(0x97a0) & shl16(1, c & 0xff));
            got = (s16)(got + g_3fa6_clue(1, c, 99, 0, 0));
        }
        SW(0xa66a, 0);
        s16 want = (s16)((4 - W(0x7604)) * 2);
        if (!(want != got && got <= want)) break;
    }
    SW(0xa3e8, 1);
    SW(K(0xb30e), 1);                                /* FUN_B3DF(0, 1): animation register 0 */
    /* GFX#27(0x168E, 0x168E) */
    f_98a5_advisor(0x27a6, 0, 0);                    /* "briefing.pan" */
    ds_strcpy(0x7202, 0x27b3);                       /* "The rest is up to you. " */
    if (W(0x7604) == 0) ds_strcat(0x7202, 0x27cb);   /* "I've assigned one of my best research assistants..." */
    ds_strcat(0x7202, 0x281c);                       /* "The President's counting on you Max..." */
    f_8060_wrap(0x28);
    g_3c87_dialog(0x7202, 8, 0x95);
}

/* 10F7:034E - hand the state over to the next program (DS:A3EE); when
 * the player quits, the advertisement */
void g_034e_leave(void) {
    ENVSW(0x48, g_3a95_suspicion(W(0xaa58), W(0xa626)));
    ENVSW(0x50, W(0x7604));
    ENV[ENV_STATE] = (u8)W(0xa3ee);
    ENV[7] = (u8)W(0xa3ee);
    ENV[0xf] = 0;
    f_a2f6_save_state(0x16d0);                       /* "env.sve" */
    mgr_26_apply_block(G, F->ds + 0x16ae);
    mgr_30_show_page(G, 0);
    if (ENV[ENV_STATE] == 0xff) {
        f_c42a_load_pic(0x16d8, 0);                  /* "ad.pic" */
        f_5f98_wait_key();
    }
}

/* 10F7:005A */
static void g_005a_main(void) {
    u8 *env = ENV;
    /* FUN_05B9 x3: the overlays are bound already */
    CaView *v = SCREEN_VIEW;
    v->font = 1;
    v->bg = 0xf;
    f_7a8e_init_sprites();
    mgr_26_apply_block(G, F->ds + 0x16ae);
    /* GFX#27(0x149E, 0x14AE): EGA/CGA palette tables, nothing on MCGA */
    f_a6dd_load_state(0x76);                         /* "env.sve" */
    g_d4d4_seed();
    g_3cb4_clear();
    SW(0x93ee, -1);
    SW(0x9686, 1);
    if (env[1] == 0) {                               /* a new case */
        SW(0x1454, -1);
        g_3b76_case_start();
        env[1] = 1;
        SW(0xa624, 99);
        SW(0xaa58, 1);
        SB(0x789a, B(0x789a) | 0xc);
    } else {                                         /* back from an action program */
        SW(0x7604, ENVW(0x50));
        SW(0xa624, (s8)env[7]);
        g_9680_clock();
        if (!(W(0xa624) == 3 && env[9] == 2) && !(W(0xa624) == 1 && (env[10] & 2)))
            g_8708_pass_time((s16)((u16)((s16)(s8)env[0xf] + 0x1d) / 0x1e * 0x1e));
        SW(0xa3e8, 1);
    }
    env[ENV_STATE] = 0xff;
    f_9b17_flush();
    do {
        g_1608_city(W(0xa626));
        if (W(0xa3ee) == 0) g_33aa_travel();
    } while (W(0xa3ee) == 0);
    switch (W(0xa3ee)) {                             /* the next program's disk */
    case 1: case 7: case 8: case 10: case 13: f_aaa0_disk_check(3, 1); break;
    case 9: case 11: f_aaa0_disk_check(1, 1); break;
    default: break;
    }
    SW(0x9fae, 1);
    g_3c87_dialog(0x7e, 0x64, 2);                    /* "One moment please..." */
    g_034e_leave();
    game_exit();
}

/* ------------------------------------------------------------ running */
static bool game_load(CaProg *g, CaMachine *mc) {
    memset(g, 0, sizeof *g);
    CaExe exe;
    if (!ca_exe_load("GAME.EXE", &exe)) return false;
    if (exe.image_len != GAME_IMAGE_LEN || ca_crc32(0, exe.image, exe.image_len) != GAME_IMAGE_CRC) {
        ca_set_error("GAME.EXE is not the 447.01 build this port supports");
        ca_exe_free(&exe);
        return false;
    }
    g->ds = calloc(1, 0x10000);
    memcpy(g->ds, exe.image + GAME_DGROUP, exe.image_len - GAME_DGROUP);
    ca_exe_free(&exe);
    g->name = "GAME.EXE";
    g->mc = mc;
    g->g = mc->gfx;
    g->map = game_dsmap;
    g->nmap = game_ndsmap;
    g->dialog_redraw = g_9680_clock;
    g->dialog = g_3c87_dialog;
    g->event_text = g_801e_event_text;
    return true;
}

static void game_free(CaProg *g) {
    if (g->have_cat) ca_cat_close(&g->cat);
    prog_anim_release(g);
    free(g->ds);
    memset(g, 0, sizeof *g);
}

int game_run(CaMachine *mc) {
    static CaProg game;              /* static: survives longjmp unchanged */
    if (!game_load(&game, mc)) return -1;
    CaProg *save = P;
    P = &game;
    mc->dgroup = game.ds;
    if (setjmp(game.exit_jb) == 0) g_005a_main();
    mc->dgroup = NULL;
    int next = mc->env[ENV_STATE];
    bool todo = game.not_ported;
    P = save;
    game_free(&game);
    return todo ? -2 : next;
}
