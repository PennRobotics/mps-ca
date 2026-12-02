# covert-engine

A C11 + SDL2 reimplementation of the Sid Meier's Covert Action (1990, DOS) engine.
The goal is 1:1 behaviour with the original executables. Every image, string, table
and palette is loaded from **your own game files** at runtime. No game content is
compiled into this source tree.

Target release: **DOS version 447.01**. `catool info` checks your files against it.

## Status (all six game programs are ported; now checking whole cases)

`build/covert` runs the game the way COVERT.EXE does. Ported so far: the
graphics driver, all four sound drivers (AdLib, Roland, PC speaker, Tandy), and everything FINAL.EXE does before
GAME.EXE starts: the intro, the main menu with all four entries, character
creation, briefings, case generation, the Hall of Fame, loading a saved
game, and practice; all of GAME.EXE's own code (the case between the
action sequences); CODE.EXE, the code-breaking mini-game; BUG.EXE,
the electronics mini-game; CHASE.EXE, the car chases; and TAC.EXE, the
break-ins.

| Part | State | Checked against the original |
|---|---|---|
| MGRAPHIC.EXE (MCGA/VGA driver), all 51 routines except #21 (scaled sprites, which no program calls) | ported | byte-identical to the real driver code run under an emulator: 25 routines × 60 random cases (`make difftest`); the rest through the screen checks |
| LABS splash, TITLE2 → CREDITS intro (pacing, key rules) | ported | all 220 distinct frames identical and in order; tick-for-tick timing |
| Main menu, dialogs, Alt-A/S/J, Alt-Q quit | ported | pixel-identical |
| Create a character: code name, sex, face, skill points, first briefing (BRIEFING.PAN, advisor), case generation, face check, next briefing | ported | every screen, the data segment and the 16 KB state handed to GAME.EXE identical to the original run under an emulator |
| Hall of Fame (FAME.DTA) and the five time-off scenes (FINAL3/4.CAT) | ported | same |
| Load a saved game (drive prompt, CV0-3.SVE list, resume in GAME.EXE or start the next case) | ported | same |
| Practice: menus, hand-over to the mini-game, the code-breaking message, coming back (state 17) | ported | same |
| ASOUND.CA (AdLib driver): music, effects, car engines, tension music, and the timer it reprograms (the game's clock runs at 20.29 or 18.76 Hz with it) | ported; the card is emulated with Nuked OPL3 | every OPL register write, the timer and the driver's memory identical to the real driver run under an emulator (`make difftest`); the intro music lines up with a DOSBox recording; the game's sound requests match the original's |
| Saved games | done | the same file as the original's; saved and loaded four ways (original/port), under the emulator and in DOSBox |
| The end: all 26 MasterMinds caught (or 120 cases) | done | retirement and back to DOS; checked against the original and in DOSBox with a changed save |
| RSOUND.CA (Roland MT-32 driver through an MPU-401): uploading its sounds to the MT-32 (42 SysEx messages), music, effects, car engines, tension music, the same timer as AdLib's music mode | ported; the MT-32 is emulated with Munt and **your own MT-32 ROMs** (`--mt32-roms`); without them the driver runs silently | every byte sent to the MPU-401, the timer and the driver's memory identical to the real driver run under an emulator (`make difftest`; every path of the driver but one command no sound uses); with Munt's test ROMs (no sound samples) the upload is accepted and the music starts and stops where AdLib's does; not yet heard with real ROMs |
| ISOUND.CA (PC speaker driver): tones with trills and slides, noise effects, the click BUG waits for, the timer it switches between 60.88 and 300 Hz | ported; the speaker (PIT channel 2) is emulated | every byte written to the speaker's ports, the timer and the driver's memory identical to the real driver run under an emulator (`make difftest`); the intro's notes match a DOSBox recording |
| The joystick: MISC.EXE's centring and reading (auto-ranging), the buttons, the calibration at the first run, Alt-J, and every place the programs use it (menus and dialogs, BUG's cursor, TAC's equipment and Max, GAME's airport and clues) | ported; a game controller through SDL, the stick in eight directions, its other buttons (the port's) as the keys | identical to the originals under the emulator with a modelled game port (`tests/frontend/joy_*.cap`: FINAL, GAME, TAC, BUG, CHASE, CODE); the other buttons give the original's screens where they type its keys (`tests/port/pad_tac_keys.cap`, `pad_chase.cap`, `pad_bug.cap`), the first button's choice in a building is the port's own (`tests/port/pad_tac.cap`); the PC joystick part tried with an 8BitDo SN30 Pro |
| TSOUND.CA (Tandy 1000 driver): five voices on the 3-voice + noise chip, music, effects, engines, tension music | ported; the chip (SN76496 / NCR 8496) is emulated | every byte written to the chip, the timer and the driver's memory identical to the real driver run under an emulator (`make difftest`); the intro music's pitches match DOSBox's Tandy sound |
| GAME.EXE, stage 1: a new case starts - time passes and the enemy's plan advances, the first clues come in (clue cards, dossiers, teletype reports), the chief's briefing | ported | every screen and the data segment identical to the original run under an emulator, through the whole simulation (`tests/frontend/game_case_start.cap`) |
| GAME.EXE, the rest: the city screen and its buildings (wiretap, break-in, watching, following or tracing a car), the CIA building (Data Section reviews and summaries, scans, wire taps, accusing the double agent, Sam, coded messages), the airport and the flight, the hotel (lounge, sleeping, save, load), interrogations, being caught | ported (all of GAME's own code) | every screen, the data segment, the block handed to the next program and the saved game identical to the original run under an emulator, on the paths the checks take (`tests/frontend/game_*.cap`); break-in results checked with the block TAC hands back, or with it changed: captured suspects and their interrogation, Max caught (exchange, cell, escape), wounds, a prisoner's bust-out (`game_after_tac.cap`, `game_interrogation.cap`, `game_caught*.cap`, `game_wounded.cap`, `game_bustout.cap`) |
| What FINAL does after a case: the chronology, the Efficiency Report, the plot explained, time off, the Hall of Fame entry, the career record, promotion, retirement, Continue / Save / End / Change Difficulty, the next case | ported | every screen, the data segment and the block for the next case identical to the original after a case slept through (`tests/frontend/final_after_case.cap`) |
| CODE.EXE, the crypto workstation: the substitution (two cipher letters for one at the higher levels), hints, F1/F10, pause, the clock, decoding, the hand-back to GAME or to FINAL after practice | ported | every screen, the data segment and the block handed back identical to the original run under an emulator at levels 0-3 (`tests/frontend/code_*.cap`); a practice session in DOSBox gives the same screens (the clock aside, which runs on real time there); GAME's handling of the result too (`game_after_code.cap`) |
| BUG.EXE, the electronics boards: wiring, tiles, current tracing, phones and alarms, the clock, pause, wiretaps with the clues they give (GAME's clue code, shared), the car tracer, the hand-back | ported | screens, data and block identical to the original under an emulator in practice at levels 1 and 3, for wiretaps and car tracers from GAME (`tests/frontend/bug_*.cap`, `fuzz.py --bug`); GAME taking each result back (`game_after_*.cap`) |
| CHASE.EXE, the car chases: picking the two cars, the city map (the same streets for a city every time), the driver's view and the close-up, gears, turns, autopilot and tracker, the suspect's driving and noticing, following him home, arrests, shaking off pursuers, the hand-back | ported | screens, data, sounds and block identical to the original under an emulator in driving practice and from GAME (`tests/frontend/chase_*.cap`, `fuzz.py --chase`, also for states 5 and 6); GAME taking the result back (`game_after_chase*.cap`); the car selection and a frame of a chase identical to DOSBox |
| TAC.EXE, the break-ins: the building (rooms, doors, furniture, the password), the equipment, the way in, the player (walking, jumping, sneaking, shooting, grenades, traps, searching, safes, photographs with their clues and the floor safe's secrets, bugs, the computer and its database), the guards (patrols, noticing, the alarm, cover, shooting, grenades, gas and stun), the clock, leaving, the hand-back | ported | screens, data, sounds and block identical to the original under an emulator in combat practice and after GAME's break-in (`tests/frontend/tac_*.cap`, `fuzz.py --tac`: 126 random runs, also at every difficulty x combat skill and in states 7, 8, 10; `fuzz.py --tac-case`: photographs, safes and searches in a real case, also one with nothing left to find, where they give rumours, `tac_rumours.cap`; `fuzz.py --tac-walk`: a bot walks Max to every piece of furniture, all eight floor safes included, `tac_walk_floor_safes.cap`); GAME taking the result back (`game_after_tac.cap`); the equipment screen and the first room identical to DOSBox, and a whole break-in from a new game in DOSBox (FINAL, GAME, the plan, the lounge, out again, GAME after it: `dosbox_*.cap`, `tests/reference/dosbox_break_in.txt`) |
| Whole cases: the case clock (the enemy's plan moving at noon and midnight, clues as they come in), the action programs in between, FINAL's debrief | in progress | `fuzz.py --game`: from a new game at every difficulty, GAME played by a bot that reads the menus (`gamebot.py`: break-ins, wiretaps, watching and following, the Crypto Branch, the hotel, flights) or random keys; break-ins by `tacbot.py` (the furniture, then out); each program the state calls for on the original's result, compared at every step |
| DOS memory: the blocks COVERT.EXE and each program have, laid out as in DOSBox, so memory runs out where it does there (the original leaks an animation each time a key cuts one short) | done | the emulator and the port use the same model, measured in DOSBox; the CHASE dashboard row that shows the sprite pool's bytes is identical to DOSBox (MCGA) |
| Milestone 1: formats, palette, fonts, PAN player, EXEPACK, viewer | done | see `docs/NOTES.md` |

How it is checked: the intro and menus against DOSBox 0.74-3 captures of the
original 447.01 (VGA, AdLib, keyboard, `cycles=fixed 6000`). The port is
the MCGA driver (MGRAPHIC.EXE); the setup menu's "VGA" choice loads
EGRAPHIC.EXE, which looks the same but keeps its pages in video memory, so
memory-dependent behaviour is compared with "MCGA" chosen. All six
programs against the originals run under an emulator (`tests/emu/`,
itself checked against DOSBox), comparing the screen at every key press,
the program's data segment, the sound requests and the state it hands on.
The recorded runs (`tests/frontend/*.cap`, each also as a variant where
the program runs on between keys, so that animations are compared frame by
frame) are replayed by `make check`,
with a static check that every data address the programs' shared code can
reach has its place in each program (`tests/static/mapcheck.py`); `make
emucheck` compares new random key sequences. Details in `docs/NOTES.md`.

## Build (Linux)

```sh
sudo apt install build-essential pkg-config libsdl2-dev   # SDL >= 2.0.12
make                     # builds build/covert, build/catool and build/caview
                         # (make MT32=0: without the MT-32 emulator, no C++ needed)
make check GAME=/path/to/your/covert/files
make difftest GAME=...   # optional: driver ports vs the originals (pip install unicorn)
make emucheck GAME=...   # optional: FINAL.EXE port vs the original (pip install unicorn pillow)
```

`GAME` is the folder that holds `COVERT.EXE`, `FINAL.EXE`, `*.PIC` and so on.
File names are matched case-insensitively. A recorded run that reads a game
file you changed (a fixed `CRIME12.DTA`: `final_last_plot_again.cap` and its
idle twin) says it is skipped instead of failing: it was recorded with the
shipped file.

## Play

```sh
build/covert /path/to/game
```

The original's keys work as in DOS: arrows, Enter/Space/F1, Esc; Alt-A
toggles animations, Alt-S sound, Alt-Q quits. Alt+Enter toggles fullscreen.
The keypad follows the BIOS's NumLock flag, not the host's: in a building
TAC turns it on, so the keypad walks and Shift+keypad (or the arrow keys)
jumps, as in DOS; the NumLock key toggles it elsewhere.
**Joystick.** The first game controller (or joystick) is the PC joystick: the
D-pad or the left stick moves it, the bottom face button is its first button
and the right one its second (by place: A and B on an Xbox pad, B and A on a
Nintendo-style one such as the 8BitDo SN30 Pro). The stick counts in eight
directions, all the way: the programs take a diagonal only near the corners of
the square, which a round stick never reaches. With `--joystick` the game
starts as after INTRO.EXE's "Joystick and Keyboard": FINAL asks you to push the
stick to the upper-left corner and press the button, then to the lower-right;
Alt-J turns the joystick on and off in menus and in the buildings (each time on,
it takes the stick's position as the centre), as in the original. The joystick
moves menu selections (the first button chooses, the second goes back), the
cursor in electronics, Max in a building. Without a controller the stick counts
as centred.

A game controller does more than DOS's two buttons could (`--pad classic`:
only those, the original's way). The other buttons type what the keyboard
did, and in a building the first button does what the thing in front of Max
asks for. A press counts at once and once: the original waited for the
button to be let go before it acted, and held the game still meanwhile. By
place, with the SN30 Pro's labels:

| button | in a building (the joystick on) | car chase | electronics |
|---|---|---|---|
| bottom (B) | opens what is shut, photographs it, plants a bug, sits at a terminal searched for its letter, or searches (shuts what is open) | arrest face to face, else the suspect at a site (F1) | takes and puts tiles |
| right (A) | sneaks; with the stick, jumps that way | | done (Esc) |
| left (Y) | | the other car (space) | |
| top (X) | fire (space) | autopilot (F10) | |
| L2, R2 (back) | a grenade near, far (F5, F7) | a gear down, up | |
| L, R | a trap at Max's feet (F9), the traps go off (F8) | a gear down, up | |
| left stick's button | sneak on, off (5) | | |
| Select | the next kind of grenade (F10) | | |
| Start, Home | pause (Alt-P, the original's: "PAUSED" until a key) | pause | pause |
| D-pad, left stick | walk | the way at the next corner (arrows) | the cursor |

The car chase never read the joystick, so there the buttons work with or
without `--joystick`; code breaking takes letters from the keyboard.

When the game asks which drive holds your saved games, any letter will do:
saved games are read from the save folder (see `--save-dir`), then the game
folder. INTRO.EXE's text-mode hardware questions are replaced by options:

| Option | Meaning |
|---|---|
| `--sound A\|R\|I\|T\|N` | sound card the game is told about: A AdLib (default), R Roland MT-32, I PC speaker ("IBM sounds"), T Tandy 1000, N none |
| `--mt32-roms DIR` | with `--sound R`: the folder with the MT-32 ROMs (default: the game folder and DOSBox Staging's folders), see below |
| `--wav FILE` | also record what the sound card plays to a WAV file |
| `--adlib-timing` | with `--sound N`: still run the BIOS clock at the AdLib music rate (20.29 Hz) |
| `--joystick` | "Joystick and Keyboard": the first game controller is the joystick (see below) |
| `--pad classic` | a game controller as the PC joystick only: two buttons, the first one firing or searching in a building, as in DOS |
| `--fast` | skip the reference machine's load pause on the splash screen |
| `--combine-arrows` | in a building: the arrow keys walk, Shift+arrows jump, and two arrows held go diagonally (not in the original, where the arrows only jump and the keypad walks) |
| `--letter-pad` | in a building: the keys I O P / K L ; / , . / (by place: ; is Ö and / is - on a German keyboard) are the keypad's 7 8 9 / 4 5 6 / 1 2 3 - they walk, L sneaks, Shift+key jumps, and the left hand keeps Shift, Space, S D F and F1-F10; for keyboards without a keypad (not in the original) |
| `--scale N`, `--fullscreen`, `--no-aspect` | window |
| `--seed N` | fixed random seed instead of the clock (`A,B,...`: one per program started, in turn) |
| `--virtual-clock` | time passes only while the game waits: fast and repeatable |
| `--script FILE` | scripted keys, screenshots and screen checks (`tests/frontend/*.cas`) |
| `--record DIR` | save every distinct frame, for comparison with captures |
| `--save-dir DIR` | where saved games (CV0-3.SVE) and FAME.DTA are read first and written (default: the game folder) |
| `--fixes on\|off` | the port's fixes of the original's bugs (see Fixes): on by default; off plays exactly as the original |

**Roland MT-32.** With `--sound R` the game gets the Roland driver, which talks
to an MT-32 through an MPU-401. The MT-32 is emulated by Munt, which needs the
ROMs of a real unit: a control ROM and a PCM ROM (for instance
`MT32_CONTROL.ROM` and `MT32_PCM.ROM`, the files DOSBox and Munt use; the
two halves of each chip also work). They are not part of the game. Without
`--mt32-roms DIR` the program looks in the game folder, its `mt32-roms`
folder and where DOSBox Staging keeps them (`~/.local/share/dosbox/mt32-roms`,
`~/.local/share/mt32-rom-data`, `/usr/local/share/mt32-rom-data`,
`/usr/share/mt32-rom-data`, `~/.config/dosbox/mt32-roms`). Files are
recognised by content, whatever their names. An MT-32 with the old firmware (1.04-1.07,
what Covert Action was made for) is preferred if there are several; the later
MT-32s and the CM-32L/LAPC-I also work. The program says on start which ROMs
it took, or that it found none (then the game runs with the Roland driver but
silently).

## Fixes

The port plays as the original did, bugs included, except for the bugs below, which it fixes unless you
start it with `--fixes off`. The checks run without fixes, as the original, unless one says
`# fixes: on`.

- **Animations in dialogs.** The original frees a dialog's animation (the advisor talking, the building
  in "Watch the building") only if the dialog closes while it still plays. Once a key has stopped it,
  or it has played to its end, its memory stays taken, and after a few of those the next picture does
  not fit: back at a building after Esc, the binoculars show a black screen. The port frees it then.
  `tests/frontend/game_watch_again.cap` is the original's black screen, `tests/port/game_watch_again_fixed.cap`
  the same keys with the fix.

## Asset viewer

```sh
build/caview /path/to/game            # browse images, animations, fonts, text
build/caview /path/to/game --item TITLE2.PAN+CREDITS.PAN --adlib-timing
```

| Key | Action |
|---|---|
| Tab / 1-4 | mode: Images, Animations, Fonts, Text |
| Left / Right, Home / End | previous / next item, first / last |
| PgUp / PgDn | Text: switch table; elsewhere: jump 10 |
| Space, `.`, R | pause, single-step, restart animation |
| T | tick rate 18.21 Hz (BIOS) ↔ 20.29 Hz (AdLib music mode) |
| P | image palette: in-game (colour 5 = black) ↔ the driver's raw table |
| F12 | screenshot (`caview_NNN.png`, 320x200 indexed, comparable to DOSBox) |
| Alt+Enter | fullscreen |
| Esc / Q | quit |

Options: `--scale N`, `--fullscreen`, `--no-aspect` (square pixels, integer
scale), `--mode images|anims|fonts|text`, `--item NAME`, `--reg N=V` (preset a
PAN register), `--shot FILE --after TICKS` (screenshot and exit, for tests).

`catool` is the command-line counterpart:

```sh
build/catool GAME info                     # identify the release
build/catool GAME selftest                 # what `make check` runs
build/catool GAME pic HOTEL.PIC out.png
build/catool GAME cat CITIES.CAT
build/catool GAME export outdir            # every PIC/CAT image to PNG
build/catool GAME pan TITLE2.PAN           # header + program listing
build/catool GAME panframes TITLE2.PAN+CREDITS.PAN frames/ 1000
build/catool GAME fonts | text 0 15 "Hello" out.png
build/catool GAME strings PROSE.DTA [key]
build/catool GAME unexe GAME.EXE game_unpacked.exe   # for Ghidra/IDA
```

## Save editor

`tools/cvsave.py` edits every field of a saved game (`CVn.SVE` in the game
folder). It is one Python 3 file; the window needs Tk.

```sh
sudo apt install python3-tk          # Debian/Ubuntu; python.org's Python has Tk
python3 tools/cvsave.py GAME/CV0.SVE                # the window
python3 tools/cvsave.py --check GAME/CV0.SVE        # as Tools > Check
python3 tools/cvsave.py --json GAME/CV0.SVE > cv0.json
python3 tools/cvsave.py --diff GAME/CV0.SVE GAME/CV1.SVE
python3 tools/cvsave.py --fields                    # docs/SAVE_FORMAT.md
```

- Left: Overview (the fields people change most), then the file's sections in
  file order (block, career and its record of cases, participants, events,
  cities, organisations, sites, ...). Right: the chosen record's fields; the
  pane below says what the selected field means and where it is in the file
  and in FINAL's data segment.
- Enter or a double click edits a field. Flags and packed numbers (skills,
  "known" bits, members) are edited part by part; fields that name a site, a
  participant or an event offer the names. Ctrl+G goes to the record a field
  names; Edit > What refers lists what points at the selected record.
- People have names: a site's identity word is the person's face, and its bits
  1-8 with the organisation's nationality pick the first name and surname from
  FINAL's fixed tables (the editor carries them). Its dialog offers the names;
  changing a name changes the face too, as in the game. The 26 MasterMinds are
  fixed people: number, organisation, face and name always go together.
- City menus (in the tree) lists what each city's "Do you go to ..." menu
  offers Max, as GAME builds it: buildings on his map by name, or "unknown
  building" when he does not know whose they are, then the addresses clues
  gave him ("North Ave. 59": a clue about a participant's activity in a city
  names a street, and the menu leads to that participant's building). Beside
  each: whose building it really is, its record and how Max knows of it. An
  organisation's record has a button, "Cities where it is known", for the
  same list cut down to that organisation.
- The plan (in the tree) goes through the plot participant by participant with
  GAME's own rules: each event, done or still to do, what it gets or uses up,
  and why it can or cannot happen yet (or never: someone in jail, a double
  agent, someone hiding before a solo event). Each participant gets an outlook
  (stays, may go into hiding, comes out at the next half-day, hidden for good)
  and "If arrested now": which events that arrest would make impossible. Then
  the items, step by step. Case state names the crime (`block.crime`). The
  "never" verdicts are an analysis of GAME's rules; `make check` runs random
  half-days of those rules on all 13 crimes against it. Check warns when GAME
  would hang at a half-day (an edited "goes ahead without the other" flag can
  do that), and when no event can count as the crime (weight 5 or more):
  CRIME12.DTA as shipped, where FINAL calls the crime prevented whatever
  happens. A fixed CRIME12.DTA helps new cases only; a case under way keeps
  its copy of the events (give one a weight of 5 or more here).
- Timeline (in the tree) is the case as FINAL's debrief tells it if the case
  ended now, every log entry in FINAL's words with the intercepted messages;
  Clues as the CIA reads them gives each clue's text, source and method as
  GAME shows them. The words come from the player's own `FINAL.EXE`,
  `GAME.EXE`, `TEXT.DTA` and `CLUES.TXT` (the editor ships none of them; the
  code's comments give the shipped text): next to the save, or File > Game
  folder. Changed files show as changed. Both views were compared with
  the original's screens (`tests/frontend/final_after_case.cap`,
  `game_review_clues.cap`).
- Edit > Add/Remove participant or event keeps the counts, the intel list and
  the events' end mark in step; removing is refused while something refers to
  the record.
- Tools > Check (F5) lists what the game could not handle (errors) or what
  looks unlike a game the programs made (warnings). Tools > Compare (Ctrl+D)
  lists the fields that differ from another save and can take its values.
- Save asks first if Check finds errors or the file changed on disk. The first
  save keeps the old file as `CV0.SVE.bak` (only while no `.bak` exists).
- File > Export/Import JSON: every field by name. An import changes only the
  fields it names; its participant and event lists set how many there are,
  the other lists need an entry for every record.

Loading keeps a few things from the running game: the overlay segments, the
graphics mode and the joystick setting. If `block.options` "saved between
cases" is set, FINAL briefs and makes the next case; otherwise GAME resumes
and uses `block.game_difficulty` (Overview > difficulty sets both). `make
check` runs `tests/unit/cvsave_test.py`; `make emucheck` has the original
FINAL and GAME load and save edited files again (`tests/emu/cvsave_orig.py`).

### In a browser

`web/` is the same editor as a web page, for GitHub Pages or any web server
(`web/README.md` says how; `.github/workflows/pages.yml` publishes it). Nothing
is uploaded: the page edits the file in the browser and Save downloads it. It
also draws the faces, as the game's file photos, as seen watching a building,
and the MasterMinds' portraits, from the player's own `FACES.PIC` and
`FACESF.PIC`, and takes the game's words from `FINAL.EXE`, `GAME.EXE`,
`TEXT.DTA` and `CLUES.TXT` (Game files…: chosen once, kept by the browser);
the site ships none of the game's art or text. The watch view shows the part
of GAME's window around the person (drawn as GAME draws it with animations
off; not compared with the original). Its fields come from `tools/cvsave.py --schema` (`web/format.js`),
and `make check` runs the same edits through both editors and compares the
results (with `node`, if installed).

## Layout

```
src/core/       types, file access (case-insensitive), PNG writer, CRC32,
                VGA palette model, release identification
src/formats/    lzw (PIC codec), pic, cat, font, pan (parser + VM player),
                strtab, driver (MGRAPHIC tables), exepack
src/platform/   platform.h (DOS-service model) + platform_sdl.c (only SDL user)
src/gfx/        mgraphic: port of the MCGA/VGA graphics driver
src/snd/        asound, rsound, isound, tsound: ports of the AdLib, Roland, PC
                speaker and Tandy drivers; mt32: the MT-32 (Munt); pcspeaker,
                sn76496: the speaker and the Tandy chip; sound: timer, card,
                audio out
third_party/    nuked-opl3: the OPL2/OPL3 chip emulator (LGPL-2.1+)
                munt: libmt32emu, the MT-32 emulator (LGPL-2.1+)
src/game/       machine: what COVERT.EXE provides to every program (driver,
                pages, shared block, keyboard, clocks, scripting)
src/game/final/ final: port of FINAL.EXE (DGROUP kept as a 64 KB array)
tools/          covert.c (launcher), catool.c, caview.c, cvsave.py (save editor),
                memmap.py (the memory map, make memmap), dosbuild.py (the DOS build),
                decomp/ (the decompilation: importer.py, dc.py)
web/            the save editor as a web page (GitHub Pages: .github/workflows/pages.yml)
tests/          frontend/ - screen checks (.cas) and recorded runs (.cap) for make check
                port/ - checks of what only the port does (a game controller's buttons, the fixes)
                static/ - map coverage (mapcheck.py), DOSBox points, dos/MAKEFILE vs .LNK files
                unit/ - key mapping (keys.c), save editor (cvsave_test.py), memory map (memmap_test.py)
                web/ - the web editor: model_check.js (for cvsave_test.py), ui_check.py
                emu/ - the original FINAL.EXE under an emulator: compare, fuzz, record;
                  ds_to_save.py: a save from a snapshot of their data
                diff/ - driver differential test (Unicorn)
                reference/ - DOSBox capture + comparison scripts (Python)
docs/NOTES.md   reverse-engineering notes: program structure, drivers, timing
docs/SAVE_FORMAT.md  every field of CVn.SVE (python3 tools/cvsave.py --fields)
docs/memory/    the programs' data address by address (memory_map.csv) and its records as C
                structs (structs.h), for naming the globals; generated, see its README.md
dos/            the DOS programs with Microsoft C 5.1 (see its README.md): the decompilation,
                a folder per program that rebuilds it (dos/CODE; DECOMP.md, make decomp)
```

Ported game logic should use `s16`/`u16`, because the original is 16-bit
Microsoft C 5.1 and its overflow and rounding behaviour has to match. Ported
functions are named after their original addresses (`f_8f74_dialog` is
1100:8F74) and address FINAL's globals by their DS offsets, so the port can be
read side by side with a disassembly.

## Credits

Format knowledge, and the reference behaviour for the PAN engine, come from
[CovertActionTools](https://github.com/RedMike/CovertActionTools) by Mike Roibu
(MIT) and the [Covert Action notes](https://github.com/jarikomppa/covert_action)
by deanolium & Sol_HSA (public domain). The AdLib card is emulated with
[Nuked OPL3](https://github.com/nukeykt/Nuked-OPL3) by Nuke.YKT (LGPL-2.1+,
in `third_party/`), the Roland MT-32 with [Munt](https://github.com/munt/munt)'s
libmt32emu by Dean Beeler, Jerome Fisher and Sergey V. Mikayev (LGPL-2.1+, in
`third_party/`). See `THIRD_PARTY_NOTICES.md`.
Covert Action is © MicroProse / its current rights holder. You need your own copy
of the game.
