/* Port of FINAL.EXE 447.01: a new character (1100:067E and what follows).
 * Same conventions as final.c: functions carry their original addresses,
 * globals are DGROUP offsets. */
#include "final_int.h"
#include <stdio.h>
#include <stdlib.h>

/* ------------------------------------------------------------ text helpers */
/* 1100:8B3B - width of a string in the screen view's font */
s16 f_8b3b_text_width(const char *s) {
    s16 font = SCREEN_VIEW->font, w = 0;
    for (; *s; s++) w = (s16)(w + mgr_04_char_advance(G, font, (s16)(s8)*s));
    return w;
}

/* 1100:8BF1 - text centred on cx, transparent */
void f_8bf1_text_centered(const char *s, s16 cx, s16 y, s16 colour) {
    s16 w = f_8b3b_text_width(s);
    SCREEN_VIEW->mode = 0;
    f_c038_text(s, (s16)(cx - w / 2), y, colour);
    SCREEN_VIEW->mode = 1;
}

/* 1100:173C - clear the text area under a picture */
void f_173c_clear_text_area(void) { f1000_0602_fill(SCREEN_VIEW, 4, 0x95, 0x138, 0x30, 5); }

/* MSC sprintf(dst, fmt) with a format and no arguments, as FINAL uses it
 * to copy strings the player typed: "%%" becomes "%". */
void ds_sprintf_noargs(u16 dst, u16 fmt) {
    char tmp[256];
    const char *s = STR(fmt);
    size_t n = 0;
    while (*s && n < sizeof tmp - 1) {
        if (s[0] == '%' && s[1] == '%') s++;
        tmp[n++] = *s++;
    }
    tmp[n] = 0;
    memcpy(STR(dst), tmp, n + 1);
}

/* ---------------------------------------------------------- text input */
/* 1100:10FB - draw the input field (DS:79E2), note where the cursor is */
void f_10fb_draw_field(s16 x, s16 y, s16 n) {
    u16 buf = K(0x79e2);                                 /* (K(): TAC's 42D6 is a twin) */
    x = (s16)(x + 2);
    y = (s16)(y + 2);
    for (s16 i = 0; i < n; i++) {
        f1000_0602_fill(SCREEN_VIEW, x, y, 8, 8, 5);
        if ((s16)strlen(STR(buf)) > i) {
            u8 keep = B((u16)(buf + 1 + i));
            SB((u16)(buf + 1 + i), 0);
            f_c038_text(STR((u16)(buf + i)), x, y, 10);
            SB((u16)(buf + 1 + i), keep);
            if (i == W(K(0x5cb6))) {                     /* DS:5CB6 cursor position */
                SW(K(0x5cba), x);                        /* DS:5CBA cursor x, 5CB8 width */
                SW(K(0x5cb8), mgr_04_char_advance(G, 1, (s16)(s8)B((u16)(buf + i))));
            }
            x = (s16)(x + mgr_04_char_advance(G, 1, (s16)(s8)B((u16)(buf + i))));
        }
    }
}

