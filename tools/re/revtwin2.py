# revtwin2.py PROG OTHER FUN...: best twin of PROG functions in OTHER (instruction shapes)
import struct, re, sys, difflib
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
def load(p):
    d=open('/home/claude/work/ghidra/%s_unp.exe'%p,'rb').read(); img=d[struct.unpack_from('<H',d,8)[0]*16:]
    fns={}
    for line in open('/home/claude/work/ghidra/out/%s.functions.txt'%p):
        a,name,size=line.split('\t')[:3]; seg,off=(int(x,16) for x in a.split(':')); fns[name]=((seg-0x1000)*16+off,int(size))
    return img,fns
def key(i): return i.mnemonic+' '+re.sub(r'0x[0-9a-f]+|\b\d+\b','N',i.op_str)
pi,pf=load(sys.argv[1]); oi,of=load(sys.argv[2])
oseq={n:[key(i) for i in md.disasm(oi[a:a+s],0)] for n,(a,s) in of.items()}
for name in sys.argv[3:]:
    a,s=pf[name]; q=[key(i) for i in md.disasm(pi[a:a+s],0)]
    best=sorted(((difflib.SequenceMatcher(None,q,g,autojunk=False).ratio(),n) for n,g in oseq.items() if 0.6<len(g)/max(1,len(q))<1.6),reverse=True)[:2]
    print(name, s, ['%s %.2f (%d)'%(n,r,of[n][1]) for r,n in best])
