# immediates/displacements that differ between twin functions and are not explained by the DS map
import struct, re, json, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
def load(exe, flist):
    d = open(exe, 'rb').read()
    img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
    fns = {}
    for line in open(flist):
        a, name, size = line.split('\t')[:3]
        seg, off = (int(x, 16) for x in a.split(':'))
        fns[name] = ((seg - 0x1000) * 16 + off, int(size))
    return img, fns
prog = sys.argv[1] if len(sys.argv) > 1 else 'GAME'
gi, gf = load('/home/claude/work/ghidra/%s_unp.exe' % prog, '/home/claude/work/ghidra/out/%s.functions.txt' % prog)
fi, ff = load('/home/claude/work/ghidra/FINAL_unp.exe', '/home/claude/work/ghidra/out/FINAL.functions.txt')
d = json.load(open('/home/claude/work/scripts/dsmap.json'))
pairs = {int(f, 16): {int(g, 16) for g in c} for f, c in d['pairs'].items()}
for g, f in d['functions']:
    if g not in gf or f not in ff: continue
    gb, gs = gf[g]; fb, fs = ff[f]
    gins = list(md.disasm(gi[gb:gb + gs], gb)); fins = list(md.disasm(fi[fb:fb + fs], fb))
    out = []
    for a, b in zip(fins, gins):
        na = [int(x, 16) if x.startswith('0x') else int(x) for x in re.findall(r'0x[0-9a-f]+|\b\d+\b', a.op_str)]
        nb = [int(x, 16) if x.startswith('0x') else int(x) for x in re.findall(r'0x[0-9a-f]+|\b\d+\b', b.op_str)]
        if a.mnemonic in ('call', 'jmp', 'lcall', 'ljmp') or a.mnemonic.startswith('j') or a.mnemonic.startswith('loop'):
            continue
        for x, y in zip(na, nb):
            if x == y: continue
            if (x & 0xFFFF) in pairs and (y & 0xFFFF) in pairs[x & 0xFFFF]: continue
            # negative displacement forms
            if ((-x) & 0xFFFF) in pairs and ((-y) & 0xFFFF) in pairs[(-x) & 0xFFFF]: continue
            out.append('  F %05x %-6s %-28s | G %05x %s %s' % (a.address, a.mnemonic, a.op_str, b.address, b.mnemonic, b.op_str))
    if out:
        print('%s = %s' % (g, f)); print('\n'.join(out))