/* 1100:0ED2 - edit DS:79E2 in a field of n characters at (x, y) */
void f_0ed2_input(s16 x, s16 y, s16 n) {
    f1000_0602_fill(SCREEN_VIEW, x, (s16)(y + 1), (s16)(n * 7), 9, 5);
    SCREEN_VIEW->bg = 5;
    SW(0x5cb6, 0);
    bool first = true;
    for (s16 i = (s16)strlen(STR(0x79e2)); i < n; i++) SB((u16)(0x79e2 + i), ' ');
    SB((u16)(0x79e2 + n), 0);
    f_10fb_draw_field(x, y, n);
    for (;;) {
        while (misc0_no_key() != 0) {                    /* blink the cursor */
            mgr_03_recolor(G, SCREEN_VIEW, W(0x5cba), (s16)(y + 1), W(0x5cb8), 10, 5, 2);
            f_c082_delay(10);
            mgr_03_recolor(G, SCREEN_VIEW, W(0x5cba), (s16)(y + 1), W(0x5cb8), 10, 2, 5);
            if (misc0_no_key() != 0) f_c082_delay(10);
        }
        s16 key = f_99b8_get_key();
        if (key == 0x0d) break;
        s16 pos = W(0x5cb6);
        if (key == 0x4b00 && pos != 0) SW(0x5cb6, (s16)(pos - 1));
        if (key == 0x4d00 && n - 1 > W(0x5cb6)) SW(0x5cb6, (s16)(W(0x5cb6) + 1));
        pos = W(0x5cb6);
        if (key == 0x5200) {                             /* Ins: open a gap */
            char tmp[0x40];
            snprintf(tmp, sizeof tmp, "%s", STR((u16)(0x79e2 + pos)));
            memcpy(STR((u16)(0x79e3 + pos)), tmp, strlen(tmp) + 1);
            SB((u16)(0x79e2 + pos), ' ');
            SB((u16)(0x79e2 + n), 0);
        }
        if (key == 0x5300) {                             /* Del */
            memmove(STR((u16)(0x79e2 + pos)), STR((u16)(0x79e3 + pos)), strlen(STR((u16)(0x79e3 + pos))) + 1);
            SB((u16)(0x79e2 + pos), ' ');
            SB((u16)(0x79e1 + n), ' ');
            SB((u16)(0x79e2 + n), 0);
        }
        if (key == 8 && pos != 0) {                      /* Backspace */
            memmove(STR((u16)(0x79e1 + pos)), STR((u16)(0x79e2 + pos)), strlen(STR((u16)(0x79e2 + pos))) + 1);
            SB((u16)(0x79e1 + n), ' ');
            SB((u16)(0x79e2 + n), 0);
            SW(0x5cb6, (s16)(pos - 1));
        }
        if (key < 0x80 && key >= 0x20) {
            if (first)
                for (s16 i = 0; i < n; i++) SB((u16)(0x79e2 + i), ' ');
            pos = W(0x5cb6);
            SB((u16)(0x79e2 + pos), (u8)key);
            if (n - 1 > pos) SW(0x5cb6, (s16)(pos + 1));
        }
        first = false;
        f_10fb_draw_field(x, y, n);
    }
    for (s16 i = (s16)(n - 1); i > 0 && B((u16)(0x79e2 + i)) == ' '; i--) SB((u16)(0x79e2 + i), 0);
}

/* 1100:0AF4 - code name: framed field, prompt, input */
static void f_0af4_code_name(void) {
    /* GFX#27(0x1622, 0x1622): no-op on MCGA */
    f_c0f4_fill_xyxy(99, 0x55, 0xdd, 0x72, 8);
    f_c0f4_fill_xyxy(100, 0x57, 0xdc, 0x71, 5);
    f_c0f4_fill_xyxy(0x65, 0x58, 0xdb, 0x70, 8);
    f_c0f4_fill_xyxy(0x69, 0x65, 0xd7, 0x6e, 5);
    f_c018_line(0x65, 0x56, 0xdb, 0x56, 7);
    f_c018_line(0x67, 99, 0xd9, 99, 5);
    f_c018_line(0x66, 0x70, 0xda, 0x70, 5);
    f_c018_line(0x68, 0x65, 0x68, 0x6e, 7);
    f_c018_line(0xd8, 0x65, 0xd8, 0x6e, 7);
    f_8bf1_text_centered(STR(0x23b4), 0xa1, 0x5a, 2);   /* "Max's code name is:" */
    SB(0x79e2, 0);
    f_0ed2_input(0x6a, 100, 0xf);
    ds_sprintf_noargs(0x7e6c, 0x79e2);                  /* DS:7E6C code name */
    SCREEN_VIEW->bg = 5;
    /* GFX#27(0x1592, 0x15a2): no-op on MCGA */
}

/* ---------------------------------------------------------- skills */
/* 1100:0E1A - the four skill levels under the training pictures */
static void f_0e1a_skill_bars(const s16 *pts) {
    if (W(0x8092) != 0) SW(0x24ae, 0);                  /* CGA: no green */
    for (s16 i = 0; i < 4; i++) {
        static const u16 names[4] = {0x2488, 0x2490, 0x2495, 0x249f};   /* Average .. Awesome */
        if (pts[i] >= 0 && pts[i] <= 3) ds_sprintf(0x79e2, "%s", STR(names[pts[i]]));
        f1000_0602_fill(SCREEN_VIEW, (s16)(0x50 * i + 8), 0xbc, 0x40, 8, W((u16)(0x24a8 + 2 * i)));
        f_8bf1_text_centered(STR(0x79e2), (s16)(0x50 * i + 0x28), 0xbc, W(0x8092) ? 0xf : 0xe);
    }
}

/* 1100:0C70 - training picture and skill menu. practice = 1: choose a
 * skill to practise (returns it, -1 for Esc). practice = 0: hand out four
 * skill points (DS:A7B2 gets 2 bits per skill). */
