#!/usr/bin/env python3
"""A saved game made from a snapshot of FINAL's or GAME's data segment (64 KB, as tests/emu/dosrun.py writes
them next to the frames it captures), for tests of the save editor against what the original showed: the
records are copied from where FINAL keeps them (tools/cvsave.py's DS addresses), or GAME (through
src/game/game/dsmap.c); what neither keeps comes from TEMPLATE.

usage: ds_to_save.py final|game SNAPSHOT.ds TEMPLATE.SVE OUT.SVE"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import cvsave as cv  # noqa: E402


def game_map():
    """FINAL's data offsets -> GAME's (the pairs src/game/game/dsmap.c lists)."""
    src = open(os.path.join(ROOT, 'src', 'game', 'game', 'dsmap.c')).read()
    return {int(a, 16): int(b, 16) for a, b in re.findall(r'\{0x([0-9a-f]+), 0x([0-9a-f]+)\}', src)}


def save_from_ds(ds, template, game=False):
    where = game_map() if game else None
    at = (lambda off: where[off]) if game else (lambda off: off)
    s = cv.Save(template)
    blk = s.recs['block'][0]
    for f in cv.BLOCK.fields:
        if f.ds:
            blk[f.off:f.off + f.size] = ds[at(f.ds):at(f.ds) + f.size]
    for sec in cv.SECTIONS[1:]:
        n = s.b('nparticipants') if sec.key in ('participant', 'intel') else s.b('nevents') if sec.key == 'event' \
            else s.count(sec.key)
        base, size = at(sec.ds), sec.rec.size
        s.recs[sec.key] = [bytearray(ds[base + i * size:base + (i + 1) * size]) for i in range(n)]
    return cv.Save(s.to_bytes())


def main():
    if len(sys.argv) != 5 or sys.argv[1] not in ('final', 'game'):
        sys.exit(__doc__)
    ds = open(sys.argv[2], 'rb').read()
    template = open(sys.argv[3], 'rb').read()
    with open(sys.argv[4], 'wb') as f:
        f.write(save_from_ds(ds, template, sys.argv[1] == 'game').to_bytes())


if __name__ == '__main__':
    main()
