/* FINAL.EXE: loading a saved game (CV0.SVE .. CV3.SVE) and reading the
 * state that the previous program left (ENV.SVE). */
#include "final_int.h"
#include "../../core/fileio.h"
#include <stdio.h>
#include <stdlib.h>

/* 1100:A295 - is there a disk in the drive? The original verifies a
 * sector of A: or B: through the BIOS; the port has no floppy drives and
 * every drive letter means the save folder. */
s16 f_a295_disk_ready(s16 drive) {
    (void)drive;
    return 1;
}

/* 1100:A12E - "Which drive contains your saved game files?" (DS:5DF0 = 1)
 * or "...your Save Game disk?". Returns the drive (0 = A:) or -1, and puts
 * its letter into the file name at DS:4834 ("a:cv0.sve"). */
s16 f_a12e_choose_drive(void) {
    s16 drive = (s16)(msc_dos_getdrive() - 1);
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 0xc8, 0);
    s16 k;
    do {
        ds_sprintf(K(0x79e2), "%s", STR(W(K(0x5df0)) ? K(0x494d) : K(0x4988)));
        u16 n = (u16)strlen(STR(K(0x79e2)));
        SB((u16)(K(0x79e2) - 1 + n), (u8)(drive + 'A'));  /* over the last character */
        ds_strcat(K(0x79e2), K(0x49c1));                    /* ":\n\n    Press drive letter and..." */
        ds_strcat(K(0x79e2), K(0x49fe));                    /* "    Press Escape to cancel.\n" */
        SW(K(0xa7b0), 1);                                   /* draw only */
        lib_dialog(K(0x79e2), 0x50, 0x50);
        k = f_99b8_get_key();
        if (k == 'A' || k == 'a') drive = 0;
        if (k == 'B' || k == 'b') drive = 1;
        if (k == 'C' || k == 'c') drive = 2;
        if (k == 'D' || k == 'd') drive = 3;
        if (k == 0x1b) drive = -1;
    } while (k != 0x0d && k != 0x1b);
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 0xc8, 0);
    if (drive != -1 && f_a295_disk_ready(drive) == 0) {
        ds_sprintf(K(0x79e2), "%s", STR(K(0x4a1b)));       /* "No Disk in Drive A.\n" */
        u16 n = (u16)strlen(STR(K(0x79e2)));
        SB((u16)(K(0x79e2) - 3 + n), (u8)(drive + 'A'));
        lib_dialog(K(0x79e2), 0x64, 0x50);
        return -1;
    }
    SB(K(0x4834), (u8)(drive + 'a'));
    return drive;
}

/* 1100:9D3B - list == 1: add the slot's line to the menu text at DS:79E2
 * (returns 1 if the file is there); list == 0: load it. */
s16 f_9d3b_slot(u16 name, s16 list) {
    ds_sprintf((u16)(name + 6), "%s", STR(K(0x483e)));         /* "sve" */
    if (list == 0) {
        f_a6dd_load_state(name);
        SB(K(0x8090), B(K(0x8090)) & 0x7f);
        return 1;
    }
    int h = msc_open(STR(name), 0x8000);
    SW(K(0x5df4), (s16)h);
    if (h == -1) {
        ds_strcat(K(0x79e2), K(0x489d));                          /* " (EMPTY)\n \n \n" */
    } else {
        msc_lseek(h, 0x3f0, 0);
        msc_read(h, F->ds + K(0x9bf0), 0x28e);                 /* DS:7DF2 of the saved game */
        msc_lseek(h, 0x2a, 0);
        msc_read(h, F->ds + K(0x5df6), 2);                     /* its DS:7DE6, the difficulty */
        ds_strcat(K(0x79e2), K(0x4842));                          /* " Max '" */
        ds_strcat(K(0x79e2), K(0x9c6a));                          /* code name */
        ds_strcat(K(0x79e2), K(0x4849));                          /* "' Remington: 00" */
        ds_strcat(K(0x79e2), f_e190_itoa(W(K(0x9c16)), K(0x5de0), 10));
        ds_strcat(K(0x79e2), K(0x4859));                          /* " rank\n ... " */
        ds_strcat(K(0x79e2), K(0x9c0a));
        ds_strcat(K(0x79e2), K(0x4865));                          /* ": " */
        ds_strcat(K(0x79e2), UW((u16)(K(0x367c) + 2 * (W(K(0x9c06)) % 12))));
        ds_strcat(K(0x79e2), K(0x4868));                          /* " " */
        ds_strcat(K(0x79e2), f_e190_itoa((s16)(W(K(0x9c08)) / 0x5a0 + 1), K(0x5de0), 10));
        ds_strcat(K(0x79e2), K(0x486a));                          /* ", " */
        ds_strcat(K(0x79e2), f_e190_itoa((s16)(W(K(0x9c06)) / 12 + 1990), K(0x5de0), 10));
        switch (W(K(0x5df6))) {
        case 0: ds_strcat(K(0x79e2), K(0x486d)); break;           /* " (Local)" */
        case 1: ds_strcat(K(0x79e2), K(0x4876)); break;           /* " (National)" */
        case 2: ds_strcat(K(0x79e2), K(0x4882)); break;           /* " (Regional)" */
        case 3: ds_strcat(K(0x79e2), K(0x488e)); break;           /* " (Global)" */
        }
        ds_strcat(K(0x79e2), K(0x4898));                          /* ".\n \n" */
    }
    msc_close(W(K(0x5df4)));
    return W(K(0x5df4)) != -1 ? 1 : 0;
}