s16 f_0c70_skills(s16 practice) {
    /* the original's frame: pts[0..3] at bp-12h, then the choice at bp-0Ah.
     * The loop below reads fr[4 - count], which is the choice when no point
     * was handed out. */
    s16 fr[5] = {0, 0, 0, 0, 0};
    s16 count = 0;
    f_c42a_load_pic(0x2457, 1);                         /* "training.pic" to page 1 */
    mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 320, 200, SCREEN_VIEW, 0, 0);
    /* GFX#27(0x1592, 0x15a2): no-op on MCGA */
    SW(0xac1c, 0);
    for (;;) {
        SCREEN_VIEW->bg = 5;
        if (practice == 0) f_0e1a_skill_bars(fr);
        ds_sprintf(0x79e2, "%s", STR(0x2464));
        for (int i = 0; i < 4; i++) {
            ds_strcat(0x79e2, UW((u16)(0x247e + 2 * i)));  /* skill names */
            ds_strcat(0x79e2, practice ? 0x2466 : 0x2472);  /* " practice\n " / " training\n " */
        }
        s16 sel = f_8f74_dialog(0x79e2, 0x5c, 0x19);
        fr[4] = sel;
        SW(0xac1c, sel);
        if (practice != 0) { SW(0xac1c, 0); return sel; }
        if (sel != -1 && fr[sel] != 3) { count++; fr[sel]++; }
        if (sel == -1 || count == 4) break;
    }
    s16 i = 0;
    for (; i < 4 - count; i++)
        if (fr[i] < 3) fr[i]++;
    f_0e1a_skill_bars(fr);
    if (fr[i] == 2) fr[i] = 1;
    for (i = 0; i < 4; i++) SW(0xa7b2, (s16)(W(0xa7b2) + (s16)(fr[i] << (i * 2))));
    f_c082_delay(0x3c);
    if (W(0x7de6) == 0) SW(0xa7b2, 0x55);
    SB(0xa7b3, B(0xa7b3) | 5);
    return fr[4];
}

/* ---------------------------------------------------------- 067E */
/* 1100:067E - gender, code name, difficulty, skills */
void f_067e_new_character(void) {
    SW(0x7e06, 0);
    SW(0x7e08, 0);
    SB(0x7e7c, 0xff);
    SW(0x807e, 0);
    SW(0x807c, 0);
    SW(0x7e18, 99);
    f_c42a_load_pic(0x1c5b, 1);                         /* "gender.pic" */
    mgr_19_copy_rect(G, PAGE1_VIEW, 0, 0, 320, 200, SCREEN_VIEW, 0, 0);
    ds_sprintf(0x79e2, "%s", STR(0x1c66));              /* "Select one..." */
    if (f_8f74_dialog(0x79e2, 0x60, 0x21) == 1) SB(0x8090, B(0x8090) | 2);   /* Maxine */
    f_0af4_code_name();
    ds_sprintf(0x79e2, "%s", STR(0x1c9e));              /* "Which difficulty level?" */
    SW(0x7de6, f_c182_clamp(f_8f74_dialog(0x79e2, 0x60, 0x81), 0, 3));
    f_0c70_skills(0);
}

/* ---------------------------------------------------------- world data */
/* 1100:4C2C - load WORLDn.DTA: cities (DS:8294, 22h bytes each) and
 * organisations (DS:A7BE, 24h bytes each) */
void f_4c2c_load_world(s16 n) {
    SB(0x3287, (u8)('0' + n));                          /* "world0.dta" */
    s16 ncity = 0x10, norg = 0x10;
    int h = msc_open(STR(0x3282), 0x8000);
    msc_read(h, &ncity, 2);
    msc_read(h, &norg, 2);
    msc_read(h, F->ds + 0x8294, (u16)(ncity * 0x22));
    msc_read(h, F->ds + 0xa7be, (u16)(norg * 0x24));
    msc_close(h);
}

/* 1100:11B7 - face bits of one of the people in DS:1CFE (10h bytes each) */
s16 f_11b7_face_bits(s16 p) {
    u16 b = (u16)(p << 4);
    s16 v = (s16)(W((u16)(b + 0x1d00)) * 2 + W((u16)(b + 0x1d0a)) * 4 - W((u16)(b + 0x1cfe)) + 1);
    for (s16 i = 0; i < 4; i++)
        v = (s16)(v + (s16)((u16)(W((u16)(b + 2 * i + 0x1d02)) - 1) << ((i * 3 + 4) & 0x1f)));
    return v;
}

/* ---------------------------------------------------------- PLOT.TXT */
/* 1100:75F9 - replace the first occurrence of each placeholder */
static void f_75f9_substitute(char *line, u16 names, u16 values, s16 n) {
    for (s16 i = 0; i < n; i++) {
        const char *ph = STR(UW((u16)(names + 2 * i)));
        char *p = msc_strstr(line, ph);
        if (p) {
            snprintf(STR(K(0xac6c)), 0x100, "%s", p);          /* DS:AC6C rest of the line */
            *p = 0;
            strcat(line, STR(UW((u16)(values + 2 * i))));
            strcat(line, STR((u16)(K(0xac6c) + strlen(ph))));
        }
    }
}

