#!/usr/bin/env python3
"""Check that the distinct frames our player renders appear, in order, in a
DOSBox video capture of the original game.
usage: match_sequence.py <our_frames_dir> <dosbox_frames_dir> [start_index]
Our frames are 00000.png...; DOSBox frames f00001.png... (ffmpeg -i x.avi f%05d.png).
Comparison is in RGB so palette handling is checked as well."""
import sys, glob, hashlib
from PIL import Image
import numpy as np

def rgb_hash(path, crop=None):
    a = np.asarray(Image.open(path).convert('RGB'))
    if crop: a = a[crop[1]:crop[1]+crop[3], crop[0]:crop[0]+crop[2]]
    return hashlib.md5(a.tobytes()).hexdigest()

ours = sorted(glob.glob(sys.argv[1] + '/*.png'))
ref = sorted(glob.glob(sys.argv[2] + '/f*.png'))
start = int(sys.argv[3]) if len(sys.argv) > 3 else 0
w, h = Image.open(ours[0]).size
crop = None if (w, h) == (320, 200) else (0, 0, w, h)

def distinct(seq):
    out = []
    for i, hh in seq:
        if not out or out[-1][1] != hh: out.append((i, hh))
    return out

od = distinct([(i, rgb_hash(p)) for i, p in enumerate(ours)])
rd = distinct([(i, rgb_hash(p, crop)) for i, p in enumerate(ref) if i >= start])
ref_pos = {}
for k, (i, hh) in enumerate(rd): ref_pos.setdefault(hh, []).append(k)
# greedy in-order matching
k = 0; matched = 0; first_miss = None
for (i, hh) in od:
    cands = [x for x in ref_pos.get(hh, []) if x >= k]
    if cands:
        k = cands[0] + 1; matched += 1
    elif first_miss is None:
        first_miss = i
print('our distinct frames: %d, matched in order: %d, reference distinct: %d'
      % (len(od), matched, len(rd)))
if first_miss is not None: print('first unmatched our frame:', first_miss)
our_set = set(hh for _, hh in od)
extra = [i for (i, hh) in rd[:k] if hh not in our_set]
print('reference frames (within matched span) not produced by us:', len(extra), extra[:10])
sys.exit(0 if matched == len(od) else 1)
