# DS map FINAL -> PROG from (1) functions with identical instruction shapes and
# (2) partial matches: any run of >= MIN identical-shape instructions starting at a
# PROG function entry that also occurs in FINAL (split functions, shifted boundaries).
# usage: dsmap2.py PROG [MIN]  -> work/scripts/dsmap_PROG.json
import struct, re, sys, json
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
from capstone.x86 import X86_OP_MEM, X86_OP_IMM, X86_REG_INVALID, X86_REG_BP, X86_REG_SS, X86_REG_ES, X86_REG_CS
md = Cs(CS_ARCH_X86, CS_MODE_16); md.detail = True
prog = sys.argv[1]; MIN = int(sys.argv[2]) if len(sys.argv) > 2 else 24
def load(p, flist):
    d = open('/home/claude/work/ghidra/%s_unp.exe' % p, 'rb').read()
    img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
    fns = []
    for line in open('/home/claude/work/ghidra/out/%s.functions.txt' % p):
        a, name, size = line.split('\t')[:3]
        seg, off = (int(x, 16) for x in a.split(':'))
        fns.append((name, (seg - 0x1000) * 16 + off, int(size)))
    return img, fns
def key(ins): return ins.mnemonic + ' ' + re.sub(r'0x[0-9a-f]+|\b\d+\b', 'N', ins.op_str)
gi, gf = load(prog, None); fi, ff = load('FINAL', None)
def stream(img, fns):
    """all instructions of all functions, in address order, as one list (with function boundaries)"""
    out = []
    for name, base, size in sorted(fns, key=lambda f: f[1]):
        for ins in md.disasm(img[base:base + size], base): out.append((ins, name))
    return out
fs = stream(fi, ff); gs = stream(gi, gf)
fkeys = [key(i) for i, _ in fs]; gkeys = [key(i) for i, _ in gs]
# index FINAL 8-grams
idx = {}
for k in range(len(fkeys) - 8): idx.setdefault(tuple(fkeys[k:k + 8]), []).append(k)
pairs = {}; spans = []
def harvest(a, b):
    for oa, ob in zip(a.operands, b.operands):
        if oa.type == X86_OP_MEM and oa.mem.base == X86_REG_INVALID and oa.mem.index == X86_REG_INVALID \
           and oa.mem.segment not in (X86_REG_ES, X86_REG_CS, X86_REG_SS):
            fa, ga = oa.mem.disp & 0xFFFF, ob.mem.disp & 0xFFFF
        elif oa.type == X86_OP_MEM and oa.mem.base != X86_REG_BP and oa.mem.base != X86_REG_INVALID and (oa.mem.disp & 0xFFFF) > 0x40 \
           and oa.mem.segment not in (X86_REG_ES, X86_REG_CS, X86_REG_SS):
            fa, ga = oa.mem.disp & 0xFFFF, ob.mem.disp & 0xFFFF
        elif oa.type == X86_OP_IMM and a.mnemonic in ('push', 'mov') and 0x40 <= (oa.imm & 0xFFFF) < 0xFFF0 \
           and (oa.imm & 0xFFFF) != (ob.imm & 0xFFFF):
            fa, ga = oa.imm & 0xFFFF, ob.imm & 0xFFFF
        else: continue
        pairs.setdefault(fa, {}).setdefault(ga, 0); pairs[fa][ga] += 1
g = 0
covered = 0
while g < len(gs) - 8:
    cands = idx.get(tuple(gkeys[g:g + 8]), [])
    best, bk = 0, None
    for k in cands:
        n = 0
        while g + n < len(gs) and k + n < len(fs) and gkeys[g + n] == fkeys[k + n]: n += 1
        if n > best: best, bk = n, k
    if best >= MIN:
        for d in range(best): harvest(fs[bk + d][0], gs[g + d][0])
        spans.append((gs[g][0].address, gs[g + best - 1][0].address, fs[bk][0].address, best, gs[g][1], fs[bk][1]))
        covered += best; g += best
    else:
        g += 1
conf = {f: c for f, c in pairs.items() if len(c) > 1}
print('%s: %d of %d instructions in %d spans matched; %d offsets, %d conflicts' % (prog, covered, len(gs), len(spans), len(pairs), len(conf)))
for f, c in sorted(conf.items()): print('  conflict %04x -> %s' % (f, {('%04x' % k): v for k, v in c.items()}))
json.dump({'pairs': {('%04x' % f): {('%04x' % k): v for k, v in c.items()} for f, c in pairs.items()},
           'spans': spans}, open('/home/claude/work/scripts/dsmap_%s.json' % prog, 'w'), indent=0)