/* 1100:9C60 - choose a saved game and load it. Returns the slot or -1. */
s16 f_9c60_load_menu(void) {
    SW(K(0x5df0), 1);
    if (f_a12e_choose_drive() == -1) return -1;
    ds_sprintf(K(0x79e2), "%s", STR(K(0x481e)));                 /* "Select Load File...\n" */
    SW(K(0x9f8e), 0);
    for (u16 k = 0; k < 4; k++) {
        SB(K(0x4838), (u8)('0' + k));
        if (f_9d3b_slot(K(0x4834), 1)) SW(K(0x9f8e), (s16)(UW(K(0x9f8e)) | shl16(1, (int)k)));
    }
    s16 r = lib_dialog(K(0x79e2), 4, 0x10);                    /* three lines a slot */
    SW(K(0xb07c), r);
    if (r >= 0) SW(K(0xb07c), (s16)(r / 3));
    if ((UW(K(0x9f8e)) & shl16(1, UW(K(0xb07c)) & 0x1f)) == 0) SW(K(0xb07c), -1);
    if (W(K(0xb07c)) != -1) {
        SB(K(0x4838), (u8)(B(K(0xb07c)) + '0'));
        if (f_9d3b_slot(K(0x4834), 0) == 0) SW(K(0xb07c), -1);
    }
    f_aaa0_disk_check(1, 1);
    return W(K(0xb07c));
}

/* 1100:A055 - write the saved game `name` ("a:cv0" + "sve"): open it first
 * to see that it can be written, then FUN_A2F6. Returns 0 if not. */
static s16 f_a055_save_file(u16 name) {
    ds_sprintf((u16)(name + 6), "%s", STR(K(0x4921)));         /* "sve" */
    int h = msc_open(STR(name), 0x8301);
    SW(K(0x5df4), (s16)h);
    if (h == -1) {
        ds_sprintf(K(0x79e2), "%s", STR(K(0x4925)));           /* "File Error: " */
        ds_strcat(K(0x79e2), name);
        ds_strcat(K(0x79e2), K(0x4932));                        /* "\n" */
        lib_dialog(K(0x79e2), 100, 0x50);
        return 0;
    }
    msc_close(h);
    SW(K(0xa7b0), 1);                                           /* draw only */
    ds_sprintf(K(0x79e2), "%s", STR(name));
    ds_strcat(K(0x79e2), K(0x4934));                            /* "\n ... save in progress.\n" */
    lib_dialog(K(0x79e2), 4, 100);
    f_a2f6_save_state(name);
    return 1;
}

/* 1100:9F20 - choose a slot and save the game there. DS:5DF2 would hold
 * the DOS critical error (the original hooks INT 24h around the writes,
 * 1000:001D/0042); the port's file system has none. */
void f_9f20_save_menu(void) {
    SW(K(0x5df2), 0);
    SW(K(0x5df0), 0);
    if (f_a12e_choose_drive() != -1) {
        ds_sprintf(K(0x79e2), "%s", STR(K(0x48ab)));           /* "Select Save File...\n" */
        for (u16 k = 0; k < 4; k++) {
            SB(K(0x4838), (u8)('0' + k));
            f_9d3b_slot(K(0x4834), 1);
        }
        SW(K(0xac1c), W(K(0xb07c)));                            /* the last slot (a line, not a slot's three) */
        s16 r = lib_dialog(K(0x79e2), 4, 0x10);
        if (r >= 0) r = (s16)(r / 3);
        if (r != -1) {
            SB(K(0x6c), 1);                                     /* INT 24h handler in */
            SW(K(0xb07c), r);
            SB(K(0x4838), (u8)(r + '0'));
            if (f_a055_save_file(K(0x4834))) {
                ds_sprintf(K(0x79e2), "%s", STR(W(K(0x5df2)) == 0 ? K(0x48c0) : K(0x48d6)));   /* "Game has been saved." / "NOT" */
                if (W(K(0x5df2)) == 0xd) ds_strcat(K(0x79e2), K(0x48e7));    /* "Write access denied.\n" */
                if (W(K(0x5df2)) == 0x1c) ds_strcat(K(0x79e2), K(0x48fd));   /* "Disk Full.\n" */
                ds_strcat(K(0x79e2), K(0x4909));                /* "Press key to continue.\n" */
                lib_dialog(K(0x79e2), 4, 0x80);
            }
            SB(K(0x6c), 0);                                     /* and out */
        }
    }
    f1000_0602_fill(SCREEN_VIEW, 0, 0, 0x140, 0xc8, 5);
    f_aaa0_disk_check(W(K(0x1664)), 1);
}

