# compare FINAL range with PROGRAM range instruction by instruction; report differences not explained by the DS map
# usage: rangediff.py PROG FINAL_imgoff PROG_imgoff LEN
import struct, re, json, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
def img(p):
    d = open(p, 'rb').read(); return d[struct.unpack_from('<H', d, 8)[0] * 16:]
prog = sys.argv[1]
gi = img('/home/claude/work/ghidra/%s_unp.exe' % prog); fi = img('/home/claude/work/ghidra/FINAL_unp.exe')
fa, ga, n = (int(x, 16) for x in sys.argv[2:5])
d = json.load(open('/home/claude/work/scripts/dsmap.json'))
pairs = {int(f, 16): {int(g, 16) for g in c} for f, c in d['pairs'].items()}
fins = list(md.disasm(fi[fa:fa + n], fa)); gins = list(md.disasm(gi[ga:ga + n], ga))
def key(i): return i.mnemonic + ' ' + re.sub(r'0x[0-9a-f]+|\b\d+\b', 'N', i.op_str)
bad = 0
for a, b in zip(fins, gins):
    if key(a) != key(b):
        print('SHAPE F %05x %s %s | G %05x %s %s' % (a.address, a.mnemonic, a.op_str, b.address, b.mnemonic, b.op_str)); bad += 1; continue
    if a.mnemonic in ('call', 'jmp', 'lcall', 'ljmp') or a.mnemonic.startswith('j') or a.mnemonic.startswith('loop'): continue
    na = [int(x, 0) for x in re.findall(r'0x[0-9a-f]+|\b\d+\b', a.op_str)]
    nb = [int(x, 0) for x in re.findall(r'0x[0-9a-f]+|\b\d+\b', b.op_str)]
    for x, y in zip(na, nb):
        if x == y: continue
        if (x & 0xFFFF) in pairs and (y & 0xFFFF) in pairs[x & 0xFFFF]: continue
        if ((-x) & 0xFFFF) in pairs and ((-y) & 0xFFFF) in pairs[(-x) & 0xFFFF]: continue
        print('VALUE F %05x %s %s | G %05x %s %s' % (a.address, a.mnemonic, a.op_str, b.address, b.mnemonic, b.op_str)); bad += 1
print('%d/%d instructions, %d differences' % (len(fins), len(gins), bad))
