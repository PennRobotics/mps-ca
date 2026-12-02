#!/usr/bin/env python3
"""Locate a rendered text strip (ours) inside a reference capture and check
that the ink pixels match exactly. usage: find_text.py strip.png ref.png ink [rows]"""
import sys
from PIL import Image
import numpy as np
s = np.asarray(Image.open(sys.argv[1])); r = np.asarray(Image.open(sys.argv[2])); ink = int(sys.argv[3])
rows = int(sys.argv[4]) if len(sys.argv) > 4 else s.shape[0]
s = s[:rows]
mask = s == ink
h, w = s.shape
best = None
for y in range(r.shape[0] - h + 1):
    for x in range(r.shape[1] - w + 1):
        win = r[y:y+h, x:x+w]
        if np.array_equal(win == ink, mask):
            print('exact match at x=%d y=%d (%dx%d)' % (x, y, w, h)); sys.exit(0)
        score = int(((win == ink) == mask).sum())
        if best is None or score > best[0]: best = (score, x, y)
print('no exact match; best %d/%d at x=%d y=%d' % (best[0], h*w, best[1], best[2])); sys.exit(1)
