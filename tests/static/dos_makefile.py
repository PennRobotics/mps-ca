#!/usr/bin/env python3
"""dos_makefile.py: dos/MAKEFILE and the LINK response files agree (no DOS tools needed).

For each program's .LNK: every object has its block in MAKEFILE before the program's, the
program's block lists exactly those objects and the .LNK, the run file and map are named after
the program, the libraries are SLIBCR+LIBH, and /EXEPACK is there for the six game programs and
not for COVERT and INTRO (as the originals). Every name is a DOS 8.3 name in capitals.
"python3 tools/dosbuild.py check MSCDIR" builds them for real.

usage: dos_makefile.py   (exit 1 on a mismatch)"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import dosbuild  # noqa: E402

DOS = os.path.join(ROOT, 'dos')
NAME = re.compile(r'[A-Z0-9_]{1,8}(\.[A-Z0-9_]{1,3})?$')


def main():
    errors = []
    order = dosbuild.blocks(os.path.join(DOS, 'MAKEFILE'))
    where = {t: i for i, (t, _) in enumerate(order)}
    deps = dict(order)
    for t, ds in order:
        for n in [t] + ds:
            if not NAME.match(n):
                errors.append('MAKEFILE: %s is not an 8.3 name in capitals' % n)
    lnks = sorted(f for f in os.listdir(DOS) if f.endswith('.LNK'))
    progs = [t[:-4] for t, _ in order if t.endswith('.EXE')]
    if sorted(p + '.LNK' for p in progs) != lnks:
        errors.append('programs in MAKEFILE %s, response files %s' % (progs, lnks))
    for p in progs:
        path = os.path.join(DOS, p + '.LNK')
        if not os.path.exists(path):
            continue
        lines = [ln.strip() for ln in open(path).read().split('\n') if ln.strip()]
        objs = []
        while lines and lines[0].endswith('+'):
            objs.append(lines.pop(0)[:-1])
        objs.append(lines.pop(0))
        if len(lines) != 4 or lines[3] != ';':
            errors.append('%s: objects, run file, map, libraries, ";" expected' % path)
            continue
        run, mapline, libs = lines[0], lines[1].split(), lines[2]
        if run != p + '.EXE' or mapline[0] != p + '.MAP':
            errors.append('%s: run file %s, map %s' % (path, run, mapline[0]))
        if libs != 'SLIBCR+LIBH':
            errors.append('%s: libraries %s, not SLIBCR+LIBH' % (path, libs))
        packed = '/EXEPACK' in mapline
        if packed != (p not in ('COVERT', 'INTRO')):
            errors.append('%s: /EXEPACK %s' % (path, 'there' if packed else 'missing'))
        want = sorted([o + '.OBJ' for o in objs] + [p + '.LNK'])
        if sorted(deps[p + '.EXE']) != want:
            errors.append('MAKEFILE: %s.EXE depends on %s, %s.LNK links %s' % (
                p, ' '.join(sorted(deps[p + '.EXE'])), p, ' '.join(want)))
        for o in objs:
            if not NAME.match(o):
                errors.append('%s: %s is not an 8.3 name in capitals' % (path, o))
            if o + '.OBJ' not in where:
                errors.append('%s: no block for %s.OBJ' % (path, o))
            elif where[o + '.OBJ'] > where[p + '.EXE']:
                errors.append('MAKEFILE: %s.OBJ comes after %s.EXE (MAKE goes top to bottom)' % (o, p))
    for e in errors:
        print('dos_makefile: ' + e)
    print('dos_makefile: %d programs, %d objects, %s' % (len(progs), sum(t.endswith('.OBJ') for t, _ in order),
                                                       'ok' if not errors else '%d problems' % len(errors)))
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
