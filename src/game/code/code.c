/* CODE.EXE: the crypto workstation. */
#include "code_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../../core/crc32.h"
#include "../../core/fileio.h"
#include "../../formats/exepack.h"

#define CODE_IMAGE_CRC 0xe8327badu   /* unpacked CODE.EXE */
#define CODE_IMAGE_LEN 0x5140u
#define CODE_DGROUP    0x36d0u       /* image offset of DGROUP (paragraph 0x36D) */

/* the data segment (CODE offsets) */
#define LETTERS   0x1abe   /* alphabet size: 26 */
#define CIPHER    0x105a   /* plaintext letter i is sent as CIPHER[i] */
#define PLAIN     0x1078   /* ... and CIPHER[i] reads as PLAIN[i] (two cipher letters can read alike) */
#define GUESS     0x1096   /* the player's reading of cipher letter c ('A' + c), ' ' = none */
#define HINTED    0x1a7c   /* words: cipher letter c was given away */
#define COUNT     0x1ac0   /* words: how often cipher letter c occurs */
#define MSG       0x1b72   /* the message (plaintext, upper case) */
#define LEVEL     0x1d72   /* difficulty, -3..5 */
#define FLAGS     0x1d78   /* option flags (sound 4, joystick 0x10, practice 0x20) */
#define SECONDS   0x1a7a
#define MINUTES   0x1d90
#define DECODED   0x1d8e
#define DONE      0x1dbe
#define CHAR1     0x10da   /* one-letter string */
#define COUNT_AT(c) ((u16)(0x1a3e + 2 * (c)))   /* COUNT by cipher character ('A'..) */
#define GUESS_AT(c) ((u16)(0x1055 + (c)))       /* GUESS by cipher character */
#define CIPHER_OF(p) ((u16)(0x1019 + (p)))      /* CIPHER by plaintext character */

static void code_exit(void) { longjmp(P->exit_jb, 1); }

static size_t msg_len(void) { return strlen(STR(MSG)); }

/* 10B4:017D - a sound, when sound is on */
static void c_017d_sound(s16 n) { f_041d_sound(n); }

/* 10B4:1F32 - seed rand() from the clock (DS:1D76) */
static void c_1f32_seed(void) {
    u16 seed = prog_seed();
    SW(0x1d76, (s16)seed);
    msc_srand(seed);
}

/* 10B4:01B6 - the substitution and the message: blanks go from level 3
 * up, full stops at levels 1 and 2; the last character is dropped */
static void c_01b6_setup(void) {
    SW(LETTERS, 0x1a);
    for (s16 i = 0; i < W(LETTERS); i++) {
        s16 j = f_c169_random(W(LETTERS));
        u8 c = B((u16)(CIPHER + i));
        SB((u16)(CIPHER + i), B((u16)(CIPHER + j)));
        SB((u16)(CIPHER + j), c);
        SW((u16)(HINTED + 2 * i), 0);
    }
    ds_strcpy(MSG, 0x1058);                          /* "" */
    for (s16 i = 0; i < 0x200; i++) SB((u16)(MSG + i), ENV[0x200 + i]);
    for (s16 i = 0; i < (s16)msg_len(); i++) {
        if (B((u16)(MSG + i)) == ' ' && W(LEVEL) > 2)
            memmove(STR((u16)(MSG + i)), STR((u16)(MSG + i + 1)), strlen(STR((u16)(MSG + i + 1))) + 1);
        if (B((u16)(MSG + i)) == '.' && (W(LEVEL) == 1 || W(LEVEL) == 2))
            memmove(STR((u16)(MSG + i)), STR((u16)(MSG + i + 1)), strlen(STR((u16)(MSG + i + 1))) + 1);
    }
    SB((u16)(MSG - 1 + msg_len()), 0);
    for (char *p = STR(MSG); *p; p++)                /* strupr */
        if ((u8)(*p - 'a') < 26) *p = (char)(*p - 'a' + 'A');
}

/* 10B4:07ED - give a letter away: a cipher letter in the message not read
 * yet (after 999 tries any) */
static void c_07ed_hint(void) {
    s16 tries = 0, c;
    do {
        do c = f_c169_random(W(LETTERS)); while (W((u16)(COUNT + 2 * c)) == 0);
    } while (B((u16)(GUESS + c)) != ' ' && ++tries < 999);
    for (s16 i = 0; i < W(LETTERS); i++)
        if ((s8)B((u16)(CIPHER + i)) == c + 'A') {
            SB((u16)(GUESS + c), B((u16)(PLAIN + i)));
            SW((u16)(HINTED + 2 * c), 1);
        }
}

