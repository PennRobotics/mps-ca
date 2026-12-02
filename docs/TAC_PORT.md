# TAC.EXE port

Status: **ported** (milestone 9). Everything TAC.EXE does is ported and
identical to the original under the emulator: the state load, the
building, the password, the sprites, the equipment screen, the way in,
the main loop (the player walking, jumping, sneaking, shooting, throwing
grenades, setting traps, searching, opening furniture and safes, taking
photographs - with the clue or the floor safe's secret they give -,
planting bugs, the computer: the password and the database), the guards
(coming in, patrolling, opening furniture, noticing the player, the
alarm, cover, shooting, grenades, gas, stun), the view, the plan, the
clock, leaving, the end (the block, ENV.SVE, the disk check). Checks:
`tests/frontend/practice_tac.cap`, `tac_practice.cap` (61 captures),
`tac_break_in.cap` (the computer), `game_after_tac.cap`;
`fuzz.py --tac` (combat practice at the four difficulties and GAME's
break-in): 86 random runs identical (screens, data segment, sounds,
block), and again with the blocks copied at every difficulty x combat
skill and in states 1, 7, 8 and 10 (40 more runs). DOSBox (combat practice
at difficulty 1, FINAL's seed found from the wall clock): the equipment
screen with the building's plan and the first room 28 turns in, clock
included, pixel-identical. The joystick: see NOTES.md (Input);
`joy_tac.cap` checks the equipment and Max with it. A game controller (the
port's): the joystick's first button picks what the thing in front asks
for - open, photograph, bug, the computer, search (`play.c`'s
`c_pad_action`, `tests/port/pad_tac.cap`) - where the original fired at a
guard in the sights, else searched; a press counts at once (FINAL's 9B17
does not wait for the release); the other buttons type space, F5, F7-F10, 5
and Alt-P (`tests/port/pad_tac_keys.cap`).

The levels: DIFF (DS:CF42) is the career difficulty (block +0x3A); LEVEL
(DS:91E0) = DIFF - combat skill (block +0x4E bits 0-1) + 1, +1 in state 8,
+1 later than day 50/DIFF (DS:8DD0), 0 at difficulty 0, at most 4, +1 at
the site of the case's local agent; it sets the guards' numbers, aim,
alertness and grenades.

Keys: the arrows (and Shift+keypad) jump - the manual's word for
B90E = 4, which clears furniture -, the keypad's digits walk: TAC sets the
BIOS NumLock flag for its movement (10 places, `tac_numlock`) and the
port's keyboard follows that flag, not the host's. `--combine-arrows`
(not in the original): during the movement the arrows walk, Shift+arrows
jump, and two arrows held go diagonally (the platform turns them into the
keypad's words, repeating them while held; `tests/unit/keys.c`).
`--letter-pad` (not in the original either): during the movement the keys
in the places of I O P / K L ; / , . / are the keypad's 7 8 9 / 4 5 6 /
1 2 3 (by scan code, so the block is the same on any layout), Shift and
NumLock as for the keypad; the left hand keeps Shift, Space, S D F and
F1-F10. None of these keys does anything in the original's movement; with
Ctrl or Alt (Alt-P) and outside the movement they stay what they are.

## Layout

Code segment 10E8 (image 0xE80), DGROUP paragraph 0x10E3 (image 0x10E30,
0x8DD0 bytes initialised, BSS after), stack DS:D48E-DC8E, entry
00E8:D7C8, image 0x19C00 bytes, CRC 0xDABA5AF1, overlay thunks at
1000:0196 (like FINAL and BUG). Seed DS:9B66 = time() & 0x7FFF
(10E8:D1EC = GAME's D4D4); the building itself comes from
srand((city + 13) x (organisation + 7) x 23 + (FINAL's seed & 0x3FFF)).

318 functions (64.7 KB): 156 are FINAL's library (exact twins, K() via
`src/game/tac/dsmap.c` from `dsmap2.py` + `tools/re/extra_TAC.txt`, which
`twinpairs.py` made from every exact twin and the dialog BAE6/8F74), about
20 GAME's clue code (J() via `src/game/tac/gmap.c`, `jmap.py TAC
tools/re/jpairs_TAC.txt ... 94=6fe 96=700 98=702 9a=704 9b=705 9e=708
a0=70a a2=70c`), 130 TAC's own (33 KB).

Ghidra traps: near calls to 10E8:F180-FFFF (the C runtime) show as
FUN_1000_(x - F180) with wrong arguments (FUN_1000_00AA is itoa at F22A,
FUN_1000_0BA0 abs at FD20, 0BB6 srand at FD36, 0DEC/FF6C the long
shift); 79EA's decompile is garbage (a jump table) - use the annotated
disassembly (`tools/re/annot.py TAC_unp.exe TAC.functions.txt 0x10e3
FUN_10e8_xxxx`).

## Data (TAC offsets)

- A1E4 mode: 0 state 1 (break-in) and 13 (practice), 1 state 7, 2 state 8,
  3 state 10 (a small building). 9B68 option flags, 9B6C CGA, 9B72 what
  the player takes, bit 1 << the box on the equipment screen (1 pistol,
  2 UZI, 4 camera, 8 bugs, 0x10 safecracking kit (probably: to be
  confirmed by 2D10), 0x20 gas mask (a gassed room), 0x40 Kevlar vest
  (3 hits), 0x80 motion detector (guards on the plan up to 0x100 away,
  not 0x60), 0x100 << i grenades, 0x800 assorted, 0x8000 the floor plan).
- D48A organisation, CBBA city (FINAL B374, AE36), BDDC the site, 91E0 the
  guards' skill (0-4), CF42 difficulty, CF88 guards left to place.
- The map, 40 x 32 cells (x * 0x20 + y): CF8A walls (bit d = side d, 0
  north 1 east 2 south 3 west), B40A room, 91EE tile (FF floor, 0-7 walls
  via DS:1FF0, 8+d doors, 0x0C-0x3C furniture: 0x14-byte records at
  DS:019A + 0x14 t: sprite x, y, flags, room types, name; 0x3C the
  MacGuffin, 0x3D its guard). Rooms A05E + 0xE r: x y w h, +4/+6 the rooms
  it opens on (16-bit `1 << r`, sign-extended: rooms 16+ never count), +8
  flags (1 dropped, 2 known), +A type (DS:00B2, 0x16 each), +C distance in
  doors (6CB1). Doors 96F8 + 5 i: room, room, x, y, direction (CF46 of
  them). B912 the room the player comes for, 96EE the exit.
- People C870 + 0x1C i (0 the player, 1-8 guards): +0 flags (0x80
  present, 1 leaving the room, 2 hit, 4 crouching, 8 out of sight), +2 x,
  +4 y (pixels, cell x 16 + 8), +6/+8 the cell he goes to (-1 none), +A
  frame, +C facing (1 north .. 8 north-west), +E doing, +10 shooting, +12
  room, +14 waiting, +16 has noticed the player for, +18 has seen him for,
  +1A out of it for (gas, stun; 9999 for good). BB72/BB7C the player,
  1C42 his facing, B90E 1 walking 2 searching 4 jumping (the manual's word: arrows,
  Shift+keypad; it clears furniture), BB60 sneaking,
  96F6 the clip, 8DD6 clips, CBAC hits taken, C88A gassed.
- Guard i's way: DS:438E + 0x500 i, steps per cell from where he goes
  (6EC9: BFS with the queue at 709A/719A, no cutting corners past
  furniture); he steps to the neighbour one less. A1AE + 2 r the frame
  each room was last visited, B91A + 2 r the distances to the post (96EE).
- Grenades and traps 9D78 + 10 k (16): +0 x +2 y +4 direction +6 frames to
  go (-0x3F the bang .. 0; -9999 remote-controlled (F8), -9998 booby trap)
  +8 type (0 hurts, 1 gas, 2 stuns; +0x80 the guards'; -1 free).
- The alarm: C86E its room, 91EA its clock (frames), A03A/A05C the cell of
  the noise; A8EC the frame count (the clock, 60 a second).
- Password C846 (5-9 small letters from text.dta), C98C dots.

## Done

main 0018, 44E4 building (45DA, 534F, 46CB, 4838, 4931, 4D3A, 4EAD,
4F8D), 38BB password (text.dta: msc_fseek/msc_fscanf_word in crt.c), D1EC
seed, 5B2D sprites, 79EA equipment, 7E72 kit, 7E0C film, 540C plan, 070E
the way in, 6CB1 alarm, 7155 guard places, 34E2 closing, 0662 sound,
063D, 34C0 dialog; the loop: 0BCB turn, 0F4C player, 5674 room, 3407
status line, B969 clock, 5CA6 guards (74EE, 757F, 7615 line of sight,
7821 goal, 6B78/6C44 the next room, 6E34 door cell, 6EC9 way, 5962 tile,
792E/78B2 directions), 1B32 view, 225D shots, 26B0 grenades, 2553 throw /
trap, 2C8D down; CF7C = FINAL's AAA0.

`src/game/tac/`: tac.c (main, setup, equipment, kit, alarm, guard
places), map.c (the building, the password), play.c (turn, player, room,
status), guards.c, view.c.

## Functions (by file)

- actions.c: 2FC9 the cell in front, 347C message, 39A1 a password
  letter, 2D10 search, 3081 photograph, 3573 the floor safe, 32E6 bug,
  33CA/3A3E the computer, 3B0B its screen, 4078 input (FINAL's 0ED2 with
  a keyboard flush, Esc = -1, NumLock; its field 42D6 = FINAL's 10FB,
  now K()-mapped), 3C1C the database (people, cities, organisations,
  activities, the four), 4392 the answer as a photograph.
- GAME code TAC shares (J()): 3FA6 clue (8106), 0978 document (B4A6,
  now J()-mapped: two string pairs added by hand to gmap.c, 1DF8=363A
  1DFB=363D), 5446/5668 activity (95A6/97C8), 4F52 fact (90B2), 0774
  presence text (B2A2), 08A6 name (B3D4).
- The clue code's rumours (the end of 3FA6, after its jump table): Ghidra's
  function ends at the switch, so the map lacked what only the cases use
  (" " DS:2B37, " in " 2B39, the building 4E4F = 8FAF) and a rumour of the
  third kind stopped the port ("GAME's data at DS:2B37 has no address in
  this program"). jmap.py now reads whole functions (recursive descent,
  switch tables followed); `jpairs_close.py` adds the twins of the twins'
  callees (8FAF/4E4F, B16D/063F, B321/07F3, the dossier family 9A3C/58DC,
  A081/5F21, A84C/801E, B23D/070F...); through GAME's maps TAC also got
  FINAL's " ... " (3FDE = 2F24) for a partly decoded transcript in an
  arrest's dossier. Where GAME calls its empty 03EA after a rumour, TAC
  calls 4392: the photograph's frame (`clue_shown`). `tac_rumours.cap`
  plays a case with nothing left to find.

A break-in from GAME, checked against DOSBox: a session played there from a
new game through FINAL, GAME's clues and menus, a break-in at the Mossad
active cell (the plan, the doors, the lounge paused, a minute in, out by
the same door) and back to GAME; its screenshots are captures of
`dosbox_final.cap`, `dosbox_game.cap`, `dosbox_tac.cap` and
`dosbox_game_after.cap` (recorded under the emulator with the seeds found
from DOSBox's clock), so the original in DOSBox, the original under the
emulator and the port draw them alike; `tests/reference/dosbox_break_in.txt`
lists them and `tests/static/dosbox_points.py` checks the list. TAC reads a
key once a turn and then empties the keyboard (10E8:0F4C's flush): a key
that comes between the two is lost, so the recorded keys come one poll
apart (`--polls 1`), as DOSBox's presses did.

## Emulator / compare changes

- `machine.c`: no sound request is logged after the test's last capture
  (the original is stopped there; the port runs on to its next check).
- `covert --test`: checks may build on each other 8 deep (tac_break_in is
  five checks from a new game); up to 8192 keys and captures (there were
  512, and longer runs ended early, "keys used up").
- `fuzz.py --tac-case`: GAME's break-in with the camera and the safecracking
  tools, a walk that goes until something stops him and then opens and
  photographs what is ahead; also from a block whose case has nothing left
  to find (`exhausted()`: every participant's facts, the sites' and the
  reports' flags known), where every photograph's clue is a rumour.
- `fuzz.py --tac-walk`: the same played by `tests/emu/tacbot.py`, a player
  dosrun.py asks for each key (`--bot`): it reads the building and Max from
  TAC's data, walks him to every piece of furniture (the floor safes first;
  rooms only through their doors' two halves, which he opens; over furniture
  with a jump), opens and photographs it, presses Enter while a page waits
  (DS:A8EC, the turn count, standing still); the keys it chose (keys.txt) go
  to compare.py. A random walk never reached a floor safe in 400 runs; this
  reaches all eight of its building (`tac_walk_floor_safes.cap`).

- `mgraphic.c`: a new sprite pool goes after the pools still allocated
  (TAC keeps three: the camera's, the people's, the equipment's);
  pool_shrink records the size used.

- `dosrun.py`: tac.exe (DGROUP 0x10E3, thunks 0x196, seed 9B66); INT 10h
  AH=03 (TAC's int86(0x10), meant for INT 16h's repeat rate).
- `compare.py` IGNORE_TAC: page 3, stdio/heap, the int86 registers, the
  COVERT segment, PAN/picture decoding, LZW state, sprite handles, PAN
  sprite slots.