/* 1100:750D - append the text block under *KEY in a text file to DS:79E2 */
s16 f_750d_read_text(u16 file, u16 key, u16 names, u16 values, s16 n) {
    char line[256] = {0};
    MscFile *f = msc_fopen_rt(STR(file));
    s16 r = -1;
    if (f) {
        do {
            r = (s16)msc_fscanf_line(f, line, sizeof line);
            if (strcmp(line, STR(key)) == 0) break;
        } while (r != -1);
    }
    if (r == -1) {
        ds_strcat(K(0x79e2), K(0x3f00));                          /* "This information requires security clearance: " */
        ds_strcat(K(0x79e2), key);
        msc_fclose(f);
        return 0;
    }
    do { r = (s16)msc_fscanf_line(f, line, sizeof line); } while (line[0] == '*' && r != -1);
    do {
        f_75f9_substitute(line, names, values, n);
        if (strlen(STR(K(0x79e2))) + strlen(line) + 2 < 0x400) {
            strcat(STR(K(0x79e2)), line);
            ds_strcat(K(0x79e2), K(0x3ef7));                      /* " " */
        }
        r = (s16)msc_fscanf_line(f, line, sizeof line);
    } while (line[0] != '*' && r != -1);                    /* (the original needs a closing key) */
    msc_fclose(f);
    return 1;
}

/* 1100:74F0 */
s16 f_74f0_read_text(u16 file, u16 key) { return f_750d_read_text(file, key, K(0x3eca), K(0x3ed8), 7); }

/* 1100:8060 - wrap DS:79E2 at about n columns; '^' forces a line break */
void f_8060_wrap(s16 n) {
    s16 col = 0;
    for (s16 i = 0; i < (s16)strlen(STR(K(0x79e2))); i++) {
        if (B((u16)(K(0x79e2) + i)) == '^') {
            SB((u16)(K(0x79e2) + i), ' ');
            SB((u16)(K(0x79e3) + i), '\n');
            col = -1;
        }
        if (B((u16)(K(0x79e2) + i)) == '\n') col = -1;
        col++;
        if (col > n && B((u16)(K(0x79e2) + i)) == ' ' && B((u16)(K(0x79e3) + i)) != ' ') {
            SB((u16)(K(0x79e2) + i), '\n');
            col = 0;
        }
    }
    if (col > 0) ds_strcat(K(0x79e2), K(0x3fdc));                /* "\n" */
}

/* ---------------------------------------------------------- faces */
/* 1100:2C60 - one of the cut-out sprites (DS:9E9C) */
void f_2c60_sprite(s16 idx, s16 x, s16 y) {
    mgr_31_sprite(G, SCREEN_VIEW, x, y, UW((u16)(K(0x9e9c) + 2 * idx)));
}

/* 1100:7AFE - a face from its bits: sex, hair colour and 4 parts */
void f_7afe_face(s16 bits, s16 x, s16 y) {
    u16 b = (u16)bits;
    s16 x1 = (s16)(x + 1), y1 = (s16)(y + 1);
    s16 base = (b & 1) ? 0x28 : 0;
    f_2c60_sprite((s16)((b & 2) * 2 + 0x20 + base), x1, y1);
    f_2c60_sprite((s16)(((bits >> 4) & 7) + 0x18 + base), x1, y1);
    f_2c60_sprite((s16)(((bits >> 7) & 7) + 0x10 + base), x1, y1);
    f_2c60_sprite((s16)(((bits >> 10) & 7) + 8 + base), x1, y1);
    f_2c60_sprite((s16)(((bits >> 13) & 7) + base), x1, y1);
    if (B(K(0xae2c)) != 'C') {
        switch ((bits >> 2) & 3) {                          /* hair */
        case 0: mgr_03_recolor(G, SCREEN_VIEW, x, y, 0x20, 0x23, 0xb, 0xe); break;
        case 1: mgr_03_recolor(G, SCREEN_VIEW, x, y, 0x20, 0x23, 0xb, 6); break;
        case 3: mgr_03_recolor(G, SCREEN_VIEW, x, y, 0x20, 0x23, 0xc, 6); /* fall through */
        case 2: mgr_03_recolor(G, SCREEN_VIEW, x, y, 0x20, 0x23, 0xb, 5); break;
        }
    }
    SW(K(0x8bb8), -1);
}

