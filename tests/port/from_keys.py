#!/usr/bin/env python3
"""from_keys.py SOURCE.cap OUT.cap TITLE KEY=BUTTON...

A check that a game controller's buttons (the port's, not the original's) do
in a program what the keys they type did in the original: the original's own
recording (SOURCE, in tests/frontend) with some of its keys replaced by the
buttons that type them (pad-north, pad-l2, ...: tests/frontend's keys names,
machine.c's pad_profile), the original's screens, block and sound expected.
Each KEY=BUTTON replaces every KEY. The new file starts from the same block
(its env path made relative to OUT's folder)."""
import os
import sys


def main():
    src, out, title = sys.argv[1:4]
    swap = dict(a.rsplit('=', 1) for a in sys.argv[4:])
    lines = open(src).read().splitlines(True)
    rel = os.path.relpath(os.path.dirname(os.path.abspath(src)), os.path.dirname(os.path.abspath(out)))
    res, used = [], set()
    for i, line in enumerate(lines):
        if i == 0:
            res.append('# %s\n' % title)
            res.append('# The original\'s screens from %s, with a game controller\'s buttons for\n'
                       '# keys (tests/port/from_keys.py): %s.\n' % (os.path.basename(src), ', '.join(
                           '%s for %s' % (b, k) for k, b in swap.items())))
        elif line.startswith('# keys: '):
            keys = line[8:].strip().split(',')
            used |= {k for k in keys if k in swap}
            res.append('# keys: %s\n' % ','.join(swap.get(k, k) for k in keys))
        elif line.startswith('# env: '):
            name, _, patches = line[7:].strip().partition(' ')
            res.append('# env: %s%s\n' % (os.path.join(rel, name), ' ' + patches if patches else ''))
        elif line.startswith('# file: ') or line.startswith('# save: '):
            sys.exit('%s: files are not supported' % src)
        else:
            res.append(line)
    if used != set(swap):
        sys.exit('keys not in %s: %s' % (src, ', '.join(sorted(set(swap) - used))))
    open(out, 'w').write(''.join(res))
    print('%s: from %s' % (out, src))


if __name__ == '__main__':
    main()
