#!/usr/bin/env python3
"""Compare two 320x200 captures pixel by pixel (RGB and, if both are
paletted, raw indices). Exit 0 on exact RGB match.
usage: compare.py ours.png reference.png [diff.png]"""
import sys
from PIL import Image
import numpy as np

def load(p):
    im = Image.open(p)
    idx = np.asarray(im) if im.mode == 'P' else None
    return np.asarray(im.convert('RGB')).astype(int), idx

a, ai = load(sys.argv[1]); b, bi = load(sys.argv[2])
if a.shape != b.shape:
    print('size differs', a.shape, b.shape); sys.exit(2)
diff = np.any(a != b, axis=2)
n = int(diff.sum())
msg = 'RGB mismatches: %d / %d' % (n, diff.size)
if ai is not None and bi is not None:
    msg += ', index mismatches: %d' % int((ai != bi).sum())
if n:
    ys, xs = np.nonzero(diff)
    msg += ', bbox x%d-%d y%d-%d' % (xs.min(), xs.max(), ys.min(), ys.max())
    if len(sys.argv) > 3:
        out = (b // 3).astype(np.uint8); out[diff] = (255, 0, 255)
        Image.fromarray(out).save(sys.argv[3])
print(msg)
sys.exit(0 if n == 0 else 1)