/* ---------------------------------------------------------- advisor */
/* 1100:98A5 - the next dialogs play this animation (when animations are
 * on): name, x, y. Returns 1 if they will. */
s16 f_98a5_advisor(u16 name, s16 x, s16 y) {
    if (B(K(0x8090)) & 8) {
        if (strcmp(STR(name), STR(K(0x47ea))) == 0 || f_aaa0_disk_check(4, 0) != 0) {   /* "briefing.pan" */
            ds_sprintf(K(0x47fe), "%s", STR(name));
            u8 c = B((u16)(name + 3));
            SB((u16)(name + 3), 0);
            if (strcmp(STR(name), STR(K(0x47f7))) == 0) SW(K(0x47fc), 1);   /* "bld": building animations */
            SB((u16)(name + 3), c);
            SW(K(0x98e0), 1);
            SW(K(0x5d76), K(0x47fe));
            SW(K(0x5d7c), -1);
            SW(K(0x5d7e), x);
            SW(K(0x5d80), y);
            SW(K(0x5d82), -1);
            return 1;
        }
    }
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 320, 200, 5);
    SW(K(0x5d7e), x);
    SCREEN_VIEW->bg = 5;
    return 0;
}

/* 1100:9966 - put the dialog (left of the animation) onto the animation's
 * draw page so that the next frames keep it */
void f_9966_keep_dialog(void) {
    mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, W(K(0x47c0)), 200, PAGE1_VIEW, 0, 0);
    if (W(K(0x47fc)) != 0) {
        mgr_19_copy_rect(G, SCREEN_VIEW, 0, 0, 0xa0, 0x1e, PAGE1_VIEW, 0, 0);
        SW(K(0x47fc), 0);
    }
}

/* ---------------------------------------------------------- 0734 */
/* 1100:0734 - pick the case and give the first briefing */
void f_0734_first_briefing(void) {
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 320, 200, 5);
    SW(0xac1c, 0);
    for (s16 i = 0; i < 0x10; i++) f_c169_random(0xfff);
    if (W(0x7de6) == 0 && W(0x7e08) == 0) {
        SW(0x7df2, 0);                                       /* DS:7DF2 plot: the tutorial case */
    } else {
        s16 old = W(0x7df2);
        do SW(0x7df2, (s16)(f_c169_random(0xf) + 1)); while (old == W(0x7df2));
    }
    for (;;) {
        s16 i = 0;
        for (;;) {
            if ((i & 7) == 0) {
                SW(0x7e04, f_c169_random(3));                /* DS:7E04 world */
                f_4c2c_load_world(W(0x7e04));
            }
            SW(0x7df4, 0);
            SW(0x7df6, 0);
            SW(0x7df8, (s16)(f_c169_random(0xc) + 4));      /* DS:7DF8 organisation (not 0-3) */
            SW(0x7dfa, f_c169_random(0x10));                /* DS:7DFA city */
            SW(0x7e00, -1);
            i++;
            u16 org = ORG(W(0x7df8), 0x20);
            u8 sh = B(org);
            u32 bit = sh < 32 ? 1u << sh : 0;
            u32 used = (u32)UW(0x807c) | (u32)UW(0x807e) << 16;
            if (i < 999 && (bit & used) != 0) continue;
            if (W(org) == -1) continue;
            break;
        }
        u16 org = ORG(W(0x7df8), 0x20);
        SW(0x7dfc, f_11b7_face_bits(B(org)));
        u16 si = UW(org);
        SW(0x7dfe, (s16)(si & 0xff));
        if (UW((u16)(0x4a * W(0x7df2) + 0x1eb6)) & si) break;
    }
    ds_sprintf(0x28c0, "%s", STR(0x233e));                  /* "*PL0090" */
    SB(0x28c3, (u8)(W(0x7df2) / 10 + '0'));
    SB(0x28c4, (u8)(W(0x7df2) % 10 + '0'));
    SW(0xb30e, 4);                                          /* FUN_AC01(0, 4) */
    /* GFX#27(0x15d2, 0x15d2): no-op on MCGA */
    f_98a5_advisor(0x2346, 0, 0);                           /* "briefing.pan" */
    s16 r;
    do {
        SB(0x79e2, 0);
        r = f_74f0_read_text(0x2353, 0x28c0);               /* "plot.txt" */
        if (r != 0) {
            f_8060_wrap(0x28);
            f_8f74_dialog(0x79e2, 8, 0x95);
            f_173c_clear_text_area();
        }
        SB(0x28c6, (u8)(B(0x28c6) + 1));
    } while (r != 0);
    SW(0xae32, 1);
}