/* 10B4:0863 - F10: forget the guesses (letters given away stay) */
static void c_0863_clear(void) {
    for (s16 c = 0; c < W(LETTERS); c++) {
        if (W((u16)(HINTED + 2 * c)) == 0) {
            SB((u16)(GUESS + c), ' ');
        } else {
            for (s16 i = 0; i < W(LETTERS); i++)
                if ((s8)B((u16)(CIPHER + i)) == c + 'A') SB((u16)(GUESS + c), B((u16)(PLAIN + i)));
        }
    }
}

/* 10B4:0DEE - the clock, top right (seconds carry into minutes) */
static void c_0dee_clock(void) {
    SW(MINUTES, (s16)(W(MINUTES) + W(SECONDS) / 0x3c));
    SW(SECONDS, (s16)(W(SECONDS) % 0x3c));
    CaView *v = SCREEN_VIEW;
    v->font = 2;
    s16 h = (s16)(W(MINUTES) / 0x3c);
    SB(0x111e, (u8)(h / 10 + '0'));
    SB(0x111f, (u8)(h % 10 + '0'));
    s16 m = (s16)(W(MINUTES) % 0x3c);
    SB(0x1121, (u8)(m / 10 + '0'));
    SB(0x1122, (u8)(m % 10 + '0'));
    SB(0x1124, (u8)(W(SECONDS) / 10 + '0'));
    SB(0x1125, (u8)(W(SECONDS) % 10 + '0'));
    v->bg = 10;
    f_c038_text(STR(0x111e), 0x100, 1, 2);           /* "00:00:00" */
}

/* 10B4:0C1B - redraw: the guesses beside the alphabet on the left, the
 * message in cipher with the guesses under it */
static void c_0c1b_redraw(void) {
    CaView *v = SCREEN_VIEW;
    v->bg = 0;
    for (s16 i = 0; i < W(LETTERS); i++) {
        SB(CHAR1, B((u16)(GUESS + i)));
        f_c038_text(STR(CHAR1), 4, (s16)(i * 7 + 9), 0xb);
    }
    s16 row = 0, col = 0;
    v->bg = 0;
    for (s16 i = 0; i < (s16)msg_len(); i++) {
        s16 c = (s8)B((u16)(MSG + i));
        if (c >= 'A' && c <= 0x5c) c = (s8)B(CIPHER_OF(c));
        SB(CHAR1, (u8)c);
        v->font = 3;
        s16 x = (s16)(col * 6 + 0x2c), y = (s16)(row * 0x10 + 0x10);
        f1000_0602_fill(v, x, y, 6, 7, 0);
        f_c082_delay(0);
        f_c059_text_transparent(STR(CHAR1), x, y, 10);
        v->font = 2;
        s8 p = (s8)B((u16)(MSG + i));
        if (p >= 'A' && p <= 0x5c) {
            c = (s8)B(GUESS_AT(c));
            SB(CHAR1, (u8)c);
        }
        f_c038_text(STR(CHAR1), (s16)(col * 6 + 0x2c), (s16)(row * 0x10 + 0x17), 0xb);
        if (++col >= 0x2a) { col = 0; row++; }
    }
}

/* 10B4:02ED - the workstation: frame, title, the alphabet with each
 * letter's count, the message coming in letter by letter. From level 2
 * (not 3) cipher letters the message does not use stand in for every
 * other occurrence of the commonest letter's plaintext; at level 0 and
 * below the commonest letter is given, below 0 one more per level. */
