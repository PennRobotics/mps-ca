# bug_solve.py DSFILE [TAPS]: keys that tap TAPS phones (default: as many as found) on the BUG board in a
# data-segment dump taken before the first key, without setting off an alarm (search over tile swaps)
import sys, struct, itertools
ds = bytearray(open(sys.argv[1], 'rb').read())
want = int(sys.argv[2]) if len(sys.argv) > 2 else 99
W = lambda a: struct.unpack_from('<h', ds, a)[0]
level = W(0x1652); tracer = W(0x6056)
tiles = [[W(0x594c + e * 10 + r * 2) for r in range(5)] for e in range(7)]
perm = [[W(0x747e + e * 0x14 + l * 2) for l in range(10)] for e in range(6)]
logic = [[(W(0xb2 + t * 16 + i * 4), W(0xb4 + t * 16 + i * 4)) for i in range(4)] for t in range(12)]
alarm = [W(0x7622 + 2 * i) for i in range(10)]
hand = W(0x5c30) & 0x3f
inp = [W(0x750a + 2 * i) for i in range(10)]
def evaluate(tl):
    lines = inp[:]
    for e in range(7):
        out = [0] * 10
        for r in range(5):
            t = tl[e][r] & 0x3f
            o0, o1 = logic[t][(lines[2 * r + 1] * 2 + lines[2 * r]) & 3]
            out[2 * r], out[2 * r + 1] = o0, o1
        if e < 6:
            nxt = [0] * 10
            for l in range(10): nxt[perm[e][l]] = out[l]
            lines = nxt
        else: lines = out
    taps = sum(1 for i in range(10) if not alarm[i] and lines[i] == 0)
    bad = sum(1 for i in range(10) if alarm[i] and lines[i])
    return taps, bad
cells = [(e, r) for e in range(6) for r in range(5) if not (tiles[e][r] & 0x40)]
best = (evaluate(tiles)[0], [])
frontier = [(tiles, hand, [])]
for depth in range(4):
    nf = []
    for tl, h, path in frontier:
        for (e, r) in cells:
            t2 = [col[:] for col in tl]
            old = t2[e][r] & 0x3f
            t2[e][r] = h + 0x80
            taps, bad = evaluate(t2)
            if bad: continue
            p2 = path + [(e, r)]
            if taps > best[0]: best = (taps, p2)
            nf.append((t2, old, p2))
    if best[0] >= want: break
    frontier = sorted(nf, key=lambda x: -evaluate(x[0])[0])[:400]
taps, path = best
keys, c, r = [], 3, 2
for (e, rr) in path:
    while c < e: keys.append('right'); c += 1
    while c > e: keys.append('left'); c -= 1
    while r < rr: keys.append('down'); r += 1
    while r > rr: keys.append('up'); r -= 1
    keys.append('enter')
print(','.join(keys))
print('taps', taps, 'swaps', path, 'level', level, 'tracer', tracer, file=sys.stderr)
