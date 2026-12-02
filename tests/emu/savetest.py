#!/usr/bin/env python3
"""Saving and loading, four ways: a game saved by the original and loaded by
the original, saved and loaded by the port, saved by the original and loaded
by the port, saved by the port and loaded by the original (the original runs
under dosrun.py). Each way: GAME saves at the hotel (game_hotel_save.cap's
keys), FINAL loads the file from its menu, GAME saves the loaded game again;
the second file must equal the first except for what loading changes on
purpose (see EXPECTED). The two first files (original's and port's) must
also be equal, as compare.py checks for any file.

usage: savetest.py GAMEDIR [WORKDIR]"""
import os, shutil, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
from record import read_cap, emulate, time_for_seed

LOAD_KEYS = 'space,down,enter,enter,enter'                 # FINAL: Load a Saved Game, drive, slot 0
SAVE_AGAIN = 'up,down,enter,down,down,down,enter,enter,down,enter,enter,enter'   # GAME: hotel, Save, slot 0
# file offsets that a load and a save change on purpose (file +0x50: the
# machine's overlay segments; +0x14: DS:8090, whose bit 7 loading clears)
EXPECTED = {0x14}

def run_orig(game, keys, out, state, env=None, files=(), seed=15152):
    os.makedirs(out, exist_ok=True)
    args = [sys.executable, os.path.join(HERE, 'dosrun.py'), game, keys, out, '--state', str(state),
            '--time', time_for_seed(seed), '--polls', '2', '--sound', 'N']
    if env: args += ['--env', env]
    for f in files: args += ['--file', f]
    r = subprocess.run(args, capture_output=True, text=True, env=dict(os.environ, DOSRUN_MAX='4000000000'))
    if r.returncode: sys.exit('dosrun failed: ' + r.stderr[-800:])
    return out

def run_port(game, keys, out, state, env=None, files=(), seed=15152):
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(os.path.join(out, 'files'))
    for f in files:
        src, name = f.split('=')
        shutil.copy(src, os.path.join(out, 'files', name))
    args = [os.path.join(ROOT, 'build', 'covert'), game, '--test-keys', keys, '--capture', out,
            '--seed', str(seed), '--save-dir', os.path.join(out, 'files'), '--state', str(state),
            '--sound', 'N', '--polls', '2']
    if env: args += ['--env', env]
    r = subprocess.run(args, capture_output=True, text=True,
                       env=dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy'))
    return out

def saved(out):
    for d in (os.path.join(out, 'files'), out):
        p = os.path.join(d, 'CV0.SVE')
        if os.path.exists(p): return p
    return None

def diff(a, b):
    x, y = open(a, 'rb').read(), open(b, 'rb').read()
    d = [i for i in range(min(len(x), len(y))) if x[i] != y[i] and not 0x50 <= i < 0x56]
    return len(x), len(y), d

def main():
    if len(sys.argv) < 2: sys.exit(__doc__)
    game = sys.argv[1]
    work = sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix='savetest')
    base = os.path.join(ROOT, 'tests', 'frontend')
    cap = read_cap(os.path.join(base, 'game_hotel_save.cap'))
    env = os.path.join(emulate(game, read_cap(os.path.join(base, cap['env'])), base, os.path.join(work, 'env')), 'block.bin')
    first = {'original': saved(run_orig(game, cap['keys'], os.path.join(work, 'save_o'), 0, env)),
             'port': saved(run_port(game, cap['keys'], os.path.join(work, 'save_p'), 0, env))}
    n1, n2, d = diff(first['original'], first['port'])
    print('saved at the hotel: original %d bytes, port %d bytes, %s' %
          (n1, n2, 'identical' if not d and n1 == n2 else '%d bytes differ, first %s' % (len(d), [hex(i) for i in d[:8]])))
    runners = {'original': run_orig, 'port': run_port}
    bad = 0
    for saver in ('original', 'port'):
        for loader in ('original', 'port'):
            tag = '%s_%s' % (saver[0], loader[0])
            run = runners[loader]
            lo = run(game, LOAD_KEYS, os.path.join(work, 'load_' + tag), 11, files=['%s=CV0.SVE' % first[saver]])
            blk = os.path.join(lo, 'block.bin')
            if not os.path.exists(blk):
                print('%-8s saved, %-8s loaded: FINAL did not hand over' % (saver, loader)); bad += 1; continue
            again = saved(run(game, SAVE_AGAIN, os.path.join(work, 'again_' + tag), 0, blk))
            if not again:
                print('%-8s saved, %-8s loaded: no file saved again' % (saver, loader)); bad += 1; continue
            n1, n2, d = diff(first[saver], again)
            unexpected = [i for i in d if i not in EXPECTED]
            ok = n1 == n2 and not unexpected
            bad += not ok
            print('%-8s saved, %-8s loaded and saved again: %s' % (saver, loader,
                  'same game (%d bytes%s)' % (n2, ', file +%s as expected' % ', +'.join('%X' % i for i in d) if d else '')
                  if ok else '%d bytes differ (%d unexpected), first %s' % (len(d), len(unexpected), [hex(i) for i in unexpected[:8]])))
    print('work files in', work)
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