static void c_02ed_start(void) {
    char buf[0x28];
    s16 i, j, c = 0, row, col, max = 0, arg = 0, idx = 0;
    CaView *v = SCREEN_VIEW;
    f_c0f4_fill_xyxy(0, 0, 0x140, 200, 0);
    f_c0f4_fill_xyxy(0x22, 0, 0x140, 8, 10);
    f_c018_line(1, 0, 0x1f, 0, 2);
    f_c018_line(1, 199, 0x1f, 199, 2);
    f_c018_line(0, 1, 0, 0xc6, 2);
    f_c018_line(0x20, 1, 0x20, 0xc6, 2);
    f1000_0602_fill(v, 2, 2, 0x1d, 4, 2);
    f1000_0602_fill(v, 2, 0xc2, 0x1d, 4, 2);
    v->font = 2;
    memset(buf, 0, sizeof buf);
    snprintf(buf, sizeof buf, "%s", STR(0x10b6));    /* "CRYPTO WORKSTATION, Msg:#M173" */
    buf[0x1a] = (char)((B(0x1b7f) & 7) + '0');       /* the number from the message */
    buf[0x1b] = (char)((B(0x1b87) & 7) + '1');
    buf[0x1c] = (char)((B(0x1b79) & 7) + '2');
    f_c059_text_transparent(buf, 0x40, 1, 0);
    row = 0;
    col = 0;
    v->font = 3;
    for (i = 0; i < (s16)msg_len(); i++) {           /* count the cipher letters */
        c = (s8)B((u16)(MSG + i));
        if (c >= 'A' && c <= 'Z') {
            c = (s8)B(CIPHER_OF(c));
            SW(COUNT_AT(c), (s16)(W(COUNT_AT(c)) + 1));
        }
    }
    if (W(LEVEL) == 2 || W(LEVEL) > 3) {
        for (i = 0; i < W(LETTERS); i++) {
            if (W((u16)(COUNT + 2 * i)) != 0) continue;
            max = 0;                                 /* the commonest cipher letter */
            for (j = 0; j < W(LETTERS); j++)
                if (max < W((u16)(COUNT + 2 * j))) { arg = j; max = W((u16)(COUNT + 2 * j)); }
            for (j = 0; j < W(LETTERS); j++)         /* its reading */
                if ((s8)B((u16)(CIPHER + j)) == arg + 'A') { c = (s8)B((u16)(PLAIN + j)); break; }
            for (j = 0; j < W(LETTERS); j++)         /* the plaintext letter sent as i */
                if ((s8)B((u16)(CIPHER + j)) == i + 'A') { idx = j; break; }
            for (j = 0; j < (s16)msg_len(); j++) {
                if ((s8)B((u16)(MSG + j)) == c && (j & 1)) {
                    SB((u16)(MSG + j), (u8)(idx + 'A'));
                    SW((u16)(COUNT + 2 * i), (s16)(W((u16)(COUNT + 2 * i)) + 1));
                    SW((u16)(COUNT + 2 * arg), (s16)(W((u16)(COUNT + 2 * arg)) - 1));
                    SB((u16)(PLAIN + idx), (u8)c);
                }
            }
        }
    }
    for (i = 0; i < 10; i++) buf[i] = (char)B((u16)(MSG + i));   /* MSG is a scratch buffer below */
    max = 0;
    for (i = 0; i < W(LETTERS); i++) {               /* the alphabet, counts at 0 */
        v->font = 3;
        SB(CHAR1, (u8)(i + 'A'));
        s16 y = (s16)(7 * i + 9);
        f_c059_text_transparent(STR(CHAR1), 0xc, y, 10);
        v->font = 2;
        f_c059_text_transparent(STR(0x10d4), 0x14, y, 10);   /* "0" */
        if (max < W((u16)(COUNT + 2 * i))) { max = W((u16)(COUNT + 2 * i)); arg = i; }
        SW((u16)(COUNT + 2 * i), 0);
    }
    if (msg_len() > 0x1ce) SB(0x1d40, 0);           /* at most 11 lines */
    for (i = 0; i < (s16)msg_len(); i++) {           /* the message comes in */
        c = (s8)B((u16)(MSG + i));
        if (c >= 'A' && c <= 0x5c) {
            c = (s8)B(CIPHER_OF(c));
            v->font = 2;
            s16 y = (s16)(c * 7 - 0x1be);
            f1000_0602_fill(v, 0x14, y, 0xc, 7, 0);
            ds_strcpy(MSG, 0x10d6);                  /* "" */
            SW(COUNT_AT(c), (s16)(W(COUNT_AT(c)) + 1));
            ds_strcat(MSG, f_e190_itoa(W(COUNT_AT(c)), 0x1ab4, 10));
            f_c059_text_transparent(STR(MSG), 0x14, y, 10);
            for (j = 0; j < 10; j++) SB((u16)(MSG + j), (u8)buf[j]);
        }
        SB(CHAR1, (u8)c);
        v->font = 3;
        s16 y = (s16)(row * 0x10 + 0x10);
        f_c059_text_transparent(STR(CHAR1), (s16)(col * 6 + 0x2c), y, 10);
        if (++col >= 0x2a) {
            s8 a = (s8)B((u16)(MSG + i)), b = (s8)B((u16)(MSG + i + 1));
            if (a >= 'A' && a <= 'Z' && b >= 'A' && b <= 'Z')
                f_c059_text_transparent(STR(0x10d7), (s16)(col * 6 + 0x2c), y, 10);   /* "-" */
            col = 0;
            row++;
        }
        f_c082_delay(2);
    }
    for (i = 0; i < 10; i++) SB((u16)(MSG + i), (u8)buf[i]);
    if (W(LEVEL) <= 0) {
        for (i = 0; i < W(LETTERS); i++)
            if ((s8)B((u16)(CIPHER + i)) == arg + 'A') {
                SB((u16)(GUESS + arg), (u8)(i + 'A'));
                SW((u16)(HINTED + 2 * arg), 1);
            }
        for (j = W(LEVEL); j < 0; j++) c_07ed_hint();
        c_0c1b_redraw();
    }
}

