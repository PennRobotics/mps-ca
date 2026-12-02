# Reverse-engineering notes: Covert Action 447.01 (DOS)

Offsets below are into the **load image**, which starts after the MZ header. For
the six EXEPACK'd programs, offsets refer to the unpacked image
(`catool unexe X.EXE out.exe`). Everything here was observed on the 447.01 files
(`catool info`).

## Program structure

| File | Role | Notes |
|---|---|---|
| COVERT.EXE | launcher | not packed; Microsoft C runtime ("MS Run-Time Library - Copyright (c) 1988") |
| INTRO.EXE | text-mode hardware selection | graphics 1-5 (VGA, MCGA, EGA, Tandy, CGA), sound 1-6 (none, IBM, Tandy, AdLib, MT-32, custom `XSOUND.EXE`), joystick or keyboard |
| FINAL.EXE | front end | MPS Labs splash (LABS.PIC), intro (TITLE2.PAN → CREDITS.PAN), main menu, character creation, briefings (PLOT.TXT), case generation (CRIMEn.DTA), hall of fame (FAME.DTA), time-off scenes (FINAL3/4.CAT), loading games |
| GAME.EXE | investigation / strategy layer | maps, cities (CITIES.CAT), clues, PROSE.DTA, TEXT.DTA |
| TAC.EXE | building break-in | GUYS2/3, SPRITES(F), EQUIP1/1M/2 |
| CHASE.EXE | car chase | STREET, CHASE, CARS |
| CODE.EXE | code breaking | names only PAN files (BRIEFING, HQ); message source not traced yet |
| BUG.EXE | electronics / wiretap | BOARD, BUGS, CAMERA, FACES(F), CLUES.TXT, TEXT.DTA |
| MISC.EXE | 980-byte helper | its only BIOS calls are INT 16h (keyboard) |
| xGRAPHIC.EXE | graphics drivers (M=MCGA/VGA, E=EGA, T=Tandy, C=CGA) | MZ overlays, CS:IP = 0000:0010 |
| xSOUND.CA | sound drivers (A=AdLib, I=IBM speaker, N=none, R=MT-32, T=Tandy) | MZ overlays; the music is inside each driver |

The programs chain into each other with INT 21h/4B00 (exec). State is passed in
COVERT.EXE's memory (the programs call it `env.sve`, but no file is written).
Saves are `CVn.SVE`. FINAL, GAME, TAC, CHASE, CODE and BUG are
Microsoft EXEPACK'd. Their real entry points after unpacking:

| Program | Unpacked image | CS:IP | SS:SP | Relocs |
|---|---|---|---|---|
| FINAL | 100192 | 0100:C72E | 1C10:0800 | 260 |
| GAME | 103008 | 00F7:DAB0 | 1CAC:0800 | 264 |
| TAC | 105472 | 00E8:D7C8 | 1E2C:0800 | 213 |
| CHASE | 42160 | 00DF:489C | 0D01:0800 | 136 |
| CODE | 20800 | 00B4:1F80 | 054C:0800 | 81 |
| BUG | 64368 | 00E8:7594 | 1361:0800 | 185 |

## Graphics driver MGRAPHIC.EXE ("MGRAPHIC.EXE02-20-89")

- Image +0x10: ASCII signature `MGRAPHIC.EXE02-20-89`. Image +0x2A: table of
  16-bit routine offsets (the game calls through it).
- The data segment is paragraph 0x124 of the image, i.e. image +0x1240.
  Data +0x00 holds the copyright string, and data +0x80 holds a **128-entry
  table of 6-bit RGB "standard colours"**. Entries 0-15 are the EGA colours;
  16-127 are extra ramps.
- 0x45C: mode set (INT 10h AX=0013h, bit 7 = no clear), verified with
  AH=0Fh. Then 0x171 loads DAC 0-127 from the table (INT 10h AX=1012h), then
  0x4A9 turns the screen back on.
- 0x118: apply a **17-byte colour block** (the same block PAN files embed):
  DAC c ← table[block[c]] for c = 0..15. The overscan register gets the first
  index, searching 15 down to 0, whose block value equals block[16].
- 0xEC: set one DAC register to standard colour n (INT 10h AX=1010h).
- In-game block: identity, except colour 5 → 0 (black). Colour 0 is black and is
  the transparent colour for sprites. `ca_palette_*` in `src/core/video.c`
  models this.

## Timer and frame pacing

- No program reprograms the PIT itself. The **sound drivers** do:
  - ASOUND mode A (music), handler at 0x1036: PIT divisor 0x4C90 (60.876 Hz).
    The music sequencer runs on every IRQ, and the old INT 8 is chained every 3rd IRQ, so
    **BIOS ticks run at 20.292 Hz**, not 18.2.
  - ASOUND mode B (effects), handler at 0x0F80: divisor 0x0F88 (300.1 Hz).
    Effect processing runs on every IRQ, the music sequencer on every 5th
    (60.0 Hz), the BIOS on every 16th (**18.756 Hz**).
  - The restore routine sets divisor 0 (18.2065 Hz).
  - ISOUND (PC speaker) uses the same two divisors and ratios: 60.88 Hz
    with the BIOS every 3rd interrupt while silent, 300.1 Hz (a tick every
    5th, the BIOS every 16th) while a sound plays. TSOUND (Tandy) stays at
    60.88 Hz, BIOS every 3rd (20.29 Hz). So with the PC speaker the game's
    clock slows to 18.76 Hz while anything sounds (the intro's screens then
    come later than the AdLib checks expect, as in the original).
- FINAL.EXE 0xBE96 is the frame pacer. Calls alternate, toggling DS:0x4B3E.
  The first call sets `target = _bios_timeofday() + DS:0x96D4` (the delay). The
  second busy-waits until `now >= target`. `_bios_timeofday` (MSC) is at
  0xF972 (INT 1Ah). A frame therefore lasts max(delay ticks, processing time).
- In the capture, CREDITS ran at 20.30 Hz (prediction: 20.29, AdLib music).
  TITLE2 ran at 19.70 Hz, because some of its frames take longer than one tick
  at DOSBox 6000 cycles. The port models the tick rate; it cannot model the
  CPU-bound overruns.
- GAME.EXE sets the INT 08h vector near 0x3B33 (via a DOS-call helper; not analysed yet).
- Short delays (FUN_C082 in FINAL, D404 in GAME, and their twins) wait n
  vertical retraces of the VGA (port 3DAh bit 3, in and out of the retrace):
  70.086 Hz in mode 13h. The teletype waits one per column (three every
  eighth): 236 retraces, 3.4 s, a line. The port's machine counts them on
  its clock and shows the screen without waiting for the monitor's own
  refresh, which on a 60 Hz monitor had made each wait last one or two
  monitor frames (the teletype ran at less than half speed).

## Input

- Every main program uses INT 33h (mouse). In mode 13h, X runs 0..638.
- The keyboard goes through BIOS INT 16h (MISC.EXE, INTRO.EXE). No INT 9 hook.
- README.DOC: the joystick cannot be used in the car chase or code breaking.
- The joystick is a PC game port (port 201h). The programs read its buttons
  themselves (FINAL 9C3E and its twins: inp(201h), bit 4 + n clear while
  pressed) and the stick through MISC.EXE ("MISCOVR.EXE 02-20-89", slots
  90-97: 0 key waiting, 1 read a key, 2 getche, 3/4 clear the shift states,
  5 a button, 6 centre, 7 read): MISC#7 fires the timers (OUT 201h) and
  counts loop passes until each axis bit drops, then scales each axis
  against the furthest count seen so far on that side of the centre (a new
  extreme gives +-127, and becomes the range); MISC#6 takes the counts as
  the centre and both extremes. Its state stays with the overlay, from
  program to program (the port keeps it in the machine). 9BC2 turns the
  two bytes into -1/0/1 beyond +-60h and a direction 1-8 (up, clockwise;
  -1 centred) from DS:4814; 9B45 makes menus' arrows of it (1, 2, 8 up, 4-6
  down) and the buttons Enter and Esc; 9B12 drains the keyboard, then spins
  on port 201h until no button is down. Every program has these as twins
  of FINAL's (shared code in the port, through the DS maps). Joystick use:
  FINAL's first run with "Joystick and Keyboard" (MISC#6, then "Move
  JOYSTICK to upper-left corner and press button", then lower-right: the
  dialogs' reads set the extremes), every menu and dialog (Alt-J toggles
  DS:8090 bit 4 and centres), the portrait grid, waits for a key or button,
  the animations' stop, BUG's cursor, TAC's equipment and Max (a direction
  walks, button 1 fires near a guard or searches, button 2 sneaks or, with
  a direction, jumps), GAME's airport and clue review.
