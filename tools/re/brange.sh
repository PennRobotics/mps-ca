#!/bin/bash
# brange.sh START END [PROG]: raw disassembly of a code range (segment offsets)
python3 - "$@" <<'PY'
import struct, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md=Cs(CS_ARCH_X86, CS_MODE_16)
prog = sys.argv[3] if len(sys.argv) > 3 else 'BUG'
seg={'BUG':0xe80,'GAME':0xf70,'CODE':0xb40,'CHASE':0xdf0,'FINAL':0x1000}[prog]
d=open('/home/claude/work/ghidra/%s_unp.exe' % prog,'rb').read()
img=d[struct.unpack_from('<H',d,8)[0]*16:]
a,b=int(sys.argv[1],16),int(sys.argv[2],16)
out=[]
for i in md.disasm(img[seg+a:seg+b], a):
    out.append('%04x: %s %s' % (i.address, i.mnemonic, i.op_str))
w=46
for k in range(0,len(out),3):
    print(''.join(x[:w].ljust(w) for x in out[k:k+3]))
PY