/* 10B4:08C9 - F1: the message flickers while a letter is given away */
static void c_08c9_flicker(void) {
    CaView *v = SCREEN_VIEW;
    c_017d_sound(0x2e);
    v->font = 3;
    for (s16 n = 0; n < 200; n++) {
        s16 k = f_c169_random((s16)msg_len());
        s16 c = (s8)B((u16)(MSG + k));
        if (c >= 'A' && c <= 'Z') c = (s8)B(CIPHER_OF(c));
        SB(CHAR1, (u8)c);
        s16 x = (s16)(k % 0x2a * 6 + 0x2c), y = (s16)(k / 0x2a * 0x10 + 0x10);
        f1000_0602_fill(v, x, y, 6, 6, 0);
        f_c082_delay(2);
        f_c059_text_transparent(STR(CHAR1), x, y, 10);
    }
    v->font = 2;
}

/* 10B4:0997 - a cipher letter chosen: it blinks (the clock running)
 * until the next key */
static void c_0997_blink(s16 c) {
    SB(CHAR1, (u8)(c + 'A'));
    do {
        SW(SECONDS, (s16)(W(SECONDS) + 1));
        c_0dee_clock();
        CaView *v = SCREEN_VIEW;
        v->font = 3;
        v->bg = 0xe;
        s16 y = (s16)(c * 7 + 9);
        f1000_0602_fill(v, 0xc, y, 6, 6, 0);
        f_c082_delay(5);
        f_c059_text_transparent(STR(CHAR1), 0xc, y, 10);
        SCREEN_VIEW->font = 2;
        f_c082_delay(5);
    } while (!machine_key_typed(P->mc));             /* kbhit() */
}

/* 10B4:0D64 - decoded: no wrong reading and at least 20 right, the
 * letters the message does not use counting half */
static bool c_0d64_decoded(void) {
    s16 unused = 0, wrong = 0, right = 0;
    for (s16 i = 0; i < W(LETTERS); i++) {
        s16 c = (s16)((s8)B((u16)(CIPHER + i)) - 'A');
        if (B((u16)(GUESS + c)) != ' ' && W((u16)(COUNT + 2 * c)) > 0) {
            if (B((u16)(GUESS + c)) == B((u16)(PLAIN + i))) right++;
            else wrong++;
        }
        if (W((u16)(COUNT + 2 * c)) == 0) unused++;
    }
    return unused / 2 + right > 0x13 && wrong == 0;
}

/* GFX#19: the screen to page 1 and back (around a dialog) */
static void save_screen(void) { mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 0x140, 200, PAGE1_VIEW, 0, 0); }
static void restore_screen(void) { mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 0x140, 200, SCREEN_VIEW, 0, 0); }

/* 10B4:0A1A - one key: the clock runs until it comes. Esc gives up,
 * F1 gives a letter away for an hour, F10 forgets the guesses; a letter
 * picks a cipher letter, the next letter is its reading (anything else
 * clears it). */
