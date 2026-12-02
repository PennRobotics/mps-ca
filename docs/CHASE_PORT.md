# CHASE.EXE port

Status: **done** (milestone 8). `src/game/chase/chase.c` ports all of
CHASE's own code; the library it shares with FINAL runs through K()
(`src/game/chase/dsmap.c`, 216 pairs: `tools/re/dsmap2.py CHASE`,
`gen_dsmap_c.py CHASE`, plus `tools/re/extra_CHASE.txt` from the dialog
twins 36EB/9443 and 321C/8F74). CHASE has no clue code, so no J() map.

Layout: code segment 10DF (image 0xDF0), DGROUP paragraph 0x663 (image
0x6630, 0x3E80 bytes of initialised data, BSS after), stack DS:69E0-71E0,
entry 00DF:489C, image 0xA4B0 bytes, CRC 0xADA8F954, overlay thunks at
1000:010A. Seed: DS:455C = time() & 0x7FFF (10DF:42C0).

## What it does

States: 3 (GAME: follow a car) and 14 (FINAL: driving practice) give mode
0 (DS:16F4), 5 mode 1, 6 mode 2 (shaking off pursuers: car 0 is the
player's, no car selection, Esc does not end it). The city is the same
every time: srand(city × 0x7B) before the map (24×24 blocks DS:4788: low
bits the streets, high nibble the tile), 0xC0 streets closed, 16 sites
(only those in the city's DS:457E mask are drawn, with the organisation's
name). Cars DS:4290 + 0x14 each: x, y, direction, F6 (suspect: seen this
frame; player: autopilot F10; pursuer: has seen you), last seen x/y, next
turn (the suspect: direction last seen), attention, gear, type (bits 0-1
speed, 2 tracker, 3 handling (U-turns), 4-5 conspicuousness). A frame is a
second on the clock; gear g moves on DS:17B0[g] of every 6 frames.

Keys (only from frame 0x21): arrows the next turn, = - gears, space the
other car, F10 autopilot (follows where the suspect was seen going,
DS:42AC; with a tracker, where he is), a/F1 arrest when face to face,
e/F2 (and a/F1 otherwise): car 0 at a site ends it (mode 2: you dash
into the building; mode 0: "lost track"), s d f game speed,
Alt-P/S/Q, Esc gives up. The suspect heads for his destination; drawing
too much attention (attention > 2 × DS:6846) makes him speed up, turn at
random and finally notice (DONE 2). At his destination he stops; seeing
him there in the next 0x100 - 0x40 × level frames follows him home
(result 1). Hand-back: +9 result, +A attention × 25 (0-100), +F minutes,
+4E the game speed (`& 0xF7FF | speed << 10`: bit 10 is never cleared),
state 0 or 0x11 after practice.

## Quirks kept

- The shift-up sound test compares the gear with `(type + 2) & 3`, not
  `(type & 3) + 2` (the limit the gear gets).
- FUN_3190 (is the suspect at a site?) leaves its distance unset for sites
  not in the city's mask: the original compares a stack word, which is the
  return offset 3C6B of the MISC#1 call in FUN_3C60 (always called right
  before, from FUN_0DC6), so such sites are skipped.
- The close-up's tiles are not drawn while it shows block (0,0) at first
  (DS:23BE/23C0 start at 0).
- Mode 1 sets no closing message: the dialog shows what DS:3E86 last held.
- 2C51 copies the dashboard frame from chase.pic rows 101-200: row 200 is
  past the picture, in the 1536 bytes after the page's 64000. With MCGA
  graphics that is the next DOS block: CHASE allocates page 3 and then the
  sprite pool, which DOS puts right after it, so the row shows the pool's
  first sprites (bytes 184-303 of the pool). The port lays DOS memory out as
  DOSBox does (`src/core/dosmem.c`) and shows the same pixels; checked in
  DOSBox with "MCGA". (With "VGA", EGRAPHIC.EXE keeps pages in video memory
  and the row reads zeros, which an earlier version of this note described.)

## Fixes this needed elsewhere

- `mgraphic.c`: pages allocated by a program (CHASE's page 3) came from
  segment 0x4000, where the sprite pool was mapped too: the pool moved to
  0x7000 and pages take the first free slot from 0x2000. Each program's
  pages and pools are freed when it exits (`mgr_mark`/`mgr_release` in the
  launcher, as DOS does), so long sessions no longer pile up regions.
  A second pool still gets a new block: FINAL's time-off scene relies on
  the first pool's sprites surviving it.

## Checks

- `practice_chase.cap` (FINAL, the block for driving practice),
  `chase_practice.cap` (state 14: cars, gears, turns, autopilot, the other
  car, speeds, pause, sound, e/a, Esc), `chase_follow.cap` (state 3 from
  GAME, Esc), `chase_follow_home.cap` (both cars on autopilot follow the
  suspect home), `game_after_chase.cap` / `game_after_chase_lost.cap`.
- `fuzz.py --chase`: driving practice at the four difficulties and GAME's
  follow block, also handed over as states 5 and 6; random keys and
  speeds. 53 of 53 runs identical (one needed a larger emulator budget,
  DOSRUN_MAX).
- DOSBox: the car selection (seed 12401) is identical except the blinking
  row's phase, and a frame 103 polls into the chase is pixel-identical.
