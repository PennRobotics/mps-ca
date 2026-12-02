# jpairs_close.py PROG: twin functions PROG.EXE has of GAME.EXE's that jpairs_PROG.txt does not list yet:
# the callees of listed twins, paired call by call (whole functions, as jmap.py reads them), to a fixed point.
# Prints "PROGFUN:GAMEFUN   # via PROGCALLER" lines to add to the list.
import sys, re, difflib, os
sys.argv = [sys.argv[0], sys.argv[1], os.devnull, os.devnull]
HERE = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(HERE, 'jmap.py')).read()
src = src[:src.index('jm = {}')]                     # the loaders and the disassembler only
exec(compile(src, 'jmap.py', 'exec'))
prog = sys.argv[1]
pbyoff = {pf[n][0] - SEG[prog]: n for n in pf}; gbyoff = {gf[n][0] - SEG['GAME']: n for n in gf}
pairs, todo = {}, []
for line in open(os.path.join(HERE, 'jpairs_%s.txt' % prog)):
    line = line.split('#')[0].strip()
    if line.startswith(('FUN_', 'thunk_FUN_')):
        a, b = line.split(':'); pairs[a] = b; todo.append((a, b))
new = []
while todo:
    a, b = todo.pop()
    x = dis(pi, pf[a][0], pf[a][1], SEG[prog], True); y = dis(gi, gf[b][0], gf[b][1], SEG['GAME'], True)
    sm = difflib.SequenceMatcher(None, [t[0] for t in x], [t[0] for t in y], autojunk=False)
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag != 'equal': continue
        for p, g in zip(x[i1:i2], y[j1:j2]):
            if p[0] != 'call' or not p[2].op_str.startswith('0x'): continue
            pt, gt = int(p[2].op_str, 16) & 0xffff, int(g[2].op_str, 16) & 0xffff
            if pt not in pbyoff or gt not in gbyoff: continue
            pn, gn = pbyoff[pt], gbyoff[gt]
            if pn in pairs:
                if pairs[pn] != gn: print('# %s pairs with %s and %s' % (pn, pairs[pn], gn))
                continue
            pairs[pn] = gn; todo.append((pn, gn)); new.append((pn, gn, a))
for pn, gn, a in sorted(new):
    x = dis(pi, pf[pn][0], pf[pn][1], SEG[prog], True); y = dis(gi, gf[gn][0], gf[gn][1], SEG['GAME'], True)
    r = difflib.SequenceMatcher(None, [t[0] for t in x], [t[0] for t in y], autojunk=False).ratio()
    print('%s%s:%s   # via %s; %d/%d instructions, shapes %.0f%% alike' % ('' if r >= 0.9 else '#? ', pn, gn, a, len(x), len(y), 100 * r))
