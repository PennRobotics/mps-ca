#!/usr/bin/env python3
"""compare DS dumps of two probe directories (emulator vs port), in call order.
usage: probecmp.py ORIG_DIR PORT_DIR [--stack 0xAA60] [--ignore lo-hi,...] [--all]"""
import os, sys, argparse
ap = argparse.ArgumentParser(); ap.add_argument('a'); ap.add_argument('b')
ap.add_argument('--stack', default='0xAA60'); ap.add_argument('--ignore', default=''); ap.add_argument('--all', action='store_true')
a = ap.parse_args()
ign = [tuple(int(x, 16) for x in r.split('-')) for r in a.ignore.split(',') if r]
fa, fb = sorted(os.listdir(a.a)), sorted(os.listdir(a.b))
top = int(a.stack, 0)
for x, y in zip(fa, fb):
    if x != y: print('call order differs: %s vs %s' % (x, y)); break
    da, db = open(os.path.join(a.a, x), 'rb').read(), open(os.path.join(a.b, y), 'rb').read()
    rng, st = [], None
    for k in range(top):
        d = da[k] != db[k] and not any(lo <= k <= hi for lo, hi in ign)
        if d and st is None: st = k
        if not d and st is not None: rng.append((st, k - 1)); st = None
    if rng:
        print('%s: %d ranges: %s' % (x, len(rng), ' '.join('%04X-%04X' % r for r in rng[:16])))
        if not a.all: break
    else: print('%s: same' % x)
print('%d / %d files' % (len(fa), len(fb)))
