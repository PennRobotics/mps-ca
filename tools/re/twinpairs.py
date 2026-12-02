import struct, re, sys, difflib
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
# twinpairs.py [PROG [OTHER]] PROGFUN:OTHERFUN ...: address pairs (PROG -> OTHER, default
# FINAL) from twin functions
args = sys.argv[1:]
PROG = args.pop(0) if args and args[0].isupper() else 'GAME'
OTHER = args.pop(0) if args and args[0].isupper() else 'FINAL'
SEGS = {'GAME': 0xf70, 'CODE': 0xb40, 'BUG': 0xe80, 'CHASE': 0xdf0, 'TAC': 0xe80, 'FINAL': 0x1000}
SEG = SEGS[PROG]
gi, gf = load('/home/claude/work/ghidra/%s_unp.exe' % PROG, '/home/claude/work/ghidra/out/%s.functions.txt' % PROG)
fi, ff = load('/home/claude/work/ghidra/%s_unp.exe' % OTHER, '/home/claude/work/ghidra/out/%s.functions.txt' % OTHER)
def dis(img, fns, name, seg0):
    a, n = fns[name]
    out = []
    for ins in md.disasm(img[a:a+n], a - seg0):
        t = '%s %s' % (ins.mnemonic, ins.op_str)
        if ins.mnemonic in ('call', 'jmp') or ins.mnemonic.startswith('j') or ins.mnemonic == 'loop':
            nums = []          # code addresses: not data
        else:
            nums = [int(x, 16) for x in re.findall(r'0x[0-9a-f]+', t)]
            nums += [-int(x, 16) for x in re.findall(r'- 0x([0-9a-f]+)', t)]
        norm = re.sub(r'[-+] 0x[0-9a-f]+', '+ N', t)
        norm = re.sub(r'0x[0-9a-f]+', 'N', norm)
        out.append((norm, t, [x & 0xffff for x in re.findall(r'(?:(?<=- )|(?<!- ))0x[0-9a-f]+', '') ] , ins))
    return out
def imms(t):
    vals = []
    for m in re.finditer(r'(-?) ?0x([0-9a-f]+)', t):
        pass
    # displacement/immediate values with sign
    for m in re.finditer(r'([-+]) 0x([0-9a-f]+)|(?<![-+] )0x([0-9a-f]+)', t):
        if m.group(2): v = int(m.group(2), 16) * (-1 if m.group(1) == '-' else 1)
        else: v = int(m.group(3), 16)
        vals.append(v & 0xffff)
    return vals
pairs = {}
for gname, fname in [x.split(':') for x in args]:
    g = dis(gi, gf, gname, SEG); f = dis(fi, ff, fname, SEGS[OTHER])
    sm = difflib.SequenceMatcher(None, [x[0] for x in g], [x[0] for x in f], autojunk=False)
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag not in ('equal', 'replace') or (i2 - i1) != (j2 - j1): continue
        for a, b in zip(g[i1:i2], f[j1:j2]):
            if a[3].mnemonic in ('call', 'jmp') or a[3].mnemonic.startswith('j') or a[3].mnemonic == 'loop': continue
            va, vb = imms(a[1]), imms(b[1])
            if len(va) != len(vb): continue
            for x, y in zip(va, vb):
                if x != y and x >= 0x100: pairs.setdefault(x, set()).add(y)
for x in sorted(pairs):
    print('%04x -> %s' % (x, ','.join('%04x' % y for y in sorted(pairs[x]))))
