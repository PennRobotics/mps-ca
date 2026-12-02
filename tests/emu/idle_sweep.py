#!/usr/bin/env python3
"""Idle sweep: record variants of existing checks with N "idle" releases
before every key, so that each screen - an animation, a dialog's advisor,
a cursor, an action game left alone - runs on for 2N polls and is captured
at every one of them; then replay each variant in the port.

usage: idle_sweep.py GAMEDIR [CHECK.cap ...] [--idles N] [--keep] [--jobs J] [--prefix P]

Without checks: every tests/frontend/*.cap that has keys and is not itself a
variant. A variant is written as tests/frontend/idle_NAME.cap (same seed,
state, env, files, sound) and replayed with build/covert --test; --keep keeps
the variants that pass (the ones that fail are always kept, to look at)."""
import argparse, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CAPS = os.path.join(ROOT, 'tests', 'frontend')
sys.path.insert(0, HERE)
import record

def variant(game, cap, idles, prefix='idle_'):
    c = record.read_cap(cap)
    if not c['keys']: return None, 'no keys'
    keys = []
    for k in c['keys'].split(','):
        keys += ['idle'] * idles + [k]
    name = os.path.basename(cap)
    out = os.path.join(CAPS, prefix + name)
    title = open(cap).readline()[2:].rstrip('\n')
    args = [sys.executable, os.path.join(HERE, 'record.py'), game, out,
            '--title', '%s (%d idle polls before each key)' % (title, 2 * idles),
            '--keys', ','.join(keys), '--state', str(c['state']), '--sound', c['sound'],
            '--kbhit', str(c['kbhit']), '--polls', str(c['polls'])]
    args += ['--seed', str(c['seed'])] if c['seed'] is not None else []
    if c['env']: args += ['--env', c['env']]
    if c.get('joy'): args += ['--joy']
    for (fname, src, save, between) in c['files']:
        args += (['--save', '%s=%s%s' % (fname, src, ':between' if between else '')] if save
                 else ['--file', '%s=%s' % (fname, src)])
    env = dict(os.environ)
    env.setdefault('DOSRUN_MAX', '40000000000')        # idling takes many more instructions
    r = subprocess.run(args, capture_output=True, text=True, env=env)
    if r.returncode != 0: return None, 'recording failed: ' + (r.stdout + r.stderr).strip()[-300:]
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    p = subprocess.run([os.path.join(ROOT, 'build', 'covert'), game, '--test', out],
                       capture_output=True, text=True, env=env)
    return out, (p.stdout + p.stderr).strip().splitlines()[-1] if (p.stdout + p.stderr).strip() else 'no output'

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('game'); ap.add_argument('caps', nargs='*')
    ap.add_argument('--idles', type=int, default=15)
    ap.add_argument('--keep', action='store_true')
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--prefix', default='idle_', help='name prefix of the variants (idle_)')
    a = ap.parse_args()
    caps = a.caps or sorted(os.path.join(CAPS, f) for f in os.listdir(CAPS)
                            if f.endswith('.cap') and not f.startswith('idle'))
    bad = 0
    def one(cap):
        return cap, variant(a.game, cap, a.idles, a.prefix)
    with ThreadPoolExecutor(a.jobs) as ex:
        for cap, (out, msg) in ex.map(one, caps):
            ok = out is not None and 'all identical' in msg
            print('%-40s %s' % (os.path.basename(cap), msg), flush=True)
            if out and ok and not a.keep: os.remove(out)
            if not ok and out: bad += 1
    print('%d of %d variants differ' % (bad, len(caps)))
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
