# rawcmp2.py PROG off OTHER off nbytes: instruction-shape diff between two programs' code
import struct, re, difflib, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
SEG = {'GAME': 0xf70, 'CODE': 0xb40, 'BUG': 0xe80, 'CHASE': 0xdf0, 'FINAL': 0x1000}
def img(p):
    d=open('/home/claude/work/ghidra/%s_unp.exe'%p,'rb').read(); return d[struct.unpack_from('<H',d,8)[0]*16:]
a, ao, b, bo, n = sys.argv[1], int(sys.argv[2],16), sys.argv[3], int(sys.argv[4],16), int(sys.argv[5],0)
def dis(p, off):
    im = img(p); base = SEG[p] + off
    return [(re.sub(r'[-+] 0x[0-9a-f]+', '+ N', re.sub(r'(?<![-+] )0x[0-9a-f]+', 'N', '%s %s' % (i.mnemonic, i.op_str))) if i.mnemonic not in ('call',) else '%s %s' % (i.mnemonic, 'X'),
             '%04x: %s %s' % (i.address, i.mnemonic, i.op_str)) for i in md.disasm(im[base:base + n], base - SEG[p])]
x, y = dis(a, ao), dis(b, bo)
sm = difflib.SequenceMatcher(None, [t[0] for t in x], [t[0] for t in y], autojunk=False)
for tag, i1, i2, j1, j2 in sm.get_opcodes():
    if tag == 'equal': continue
    print('---', tag)
    for t in x[i1:i2]: print('  %s %s' % (a[0], t[1]))
    for t in y[j1:j2]: print('  %s %s' % (b[0], t[1]))
