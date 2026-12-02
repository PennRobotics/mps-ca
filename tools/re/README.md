# Reverse-engineering helpers (development only)

These scripts were used to port GAME.EXE against FINAL.EXE. They read the
unpacked programs (`catool GAME unexe ...`) and Ghidra's function lists
(`NAME.functions.txt`: address, name, size, callers) from
`/home/claude/work/ghidra/` - adjust the paths at the top of each script.

- `dsmap2.py PROG` - FINAL→PROG data-segment map from code of the same
  shape; `gen_dsmap_c.py PROG` writes `src/game/<prog>/dsmap.c`.
- `kwrap.py [--apply]` - wrap FINAL offsets in the shared library in `K()`.
- `gtrace.py GAMEDIR PROGRAM KEYS OUT [--env block.bin] [--probe F,...]
  [--calls file]` - run the original under the emulator: which functions
  run (first-call order), DS dumps at function entries, every call with
  its arguments.
- `probecmp.py ORIG PORT` - compare DS dumps from gtrace and from the port
  (`CAE_PROBE=... CAE_PROBE_DIR=...`) in call order.
- `annot.py`, `callargs.py` - annotated disassembly, calls with arguments.
- `rangediff.py`, `twindiff.py`, `revtwin.py [PROG]`, `funcmatch.py [PROG]` -
  compare FINAL's code with another program's (GAME by default, CODE).
- `calltwins.py PROG OTHER pf:of ...` - walk twin functions in two programs,
  pairing their callees (shared GAME code in BUG/TAC); `rawcmp.py`,
  `rawcmp2.py` - instruction-shape diff of two code ranges; `revtwin2.py
  PROG OTHER FUN...` - best twin in any program; `brange.sh A B [PROG]` -
  raw disassembly of a range; `bug_annot*.sh` - annot.py for BUG.
- `capblock.py GAME CAP OUT` - the block a recorded check leaves (input
  for the next program); `code_solve.py DS` - the keys that decode CODE's
  message from a data-segment dump; `dbx_find.py` - find the seeds of a
  DOSBox run from a screenshot (used to check CODE against DOSBox).
- `extra_PROG.txt` - more PROG->FINAL pairs from twin functions with other
  displacement encodings, read by `gen_dsmap_c.py` (also some made through
  GAME: FINAL->GAME->PROG).
- `jmap.py PROG jpairs_PROG.txt OUT.c [GAMEOFF=PROGOFF...]` - the J() map
  (GAME->PROG) from twin functions, read whole (recursive descent, switch
  tables followed: Ghidra's sizes stop at a jump table); `jpairs_close.py
  PROG` - the twins of the listed twins' callees (code 90% alike or more),
  to add to the list.
- `rngaudit.py` - every random-number call in the six programs (with its
  range) and in the port, to line up by hand (docs/NOTES.md, "Random
  numbers").
- `jmap.py PROG PAIRS OUT.c [G=P ...]` - the GAME -> PROG map (J()) from twin
  code (`jpairs_PROG.txt`); `portcalls.py ROOT...` - the GAME port functions
  reachable from ROOT; `jwrap.py GMAP.c FUNC...` - wrap their GAME offsets
  in J(); `bug_solve.py DS [TAPS]` - keys that tap phones on a BUG board.
