# calltwins.py PROG OTHER pfun:ofun ...: walk twin functions, pairing their call targets; report pairs and shape mismatches
import struct, re, difflib, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
SEG = {'GAME': 0xf70, 'CODE': 0xb40, 'BUG': 0xe80, 'CHASE': 0xdf0, 'TAC': 0xe80, 'FINAL': 0x1000}
def load(p):
    d=open('/home/claude/work/ghidra/%s_unp.exe'%p,'rb').read(); im=d[struct.unpack_from('<H',d,8)[0]*16:]
    fns={}
    for line in open('/home/claude/work/ghidra/out/%s.functions.txt'%p):
        a,name,size=line.split('\t')[:3]; seg,off=(int(x,16) for x in a.split(':')); fns[(seg-0x1000)*16+off]=(name,int(size))
    return im,fns
P, O = sys.argv[1], sys.argv[2]
(pi, pf), (oi, of) = load(P), load(O)
def dis(im, fns, a):
    n = fns[a][1]
    return list(md.disasm(im[a:a+n], a))
def norm(i):
    if i.mnemonic == 'call' or i.mnemonic == 'lcall': return i.mnemonic
    return re.sub(r'[-+] 0x[0-9a-f]+', '+ N', re.sub(r'(?<![-+] )0x[0-9a-f]+', 'N', '%s %s' % (i.mnemonic, i.op_str)))
todo = [tuple(int(x.split('_')[-1], 16) for x in arg.split(':')) for arg in sys.argv[3:]]
todo = [(SEG[P] + a, SEG[O] + b) for a, b in todo]
seen = set(); bad = []
while todo:
    a, b = todo.pop()
    if (a, b) in seen: continue
    seen.add((a, b))
    if a not in pf or b not in of: bad.append(('nofunc', hex(a - SEG[P]), hex(b - SEG[O]))); continue
    x, y = dis(pi, pf, a), dis(oi, of, b)
    if [norm(i) for i in x] != [norm(i) for i in y]:
        bad.append(('shape', pf[a][0], of[b][0], len(x), len(y))); continue
    for i, j in zip(x, y):
        if i.mnemonic == 'call' and i.op_str.startswith('0x') and j.op_str.startswith('0x'):
            ta = SEG[P] + ((int(i.op_str, 16) - SEG[P]) & 0xffff); tb = SEG[O] + ((int(j.op_str, 16) - SEG[O]) & 0xffff)
            todo.append((ta, tb))
print('pairs:', len(seen))
for a, b in sorted(seen):
    print('  %s = %s' % (pf.get(a, ('?',))[0], of.get(b, ('?',))[0]))
print('problems:')
for t in bad: print('  ', t)
