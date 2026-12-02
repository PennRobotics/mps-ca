# CODE.EXE: decompilation progress

Written by `python3 tools/decomp/dc.py build CODE`; see [../DECOMP.md](../DECOMP.md).

| | functions | bytes of C code | |
|---|---|---|---|
| assembly that gives the original bytes | 53 of 53 | 8038 | 100% |
| C version (CODEF.EXE uses it) | 7 | 204 | 2.5% |
| C that compiles to the original bytes | 7 | 204 | 2.5% |
| ... and linked into CODE.EXE | 7 | 204 | 2.5% |

CODE.EXE: the same program (load image, relocations, registers, memory); the file differs only in the order of the relocation table (Microsoft C writes a code block's fixups last to first, MASM first to last: compiling a module from C gives the original order back)

CODEF.EXE: built (C wherever there is C); every near call lands on a function

The MicroProse segment (MPSA.ASM, MPSB.ASM) was assembly in the original too.

| _TEXT | bytes | function | state | match | |
|---|---|---|---|---|---|
| 001A | 330 | main | asm |  |  |
| 0164 | 25 | c_0164 | linked | 100.0% |  |
| 017D | 23 | c_017d_sound | linked | 100.0% |  |
| 0194 | 31 | f_0519 | asm |  |  |
| 01B3 | 1 | c_01b3 | asm |  |  |
| 01B4 | 1 | c_01b4 | asm |  |  |
| 01B5 | 1 | c_01b5 | asm |  |  |
| 01B6 | 311 | c_01b6_setup | asm |  |  |
| 02ED | 1280 | c_02ed_start | asm |  |  |
| 07ED | 118 | c_07ed_hint | asm |  |  |
| 0863 | 102 | c_0863_clear | asm |  |  |
| 08C9 | 206 | c_08c9_flicker | asm |  |  |
| 0997 | 131 | c_0997_blink | asm |  |  |
| 0A1A | 513 | c_0a1a_turn | asm |  |  |
| 0C1B | 329 | c_0c1b_redraw | asm |  |  |
| 0D64 | 138 | c_0d64_decoded | asm |  |  |
| 0DEE | 160 | c_0dee_clock | asm |  |  |
| 0E8E | 1231 | f_8f74_dialog | asm |  |  |
| 135D | 945 | f_9443_dialog_draw | asm |  |  |
| 170E | 88 | f_97f4_box | asm |  |  |
| 1766 | 89 | f_984c_frame | asm |  |  |
| 17BF | 193 | f_98a5_advisor | asm |  |  |
| 1880 | 82 | f_9966_keep_dialog | asm |  |  |
| 18D2 | 305 | f_99b8_get_key | asm |  |  |
| 1A03 | 41 | f_9ae9 | asm |  |  |
| 1A2C | 51 | f_9b12 | asm |  |  |
| 1A5F | 125 | f_9b45_joystick_menu | asm |  |  |
| 1ADC | 124 | f_9bc2_direction | asm |  |  |
| 1B58 | 34 | f_9c3e_button | asm |  |  |
| 1B7A | 306 | f_aaa0_disk_check | asm |  |  |
| 1CAC | 1 | c_1cac | asm |  |  |
| 1CAD | 1 | c_1cad | asm |  |  |
| 1CAE | 2 | c_1cae | asm |  |  |
| 1CB0 | 22 | f_bed0 | linked | 100.0% |  |
| 1CC6 | 22 | f_bee6 | asm |  |  |
| 1CDC | 22 | f_befc | asm |  |  |
| 1CF2 | 40 | f_bf12 | asm |  |  |
| 1D1A | 38 | f_bf3a | asm |  |  |
| 1D40 | 56 | f_bf60 | asm |  |  |
| 1D78 | 56 | f_bf98 | asm |  |  |
| 1DB0 | 72 | f_bfd0 | asm |  |  |
| 1DF8 | 32 | f_c018_line | asm |  |  |
| 1E18 | 33 | f_c038_text | asm |  |  |
| 1E39 | 41 | f_c059_text_transparent | asm |  |  |
| 1E62 | 56 | f_c082_delay | linked | 100.0% |  |
| 1E9A | 30 | f_c0ba | asm |  |  |
| 1EB8 | 28 | f_c0d8 | asm |  |  |
| 1ED4 | 42 | f_c0f4_fill_xyxy | asm |  |  |
| 1EFE | 26 | f_c11e | asm |  |  |
| 1F18 | 26 | f_c138 | asm |  |  |
| 1F32 | 23 | c_1f32_seed | linked | 100.0% |  |
| 1F49 | 25 | f_c169_random | linked | 100.0% |  |
| 1F62 | 30 | f_c182_clamp | linked | 100.0% |  |
