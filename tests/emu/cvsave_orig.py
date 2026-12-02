#!/usr/bin/env python3
"""Saves edited with tools/cvsave.py, loaded by the original programs: FINAL
(under dosrun.py) loads the edited CV0.SVE from its menu, GAME saves it again
at the hotel. The second file must equal the edited one except for what a load
changes on purpose (savetest.py's EXPECTED, and the overlay segments); the
port must do the same. One save has many fields edited, one has a participant
and an event added.

usage: cvsave_orig.py GAMEDIR [WORKDIR]"""
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import savetest as st  # noqa: E402
import cvsave as cv  # noqa: E402

SOURCE = os.path.join(ROOT, 'tests', 'frontend', 'data', 'dosbox_cv0.sve')
GAME = None


def many_fields():
    s = cv.Save.load(SOURCE)
    for path, v in [('career.code_name', 'Natasha'), ('career.rank', 7), ('career.points', 1234),
                    ('career.cases', 13), ('career.mm_caught', 1 << 3 | 1 << 20), ('block.skills.combat', 2),
                    ('block.skills.cryptography', 3), ('block.heat', 33), ('site[9].alert', -2),
                    ('item[0].holder', 21), ('participant[3].known.face', 1), ('city[1].entered', 0x22),
                    ('block.difficulty', 2), ('block.game_difficulty', 2), ('building[0].bugs', 25),
                    ('log[0].seen.name', 1), ('clue[0].source_city', 3), ('activity.city[1]', 7),
                    ('org[4].name', 'Edited Org'), ('event[3].weight', 4), ('block.documents', 0x11),
                    ('block.double_agents', 0x0402)]:
        s.set_path(path, v)
    s.set('career', 0, 'record', [cv.CareerCase(11, 0, 0x82, 512, 20), cv.CareerCase(11, 2, 0x41, -10)])
    return s


def longer_lists():
    s = cv.Save.load(SOURCE)
    s.add_participant()
    n = s.count('participant') - 1
    s.set_path('participant[%d].role' % n, 'Red Herring')
    s.set_path('participant[%d].site' % n, 24)
    s.set_path('site[24].members', s.get_path('site[24].members') | 0x8000)
    at = s.add_event()
    s.set_path('event[%d].participant' % at, 2)
    s.set_path('event[%d].text' % at, 'Met with')
    return s


def trial(work, name, save):
    probs = [p for p in save.check() if p.level == 'error']
    if probs:
        print('%s: the edited save has errors: %s' % (name, probs))
        return 1
    path = os.path.join(work, name + '.SVE')
    with open(path, 'wb') as f:
        f.write(save.to_bytes())
    again = {}
    bad = 0
    for who, run in (('original', st.run_orig), ('port', st.run_port)):
        lo = run(GAME, st.LOAD_KEYS, os.path.join(work, '%s_load_%s' % (name, who)), 11,
                 files=['%s=CV0.SVE' % path])
        blk = os.path.join(lo, 'block.bin')
        if not os.path.exists(blk):
            print('%s: %s FINAL did not hand over' % (name, who))
            bad += 1
            continue
        p = st.saved(run(GAME, st.SAVE_AGAIN, os.path.join(work, '%s_again_%s' % (name, who)), 0, blk))
        if not p:
            print('%s: %s GAME saved no file' % (name, who))
            bad += 1
            continue
        n1, n2, d = st.diff(path, p)
        unexpected = [i for i in d if i not in st.EXPECTED]
        ok = n1 == n2 and not unexpected
        bad += not ok
        again[who] = open(p, 'rb').read()
        print('%s: %-8s loaded it, GAME saved it again: %s' % (
            name, who, 'same game (%d bytes)' % n2 if ok else
            '%d bytes differ, unexpected %s' % (len(d), [hex(i) for i in unexpected[:8]])))
        if not ok and n1 == n2:
            for f, a, b in cv.Save.load(path).diff(cv.Save.load(p))[:12]:
                print('    %-32s %-20s %s' % (f, a, b))
    if len(again) == 2:
        a, b = again['original'], again['port']
        same = len(a) == len(b) and all(a[i] == b[i] for i in range(len(a)) if not 0x50 <= i < 0x56)
        bad += not same
        print('%s: the original and the port saved %s' % (name, 'the same game' if same else 'different files'))
    return bad


def main():
    global GAME
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    GAME = sys.argv[1]
    work = sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix='cvsave_orig')
    os.makedirs(work, exist_ok=True)
    bad = trial(work, 'many_fields', many_fields()) + trial(work, 'longer_lists', longer_lists())
    print('work files in', work)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
