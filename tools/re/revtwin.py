# revtwin.py [PROG] FUN...: for PROG's functions (default GAME), the most
# similar FINAL function (instruction shapes)
import struct, re, sys, difflib
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
def load(exe, flist):
    d = open(exe, 'rb').read(); img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
    fns = {}
    for line in open(flist):
        a, name, size = line.split('\t')[:3]
        seg, off = (int(x, 16) for x in a.split(':')); fns[name] = ((seg - 0x1000) * 16 + off, int(size))
    return img, fns
def key(i): return i.mnemonic + ' ' + re.sub(r'0x[0-9a-f]+|\b\d+\b', 'N', i.op_str)
def seq(img, b, s): return [key(i) for i in md.disasm(img[b:b + s], 0)]
args = sys.argv[1:]
prog = args.pop(0) if args and args[0].isupper() else 'GAME'
gi, gf = load('/home/claude/work/ghidra/%s_unp.exe' % prog, '/home/claude/work/ghidra/out/%s.functions.txt' % prog)
fi, ff = load('/home/claude/work/ghidra/FINAL_unp.exe', '/home/claude/work/ghidra/out/FINAL.functions.txt')
fseq = {n: seq(fi, b, s) for n, (b, s) in ff.items()}
for gn in args:
    b, s = gf[gn]; q = seq(gi, b, s)
    best = sorted(((difflib.SequenceMatcher(None, q, g, autojunk=False).ratio(), n) for n, g in fseq.items()
                   if 0.6 < len(g) / max(1, len(q)) < 1.6), reverse=True)[:2]
    print(gn, s, ['%s %.2f (%d)' % (n, r, ff[n][1]) for r, n in best])
