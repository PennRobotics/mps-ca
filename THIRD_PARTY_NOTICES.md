# Third-party notices

## CovertActionTools (MIT)

This project's decoders are an independent C implementation. The PIC LZW/RLE
quirks, the CAT, FONTS.CV and text-table layouts, and the PAN animation engine
behaviour (instruction and step semantics, sprite credit/speed model, stamping,
per-row erase spans, wait semantics) follow the documentation and the reference
implementation in CovertActionTools
(https://github.com/RedMike/CovertActionTools, version 0.1.2).

    MIT License

    Copyright (c) 2025 Mike Roibu

    Permission is hereby granted, free of charge, to any person obtaining a copy
    of this software and associated documentation files (the "Software"), to deal
    in the Software without restriction, including without limitation the rights
    to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
    copies of the Software, and to permit persons to whom the Software is
    furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all
    copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
    IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
    FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
    AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
    LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
    OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
    SOFTWARE.

## Covert Action file notes (public domain / Unlicense)

The format notes by deanolium & Sol_HSA in https://github.com/jarikomppa/covert_action
(released under the Unlicense) were used as background for the PIC, CAT, CRIME
and WORLD layouts.

## Original game

Sid Meier's Covert Action is a commercial product. This repository contains no
game data, code or text. All assets are read at runtime from a copy you supply.

## Nuked OPL3 (LGPL-2.1-or-later)

`third_party/nuked-opl3/` is Nuked OPL3 1.8 by Nuke.YKT
(https://github.com/nukeykt/Nuked-OPL3, commit in `VERSION`), unmodified.
It emulates the AdLib card's sound chip (used in OPL2 mode). It is free
software under the GNU Lesser General Public License 2.1 or later; the
full text is in `third_party/nuked-opl3/LICENSE`. You may replace it with
another version: it is built from source with the rest of the program.

## Munt libmt32emu (LGPL-2.1-or-later)

`third_party/munt/` is libmt32emu 2.8.6, the MT-32 emulation library of the
Munt project by Dean Beeler, Jerome Fisher and Sergey V. Mikayev
(https://github.com/munt/munt, tag and commit in `VERSION`). Its sources are
unmodified; `src/config.h` is filled in for this build from `src/config.h.in`,
and the library's tests are left out. It emulates the Roland MT-32 that the
Roland driver plays. It is free software under the GNU Lesser General Public
License 2.1 or later; the full text is in `third_party/munt/COPYING.LESSER.txt`
(with the GNU GPL it refers to in `COPYING.txt`), the authors in `AUTHORS.txt`.
You may replace it with another version: it is built from source with the
rest of the program (`make MT32=0` leaves it out). It needs the ROMs of a real
MT-32, which are not included.