static void c_0a1a_turn(void) {
    s16 key;
    for (;;) {
        do {
            f_c082_delay(10);
            SW(SECONDS, (s16)(W(SECONDS) + 1));
            c_0dee_clock();
        } while (!machine_key_typed(P->mc));         /* kbhit() */
        key = f_99b8_get_key();
        s16 c = (s16)(key - 0x61);
        if (key == 0x1b) { SW(DONE, 1); return; }
        if (key == 0x1000) {                         /* Alt-Q */
            save_screen();
            if (f_8f74_dialog(0x10dc, 0x50, 0x50) == 1) {   /* "Are you sure..." */
                ENV[ENV_STATE] = 0xff;               /* FUN_0164(1) */
                code_exit();
            }
            restore_screen();
            break;
        }
        if (key == 0x1900) {                         /* Alt-P */
            save_screen();
            f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 200, 0);
            SW(0x1db2, 1);                           /* the dialog only draws (FINAL's DS:A7B0) */
            f_8f74_dialog(0x1105, 0x80, 0x51);       /* "PAUSED" */
            f_99b8_get_key();
            restore_screen();
            break;
        }
        if (key == 0x1f00) { SB(FLAGS, B(FLAGS) ^ 4); break; }   /* Alt-S */
        if (key == 0x3b00) {                         /* F1 */
            c_08c9_flicker();
            c_07ed_hint();
            c_0c1b_redraw();
            SW(SECONDS, (s16)(W(SECONDS) + 0xe10));
            break;
        }
        if (key == 0x4400) { c_0863_clear(); c_0c1b_redraw(); return; }   /* F10 */
        if (c < 0 || c >= W(LETTERS)) continue;
        c_0997_blink(c);
        s16 r = (s16)(f_99b8_get_key() - 0x61);
        SB((u16)(GUESS + c), (u8)(r < 0 || r >= W(LETTERS) ? ' ' : r + 'A'));
        c_017d_sound(0x2d);
        c_0c1b_redraw();
        break;
    }
    if (c_0d64_decoded()) {
        SW(DONE, 1);
        SW(DECODED, 1);
        for (s16 i = 0; i < W(LETTERS); i++)
            SB(GUESS_AT((s8)B((u16)(CIPHER + i))), B((u16)(PLAIN + i)));
        c_017d_sound(0x2e);
        c_0c1b_redraw();
        f_8f74_dialog(0x110d, 100, 2);               /* "MESSAGE DECODED" */
    }
}

/* 10B4:001A */
static void c_001a_main(void) {
    u8 *env = ENV;
    env[ENV_STATE] = 0xff;
    /* FUN_1000_052D x3: the overlays are bound already */
    mgr_36_set_mode(G, 0);
    /* GFX#27(0xF82, 0xF82): EGA palette, nothing on MCGA */
    SW(LEVEL, f_c182_clamp((s16)(ENVW(0x3a) - ((ENVW(0x4e) >> 4) & 3) + 1), -3, 5));
    SW(FLAGS, ENVW(0x24));
    SW(0x1d7a, ENVW(0x44));
    CaView *v = SCREEN_VIEW;
    v->font = 1;
    v->bg = 0xf;
    c_1f32_seed();
    c_01b6_setup();
    c_02ed_start();
    do c_0a1a_turn(); while (W(DONE) == 0);
    env[9] = B(DECODED);
    env[0xf] = B(MINUTES);
    env[ENV_STATE] = (B(FLAGS) & 0x20) ? 0x11 : 0;  /* practice: back to FINAL; else GAME */
    /* FUN_0164(0): nothing */
    SCREEN_VIEW->font = 1;
    f_aaa0_disk_check((B(FLAGS) & 0x20) ? 1 : 2, 1);
}

/* ------------------------------------------------------------ running */
static bool code_load(CaProg *g, CaMachine *mc) {
    memset(g, 0, sizeof *g);
    CaExe exe;
    if (!ca_exe_load("CODE.EXE", &exe)) return false;
    if (exe.image_len != CODE_IMAGE_LEN || ca_crc32(0, exe.image, exe.image_len) != CODE_IMAGE_CRC) {
        ca_set_error("CODE.EXE is not the build this port supports");
        ca_exe_free(&exe);
        return false;
    }
    g->ds = calloc(1, 0x10000);
    memcpy(g->ds, exe.image + CODE_DGROUP, exe.image_len - CODE_DGROUP);
    ca_exe_free(&exe);
    g->name = "CODE.EXE";
    g->mc = mc;
    g->g = mc->gfx;
    g->map = code_dsmap;
    g->nmap = code_ndsmap;
    return true;
}

static void code_free(CaProg *g) {
    if (g->have_cat) ca_cat_close(&g->cat);
    prog_anim_release(g);
    free(g->ds);
    memset(g, 0, sizeof *g);
}

int code_run(CaMachine *mc) {
    static CaProg code;              /* static: survives longjmp unchanged */
    if (!code_load(&code, mc)) return -1;
    CaProg *save = P;
    P = &code;
    mc->dgroup = code.ds;
    if (setjmp(code.exit_jb) == 0) c_001a_main();
    mc->dgroup = NULL;
    int next = mc->env[ENV_STATE];
    P = save;
    code_free(&code);
    return next;
}
