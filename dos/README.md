# DOS build

The programs of Covert Action as DOS executables, built with the tools of the time: Microsoft C 5.1,
MASM 5.10 and Microsoft MAKE 4.07. The decompilation is in a folder per program (CODE so far): see
[DECOMP.md](DECOMP.md). `MAKEFILE` and the `.LNK` files here describe the programs not yet imported,
with placeholder sources (`dosbuild.py check`).

## Building

From the top of the repository (DOSBox 0.74 runs without a window; the build is in build/dos):

```sh
pip install py7zr                                          # only for a .7z
python3 tools/dosbuild.py install mscc5p1.7z               # once: C 5.1 from its disks into dos/MSC51
python3 tools/dosbuild.py make                             # build (or: make dos)
python3 tools/dosbuild.py make /n                          # only show what MAKE would do
python3 tools/dosbuild.py make OPT=/Od                     # other options for every C module
python3 tools/dosbuild.py check                            # build every program from throwaway placeholders
```

The archive is WinWorld's .7z of the C 5.1 floppy images (or a folder with the images); MASM 5.10 is
fetched from Microsoft's MS-DOS repository (MIT licence). git ignores dos/MSC51. For a compiler
elsewhere, add `MSC=DIR` to any of the lines (`make dos MSC=DIR`).

In a DOSBox window (or DOS), building right here:

```
mount c /path/to/covert-engine/dos
c:
set PATH=C:\MSC51\BIN;%PATH%
set INCLUDE=C:\MSC51\INCLUDE
set LIB=C:\MSC51\LIB
make MAKEFILE
```

`CLEAN.BAT` deletes what the build made (git ignores it).

MAKE 4.07 is not NMAKE: it works through the blocks from top to bottom (each object comes before the
programs that link it), it takes no target on the command line, macros go before the file name
(`make OPT=/Od MAKEFILE`), commands have no `-` or `@` prefix, and a block whose source file is
missing is skipped without a word. So while modules are still missing, their program is not linked
and the others are. MAKE, CL, MASM and LINK take files with LF line ends.

## Memory model

What the original executables show, compared with two other MicroProse games of the time that
have been rebuilt byte for byte with the same compiler (F-15 Strike Eagle II, 1989:
github.com/neuviemeporte/f15se2-re; Civilization, 1991: github.com/sjmelia/civd):

| | Covert Action (1990) | F-15 SE II (1989) | Civilization (1991) |
|---|---|---|---|
| compiler, runtime | C 5.1, 1988 runtime | C 5.1 | C 5.1, MLIBCR + LIBH |
| model | small (`/AS`) | small | medium (`/AM`) with LINK overlays |
| stack probes | off (`/Gs`) | off | off |
| programs | COVERT.EXE stays resident and starts GAME, FINAL, TAC, ... | F15.COM starts START, EGAME, END | one CIV.EXE |
| drivers | loaded once by COVERT; each program has a far jump table to them | loaded by F15.COM; jump table in the data | separate drivers |
| shared memory | far pointer at 0040:00F0 to COVERT's block (DS:04C0) | segment at 0:04F0 of a 5 KB block | not described |
| packing | LINK /EXEPACK (not COVERT, INTRO) | | LINK /EXEPACK |

How each program is laid out (`docs/memory/` has the data segments byte by byte):

- **MPSLIB**, a far code segment of assembly (0xB40-0x1000 bytes): the critical-error handler, the
  jump table to the drivers (7-byte slots, `JMP FAR 0:0` patched at start-up) with its dispatcher,
  lines and fills. The C code calls it with far calls (100 to 220 call sites per program). It is
  the first segment of the six game programs and the last code segment of COVERT and INTRO, so it
  is linked first or last. Its size differs between programs, so the original was probably several
  assembly modules from which each program took what it needed.
- **_TEXT**, the C code with near calls and near returns: the program's modules, then the C library
  they share, then Microsoft's runtime (TAC's is 0xFFB0 bytes, just under 64 KB).
- **FAR_BSS** (FINAL and GAME): one 0x1240-byte far array.
- **DGROUP**: the runtime's NULL segment, initialised data, BSS, then the 2 KB stack (C 5.1's default).

The runtime is Microsoft's own, unchanged: the game's strcat, strcpy, strlen, strncpy, strncmp,
memcpy, memset, int86x, intdos, inp, time, open and the allocator are byte for byte those of SLIBCR,
and the start-up code is crt0's. (F-15's programs replace strcat, strcpy and memcpy.) Nothing uses
floating point, so LIBH is the only other library. With optimisation on (C 5.1's default, `/Os`,
`/Ot` and `/Ox` agree here; `/Od` does not), C 5.1 gives the original's instructions for FINAL's
dialog function, bar the order of its locals.

For the C code that means:

- Globals are ordinary variables in DGROUP: `W(0x7202)` and `K(0x79e2)` become names
  (`docs/memory/memory_map.csv`), `ds_strcat(K(0x79e2), x)` becomes `strcat(g_text, x)`.
- The drivers' routines are far functions, `extern int far gfx_xxx(...);`, defined in MPSLIB.
- The shared block is far: `env = *(unsigned char far * far *)0x004000F0L;`.
- Pictures and animations are in DOS memory blocks (INT 21h function 48h), reached through far
  pointers; locals stay small (2 KB of stack).
- Structures need no packing option: no word in the game's records lies at an odd offset (some
  variables of the assembly do; they stay in MPSLIB).

## Files

| file | |
|---|---|
| `MAKEFILE` | the build; options `CFLAGS` (`/c /AS /Gs /Zl /W3`), `OPT` (empty: C 5.1's default), `AFLAGS` (`/ML /T`) |
| `*.LNK` | LINK's response file for each program: objects in link order, map, `SLIBCR+LIBH` |
| `CLEAN.BAT` | deletes objects, programs and maps |

The planned modules follow the port's files (`src/game/*/`), plus `COMMON.C` (the C library the game
programs share, now in the port's final.c), `MPSLIB.ASM` and `INTRO.C` (not ported). A byte-exact
build will need the original's own split into modules and their order, which the code itself will
show; then `MAKEFILE` and the `.LNK` files change, and per-module options like Civilization's are
possible.
