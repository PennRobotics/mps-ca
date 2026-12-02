# rawcmp.py PROG prog_off FINAL_off nbytes: compare instruction shapes over a byte range
import struct, re, difflib, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
def img(p):
    d=open(p,'rb').read(); return d[struct.unpack_from('<H',d,8)[0]*16:]
prog=sys.argv[1]; po=int(sys.argv[2],16); fo=int(sys.argv[3],16); n=int(sys.argv[4],0)
seg={'GAME':0xf70,'CODE':0xb40,'BUG':0xe80,'CHASE':0xdf0}[prog]
ci=img('/home/claude/work/ghidra/%s_unp.exe'%prog); fi=img('/home/claude/work/ghidra/FINAL_unp.exe')
def dis(im, base, n, seg0):
    return [(re.sub(r'0x[0-9a-f]+','N','%s %s'%(i.mnemonic,i.op_str)), '%04x: %s %s'%(i.address,i.mnemonic,i.op_str)) for i in md.disasm(im[base:base+n], base-seg0)]
c=dis(ci, seg+po, n, seg)
f=dis(fi, 0x1000+fo, n, 0x1000)
sm=difflib.SequenceMatcher(None,[x[0] for x in c],[x[0] for x in f],autojunk=False)
for tag,i1,i2,j1,j2 in sm.get_opcodes():
    if tag=='equal': continue
    print('---',tag)
    for x in c[i1:i2]: print('  C',x[1])
    for x in f[j1:j2]: print('  F',x[1])
