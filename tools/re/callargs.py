#!/usr/bin/env python3
"""List the calls a GAME function makes with their pushed arguments (best effort).
usage: callargs.py FUNC_NAME|START-END [...]"""
import sys, struct, re
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
d = open('/home/claude/work/ghidra/GAME_unp.exe', 'rb').read()
img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
funcs = {}
for line in open('/home/claude/work/ghidra/out/GAME.functions.txt'):
    a, name, size = line.split('\t')[:3]
    seg, off = (int(x, 16) for x in a.split(':'))
    funcs[name] = ((seg - 0x1000) * 16 + off, int(size))
byimg = {v[0]: k for k, v in funcs.items()}
THUNK = 0x10A
DS = 0x12060
def sname(off):
    p = DS + off
    if not (0x100 <= off < 0xA000) or p >= len(img): return None
    b = img[p:p + 40].split(b'\0')[0]
    if len(b) >= 2 and all(32 <= c < 127 or c in (10, 13) for c in b): return b.decode('latin1').replace('\n', '\\n')
    return None
for arg in sys.argv[1:]:
    if arg in funcs: start, size = funcs[arg]
    else:
        lo, hi = arg.split('-'); start, size = int(lo, 16) + 0xF70, int(hi, 16) - int(lo, 16)
    base = 0xF70 if start >= 0xF70 else 0
    print('==== %s' % arg)
    pushes = []; regs = {}
    for ins in md.disasm(img[start:start + size], start - base):
        m, op = ins.mnemonic, ins.op_str
        if m == 'mov' and re.match(r'^(ax|bx|cx|dx|si|di), ', op):
            r, v = op.split(', ', 1); regs[r] = v
        elif m in ('sub', 'xor') and re.match(r'^(\w\w), \1$', op): regs[op[:2]] = '0'
        elif m == 'inc' and op in regs: regs[op] = regs[op] + '+1'
        elif m == 'add' and re.match(r'^(ax|bx|cx|dx|si|di), ', op) and op[:2] in regs:
            regs[op[:2]] = '(%s+%s)' % (regs[op[:2]], op.split(', ', 1)[1])
        elif m == 'imul' and op.startswith('word ptr'): regs['ax'] = '(%s*%s)' % (regs.get('ax', 'ax'), op[9:])
        elif m == 'push':
            v = regs.get(op, op) if re.match(r'^\w\w$', op) else op
            pushes.append(v)
        elif m in ('call', 'lcall'):
            t = op.split(', ')[-1]
            try: tv = int(t, 16)
            except ValueError: tv = None
            name = t
            if m == 'call' and tv is not None:
                name = byimg.get((tv & 0xFFFF) + base, '?%05x' % ((tv & 0xFFFF) + base))
            elif m == 'lcall' and tv is not None:
                k, r = divmod(tv - THUNK, 7)
                name = ('GFX#%d' % k if k <= 50 else 'SLOT%d' % k) if r == 2 else byimg.get(tv, 'far %x' % tv)
            args = list(reversed(pushes))
            def fmt(x):
                try:
                    v = int(x, 16) if x.startswith('0x') else int(x)
                    s = sname(v)
                    return '%s"%s"' % (x, s[:24]) if s else x
                except ValueError: return x
            print('%04x: %s(%s)' % (ins.address, name, ', '.join(fmt(x) for x in args)))
            pushes = []; regs = {}
        elif m == 'add' and op.startswith('sp,'): pushes = []
        elif m in ('ret', 'retf'): pushes = []
        if m.startswith('j') or m == 'loop': regs = {}
