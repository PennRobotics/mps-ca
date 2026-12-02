# BUG.EXE port: status and notes (work in progress)

Status: **done.** The puzzle (`src/game/bug/bug.c`) and the clues a tap
gives (GAME's clue code, shared through the J() map: `src/game/bug/gmap.c`)
match the original in practice (levels 1 and 3), for wiretaps and car
tracers from GAME, and GAME taking each result back
(`tests/frontend/bug_*.cap`, `game_after_{bug,tracer,wiretap}.cap`;
`fuzz.py --bug`). `--polls N` (`# polls: N`) makes the simulated player
slow, so BUG's clock can run out in a check; `tools/re/bug_solve.py` finds
tile swaps that tap phones on a board (from a data dump).

## Layout

Code segment 10E8 (image 0xE80), DGROUP paragraph 0xA63 (image 0xA630,
0x5540 bytes initialised), stack DS:8FE0-97E0, overlay thunk table CS:0196
(like FINAL, unlike GAME/CODE's 010A): GFX#2 grab_sprite, #3 recolor, #7
pool_shrink, #12 get_pixel, #17 pool_init, #19 copy_rect, #26 apply_block
(1000:00CA picks it for MCGA/CGA, own code for EGA/Tandy), #27 EGA palette
(no-op), #31 sprite (thunk 1000:026F), MISC#0 = 040E, SND#1 = 045B.
Unpacked image CRC/length: compute like CODE (`code.c` has the recipe).

## What BUG is

The electronics game: a circuit board (6 columns x 5 rows of tiles, plus
column 6) switches ten signal lines to phones (or the car tracer) and
alarms at the right edge; the player swaps tiles against a clock. States:
4 (tap phones, from GAME), 12 (car tracer, from GAME's "trace the car"),
16 (practice, from FINAL). Tapped phones give clues through GAME's clue
code, which BUG contains (see "Shared with GAME").

## Library (BUG → FINAL), from `tools/re/funcmatch.py BUG FINAL`

Exact: 58B2=8F74 dialog, 5D81=9443, 6D48=AAA0 disk check, 659E=A2F6 save
state, 6985=A6DD load state, 836A=D504, 62F6=99B8 get key, 6455=9B17 flush,
6500=9BC2 joystick dir, 657C=9C3E button, 6E7E=C018 line, 6E9E=C038 text,
6EBF=C059 text (transparent), 6F5A=C0F4 fill xyxy, 6EE8=C082 delay,
6FCF=C169 random, 6FE8=C182 clamp, 7290=C42A load pic, 7180=C31A, 61E3=98A5,
618A=984C frame, 6132=97F4 box, 8E48=E05C strcpy, 8E08=E01C strcat,
8EA6=E0BA strlen, 8F7C=E190 itoa, 770A=C8A4 exit, 429D=7C67 face card,
471A=80E4 text, 1000:0602 fill.
Other encodings only (pairs in `extra_BUG.txt`): 31B8=6B82 4C22=85EC
22E0=5CAA 2911=62DB 37FD=71C7 44AD=7E77 282E=61F8 2C6F=6639 2D22=66EC
2E8F=6859 3FC8=7992 4A9D=8467 4B98=8562 49B9=8383 48E9=82B3 40C4=7A8E
272B=60F5 27CC=6196. dsmap2 conflicts (e.g. 4706 → 1760/2B4A, the two
"00:00:00") come from BUG-own code resembling FINAL code; check any K()
the port uses against them.

Key mappings: FINAL 8090→5C26 flags (4 sound, 0x10 joystick, 0x20
practice), 4B58→2F08 screen view, 1570→155A page-1 view, 7DE6→1652
difficulty, A7B0→7FBC dialog no-wait, ABF8→8206 (the dialog's quit
variable is BUG's done flag), 8092→5C2C CGA, AE2C→8438 graphics letter.

## Shared with GAME (not in FINAL)

`/tmp`-free tools: `tools/re/calltwins.py BUG GAME FUN_10e8_1882:FUN_10f7_3fa6 ...`
walks twin functions and pairs their callees. Identical shapes (operands
differ): 1882=3FA6 clue (its tail 1FCE-2175 is outside Ghidra's function;
GAME's empty FUN_03EA there is BUG 1613, the clue display), 5371=10C7,
5727=147D, 5262=0FB8, 272B=4E4F, 27CC=4EF0, 49B9=070F, 7224=D740,
71E4=D700, 2FE9=570D, 282E=4F52, 2911=5035, 2C6F=5393, 2D22=5446,
2DEF=5513, 2E58=557C, 2E8F=55B3, 2F44=5668, 2FC9=56ED, 31B8=58DC,
37FD=5F21, 3B43=7B99, 3C2F=7C85, 4134=81A6, 429D=830F, 471A=0470,
4805=055B, 495D=06B3, 4B50=08A6, 4B98=08EE, 4EE2=0C38, 5029=0D7F,
5171=0EC7, 51B6=0F0C, 5227=0F7D, 25CE=4CF2 (wait key), 2175=4899,
22E0=4A04, 020E=0337 (sound). Differences: 15FF=3C87 is a plain dialog
(58B2) in BUG; 3FC8 is FINAL's 7992 without GAME 801E's organisation mark;
029C=3CDD both draw a sprite (GFX#31, table DS:764C in BUG).
TAC also contains this clue code (its strings have "Source:", "Related
Clues"); CHASE does not.

**Done (Phase B):** a second map J() (GAME offset → running program's,
identity for GAME) beside K(): `CaProg.gmap`; `tools/re/jmap.py BUG
tools/re/jpairs_BUG.txt src/game/bug/gmap.c 96=174 ...` pairs the operands
of the twin functions (`jpairs_BUG.txt`, from `calltwins.py`, plus the
clue function with its tail and 4A1E=0774) - 426 offsets; ambiguous ones
are left out or given by hand (the site table's fields). `portcalls.py
g_3fa6_clue g_830f_face_card g_0470_text` lists the GAME port functions
BUG runs (21, in clue.c, plan.c, world.c, report.c); `jwrap.py` wrapped
their GAME offsets in J() (only those that differ in BUG; values such as
coordinates and masks stay plain), and the table macros take J(base). The
clue display is a hook (`P->clue_shown`: GAME's FUN_03EA is empty, BUG
draws the camera, 1613). For TAC: make `jpairs_TAC.txt`, run jmap.py for
TAC; offsets missing from its map abort with a message.

## BUG data (BUG offsets)

1652 level: main sets clamp(difficulty - skill + 1, 0, 3), skill = bits
6-7 of block +0x4E; 8F96 the difficulty before (17BB uses it; **the
original never restores 1652, so the state it saves carries the level as
the difficulty** - keep). 7DB4 seconds left: clamp(10 - (block+0x48)/5, 2,
10) * 60, halved for the car tracer; 6056 car tracer (state 12). 7636 = 1
before loading env.sve. Views: 2F08 → DS:2EF6 screen, 155A → DS:1548 page
1, 1650 → DS:163E page 2 (sprites). 5C28/5C2A camera.pic sprites,
773C 32 8x8 sprites + 777C 12 16x16 (bugs.pic). Grid DS:843C 40x25 words
(x*0x32 + y*2): bits 0-7 connections (dirs N NE E SE S SW W NW; dx table
DS:0092 = 0 1 1 1 0 -1 -1 -1, dy DS:00A2 = -1 -1 0 1 1 1 0 -1; DS:0090=0,
DS:00A0=-1 are read for dir -1), 0x100 = current flowing. Tiles DS:594C
[e*10 + r*2] (e 0-6, r 0-4): &0x3F type (0-11), 0x80 shown, 0x40 locked.
Tile logic table DS:00B2: type*16 + (in1*2 + in0)*4 → out0 (+0), out1 (+2).
Line values DS:750A, 14 rows of 10 words (0x14 bytes): row 2e = column e's
inputs, row 2e+1 its outputs (DS:751E + e*0x28 + r*4), routed into row
2e+2 (DS:7532 + e*0x28) by PERM DS:747E [e*0x14 + line*2] (6 x 10 words);
row 13 = DS:760E the ten final outputs; DS:7622 alarm flags (outputs 0 at
the first evaluation). 5C30 tile in hand, 5C24 cursor column (0-5), 5C2E
row (0-4), 8206 done, 675A result (taps), 747A alarms set off, 8C0C phones
tapped now, 5C22 best so far, 675C tick counter, 8274 = clamp(level*2+6,
0, 11), 1654 palette blocks (0x11 bytes each), 5542 message buffer, 39FE
itoa buffer, 5944/5948 clue display position, 6758 face to show, 8FD8 /
8C0E organisation / city for the clue.

## Decoded functions (to port literally)

main 0018: 7636=1; load state "env.sve" (A6DD); 8F96=1652; level, time
(above); if env[0]==12 {6056=1; 7DB4/=2}; env[0]=0xFF; (bind overlays);
SV font 1, bg 0xF; GFX#27; GFX#17; load camera.pic page 2; 5C28 =
grab(2, 0,0, 0x92,0x66); 5C2A = grab(2, 0xC8,0, 0x48,0x3D); GFX#7; 02DC;
GFX#27; load board.pic page 0; seed 6FB8 (time()&0x7FFF → 5C20, srand);
0395; flush; do 10BC while 8206==0; env[8]=5*675A; env[9]=B(747A);
env[0] = practice ? 0x11 : 0; save state "env.sve" (659E); 020E(0); 186B(4);
disk check(practice ? 1 : 2, 1).

02DC: GFX#17; 44AD (=f_7e77_grab_faces); GFX#27; load bugs.pic page 2;
773C[j*16+i] = grab(2, i*8, j*8+0x10, 8, 8) (j<2, i<16); 777C[i] =
grab(2, i*16, 0, 16, 16) (i<12); GFX#7.

0395 setup: 8274 = clamp(level*2+6, 0, 11). Grid from board.pic: cell
(x<40, y<25) bit k set when get_pixel(0, dx[k]*2 + x*8+4, dy[k]*2 + y*8+4)
== (5C2C ? 3 : 10). Then repeat { count=0; for e<6 { flag=0; for r<5 {
x=e*4+7, y=r*4+1; k=random(3); k<=1: grid[x][y], [x+1][y], [x][y+1],
[x+1][y+1] = 0x44; PERM[e][2r]=2r, [2r+1]=2r+1; if flag {count++;
grid[x][y]=0x41, [x+1][y]=5, [x][y-1]=0x12, [x+1][y-1]=0x90, [x][y-2]=9,
[x+1][y-2]=0x21, [x][y-3]=0x50, [x+1][y-3]=0x14; PERM[e][2r]=2r-1,
PERM[e][2r-1]=2r}; flag=1. k==2: 0x48, 0x24 / 0x42, 0x84 (same cells);
PERM[e][2r]=2r+1, [2r+1]=2r; flag=0 } } } until level*4 <= count <=
level*4+4 (the grid is not cleared between tries - stale cells stay).
LV rows 0-13 = -1, LV[0][i] = (i&3)==0 || (i&3)==3. For e=1..5:
grid[e*4+7][0x11] |= 0x10 (byte at -0x7BA0) and grid[e*4+8][0x11] |= 0x10
(-0x7B6E). Then repeat { tiles[e][r] = clamp(random(level+6)+level, 0,
11), column 6 again while < 4; 09CC(0); sum = sum of 760E, pairs = count
of i where 760E[i&~1] and 760E[(i&~1)+1] both set } until sum == 6 -
level/2 and (pairs == 0 or pairs/2 <= 4 - level). Then for e<7, r<5:
random(3)+1 >= level or e==6 → tile |= 0x80 (random drawn for every
cell). Then n=0; while n < level*2 { e=random(6), r=random(5); t=tile;
if t > 3 && !(t & 0x40) && (e != 5 || level == 4) { t |= 0x40; if level
!= 4: t |= 0x80; n++ } }. Draw: locked: recolor(SV, e*32+0x27, r*32+5,
0x12, 0x17, 2→8) and (3→8), lines (e*32+0x28, r*32+5)-(.., r*32+0x18) and
at e*32+0x37, colour 8; shown: 14E8(t, e*32+0x28, r*32+8, 0). 5C30 =
clamp(random(level+6)+level, 0, 11); reset LV as above; 09CC(1); cursor
(3, 2); 14E8(B(596E)&0x80 ? tile(3,2) : -1, 0x88, 0x48, 1).

09CC(anim): fill(SV, 0x9A, 0xB1, 0xC, 0x10, 8); 02BC((5C30&0x3F)+0x20,
0x98, 0xB1); if anim && 675C==0: 0EFD(7, 0x14, 0, 1). For e<7, r<5:
out0/out1 from the logic table; if anim and changed: 0EFD(e*4+7, r*4+1
(+2 for out1), 2, value); e<6: route through PERM. If anim: 8C0C=0; for
i<10: x = (i&1 ? 0x18 : 0) + 0x108 + 2, y = i*16, v = 760E[i]: alarm
(7622[i]): copy_rect(page2, v ? 0x12 : 2, 0x20, 0xC, 0x10, SV, x, y),
v → 747A++. Phone: if 8C0C == 5C22 && v == 0: sound 0x1D; not car:
copy (v ? 0x22 : 0x32), v==0 → 8C0C++, > 5C22 → 5C22 = 8C0C, not
practice → 17BB(8). Car: copy (v ? 0x42 : 0x52), v==0 → 8C0C++, > 5C22 →
5C22 = 8C0C, save screen to page 1, "Car tracer " + itoa(8C0C*20) +
"% complete" into 5542 (never shown), restore. Then SV bg = 1; 747A → 186B(0),
sound 0x1E, dialog "Alarm!!!" (100, 0x51), 675A=0, 8206=1. goal = car ? 5
: 6 - level/2; if goal <= 8C0C or 7DB4 == 0: time left → (not car: not
practice → 17BB(8F96 << 4); "Phone taps completed.") (car: "Car tracer
installed."), sound 0x2E; else "Time expired." (+ not car: itoa(8C0C) +
" phones tapped."); + (747A ? itoa(747A) : "No") + " Alarms"; bg 0xF;
dialog (100, 0x51); 675A = 8C0C; 8206 = 1. (Runs also when anim == 0.)

0EFD(x, y, dir, value): loop { cell = grid[x][y]; if !cell || dir == -1
return; grid = (cell & 0xFF) + (value ? 0x100 : 0); 0FF1(x, y, dir);
next=-1; for k<8, k != (u8)(dir+4)&7, cell bit k: first → next, others →
0EFD(x+dx[k], y+dy[k], k, value); dir = next; x += dx[next]; y +=
dy[next] (next = -1 reads DS:0090/00A0); if 675C && 7DB4 > 1 {1077(1);
delay(1)} }. 0FF1(x, y, dir): for each set bit k of cell: sprite = cell &
0x100 ? (k == ((u8)(dir+4)&7) ? 0x10 : 0x18) + k : k; 02BC(sprite, x*8,
y*8). 02BC(i, x, y) = GFX#31(SV, x, y, W(773C+2i)); 029C same with 764C.

1077(n): for i<n { 675C++; if (675C & 7) == 0 { 7DB4--; 153E; if 7DB4
== 0: 09CC(i) - the original passes the loop counter left on the stack }
186B(675C & 3) }. 186B(n) = GFX#26 block DS:1654 + 0x11*n (MCGA).
153E: 7DB4 → "hh:mm:ss" at DS:1760; fill(SV, 0x100, 0xB8, 0x30, 9, 0);
bg 0; text(1760, 0x104, 0xB9, 7). 14E8(t, x, y, hl): copy_rect(page2, hl
? 0x11 : 1, 0x37, 0xE, 0x13, SV, x+1, y-1); t != -1 → 02BC((t&0x3F)+0x20,
x, y). 020E(n): sound flag → SND#1(n). 020D: empty.

10BC (one step): 1077(1); key=-1, joy=0; joystick flag → FUN_9BC2
direction (none in the port), button 0 → key 0xD + flush; key != -1 →
joy=1. If MISC#0 (no key) and key == -1 → end. key==-1 → get key.
Directions (switch at CS:1442 for codes 1-27; arrows Home/PgUp/End/PgDn):
1 N 0x4800, 2 NE 0x4900, 3 E 0x4D00, 4 SE 0x5100, 5 S 0x5000, 6 SW 0x4F00,
7 W 0x4B00, 8 NW 0x4700: redraw cursor tile unhighlighted (14E8(t or -1,
.., 0)), col = clamp(col+dx, 0, 5), row = clamp(row+dy, 0, 4), redraw
highlighted. Enter/space: locked → end; hidden → 14E8(t, .., 1), 1077(10);
swap: old = 5C30; 5C30 = t & 0x3F; tile = old + 0x80; 14E8(old+0x80, ..,
1); sound 0x1C; 09CC(1). Esc: 675A = 8C0C, 8206 = 1. Alt-Q: screen to
page 1, bg 0xF, dialog "Are you sure..." (0x50, 0x51), Yes → env[0]=0xFF,
exit; restore. Alt-P: save, fill black, 7FBC=1, "PAUSED" (0x80, 0x51),
get key, restore. Alt-S: sound on → 020E(0); toggle bit 4. End: delay(joy
? 0x14 : 5).

17BB(effort): screen to page 1; 186B(4); 5944=0xA0, 5948=0x64; keep
level, 1652 = 8F96; GFX#27; 1882 = clue(8FD8, 8C0E, effort, 1, 0)
(GAME's g_3fa6_clue; needs Phase B); GFX#27; restore level; 186B(675C &
3); restore screen. 1613 (clue display, GAME's empty 03EA): camera sprite
5C28 at (clamp(5944-0x92, 0x1F, 5944), clamp(5948-0x66, 0x31, 5948)),
face card 6758 (if > -1), sprite 5C2A if 6758 == -2, texts via 471A,
frame (618A) unless 675E == 1, else random lines... (rest not decoded:
disassemble 1705-17BA).

## Next steps

1. Write `src/game/bug/bug.c` from the notes above (Phase A: practice,
   state 16; 17BB → not-ported stop when not practising), add to the
   Makefile and `tools/covert.c` (`bug.exe` branch), `compare.py`
   (IGNORE_BUG from the CRT ranges, stack 0x8FE0), record checks from a
   FINAL electronics practice block (`space,down,down,enter,DIFF,down,
   down,down,enter`; DIFF as in `practice_code_level*.cap`).
2. Phase B (J map, shared clue code), then states 4 and 12 from GAME
   (`game_watch_trace.cap` gives a state-12 block; a wiretap check from a
   building gives state 4).
3. Then CHASE (no clue code), TAC (clue code, via J).