/* 1100:A6DD - the reverse of FUN_A2F6: "env.sve" is read from COVERT.EXE's
 * memory after the shared block, other names from a file whose first
 * 0x3F0 bytes replace the block from +0x10 (except the overlay segments at
 * +0x60). The graphics letter comes back only from memory. */
s16 f_a6dd_load_state(u16 name) {
    u8 *env = F->mc->env;
    int h = -1;
    if (strcmp(STR(name), STR(K(0x4a38))) == 0) {             /* "env.sve" */
        SW(K(0x5e0c), 0x400);
    } else {
        h = msc_open(STR(name), 0x8000);
        SW(K(0x5e0e), (s16)h);
        if (h == -1) {
            ds_sprintf(K(0x79e2), "%s", STR(K(0x4a40)));         /* "File Error: " */
            ds_strcat(K(0x79e2), name);
            ds_strcat(K(0x79e2), K(0x4a4d));                      /* "\n" */
            lib_dialog(K(0x79e2), 100, 0x50);
            return 0;
        }
        u8 keep[6], buf[0x3f0];
        SW(K(0x5df8), 0x4c0 + 0x10);                           /* far pointer DS:5DF8 -> block + 0x10 */
        memcpy(keep, env + 0x60, 6);
        memset(buf, 0, sizeof buf);
        msc_read(h, buf, 0x3f0);
        memcpy(env + 0x10, buf, 0x3f0);
        memcpy(env + 0x60, keep, 6);
        SW(K(0x5e0c), 0);
    }
    for (int i = 0; i < STATE_NFIELDS; i++)
        memcpy(F->ds + K(STATE_FIELDS[i].var), env + STATE_FIELDS[i].off, 2);
    if (W(K(0x5e0c)) != 0) SB(K(0xae2c), env[0x44]);
    SW(K(0x8092), B(K(0xae2c)) == 'C');
    for (int i = 0; i < STATE_NPARTS; i++) {                /* FUN_A684 */
        u16 n = state_part_len(i);
        if (W(K(0x5e0c)) != 0) {
            u16 at = UW(K(0x5e0c));
            SW(K(0x5df8), (s16)(0x4c0 + at));                  /* the block's offset in COVERT.EXE */
            if ((size_t)at + n <= ENV_SIZE) memcpy(F->ds + K(STATE_PARTS[i].off), env + at, n);
            SW(K(0x5e0c), (s16)(at + n));
        } else {
            msc_read(h, F->ds + K(STATE_PARTS[i].off), n);
        }
    }
    if (W(K(0x5e0c)) == 0) msc_close(h);
    return 1;
}

/* The saved game FUN_A2F6 would write for a state that was handed over in
 * memory (a shared block an earlier run left): the block from +0x10, then
 * the regions, with the city's name copied into DS:7E0C. Tests
 * make saved games this way. */
bool final_save_from_env(const u8 *env, const char *dosname) {
    s16 people, events, city;
    memcpy(&people, env + 0x3e, 2);                         /* DS:9FA2 */
    memcpy(&events, env + 0x40, 2);                         /* DS:9E88 */
    memcpy(&city, env + 0x20, 2);                           /* DS:AE36 */
    size_t len = 0, cities = 0;
    for (int i = 0; i < STATE_NPARTS; i++) {
        s16 n = STATE_PARTS[i].n;
        if (STATE_PARTS[i].off == 0x8294) cities = len;
        len += n == -1 ? (size_t)(u16)(people * 0x30) : n == -2 ? (size_t)(u16)(people * 6)
             : n == -3 ? (size_t)(u16)(events * 0x2c) : (size_t)(u16)n;
    }
    if (0x400 + len > ENV_SIZE) return false;
    u8 *regions = malloc(len);
    if (!regions) return false;
    memcpy(regions, env + 0x400, len);
    size_t at = cities + 0x22 * (size_t)(u16)city;
    if (at + 0x22 <= len) {
        size_t n = 0;
        while (n < 0x22 && regions[at + n]) n++;
        memmove(regions + 0x1a, regions + at, n);
        regions[0x1a + n] = 0;
    }
    char path[1400];
    ca_resolve_write(dosname, path, sizeof path);
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(env + 0x10, 1, 0x3f0, f) == 0x3f0 && fwrite(regions, 1, len, f) == len;
    if (f && fclose(f) != 0) ok = false;
    free(regions);
    return ok;
}
