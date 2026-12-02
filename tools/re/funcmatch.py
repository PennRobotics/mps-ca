# match GAME functions against FINAL functions by normalised instruction sequences
import struct, re, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
def load(exe, flist, codeseg_para):
    d = open(exe, 'rb').read()
    img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
    fns = []
    for line in open(flist):
        a, name, size = line.split('\t')[:3]
        seg, off = (int(x, 16) for x in a.split(':'))
        base = (seg - 0x1000) * 16 + off
        fns.append((name, base, int(size), seg, off))
    return img, fns
def norm(img, base, size):
    out = []
    for ins in md.disasm(img[base:base + size], 0):
        ops = re.sub(r'0x[0-9a-f]+|\b\d+\b', 'N', ins.op_str)
        out.append(ins.mnemonic + ' ' + ops)
    return tuple(out)
PROG = sys.argv[1] if len(sys.argv) > 1 else 'GAME'      # funcmatch.py [PROG] [GAME|FINAL]: the other side
OTHER = sys.argv[2] if len(sys.argv) > 2 else 'FINAL'
gi, gf = load('/home/claude/work/ghidra/%s_unp.exe' % PROG, '/home/claude/work/ghidra/out/%s.functions.txt' % PROG, 0)
fi, ff = load('/home/claude/work/ghidra/%s_unp.exe' % OTHER, '/home/claude/work/ghidra/out/%s.functions.txt' % OTHER, 0)
fidx = {}
for name, base, size, seg, off in ff:
    if size < 12: continue
    fidx.setdefault(norm(fi, base, size), []).append(name)
matched = 0; msize = 0; total = 0
rows = []
for name, base, size, seg, off in gf:
    total += size
    k = norm(gi, base, size)
    if size >= 12 and k in fidx:
        matched += 1; msize += size
        rows.append((name, size, fidx[k][0]))
print('%s functions: %d, %d bytes; matching %s: %d functions, %d bytes' % (PROG, len(gf), total, OTHER, matched, msize))
for r in sorted(rows, key=lambda r: -r[1])[:200]: print('  %-18s %5d  = %s' % r)
