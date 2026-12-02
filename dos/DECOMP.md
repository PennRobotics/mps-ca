# Decompiling the DOS programs

Each program gets a folder whose sources rebuild it with the tools of the time (C 5.1, MASM 5.10).
So far: **CODE** (`dos/CODE`). Progress: [PROGRESS.md](PROGRESS.md).

| file | |
|---|---|
| `F<offset>.ASM` | one function of `_TEXT` in assembly, giving the original bytes. `<offset>` is `_TEXT:offset`, as in the port (`c_0a1a_turn`) and DOSBox's debugger |
| `C<offset>.C` | its C version, once you write one; it may hold the functions that follow it too |
| `FUNCS.TXT` | the functions in link order, with their sizes and names |
| `CODE.H` | what C sees: the data (DATA.ASM), the functions, the MicroProse library's far functions |
| `DATA.ASM` | the game's data in DGROUP (names from docs/memory/memory_map.csv) |
| `MPSA.ASM`, `MPSB.ASM` | the MicroProse library's segment, assembly in the original too |
| `MAKEFILE`, `CODE.LNK`, `CODEF.LNK` | MAKE 4.07; the .LNK files are rewritten by each build |
| `PROGRESS.md` | written by each build |

The folder holds the program's code and its text (DATA.ASM): keep that in mind before you publish it.

## Build and check

```sh
python3 tools/decomp/dc.py build CODE GAME=/path/to/your/covert/files   # GAME= only the first time
make decomp                                                             # the same, for CODE
```

It needs DOSBox and the compiler in dos/MSC51 (see [README.md](README.md)). It builds in build/dos/CODE:

- **CODE.EXE**: the assembly, and C where C gives the same bytes. Checked against your CODE.EXE.
- **CODEF.EXE**: C wherever there is C. Checked that every call lands on a function; to try it, copy
  it over CODE.EXE in a copy of your game folder.

## States

| state | |
|---|---|
| asm | the .ASM gives the original bytes (every function starts here) |
| C nn% | a C version exists and CODEF.EXE uses it; nn% of its instructions are the original's |
| C 100% | the C version compiles to the original bytes |
| linked | ... and CODE.EXE uses it |

## Decompiling a function

```sh
python3 tools/decomp/dc.py new CODE c_0a1a_turn       # C0A1A.C, with the assembly in a comment
python3 tools/decomp/dc.py build CODE
python3 tools/decomp/dc.py diff CODE c_0a1a_turn      # the original and your C, side by side
python3 tools/decomp/dc.py rename CODE c_0a1a_turn turn   # FUNCS.TXT, .ASM, .C and CODE.H follow
```

- Use only what CODE.H declares: a string literal or a `static` variable adds to DGROUP and moves the
  data after it. Give the declarations in CODE.H their real types as you learn them.
- Old-style definitions (`int f(n) int n; {`) are what the code was written in; prototypes work too.
- C 5.1 pads a module to an even size. A function that ends at an odd address only links together
  with the next one: put both in the first one's C file, in order (C0164.C, C1F32.C do).
- The flags are in MAKEFILE: `/AS /Gs /Os` (`/Os`: the original's functions sit at odd addresses).

## How the original was built

Microsoft C 5.1, small model, `/Gs /Os`; MASM 5.10 for the MicroProse part; LINK `/EXEPACK` with
SLIBCR and LIBH unmodified. MPS_TEXT was two modules: LINK lists the first one's relocations before
the C code's and the rest after (a library, most likely). The rebuilt CODE.EXE is the same program;
the file differs only in the order of its relocation table, because C 5.1 writes a block's fixups
last to first and MASM first to last. That order comes back as the modules become C.

## Working together (your repository on GitHub, mine a bundle)

Once: unpack the archive (it is a git repository), make an empty public repository on GitHub, then

```sh
cd covert-engine
git remote add origin https://github.com/YOU/covert-engine.git
git push -u origin main
```

Before asking me to continue: commit and push your changes. I clone your repository, work on top of
it and give you `covert-engine-revNN.bundle` (one file). To take it:

```sh
git pull ~/Downloads/covert-engine-revNN.bundle main     # then: git push
```

If we both changed the same lines, git asks you to choose. For PROGRESS.md and the .LNK files take
either side and build again: the build writes them.

## Another program

`python3 tools/decomp/importer.py PROG GAMEDIR` writes dos/PROG the same way and checks the assembly
against the original with MASM. It is written for the layout the game programs share (MPS_TEXT first,
the C code, the runtime); FINAL and GAME add a FAR_BSS segment and COVERT and INTRO put MPS_TEXT after
_TEXT, so those need work first.
