# derive FINAL DS offset -> GAME DS offset pairs from structurally matched functions
import struct, re, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
from capstone.x86 import X86_OP_MEM, X86_OP_IMM, X86_REG_INVALID, X86_REG_BP, X86_REG_SS, X86_REG_ES, X86_REG_CS
md = Cs(CS_ARCH_X86, CS_MODE_16); md.detail = True
def load(exe, flist):
    d = open(exe, 'rb').read()
    img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
    fns = []
    for line in open(flist):
        a, name, size = line.split('\t')[:3]
        seg, off = (int(x, 16) for x in a.split(':'))
        fns.append((name, (seg - 0x1000) * 16 + off, int(size)))
    return img, fns
def insns(img, base, size): return list(md.disasm(img[base:base + size], 0))
def key(ins): return ins.mnemonic + ' ' + re.sub(r'0x[0-9a-f]+|\b\d+\b', 'N', ins.op_str)
gi, gf = load('/home/claude/work/ghidra/GAME_unp.exe', '/home/claude/work/ghidra/out/GAME.functions.txt')
fi, ff = load('/home/claude/work/ghidra/FINAL_unp.exe', '/home/claude/work/ghidra/out/FINAL.functions.txt')
fidx = {}
for name, base, size in ff:
    if size < 12: continue
    ii = insns(fi, base, size)
    fidx.setdefault(tuple(key(x) for x in ii), []).append((name, ii))
pairs = {}   # final_off -> {game_off: count}
fnpairs = []
for name, base, size in gf:
    if size < 12: continue
    gii = insns(gi, base, size)
    k = tuple(key(x) for x in gii)
    if k not in fidx: continue
    fname, fii = fidx[k][0]
    fnpairs.append((name, fname))
    for a, b in zip(fii, gii):
        for oa, ob in zip(a.operands, b.operands):
            if oa.type == X86_OP_MEM and oa.mem.base == X86_REG_INVALID and oa.mem.index == X86_REG_INVALID \
               and oa.mem.segment not in (X86_REG_ES, X86_REG_CS, X86_REG_SS):
                fa, ga = oa.mem.disp & 0xFFFF, ob.mem.disp & 0xFFFF
            elif oa.type == X86_OP_MEM and oa.mem.base != X86_REG_BP and oa.mem.base != X86_REG_INVALID and (oa.mem.disp & 0xFFFF) > 0x40 \
               and oa.mem.segment not in (X86_REG_ES, X86_REG_CS, X86_REG_SS):
                fa, ga = oa.mem.disp & 0xFFFF, ob.mem.disp & 0xFFFF      # table base [bx+disp]
            elif oa.type == X86_OP_IMM and a.mnemonic in ('push', 'mov') and 0x40 <= (oa.imm & 0xFFFF) < 0xFFF0 \
               and (oa.imm & 0xFFFF) != (ob.imm & 0xFFFF):
                fa, ga = oa.imm & 0xFFFF, ob.imm & 0xFFFF                # address constants that differ
            else: continue
            pairs.setdefault(fa, {}).setdefault(ga, 0)
            pairs[fa][ga] += 1
# consistency
conf = [(f, g) for f, g in pairs.items() if len(g) > 1]
print('%d FINAL DS offsets mapped, %d with conflicting GAME offsets' % (len(pairs), len(conf)))
for f, g in conf[:15]: print('  conflict %04x -> %s' % (f, {('%04x' % k): v for k, v in g.items()}))
# ranges with a constant shift
items = sorted((f, max(g, key=g.get)) for f, g in pairs.items())
ranges = []
for f, g in items:
    sh = (g - f) & 0xFFFF
    if ranges and ranges[-1][2] == sh and f - ranges[-1][1] < 0x400: ranges[-1][1] = f
    else: ranges.append([f, f, sh])
print('%d ranges' % len(ranges))
for lo, hi, sh in ranges[:80]: print('  %04x-%04x shift %+d (%04x)' % (lo, hi, (sh if sh < 0x8000 else sh - 0x10000), sh))
import json
json.dump({'pairs': {('%04x' % f): {('%04x' % k): v for k, v in g.items()} for f, g in pairs.items()},
           'functions': fnpairs}, open('/home/claude/work/scripts/dsmap.json', 'w'), indent=0)
