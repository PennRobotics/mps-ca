# Memory map

`memory_map.csv`: every byte of every program's data segment, one row per range, with what it is.
`structs.h`: the records in it as C structs for Microsoft C, and proposals for more.

Both are generated from your game files and the port's sources:

```sh
make memmap GAME=/path/to/your/covert/files      # or: python3 tools/memmap.py GAME [OUTDIR]
```

Run it again after the port learns something (a new `#define`, a comment, a field in the save editor).
The CSV quotes the executables' strings, so it holds the game's text: keep that in mind before you
publish it.

## Addresses

DOS addresses are segment:offset; the physical address is segment × 16 + offset. DOS loads each
program wherever it has free memory (it depends on the DOS, the drivers, COVERT.EXE staying resident),
and the programs take turns in the same memory, so a physical address does not name a variable. Two
things stay put:

- **the image offset**: the place in the program's load image (the .EXE without its header, EXEPACK
  undone), what LINK's /MAP lists. This is `start_address`. While the program runs, its physical
  address is (PSP segment + 0x10) × 16 + `start_address`.
- **the DS offset**: the place in the data segment (DGROUP), `DS:XXXX` in DOSBox's debugger and in the
  port's code (`W(0x7202)`, `K(0x79e2)`). This is `ds_offset`; `start_address` = the program's DGROUP +
  `ds_offset`.

The one fixed physical address is 0040:00F0 (0x004F0, row `BIOS`): COVERT.EXE leaves a far pointer to
its shared block there.

| program | DGROUP at | initialised data to | stack | DGROUP size |
|---|---|---|---|---|
| COVERT | 0x017A0 | DS:04B1 | DS:33B0, 0x800 | 0x3BB0 |
| INTRO | 0x012C0 | DS:07DD | DS:0840, 0x800 | 0x1040 |
| FINAL | 0x10D80 | DS:79E0 | DS:B380, 0x800 | 0xBB80 |
| GAME | 0x12060 | DS:7200 | DS:AA60, 0x800 | 0xB260 |
| TAC | 0x10E30 | DS:8DD0 | DS:D490, 0x800 | 0xDC90 |
| CHASE | 0x06630 | DS:3E80 | DS:69E0, 0x800 | 0x71E0 |
| CODE | 0x036D0 | DS:1A70 | DS:1DF0, 0x800 | 0x25F0 |
| BUG | 0x0A630 | DS:5540 | DS:8FE0, 0x800 | 0x97E0 |

DGROUP is where the runtime's copyright is, less 8 (it is at DS:0008); the stack is where the header
(EXEPACK's, for the packed ones) puts SS:SP. MISC.EXE has no data segment of its own.

## Columns

| column | |
|---|---|
| `start_address` | image offset (above) |
| `length` | bytes |
| `multiple_exes` | true: more than one executable uses it (see `sharing`) |
| `description` | what it is, from the save editor, `KNOWN` in tools/memmap.py, the port's `#define`s and comments, or the executable |
| `program`, `ds_offset` | whose data segment, and where in it |
| `segment` | `NULL` (the runtime's first 0x42 bytes), `DATA` (initialised, in the file), `BSS` (zeroed at start), `STACK`, `above` (the stack's end to 64 KB) |
| `kind` | `variable`, `table` (records), `struct`, `buffer`, `string`, `data` (only its address is used), `runtime` (Microsoft C's), `stack`, `heap`, `port` (the port's stand-ins for the original's locals), `unidentified` |
| `length_is` | `exact`, or `at most`: the row runs to the next known one |
| `name`, `type` | a name and C type where one is known (save editor, `#define`, `KNOWN`) |
| `proposed_struct` | struct+offset member, if it is part of a proposal in structs.h |
| `sharing` | `library`: the same variable in several programs (the shared library code; the port's `dsmap.c`/`gmap.c`), `state`: case state that FINAL and GAME pass on through the shared block and the save files, `block`: COVERT's shared block itself |
| `also_in` | the same variable in the other programs, `PROGRAM:DS offset` |
| `notes`, `refs`, `first_ref` | more comments, how many places in the port use it, the first one |

Every range of each data segment is in the table once, gaps included (`unidentified`, with the
initialised bytes shown). Between half (CHASE) and 85% (CODE) of each segment is identified; most rows
are strings.

## Compiler

Every program carries "MS Run-Time Library - Copyright (c) 1988, Microsoft Corp": the 1988 runtime,
most likely Microsoft C 5.1. C 3.0 and 4.0 come with older runtimes and code generators, so they will
compile the code but not give the same executables; for a byte-exact rebuild, use 5.1.

## Toward named globals

- `structs.h` part 1 is exact (the save editor's records); part 3 are guesses: variables next to each
  other that the same functions use. Some will be globals declared one after another, not a struct.
- Microsoft C puts a module's initialised globals in the order they are defined, and LINK puts the
  modules in link order: in `DATA` the rows' order is the order to define them in. Uninitialised
  globals are communal variables that LINK places (`BSS`). The `library` rows are one set of
  definitions linked into every program.
- Then the port's accessors go: `ds_strcat(K(0x79e2), K(0x4523))` becomes `strcat(g_text, " ")`,
  `SW(K(0x7de6), 2)` becomes `g_difficulty = 2;`.
