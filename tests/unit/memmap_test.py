#!/usr/bin/env python3
"""tools/memmap.py on the game's executables (memmap_test.py GAMEDIR, as make check runs it): every data
segment covered once without overlaps, the places that are known for sure where they belong, the views
where the data says, and the structs in structs.h as long as their records."""
import os
import re
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import cvsave as cv  # noqa: E402
import memmap as mm  # noqa: E402

tests = []


def test(fn):
    tests.append(fn)
    return fn


def build():
    global B, ROWS, PROPS
    B = mm.Builder(GAME)
    ROWS = B.build()
    PROPS = mm.proposals(ROWS, B.maps)


def rows(p):
    return [r for r in ROWS if r.prog == p]


def at(p, off):
    hit = [r for r in rows(p) if r.off == off]
    assert hit, '%s DS:%04X: no row' % (p, off)
    return hit[0]


@test
def covered_once():
    for p in mm.ORDER:
        exe, pos = B.exes[p], 0
        for r in rows(p):
            assert r.off == pos, '%s: DS:%04X follows DS:%04X' % (p, r.off, pos)
            assert r.length > 0, '%s DS:%04X: empty' % (p, r.off)
            assert r.start == exe.dgroup + r.off
            pos = r.end
        assert pos == (exe.end if p in ('COVERT', 'INTRO') else 0x10000), '%s ends at %X' % (p, pos)


@test
def layout():
    final = B.exes['FINAL']
    assert (final.dgroup, final.init_end, final.stack_lo, final.stack_len) == (0x10D80, 0x79E0, 0xB380, 0x800)
    assert final.runtime == '1988'
    assert at('FINAL', 0xB380).kind == 'stack' and at('FINAL', 0xB380).length == 0x800
    assert at('FINAL', 8).desc.startswith('Microsoft C runtime: "MS Run-Time Library')
    assert [r.segment for r in (at('FINAL', 0), at('FINAL', 0x188), at('FINAL', 0x79E2))] == ['NULL', 'DATA', 'BSS']


@test
def known_places():
    t = at('FINAL', 0x79E2)
    assert (t.name, t.length, t.ctype) == ('g_text', 0x400, 'char[1024]')
    assert 'GAME:7202' in t.also and 'library' in t.sharing
    g = at('GAME', 0x7202)
    assert g.name == 'g_text' and g.length == 0x400
    s = at('FINAL', 0x0188)
    assert (s.name, s.length, s.ctype) == ('g_sites', 0x400, 'struct site[64]') and 'state' in s.sharing
    d = at('TAC', 0x91E0)                               # LEVEL in tac_int.h: FINAL's difficulty
    assert d.name == 'g_difficulty' and 'FINAL:7DE6' in d.also
    m = at('TAC', 0xC870)                                # MAN(): the player and 8 guards, then other data
    assert m.ctype == 'struct tac_man[]' and m.length == 9 * 0x1C


@test
def shared_block():
    assert at('COVERT', 0x04C0).name == 'env_state'
    c = at('COVERT', 0x04E0)
    assert c.name == 'env_city' and c.desc.startswith('Shared block +20') and 'FINAL DS:AE36' in c.notes
    k = at('COVERT', 0x08C0)
    assert k.ctype == 'struct career' and k.length == 0x28E
    bios = [r for r in ROWS if r.prog == 'BIOS']
    assert len(bios) == 1 and bios[0].start == 0x4F0 and bios[0].length == 4


@test
def views():
    n = 0
    for p in mm.PORTED:
        exe = B.exes[p]
        for r in rows(p):
            if r.ctype == 'struct view':
                n += 1
                assert r.length == 0x12
            elif r.ctype == 'struct view *':
                t = struct.unpack_from('<H', exe.ds, r.off)[0]
                assert at(p, t).ctype == 'struct view', '%s DS:%04X' % (p, r.off)
    assert n >= 20, n
    assert at('FINAL', 0x4B46).desc.startswith('A view of page 0')
    assert at('FINAL', 0x4B58).name == 'pview_4b46'          # SCREEN_VIEW: VIEWP(K(0x4b58))
    assert at('FINAL', 0x4AFE).desc.startswith('Points to the view at DS:4AEA')


@test
def strings():
    s = at('FINAL', 0x28C0)                             # "*PL0000", digits patched in by the port
    assert s.kind == 'string' and s.desc == '"*PL0000"' and any(n.startswith('+6:') for n in s.notes)
    rt = [r for r in rows('GAME') if r.kind == 'runtime' and '"R6001' in r.desc]
    assert len(rt) == 1


@test
def proposals_once():
    names = [n for _, n, _, _ in PROPS]
    assert len(names) == len(set(names))
    for p, name, run, also in PROPS:
        assert len(run) >= 3 and all(r.struct.startswith(name + '+') for r in run)
        assert all(not a.startswith(p + ' ') for a in also)


SIZES = {'char': 1, 'unsigned char': 1, 'int': 2, 'unsigned': 2, 'long': 4, 'unsigned long': 4}


@test
def structs_h():
    """Each struct's members add up to the size its comment gives (16-bit, packed)."""
    out = tempfile.mkdtemp()
    mm.write_structs(os.path.join(out, 'structs.h'), PROPS)
    text = open(os.path.join(out, 'structs.h')).read()
    checked = 0
    for m in re.finditer(r'/\* (.*?)\(0x([0-9A-F]+) bytes[^*]*\*/\nstruct (\w+) \{\n(.*?)\n\};', text, re.S):
        size, total = int(m.group(2), 16), 0
        for line in m.group(4).split('\n'):
            d = re.match(r'\s+((?:unsigned )?(?:char|int|long)|unsigned|struct view \*)\s+([^;]+);', line)
            assert d, line
            n = 2 if d.group(1).endswith('*') else SIZES[d.group(1)]
            for name in d.group(2).split(','):
                k = re.search(r'\[(\d+)\]', name)
                total += n * (int(k.group(1)) if k else 1)
        assert total == size, '%s: %d bytes, not %d' % (m.group(3), total, size)
        checked += 1
    assert checked >= len(mm.STRUCTS) + 1, checked
    assert len(cv.BLOCK.fields) > 20


def main():
    global GAME
    GAME = sys.argv[1] if len(sys.argv) > 1 else None
    if not GAME:
        print('memmap: skipped (memmap_test.py GAMEDIR)')
        return 0
    build()
    bad = 0
    for t in tests:
        try:
            t()
            print('ok    %s' % t.__name__)
        except AssertionError as e:
            bad += 1
            print('FAIL  %s: %s' % (t.__name__, e))
    print('memmap: %d of %d passed' % (len(tests) - bad, len(tests)))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
