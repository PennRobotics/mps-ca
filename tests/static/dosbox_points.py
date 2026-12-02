#!/usr/bin/env python3
"""The captures tests/reference/dosbox_break_in.txt names must have the CRCs of
the DOSBox screenshots in the recorded checks (which make check plays to the
port): a re-recording that loses the DOSBox equality fails here."""
import os, re, sys
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
bad = n = 0
caps = {}
for line in open(os.path.join(ROOT, 'tests', 'reference', 'dosbox_break_in.txt')):
    if not line.strip() or line.startswith('#'): continue
    f, idx, crc = line.split()[:3]
    if f not in caps:
        caps[f] = {int(m.group(1)): m.group(2) for m in
                   (re.match(r'^(\d{3}) ([0-9a-f]{8}) ', l) for l in open(os.path.join(ROOT, 'tests', 'frontend', f)))
                   if m}
    n += 1
    if caps[f].get(int(idx)) != crc:
        bad += 1
        print('%s capture %s: %s, DOSBox %s' % (f, idx, caps[f].get(int(idx)), crc))
print('dosbox_break_in: %d of %d DOSBox screens in place' % (n - bad, n))
sys.exit(1 if bad else 0)