- The port: the controller's position becomes the counts the timing loop
  would make (512 centred, 32-992); without a controller the stick is
  centred and no button pressed (a game port with nothing plugged in would
  never end its timers: the counts would be FFFFh, and a controller plugged
  in later would read as pushed until the next centring).
- Checks: `# joy: 1` in a recorded check is "Joystick and Keyboard"; the
  keys jc, jn, jne .. jnw move the stick, jb1/jb2 press a button and
  jb1u/jb2u let it go. They are released like keys, and also when a program
  spins on the buttons (four reads of port 201h without a keyboard poll)
  and the next key is one of them or idle. `tests/emu/dosrun.py` models the
  port the same way for the original (`--joy`). `tests/frontend/joy_*.cap`:
  FINAL's first run, its menus and the four practices, BUG, TAC, CHASE,
  CODE and GAME's menus with the joystick, identical to the originals (and
  their idle variants).
- A game controller beyond the PC joystick (the port's; `--pad classic`
  turns it off). The analog stick counts in eight directions, all the way
  (dead within 35 %): MISC#7's thresholds (0x60 of 127 on each axis) take a
  diagonal only near the square's corners, which a round gate never reaches
  (45 degrees is 71 % on each axis) - with the stick as it was, only the
  D-pad walked diagonally. The other buttons type keys, per program
  (`machine.c`'s `pad_profile`; README, Joystick): TAC's space, F5, F7-F10,
  5 and Alt-P; CHASE (which never read the joystick) its arrows, gears, F1,
  space, F10, Alt-P; BUG Esc and Alt-P. TAC's first button picks the key the
  thing in front asks for (`play.c`'s `c_pad_action`: shut - open it;
  photograph - with camera and film, open; bug - with bugs left, the room
  not yet bugged; a terminal searched for its letter - the computer; else
  search), so one button opens a drawer, photographs it, plants a bug,
  shuts it; it no longer fires at a guard in the sights (the top button
  fires). FINAL's 9B17, which every program calls after a button, drains
  the keys and then waits until no button is held: the game stands still
  for as long as the press lasts, and the program acts on it only after
  (in TAC: no turns, no guards, the action at the release). With a game
  controller the port takes the press at once instead: the buttons held at
  9B17 count as let go until they are (`machine_joy_latch`), and 9B17 does
  not wait. Alt-P (TAC, CHASE, BUG) is the original's pause.
- Checks: `tests/port/pad_tac_keys.cap`, `pad_chase.cap`, `pad_bug.cap` are
  the original's recordings with buttons (test keys `pad-west`, `pad-l2` ..)
  for the keys they type: the original's screens (`tests/port/from_keys.py`).
  `tests/port/pad_tac.cap` (`# pad: smart`) is the port's own recording of
  the first button at the files, a terminal and a typewriter
  (`tests/port/record_port.py`). A key or button released between TAC's
  read and its flush the same turn is lost (as a press would be in DOS), so
  such checks put the presses where the turn reads them.

## Formats (summary; the details are in the code)

- **PIC**: u16 format (0x07, or 0x0F with 16 CGA dither bytes), u16 w, u16 h,
  u8 max LZW bits (11), then LZW → RLE → 4-bit pixels.
  - LZW: LSB-first codes of 9..11 bits, no clear code. The dictionary resets
    when the width would exceed the max. The first code after a reset still
    creates entry 0x100 (junk).
  - RLE: `aa 90 nn` means aa repeated nn times in total; `90 00` is a literal 0x90.
    This was verified pixel-exactly.
  - Pixels: low nibble first. Odd-width rows are padded except the last.
- **CAT**: u16 n; n × {name[12], u32 stamp, u32 len, u32 ofs}. The "checksum"
  field is a DOS date/time stamp (`0x14A78F62` = 1990-05-07 17:59:04).
- **FONTS.CV**: 3 fonts. Font 0 (9 rows, hpad 1) is the menu font. The main
  menu draws its title at (85,85) and its items at x=92 with an 8-pixel line
  pitch, which is less than height+vpad, so menu code sets its own spacing. Box:
  (80,80)-(230,126), border colour 7, highlight bar colour 14, item text colour 7.
- **PAN**: see `src/formats/pan.h` and CovertActionTools' `pan-file-format.md`.
  The engine runs one VM and up to 50 sprites. Frame order: instructions →
  sprite steps → stamps → restore the previous frame's per-row dirty spans from
  the background page → draw sprites → audio. Verified on the intro.
  CREDITS.PAN uses the "previous" background type, so it starts from TITLE2's
  background page.
- **Text tables**: `*KEY\r\nbody\r\n`. Entries without a body share the next
  entry's body. They end at 0x1A.

## Sound driver ASOUND.CA ("Covert Adlib10-18-90")

- MZ overlay, 11 routines (slots 100-110); code at image 0, data segment
  at paragraph 01ACh (image +1AC0h; stack DS:206A-226A filled with 'S').
  The code from 0048h to 0B62h was compiled C, the rest hand-written
  assembly with register arguments.
- Slot 0 (18A7): store the argument at DS:2270, hook INT 8 in music mode,
  calibrate the OPL write delays with the PIT (DS:2274/2276), detect the
  card with the timer flags, reset (all registers 0FFh..1 = 0, then
  register 1 = 20h). Slot 1 (18C4): sound n = 0..2Eh through the table at
  CS:1849; a few take more arguments ([bp+8], [bp+0Ah]). Slot 2 (18DF):
  stop and unhook, PIT back to 18.2 Hz. Slot 5: the music tick count
  (CS:0BBC). The rest return at once.
- Sounds: 0 stop all, 1 every voice to the rest sequence (788h), 2 title
  music, 3-34 and 45-46 effects (one voice each), 26/27 car engine speed,
  35/36 engines on/off, 37/38 pause/resume (levels muted), 39-43 music
  (FINAL plays 40-43 in the time-off scenes), 44 tension music (level 1-5,
  intensity: generated, the bass and melody picked at random).
- Seven voices (DS:2322 + 1Ah each, channels 0-6) play byte sequences in
  the driver's data: note+ticks pairs and commands F7 detune, F8 volume
  steps, F9 volume, FA bend, FB gate, FC instrument, FD end/continue,
  FE/FF repeats. Instruments: DS:0050, 2Ch bytes (two 16h-byte operators
  in AdLib order, plus a wobble count and three words).
- Timer: music mode (0F49) puts IRQ 0 at 60.876 Hz (divisor 4C90h) into
  1036h, which runs the music tick and chains to the BIOS every 3rd
  interrupt (20.29 Hz). A note with a wobble count switches to effects
  mode (0FFF): 300.1 Hz (0F88h) into 0F80h, which wobbles up to two
  channels with a 16-bit generator (DS:2026), runs the music tick every
  5th and the BIOS every 16th interrupt (18.756 Hz); when the wobble ends
  the tick switches back. So the game's clock rate depends on what plays.
- Quirks the port keeps: the detection's "timer reset" goes to register
  60h, because AL still holds the previous value; when a wobble slot runs
  out while the other is idle, the key-off goes to the channel in AL,
  which holds the low byte of the slot's base frequency; the tension
  music's random generator starts with ADC, so it depends on the carry
  flag its caller left (0 from one call site, bit 12 of level-1 from the
  other); the tension code patches note lengths inside its sequences.

## Sound driver RSOUND.CA ("RolandMT-32g15-10-90")

- MZ overlay like ASOUND.CA, 11 routines (slots 100-110); data segment
  at paragraph 0178h (image +1780h; stack DS:15E6-17E6 filled with 'S';
  BSS from DS:2D9F). The voice loop, the sequence interpreter and its
  MIDI helpers (0E02-1772) were compiled C, the rest hand-written
  assembly. It talks to an MPU-401 in UART mode at the port in DS:15E4
  (330h): data bytes after waiting for the port (status bit 6), then it
  drains any input (bit 7).
- Slot 0 (0BB9): calibrate a delay loop with the PIT (DS:17EE, run after
  every SysEx message to pace a real MT-32), all voices off, hook INT 0Ah
  (MPU input: read and drop) and INT 8 (timer at 4C90h, BIOS every 3rd
  interrupt: 20.29 Hz, as AdLib's music mode), reset the MPU-401 (command
  FFh, up to 5 tries; AX = 52h if it never answers FEh), command 3Fh (UART
  mode), and once (DS:17E8) stop everything and upload the sounds: 42
  Roland DT1 SysEx messages (header F0 41 10 16 12 at DS:1889, checksum
  computed): "Covert Action" on the display (20 00 00, also sent by every
  stop-all), the system area (10 00 00: reverb, partial reserve, MIDI
  channels), patches (05 00 00, 05 02 00), and 38 timbres to timbre memory
  (08 xx 00: Car Engine, Elec Gtr 1/2, Slap Bass2, Cymbal, Kick Drum, Snare,
  Toms, Explosion1, Beep, Gunshot, Click, Jet Plane, Door opens, Close door,
  Buzzer, CloseDrawr, PhoneRings, Hit, Toss, Braking, AcouPiano1,
  Contrabass, Harp 1, Flute 2, Strings, Cowbell, Wood Block, Pizzicato, Steel
  Drum, Fretless 2, Cabasa, Clarinet 1, MutHiConga, Open HiHat, SynBrass4b,
  Typewriter). Slot 1 (0BE3): sound n <= 36h through CS:0B4B (negative n
  is not rejected and jumps into the code; no program asks for one).
  Slot 2 (0BFE): stop all, MPU reset, unhook, PIT back to 18.2 Hz. Slot 3
  (0C1C): one timer tick by hand. Slot 5: the tick count (CS:0059). Slots
  2 and 3 return DS:17EA, which nothing sets (0).
- The same sound numbers as ASOUND.CA: 0 stop all (notes off, controllers
  reset, volume 100, pan centre on channels 9..1), 1 the seven music voices
  to the silence sequence (DS:0050), 2 title music, 39-43 music, 44 tension
  music (DS:1810 level, DS:1812 speed), 26/27 the engine's note on channel
  7 (8 in 1-based numbering: program 0, note 2*speed + 2Bh or 30h, velocity
  69h), 35/36 engine idle on/off (program 0Ch), 37/38 pause/resume (volume
  0 and all notes off on channels 1-7 and 9, then each voice's volume), 47-54
  restart voice 0-7, 21 nothing, the rest effects on one or two voices.
- Eight voices (DS:2DA2 + 22h each) on MIDI channels 1-7 and 9 (the rhythm
  part; 2-8 and 10 counting from 1), up to four sounding notes per channel
  at DS:2EB4. Sequences: note + ticks pairs (note 0 or 0 ticks: notes off;
  a negative gate ties a repeated note), and commands F2 (a random one of n
  bytes written into the sequence), F3 pan slide (none of the 121
  sequences uses it), F4
  pan, F5 chord, F6 volume, F7 pitch bend, F8 volume slide, F9 velocity,
  FA bend slide, FB gate, FC program, FD end (loop or the next sequence),
  FE/FF repeats. The slides run every tick, also for silent voices.
- The MIDI helpers leave out the status byte when it equals the last one
  they sent (DS:2D9C). Quirks kept: pause and resume send their own status
  bytes without updating DS:2D9C, so the next message after them can go out
  without the status byte it needs (on the MT-32 it then belongs to channel
  9's controller message); stopping the engine when it is already off sends
  97 FF 00 (the "previous note" is FFFFh); the tension music's random
  numbers start with ADC (as in ASOUND.CA) and it patches note lengths and
  drum notes inside its sequences (DS:04BF, 08E9...).
- The port (src/snd/rsound.c) keeps the data segment as in the file and
  gives what it writes to the MPU-401 to a callback. The machine models the
  MPU-401 (always present, acknowledging; data passes in UART mode) and
  hands the bytes to Munt's MIDI parser as they come, which delays short
  messages by their time on a 31250-baud cable as a real MT-32 receives
  them; the delay loops after SysEx messages are not reproduced (Munt does
  not need them, and the program would not wait for them either: the
  original blocks the game while it uploads, about 2 s on a real MT-32).
  Munt needs the user's ROMs, found by content (`--mt32-roms`; by default
  the game folder, its mt32-roms folder and DOSBox Staging's ROM folders;
  an old MT-32 is preferred to a CM-32L); it renders 48 kHz directly
  (analog mode "accurate").

## Sound driver ISOUND.CA ("CovertActIBM10-12-90", PC speaker)

- MZ overlay, 11 routines (slots 100-110), hand-written assembly; data
  segment at paragraph 006Fh (image +06F0h, 0FCBh bytes in the file). It
  plays one sound at a time on PIT channel 2 (mode 3 via 43h = B6h, the
  count through 42h, the speaker through bits 0-1 of port 61h, read,
  changed and written back).
- Slot 0 (00A6): reset, save INT 8, the 60.88 Hz handler (05FC); slot 1
  (00CA): sound n <= 2Eh through CS:0048 (as in the other drivers a
  negative n would jump through the bytes before the table); slot 2: reset,
  INT 8 and 18.2 Hz back; slot 4 (01D5): the 300 Hz update (the fast
  handler calls it far, with the driver's DS; a program calling it would
  pass its own); slot 5: the tick count (CS:01A6); 3, 6-10 nothing.
- Sounds are sequences of 5-word notes ending with a zero word. Tones
  (priority, ticks, divisor, second divisor, slide; started at 0374 with a
  trill period of 1) switch between the two divisors at every 300 Hz update
  and slide at every tick; noise (priority, ticks, mask, base, slide;
  started at 03EF with a repeat count) plays (random AND mask) + base, new
  at every update. A zero divisor or mask is a rest. A sound plays unless
  the one playing has a higher priority. The fast handler runs while a
  sound plays (it switches at a note's start, back when the sound ends).
- Sounds: 0/1 stop, 2 the title music (a rhythm of noise notes, 5 times),
  31 a two-variant loop picked at random every time round (until another
  request), 37/38 pause/resume, 26/27 (the car engines) only patch notes
  no sound plays, 39-44 nothing (no tension music), 28 a click that the
  driver waits out before returning (BUG's chip swaps): the port returns at
  once and the machine runs the timer, keyboard and screen until the sound
  has played (`sound_busy`).
- Quirks kept: resuming switches the speaker on whatever is playing, so a
  pause and resume with nothing playing leaves channel 2's last pitch on
  until the next sound ends (TAC's and CHASE's Alt-P do this); sound 35
  sets the noise loop's restart point even when its priority check turned
  it away; a sequence's last noise tick plays a low random pitch (mask and
  base FFFFh); sound 28 while paused with a sound playing would wait
  forever (no program does that).
- The speaker (src/snd/pcspeaker.c): the 8254 counter in mode 3 (a control
  word stops it with the output high until the count is written; a count
  written while counting is taken at the end of the half-period; the gate
  restarts it), the output averaged over each 48 kHz sample, then a 6 kHz
  low-pass (the cone) and the DC blocker. Level: as DOSBox's. Compared with
  a DOSBox 0.74 recording of the intro: the same notes, pitches and note
  lengths from the second note on; DOSBox starts the very first note about
  20 ms late (it waits for the old count's half-period, 65536 counts, where
  an 8254 starts the new count at once after the control word).

## Sound driver TSOUND.CA ("Tandy Covert10-09-90")

- MZ overlay, 11 routines, hand-written assembly; data segment at
  paragraph 00A1h (image +0A10h, 1880h bytes). It writes to the Tandy
  1000's sound chip at port C0h (SN76496 family: three tone generators and
  a noise generator, attenuation 0-15 in 2 dB steps).
- Slot 0 (00A6): silence everything (clears DS:0050-00EF, then periods 2/3/4,
  periodic noise at tone 3's rate, all attenuations 15), ask the BIOS
  whether the machine has the Tandy SL/TL sound chip (INT 1Ah AH=81h; the
  answer, DS:00F4, is never used; the port answers as a BIOS without the
  call), hook INT 8 at 60.88 Hz (BIOS every 3rd); slot 1: sound n <= 2Eh;
  slot 2: silence, unhook, 18.2 Hz; slot 3: one tick by hand; slot 5: the
  tick count (CS:00F5); 4, 6-10 nothing.
- Five voices of 1Dh bytes at DS:0050, 006D, 008A (the three tone
  generators), 00A7 (noise) and 00C4 (effects, on any generator: the
  attenuation byte it is started with picks one; it wins, being run last).
  A sequence is a byte stream: a length below 80h then the period word
  (FFFFh a rest), a zero length ends the voice, and commands 80/F3 (two
  loops: n > 0 repeats from the mark, 0 sets it), 90 (pitch slide), A0
  (volume envelope), B0 (the envelope and tremolo start when n ticks are
  left), C0 (attenuation), D0 (envelope limit), E0/F1/F2/F4 (effects off,
  tremolo), F5 (a random byte (rand AND m) + b written to an address: the
  sequences randomise themselves) and F0, also taken for any unknown byte:
  restart, effects off. The noise control byte is only sent when it
  changes (sending it restarts the noise), and the noise voice leaves it
  alone while an effect plays a low period there.
- Sounds: 0 silence, 1 all voices end after their note, 2 and 39-43 music
  on four voices, 26/27 the engines (speed patches the engine sequence;
  speed 0 the drones of sound 23), 37/38 pause/resume (the voices' tick
  counts and the tension flag saved and zeroed, then put back), 44 the
  tension music (DS:00E8 level, 00EA its argument): levels 1-3 a melody
  whose phrases are picked at random from tables by level, with a tempo
  from the argument; from 4 a bass line; at 5 pulsing chords.
- The random numbers (0285) are DS:00EE + 7131h + CF + ticks with ADC, as
  in the other drivers; called from the tick, the carry is the interrupted
  program's (the port takes it as clear); inside the tension music it comes
  from an address computation (the port computes it). Quirks kept: sound 23
  writes one random length twice and another not at all; sound 12 starts
  two sequences on the effects voice, the second replacing the first. A
  sequence without a note would loop forever inside the timer interrupt
  (none of the game's does; the port ends the voice after a million
  commands).
- The chip (src/snd/sn76496.c): clock 3.579545 MHz, counters at clock/16
  (a tone of period N is clock / 32N), the noise a 16-bit register with the
  NCR 8496's taps (Tandy 1000), shifted at clock/512, /1024, /2048 or tone
  3's rate; the output averaged per sample, then the DC blocker. Compared
  with DOSBox 0.74's Tandy sound playing the original: the same notes in 52
  of 60 half-second windows by the strongest pitch (the rest differ in which
  of two voices is louder), the level matched to DOSBox's.

## How the programs share the machine (COVERT.EXE)

- COVERT.EXE keeps a block in its DS at 0x4C0 and leaves a far pointer to it
  at 0000:04F0 (BIOS inter-application area). Bytes: [0] next state, [1] sub
  state, [2] graphics letter, [3] sound letter, [4] joystick; [0x60/0x62/0x64]
  segments of the resident graphics, MISC and sound overlays.
- It loops: run `program[state]` until a program leaves 0xFF. The table at
  its DS+0x124 (image 0x17A0+0x124): 0 game, 1 tac, 2 code, 3 chase, 4 bug,
  5-6 chase, 7-8 tac, 9 final, 10 tac, 11 final (first boot), 12 bug, 13 tac,
  14 chase, 15 code, 16 bug, 17 final. Practice sessions are states 13-16.
- COVERT allocates pages 0-2 once (GFX#0/#24); they persist from program to
  program, which `src/game/machine.c` models.
- INTRO.EXE (run first) asks for the hardware and stores the letters. Its
  "VGA (256 color)" choice loads EGRAPHIC.EXE (letter E, as for EGA), an
  EGA-style driver that keeps its pages in video memory (GFX#0 returns fixed
  segments) and so leaves about 125 KB more DOS memory free; "MCGA" loads
  MGRAPHIC.EXE, which this port implements. The two look the same, but
  memory and page flipping differ, so DOSBox comparisons choose MCGA.
- Each program reaches the overlays through 7-byte thunk slots at 0x196+7k:
  graphics 0-50, MISC 90-97, sound 100-110. FUN_1000_05B9 binds them from the
  overlay header (+0x28 code segment, +0x2E first slot, +0x30 count, +0x32
  offsets). Slots that start `E8` go through a stub at 0x156 that hides the
  mouse cursor around the call.

## DOS memory

Measured in DOSBox 0.74-3 (a probe program in place of FINAL.EXE writes
the MCB chain to a file) and modelled the same way in `src/core/dosmem.c`
and `tests/emu/dosrun.py`: COVERT.EXE's PSP is 0192 (its block keeps a
64 KB DGROUP, to 131C); its blocks for MGRAPHIC (0x23C paragraphs with
FONTS.CV), MISC (0x26) and the sound driver (from MCB 1580: N 0x12, I 0x174,
T 0x231, A 0x40B, R 0x470), then its pages 1 and 2 (0xFA0 each: 198D and
292E with AdLib). For each program DOS copies the environment (0xA
paragraphs) and gives it all the rest (PSP 38DA with AdLib); its C startup
shrinks that to FINAL 0x20E8, GAME 0x2216, TAC 0x20F3, CODE 0x137D, CHASE
0x1673, BUG 0x1A73 paragraphs, and DOS frees everything it owns when it
exits. DOS calls behave as DOSBox's: first fit, free neighbours joined when
memory is allocated or resized, a block that cannot grow enough grown as far
as it can, the headers written into memory.

What allocates: GFX#0 a page (0xFA0), GFX#17 a sprite pool (the largest
free block; GFX#7 shrinks it to the sprites ended, or frees it), TAC's and
CHASE's page 3, and animations: FUN_BA76 puts a file's images in a pool and
its byte code in a block of its own (`_dos_allocmem`, after checking GFX#1);
FUN_AD42 frees the byte code and the first image's block (the pool).

The original leaks animations. FUN_AC84 never frees the one before, and the
dialog (FUN_8F74) ends its advisor animation only if it is still playing
when the dialog closes: if the animation ends by itself, or a key stops it
first (the step's own poll, FUN_AC20, sees the key before the dialog's loop
does), its pool and byte code stay allocated. In real time the loop's poll
almost always sees a key first (the step waits for the next frame after its
poll), so in DOSBox eleven visits to the Data Section leaked nothing; the
deterministic test model, which releases a key on the Nth empty poll, lets
the step's poll see it about half the time. A research.pan leaked costs
0xB0F paragraphs, and GAME starts with 0x450E free, so after about six in one GAME run
(memory comes back when GAME runs an action program) FUN_BA76 fails part
way. The animation that was playing then plays on: with the new file's view
(at the file's own position, not the dialog's), frame delay, background and
the images that still fit (the dirty spans stay where they were on the page:
the original keeps them in page coordinates). The handle table entries from
the image that did not fit on hold the file's raw words, which the original
draws as sprites from whatever memory they point at; the port draws nothing
there. If the animation before had been ended (its memory freed, and often
reused by the failed load's pool), the original runs whatever is now in its
byte-code block, which can loop for good (`fuzz.py --game` found three such
hangs in 16 runs); the port ends the animation instead. `dosrun.py` notes
such a load in `notes.txt` and `compare.py` reports differences from there on
as expected (exit status 3); also a load that fails while the animation
before still plays, since the image entries that did not fit can point at
memory that is not zero (stray pixels in the Data Section's menu, found by
`fuzz.py --game`: sprites from segment 9FE2, near the top of DOS memory).
`fuzz.py --game` goes on with the case when only the screens differed. `game_anim_leak.cap` (difficulty 2, found by
`fuzz.py --game`) leaks four animations, then two loads fail.

## MGRAPHIC routines (by slot)

0 alloc page, 1 free memory, 2 grab RLE sprite, 3 recolour rectangle, 4 char
advance, 5 clear page, 6 clipped sprite (clip result at CS:07A6), 7 shrink pool,
8 free page, 9 dissolve (16-bit LFSR, taps 0xB400), 10 line height, 11 read row,
12 get pixel, 14 cursor hide, 15 replace font, 16 info words (info[0] = 0 on
MCGA: no page flipping), 17 pool init, 18 write row, 19 copy rectangle between
views, 20 text, 21 scaled sprite, 22/23 screen off/on, 24 set page, 25 one DAC
entry, 26 colour block, 28 shake count, 29 cursor show, 30 show page, 31
unclipped sprite, 32-34 sprite builder, 35 swap page, 36 mode set, 37 plot, 38
fill spans, 40 colour and raster op (opcode table 88/20/08/30), 41 line, 42-46
text variants, 47 current page, 48 current view, 49 copy spans, 50 shake tick
(CRTC start address). 13, 27 and 39 are no-ops on MCGA.

Quirks the port keeps: the row table (y·320 at CS:1660) is indexed without a
bounds check, so out-of-range y reads the page table and the driver variables
behind it; text clipping on the left/right only works for fixed-width fonts;
single-pixel spans at x=0 or x=clip are skipped by the span filler; string
bytes >= 0x80 change the colour and write it back into the view.

## FINAL.EXE front end

- DGROUP is paragraph 0x10D8 (image 0x10D80), 0x79E0 bytes initialised, BSS
  after. The port keeps it as a 64 KB array and uses the original offsets.
- main (1100:0056): mode set, block DS:1652, seed = time() & 0x7FFF, then for
  state 11: splash LABS.PIC, cut ~100 sprites from FACESF/FACES.PIC on page 2
  (FUN_7A8E/7E77), TITLE2.PAN, and CREDITS.PAN only if no key is waiting.
- Animations (FUN_0434 → ABD2 → AC6C): the screen is saved to page 1; the
  PAN draws on page 1 (view DS:4AD8) with its background on page 2 (view
  DS:4AEA); after each frame GFX#30 copies page 1 to the screen and waits one
  retrace. Wherever the animation plays, its background image goes to page
  2's top left corner (FUN_BD49), and the first frame (FUN_AF05) copies the
  animation's rectangle from there (view DS:4B24: page 2 at 0,0) to the
  animation's view and on to its place on page 2. GAME draws the suspect's
  face into that corner, at the animation's own coordinates, between the
  start and the first frame (the dialog FUN_8F74 with DS:8BB8 set: the
  interrogation, the jail, the binoculars when watching a building). The pacer (FUN_AE96) is called twice a frame and starts in the
  "set deadline" phase, so a frame sets its deadline, draws, then waits. A key
  stops an animation only once 3 frames have run, and is left in the buffer.
- Dialogs (FUN_8F74/9443): lines split at `\n`, options start with a space,
  8-pixel pitch. Even y: filled box with frame; odd y: no frame. Highlight =
  GFX#3 recolour 5 ↔ 14; the choice flashes 14 → 15 for 20 retraces. Enter,
  Space, F1 choose; Esc gives -1; Alt-A/S/J toggle animation, sound, joystick
  (sound 0x14 when a flag was set, 0x13 when cleared). Alt-Q opens "Are you
  sure you want to Quit?" at the same x and y & ~1; No makes the dialog
  return -1, as Esc would.
- Menu dispatch (table at 1100:0363): Esc and Create → 1100:067E (character
  creation); Load → 9C60; Practice → 0C40 (difficulty at 0x50,0x80, then
  TRAINING.PIC and the skill menu at 0x5C,0x19) → 04A7 (state 13+skill, sub 1,
  ENV.SVE); Hall of Fame → 4CD0/4D67.
- FUN_AAA0 is the floppy-disk check before chaining (finds the next program
  with FCB calls, tries the other drive).
- **ENV.SVE is not a file.** FUN_A2F6/A6DD compare the name with "env.sve"
  and then copy the state into COVERT.EXE's memory right after the shared
  block (offset 0x400 of it, DS:5E0C). What is moved: 23 words of the block
  (+0x20..+0x52: DS variables, table in `case.c`), the graphics letter at
  +0x44, then 12 DS regions (7DF2, participants 9FA6, AD6C, events 8BCA,
  8294, A7BE, sites 0188, 0588, 1188, 84B8, AC20, AE38). A saved game
  (CV0-3.SVE) has the same layout as a file: block +0x10..+0x400 first,
  then the regions, and DS:7E0C holds the name of the city DS:AE36 (the
  Load list shows it). Loading a file keeps the overlay segments at
  block +0x60 and does not restore the graphics letter.
- Character creation (067E): code name (0ED2 line editor), sex, face
  (11B7 face bits: sex, hair, 4 parts), skill points (0C70; with difficulty 0
  every skill is 1), world (4C2C). Briefings: PLOT.TXT through 74F0/750D
  (placeholders from the tables at DS:3ECA/3ED8), BRIEFING.PAN with the
  advisor (98A5), PAN register 0 picks the scene (FUN_AC01, regs at DS:B30E).
- Case generation (3F4C): WORLDn.DTA (4C2C: 16 cities of 0x22 bytes at
  DS:8294, 16 organisations of 0x24 bytes at DS:A7BE; 0-3 are the local
  contact, CIA, MI6 and Mossad), CRIMEn.DTA (4B82), participants placed by
  46DF, links 60F5, sites 5FF1 (organisation, city). The face check (1394) shows 15 portraits; the
  user's FINAL.EXE has it patched (1100:172E = 90 90), so any face passes.
- 8090 flags: bit 1 female, 2 sound, 3 animations, 4 joystick, 5 practice,
  6 between two cases, 7 cleared.
- **Hall of Fame** (4D67): FAME.DTA is 6 entries of 0x2C bytes at DS:B1C0
  (+0 score, -1 empty; +2 name; +22 flags, 0x80 female; +24 plot; +26 phase;
  +28 EP; +2A months, shown as case number and date from Jan 1990). It is
  read only if it exists, and FUN_4D1D rewrites it only if it exists
  (access(name, 2)): the game never creates one. Each entry is drawn on a
  sheet at x = random(8) + 12. From the main menu, keys 1-5 show that
  entry's **time off** (3BCC): row min(score / 150, 20) of the table at
  DS:2F3E gives the place (laundromat, office, beach, casino: FINAL4.CAT for
  the first two, FINAL3.CAT for the others) and up to four people who join
  one by one, each step dissolved in (GFX#9). The agent's sex picks
  "babe" or "dude" pictures; an empty entry counts as female with score
  0x7FFF. Quirk kept: LAUDUDE1.PIC is also added to the office (random(3) != 0).
  While a CAT is open (DS:4C84), PIC loads look in it first (C62E,
  case-insensitive strnicmp of 12 characters).
- **Load** (9C60): drive prompt A12E (letters A-D, Enter, Esc; A: and B:
  are probed with BIOS verify, A295), then "Select Load File..." with three
  lines a slot: " Max 'NAME' Remington: 00<rank> rank", " ... CITY: Mon D,
  YYYY (Local|National|Regional|Global).", " ". Missing files show
  " (EMPTY)". After loading, bit 6 of 8090 decides: set, FINAL briefs and
  generates the next case itself; clear, GAME.EXE resumes (state 0, sub 1).
  The joystick bit is kept from before the load.
- State 17 (back from a practice mission): A6DD("env.sve"), no intro, the
  menu. Code-breaking practice (053A) writes an intercepted message to block
  +0x200: two organisations and two cities, then TEXT.DTA entries
  *SLOCnn, *RLOCnn, *SORGnn, *RORGnn, *FLUFnn in random order.
- After a case (GAME.EXE hands back with state 9; DS:A5A6 = 0): A6DD
  loads the state, then 175E (`debrief.c`): the chief, the chronology
  (1DA2: the participants' panels, every report in turn, items changing
  hands, arrests behind bars, silhouettes for who went into hiding), the
  Efficiency Report (2E06: a sheet per participant, item, crime and the
  double agents left; the rating is 25 x scored / (possible / 40)), the
  plot explained (PLOT.TXT "*PLccpn"), the MasterMind, time off (3BCC),
  the Hall of Fame entry (5164), the career record (DS:7E7C, 35D6),
  promotion (rank = (100 x cases + 10000) / (points + 100)), retirement
  after 26 MasterMinds or 120 cases (3A49), and Continue / Save (9F20) /
  End / Change Difficulty. Then 0734 (a first briefing again when the
  MasterMind was caught or the case was the first) and the next case.
  What interrogations told of Mr. Big (5B3F/5CAA with FINAL's dossier 6B82),
  reached only when no crime of weight 5 happened ("Prevented crime"): the
  first piece still unknown (in the order 2, 1, 4, 8) goes into the dossier;
  checked with the crime log emptied (`final_mrbig.cap`).

## GAME.EXE: the case

GAME.EXE's code segment is 10F7 in the disassembly (image 0xF70; CS
offsets = Ghidra offsets), DGROUP is paragraph 0x1206 (image 0x12060),
the overlay thunk table is at CS:010A (FINAL's at 0196). 378 functions;
212 are the same library code as FINAL's (same instructions, other
addresses), 165 are GAME's own (about 37 KB).

The library is ported once, against FINAL's data segment: its offsets are
wrapped in `K()`, which for GAME looks them up in `src/game/game/dsmap.c`
(547 entries, generated by `tools/re/dsmap2.py`: every run of 40 or
more instructions of GAME code that has the same shape as FINAL code gives
the pairs of addresses its operands use; split functions and shifted
boundaries are found that way). The only unexplained operand differences
in shared code are table bases in `add ax, imm` (organisation +6,
participant +4) and the 1000:xxxx span filler, which are added by hand.
Where GAME's copy of a library function calls something else, `CaProg`
has a hook (`dialog_redraw`: a dialog that clears the left of the screen
redraws GAME's status box, FUN_9680; FINAL calls an empty function).
GAME's own functions use GAME offsets directly (`GSITE`, `GCITY`, `GORG`,
`GPART`, `GEVT`).

World tables (GAME offsets): sites DS:0094 (0x10 bytes, DS:7CC0 of them:
+0 organisation, +2 identity bits (face, names), +4 city, +6 what the CIA
knows (1 photo, 2 name, 4 organisation, 8 city, 0x10 participant, 0x20,
0x100 rank, 0x200/0x400 recruiting), +8, +A roles seen, +C exposure, +E
alert: -1 arrested, -2 hiding, -3 turned); participants DS:97A6 (0x30,
DS:97A2): +0 site, +2, +4 role name, +24 activity, +28 facts known, +2A,
+2C rank; plan events DS:83C6 (0x2C, DS:9688): +0 participant (signed
byte), +2 phase it happened (999 = not yet, -1 cancelled), +4 group, +6
text, +26 kind/flags (low byte: the other participant), +28 who it
reveals; activity log DS:7CC2 (0x0E, DS:8EC6); clues DS:1094 (0x0C,
0x50); buildings DS:0494 (0x0C, DS:8ECE). Time DS:7608 in minutes, plan
phase DS:8ED0 (advances at noon and midnight), difficulty DS:7604.

The case clock (FUN_8755, from FUN_8708 whenever time passes: a scene, a
flight, Esc in the city (2 hours), sleeping): each time the clock passes
noon or midnight the phase goes up by one, and with odds random(10) <
difficulty + 4 one plan event that is ready (its participant free, the
events before it done) happens at random; participants may go into hiding.
Nothing is scheduled for a fixed time. Each event becomes clues according to
what the CIA has on its participants (bugs, taps, double agents, files).
When no event is left, or after 40000 minutes, GAME saves env.sve and hands
over to FINAL's debrief (state 9). The hotel's "Sleep through case" passes
time until then.

All of GAME's own code is ported: main (005A), the hand-over (034E), the
clock and status box (95AB, 9680), time passing and the enemy's plan (8708,
8755, 92B9, 951C, 7834, 91FA), sites and names (4899, 49D1, 4A04, 08A6,
08EE), the clue machinery (3FA6, 4F52, 5035 and its text helpers), the
dossier (58DC, 5F21, 801E, 055B), the teletype report (10C7, 147D), the
case start and the chief's briefing (3B76); the city screen with
everything the action programs hand back (1608), a building's options
(1E5A, 3A95, 39BB, 2EB9 PROSE.DTA texts), watching it (23C9: follow the car
= CHASE.EXE, trace it = BUG.EXE), after a break-in (2728, 2FB6 an item of
the plan found), an interrogation (28A4), Max caught (3077, 323B the
exchange offer); the CIA building's floors (231A, 6458): the Data Section
(98C8/9C61 clues, 7129 suspects, 704A inside information, 790C news and the
crime chronology, 6A18 organisations, 6CFA cities, 6801 activity reports),
the Intelligence Section (scans, 692A wire taps, accusing the double agent,
9E58 Sam) and the Crypto Branch (736F coded messages, 7CF4 the message
text CODE.EXE gets at block +0x200, 7554 a message decoded); the airport
(33AA travel menu, 36D3 map markers, 3791 the flight: 30 minutes per 8
steps plus an hour), Check Data (63AD), the hotel (6275: lounge, sleeping
through the case, saving and loading).

Saving and loading are library code shared with FINAL (9C60/9D3B load,
9F20/A055 save, A2F6/A6DD the state); GAME's copies call its own dialog
FUN_3C87, which tidies up after a scene first - the `dialog` hook in
`CaProg`. The original hooks INT 24h around saving (1000:001D/0042) so a
write-protected disk sets DS:55A8 ("Game NOT saved"); the port's files
cannot fail that way.

The action programs are ported (`docs/BUG_PORT.md`, `docs/CHASE_PORT.md`,
`docs/TAC_PORT.md`). Their hand-overs are checked through the shared
block (`compare.py` compares it). CODE.EXE is
ported (next section); `game_after_code.cap` checks GAME taking its
result back (the decoded message, the clues it adds).

Quirks kept: some functions read locals they did not set (FUN_1608's
choice for an unusual previous-program code, FUN_1E5A's wiretap result
and building strength); the port keeps their last value. Others: the
Organization Summary always ends the allies with "none" (its flag is never
cleared); 2EB9 is sometimes called with two of its four arguments (only for
texts without $RPLC); "*nice0" gets its digit written into the key string
itself, so later calls use that text; the save menu's initial highlight is
the last slot's number, not its line (three lines a slot). Where the
original reads a local it never set and the result matters (FUN_2728
without TAC, FUN_7CF4/7554 with no twin report), the port uses a neutral
value; those paths need the action programs.

INT 21h AH=0Bh (kbhit) is used while sleeping through a case: in the
deterministic test model it reports a key already typed but by default
never makes the player type one (`machine_key_typed`; `dosrun.py` does the
same), so a test sleeps until the case ends (`game_sleep_through.cap`,
which also gives the block FINAL.EXE gets after a case, state 9). CODE.EXE
waits for keys with kbhit alone; for it a check sets `--kbhit N` (`# kbhit:
N` in a .cap): the next key comes after N calls in a row found nothing.

Debugging aid: `CAE_PROBE=FUN_10f7_8755,... CAE_PROBE_DIR=dir` makes the
port dump its data segment at each entry of those functions;
`tools/re/gtrace.py --probe` does the same for the original, and
`probecmp.py` compares the dumps in call order (the first differing call
pins a bug to one function).

## CODE.EXE: the crypto workstation

CODE.EXE's code segment is 10B4 (image 0xB40), DGROUP paragraph 0x36D
(image 0x36D0), the stack DS:1DF0-25F0, the thunk table CS:010A. 118
functions; 69 are library code (the dialog 0E8E = FINAL 8F74, its text
135D+15B6 = 9443 - Ghidra splits it -, the disk check 1B7A = AAA0, text,
lines, fills, keys, rand), mapped by `src/game/code/dsmap.c` (134
entries; DS:ABFC by hand). The advisor animation the dialog can play is
stubbed in CODE (1CAC/1CAD/1CAE/01B5 are `ret`), and CODE never sets
it up. CODE's own code is about 3.6 KB, all ported in `src/game/code/code.c`.

GAME (state 2) or FINAL's practice menu (state 15) leave the message at
block +0x200; difficulty block +0x3A (DS:7DE6), crypto skill bits 4-5 of
+0x4E (DS:A7B2; practice: 0x555). Level = difficulty - skill + 1, clamped
to -3..5 (DS:1D72). 01B6 shuffles the alphabet (DS:105A: plaintext letter
i is sent as CIPHER[i]; DS:1078: CIPHER[i] reads as PLAIN[i]), copies the
message, removes blanks from level 3 up and full stops at levels 1 and 2,
drops its last character and upper-cases it. 02ED draws the workstation:
the title number comes from message characters 13, 21 and 7; at level 2
and above 3, each cipher letter the message does not use takes over every
other (odd position) occurrence of the commonest letter's plaintext, so
two cipher letters read alike; the letters come in with their counts; the
message is cut at 0x1CE characters (11 lines of 42); at level 0 and below
the commonest letter is given, below 0 one more per level (07ED).

0A1A: the clock (DS:1D90 minutes, DS:1A7A seconds; one second per 10
retraces, so it runs about 7 times faster than real time) runs until a
key: Esc gives up, F1 gives a letter away (08C9 flicker, 07ED) for an
hour, F10 forgets the guesses (letters given away stay, 0863), Alt-P
pauses (the screen to page 1, "PAUSED" drawn with the no-wait flag
DS:1DB2, any key), Alt-S toggles sound, Alt-Q asks (Yes: state 0xFF).
A lower-case letter picks a cipher letter (it blinks, 0997, the clock
running), the next lower-case letter is its reading (anything else
clears it); upper case is ignored. 0D64: decoded when there is no wrong
reading and right + unused/2 > 19. Then all readings are filled in and
"MESSAGE DECODED" shown. Hand-back: block +9 = decoded, +0x0F = the
minutes' low byte (GAME lets that much time pass, rounded up to half
hours, but reads it as a signed byte: past 127 minutes only half an hour
or nothing passes, and the count wraps at 256), state 0 (GAME) or 0x11
(practice: FINAL); then the disk check for the next program's disk.

Checked against DOSBox: a practice session (guess, F1, Alt-P, Alt-Q No,
Esc) in DOSBox and in the port with the same seeds (found from the wall
clock: FINAL's and CODE's seeds are time() & 0x7FFF, MSC's default TZ
PST8PDT) gives identical screens except the clock, which follows real
time there. The recorded checks (`code_*.cap`) come from the emulator.

## Random numbers

Every program has MSC's rand() and FINAL's random(n) = n x rand() >> 15
(1100:C169; GAME D4EB, TAC D203, BUG 6FCF, CHASE 42D7, CODE 1F49), seeded
with time() & 0x7FFF (TAC first with the building's own seed, then the
clock). `tools/re/rngaudit.py` lists every call in the six programs (202,
all of random(n); rand() is called nowhere else) with n as the code pushes
it, and every call in the port: each original call has its port call with
the same n (expressions alike), counting FINAL's 2E06 (five sheets, the
port's `next_sheet`), CHASE's 0DC6 (`random_way` twice) and the copies of
GAME code in FINAL, TAC and BUG (61F8 = GAME 4F52, 8106 = 3FA6...); FINAL
524C and 7668, GAME 4D4B and the copies of 4D4B, 7CF4 and 7FE9 in TAC and
BUG are never called. The odds the player meets, from the code:

- Double agents: at a case's start, for each difficulty level above the
  first a random city's CIA office (16; Washington cleared), so the second
  level has one nearly always.
- An ambush (TAC state 10) when Max visits a hideout, at any level but the
  first: a random participant's organisation's suspicion in the city (its
  site's alert and how close it is) over 50, over 20 in a city with a
  double agent (which also adds 16 to it). It can come before any
  break-in.
- A photograph (F2, the camera taken) of a file, desk or wall safe: GAME's
  clue search with the room type's worth (x2, wall safes x3); with nothing
  new, a rumour (one of 8 - difficulty kinds: a city, an organisation, a
  site, a name, where an organisation is; some come to nothing). A floor
  safe's papers instead: up to nine tries of five kinds; the double agent
  kind names this city's when it has one, so in that city floor safe after
  floor safe can say the same.
- The person to arrest sits by the centre of the largest inner room only
  in a participant's site (TAC's DS:BDDC), and not once arrested.

## Saved games

`CVn.SVE` (11152 bytes for a case of 11 participants and 18 events) is the
shared block from +0x10 to +0x400 and then the regions FUN_A2F6 moves (see
COVERT.EXE above). Checked four ways, deterministically by
`tests/emu/savetest.py` (part of `make emucheck`: GAME saves at the hotel,
FINAL loads the file, GAME saves it again, with each of original and port
saving and loading) and in DOSBox (MCGA, AdLib): a game the original saved
and loaded saves again the same, as does one the original saved and the
port loaded, or the port saved and the original loaded (the same city
screen pixel for pixel), or the port saved and loaded. The only byte that
changes is file +0x14, DS:8090: loading clears bit 7, "cleared" at the
briefing, so the next briefing checks the face again. The original's and
the port's saves of the same play are the same file; the port writes the
overlay segments DOSBox has there (file +0x50: 131D, 155A, 1581, which
loading ignores). `load_dosbox_save.cap` and `game_resave_dosbox.cap` load
a game the original saved in DOSBox and save it again (the file the
original writes then is the one DOSBox wrote, byte for byte). No published
description of the format turned up.

## The end of the game

FINAL's debrief (FUN_175E) ends the game when the MasterMinds caught (the
DS:807C bits, one per MasterMind, DS:7DFE this case's) come to 26: "INCREDIBLE:
You have arrested all 26 Masterminds! You retire to a well-deserved life of
relaxation.", Max beside the 26 portraits stamped ARRESTED at random places,
and back to DOS (state 0xFF). After 120 cases it ends the same way ("You
have completed a ten year career with the CIA."). `game_last_mastermind.cap`
plays a case whose block says 25 were caught and this one is under arrest
(DS:807C, and -1 in the MasterMind's site alert), `final_all_masterminds.cap`
its debrief; a save changed the same way did the same in DOSBox. The career
record (DS:7E7C) has the points as two bytes and a fifth byte for a case
that caught its MasterMind (the port wrote that byte in place of the
points' low byte until this check).

## Mission sets

FINAL's table at DS:1EB6 (0x4A bytes a set: a mask of the kinds of
organisation that run it, three plots as crime types, each with its place and
item) has 16 sets, the wiki's 16: set 0 is the ULTRA-Codes theft at the US
Embassy, the first case of a new character at the first level; after it
FUN_0734 picks 1-15 at random, never the set just played, and with it a
theatre, a city and an organisation of a fitting kind whose MasterMind is
still free. FUN_0906 picks each case's plot: one of the first two in either
order, the third only when both have succeeded for the enemy (Terror Campaign
too: Bombing and Terrorist Attack either way, then Assassination).

A plot has succeeded when an event of weight 5 or more (the crime itself)
happened and was not intercepted (the Efficiency Report's FUN_2E06; "couldn't
stop" in the career record); then its bit goes into DS:7DF4. A prevented plot
does not, and the enemy tries it again: the other open plot first (FUN_0906
tries 99 times not to repeat the last), else the same one. So the set, its
MasterMind, organisation, city and theatre stay until its third plot
succeeds - then a new set, with a new organisation (any whose MasterMind is
free, perhaps the same) - or the MasterMind is arrested (DS:0196, his site's
-1). The Ultimate Plot ("Manufacture": Financial Strike, Super Cannon,
Nuclear Crisis, Bioweapon Crisis) has no event heavier than 4 ("Made
Product"), so it never succeeds: it comes again until its MasterMind is
caught, and its Efficiency Report gives "Prevented crime" (EP 100/100) even
after the product was made. Checked under the emulator with changed blocks
(`final_last_plot_again.cap`: a prevented third plot comes again), and with a
Manufacture case: its events.

The wiki's account differs: it has a prevented plot end the set, the same
MasterMind lead the next set after the enemy completes one, and the Ultimate
Plot repeat by a glitch until it is prevented.

## What the wiki says (the fan wiki's text, 239 pages)

It agrees with the code where both describe something: the hotel's menu
and that it costs no time, 26 MasterMinds and that catching all ends the
game, the save slots and the drive prompt, the points per rank. The code
says more: the rating is 25 x scored / (possible / 40) (the division
truncates, which is why the wiki finds its points/maximum x 1000 "very
close to, but not exactly"); promotion is rank = (100 x cases + 10000) /
(points + 100), kept to 1-99; the case clock moves the plan at noon and
midnight with odds by difficulty; a career also ends after 120 cases;
loading clears the briefing's "cleared" flag.

Levels: every action program reads the career difficulty (block +0x3A,
FINAL DS:7DE6) and its skill from the skills word (block +0x4E, FINAL
DS:A7B2: two bits each, combat, driving, cryptography, electronics; 0x555
in practice). `fuzz.py` gives each program copies of a block at every
difficulty x skill level (`level_variants`). `--seed A,B,..` (CAE_SEED)
gives each program's seeding the next value in turn, to replay a DOSBox
session where FINAL and the action program took different seeds from the
clock (MSC's time() is the DOS clock + 8 h).

Random numbers: MSC `rand()` (x = x·214013 + 2531011, returns
(x>>16)&0x7FFF); FUN_C169(n) = n·rand() >> 15. `--seed` fixes the seed.

## How verification is done

Before anything runs, `tests/static/mapcheck.py` (in `make check`)
preprocesses the port, follows the calls from each program's run
function (any use of a function's name counts, for function pointers) and
lists the K() and J() offsets in reachable code that the program's maps
lack - the addresses the port would stop at ("... has no address in this
program"). Two things are left out on purpose: the dialog's talking head
in BUG, CHASE, CODE and TAC (DS:98E0 is set only by FINAL; their dialogs
call empty functions there), and the state hand-off's tables are checked
as tables.

`tests/reference/` has the scripts. DOSBox 0.74-3 runs the original under
Xvfb, xdotool drives it, and Ctrl+F5 takes screenshots (indexed 320x200 PNGs).
Ctrl+Alt+F5 records ZMBV video, which ffmpeg turns into indexed frames.
`match_sequence.py` checks that every distinct frame the port renders appears,
in order, in the original's frame stream. The CRCs of those captures are built
into `catool selftest` and into the screen checks in `tests/frontend/*.cas`.

Screen checks run the port on a virtual clock (time only passes while the
game waits), so they are exact and take about a second. Timing was compared
separately in real time: animation frames land on the same BIOS ticks as in
the capture. Two differences come from the reference machine's CPU speed and
are not reproduced: frames with very large sprites take longer than a tick on
it, and it needs about 0.75 s to load CREDITS.PAN. The splash screen's hold
(96 retraces while FINAL loads its sprites) is reproduced, because on a fast
machine the splash would not be seen at all; `--fast` turns it off.

The graphics driver is checked differently: `tests/diff` runs the original
MGRAPHIC.EXE code under Unicorn (real mode, with just enough BIOS/DOS/VGA) and
the C port on the same random inputs, then compares every byte of the pages,
pool, DAC writes and return values.

FINAL.EXE itself runs under `tests/emu/dosrun.py`: Unicorn with a small DOS
(files, DOSBox's memory blocks, lowest-free handles, FCB search), BIOS keyboard, clock
and VGA DAC, the real MGRAPHIC/MISC/NSOUND overlays and COVERT.EXE's setup.
Its screens were checked against DOSBox. Both it and the port
(`covert --test-keys`) follow one deterministic model: a key is released on
the second empty INT 16h/01 poll in a row, or on a read with an empty
buffer (the key "idle" is released the same way but types nothing: the
program runs on, an animation plays, and the screen is captured); the
screen (VRAM and DAC) is captured at every release; the BIOS
clock advances one tick per read; retrace waits take no time. One effect of
the model, the same on both sides: when a dialog flushes the keyboard right
after one empty poll, the flush takes the next key (after the Hall of Fame,
the first key on the menu is lost). `compare.py` runs both with the same keys and
compares every capture, the data segment at every capture (minus the ranges
that hold segments, the C runtime and the original's own PAN engine), the
16 KB shared block and every file written (data segment differences are
reported but do not fail a comparison; screens, block, sound and files do).
`fuzz.py` does that for random
keys, clock times, FAME.DTA and saved games (`make emucheck`). The emulated
date is fixed (1990-06-01), so FINAL's seed is 4720 + seconds since midnight,
mod 32768.

A key press only shows the screen at that moment; what happens while the
player does nothing - an advisor animation running on, a dialog's cursor,
an action game left alone - is checked by the "idle" variants:
`tests/emu/idle_sweep.py` records every check again with 15 "idle"
releases before each key (30 polls, each captured) and replays it
(`tests/frontend/idle_*.cap`, part of `make check`); the front end's and
GAME's checks were also swept with 60 (120 polls a key, 30-90 animation
frames on every screen). That sweep came after the missing faces (see
FINAL.EXE front end: animations away from the screen's corner): GAME's
animations are all covered, by the sweep or by checks made for them with
the action programs' result in the block changed (`game_caught*.cap`,
`game_wounded.cap`, `game_bustout.cap`, `game_interrogation.cap`,
`game_watch_face.cap`, and with DS:1454, the jailbreak the enemy plans, set
for WARNING.PAN in the city and in Max's cell, `game_jailbreak.cap`,
`game_caught_jailbreak.cap`; with the alert word, block +0x52, raised for
FOLLOWED.PAN, `game_followed.cap`). CAPTRD01.PAN is on the disk but no
program names it.

The AdLib driver port is checked like the graphics driver:
`tests/diff/test_snd.py` runs the original ASOUND.CA under Unicorn (PIT
and AdLib status port emulated just enough) and the port on the same
random sequences of sound requests and timer interrupts, and compares
every OPL register write, the timer mode, the BIOS chaining, the data
segment and the driver's variables (300 sequences, 590 000 interrupts,
940 000 register writes, identical). The machine then runs the timer
interrupts on its clock and renders the card between them (Nuked OPL3 in
OPL2 mode), so register writes land on the right sample, and filters the
output as the card's output capacitor does (a 5 Hz high-pass): "stop
everything" (sound 0) writes 0 to every register, which leaves a voice at
frequency 0 and full volume, a constant level that a real card blocks (and
that clicked here whenever the audio queue ran dry). Against a
DOSBox recording of the intro the music lines up with no drift over 37 s
(envelope correlation 0.81, the rest is the two OPL emulators). With
`--sound A`, `dosrun.py` loads the real driver and both sides log the
program's sound requests, which `compare.py` and the recorded checks
compare too.

The PC speaker and Tandy driver ports are checked the same way
(`tests/diff/test_isnd.py`, `test_tsnd.py`, in `make difftest`): every byte
written to the speaker's ports (42h, 43h, 61h) or to the Tandy chip (C0h),
the timer, the BIOS chaining, the data segment and the tick counts. For
sound 28 the emulator runs the timer interrupts inside the original's
wait loop and the port must want as many. The Tandy test also writes two
made-up sequences over sounds 19 and 20 that use every command (the game's
own never use F4) and runs the tension music through its levels up and
down. 1060 + 1300 sequences (3.8 + 5.9 million interrupts) identical;
every instruction of both drivers that can run has run (the rest: the
SL/TL answer, a tone with repeats no sound has, dead code).

The Roland driver port is checked the same way: `tests/diff/test_rsnd.py`
runs the original RSOUND.CA under Unicorn with an MPU-401 that is always
ready and acknowledges commands, and compares every byte written to it
(MIDI data and commands), the timer, the BIOS chaining, the return values,
the data segment and the driver's variables (450 sequences, 2 million
interrupts, 3.5 million bytes, identical; under gcov that covers every
line of the port but the pan slide, which none of the 121 sequences uses,
and the empty slots). The
MT-32 itself could only be tried with Munt's test ROMs (zeroed samples and
presets, open parameter limits): the driver's 42 SysEx messages are
accepted, its timbres play, and in the intro the music starts and stops
within a quarter second of the AdLib's.

`tests/emu/record.py` records a check from the original into
`tests/frontend/NAME.cap` (keys, seed, the CRC of every capture and of the
final block). A check can start from the block another check leaves
(`# env:`, optionally with words changed: `new_game_maxine.cap +3a=0002
+4e=0529` sets the difficulty and skills), or have files in the save folder: copied (`# file:`) or saved
games made from another check's final block (`# save:`, `mksave.py`), so no
game data is stored in the tests. `covert --test` replays them; `make check`
runs them all.

## Roadmap

1. ~~Graphics driver~~ (done, except #21, scaled sprites, which no program
   calls).
2. ~~Front end: splash, intro, main menu, practice menus, quit~~ (done).
3. ~~Rest of FINAL before GAME.EXE: character creation, briefings, case
   generation and hand-off, Hall of Fame and time-off scenes, Load,
   return from practice~~ (done), and ~~its part after a case (175E)~~
   (done, with GAME.EXE).
4. ~~Sound: the AdLib driver and the timer it drives~~ (done), ~~the
   Roland MT-32 driver~~ (done; the MT-32 through Munt with the user's
   ROMs), ~~the PC speaker and Tandy drivers~~ (done).
5. ~~GAME.EXE~~ (done: all of its own code; the hand-overs to the action
   programs are checked through the block each would get; what they hand
   back is ported but can only be checked once they exist).
6. ~~CODE.EXE~~ (done, checked against DOSBox; GAME's handling of its
   result is checked too).
7. ~~BUG.EXE~~ (done: the puzzle and the clues a tap gives, through a
   second map J() so GAME's clue code runs in BUG - see
   `docs/BUG_PORT.md`; GAME's handling of each result is checked too).
8. ~~CHASE.EXE~~ (done: see `docs/CHASE_PORT.md`; checked against DOSBox
   too; GAME's handling of the result is checked).
9. ~~TAC.EXE~~ (done: see `docs/TAC_PORT.md`; GAME's handling of the
   result is checked; practice and a break-in from GAME checked against
   DOSBox).
10. Now: whole cases. `fuzz.py --game` plays from a new game at each
    difficulty (random skills). In GAME mostly `gamebot.py`: it hooks the
    dialog (10F7:C6AE) and the airport (10F7:33AA), so it knows the menu
    and its text at every key, and picks a plan at the city's menu - a
    break-in, a wiretap, watching a building and following or tracing the
    car, the CIA's Crypto Branch, the hotel, a flight; else random keys and
    then time passing (random keys alone seldom leave the CIA's Data
    Section). A break-in mostly by `tacbot.py` with `out=N`: the furniture,
    then out through a door to the outside. Each action program the state calls
    for running on the original's result of the step before, FINAL's
    debrief at the end; original and port compared at every step. It found
    the lounge's PROSE.DTA (an empty first line: MSC's `fscanf("%[^\n]\n")`
    gets past it) and the animation leak above (DOS memory). Saved games
    and the end of the game are checked (their sections above). With the
    bots (runs 86-109): TAC in states 1, 7 and 10, BUG 4 and 12, CHASE 3
    and 6 and FINAL reached from cases (CODE from the Crypto Branch in run
    75), all identical but for what the original does with animation
    memory it ran out of.
11. Done: the mission sets and the Ultimate Plot against the code, above;
    the Roland MT-32, PC speaker and Tandy drivers; the joystick.
12. ~~Move `--letter-pad` from T Y U / G H J / B N M to
    I O P / K L ; / , . / (by place)~~ (done), so the walking hand stays on
    the right and the left hand is free for Shift, Space, S D F (game
    speed) and F1-F10 without the hands crossing. None of these keys does
    anything in a building in the original either.
