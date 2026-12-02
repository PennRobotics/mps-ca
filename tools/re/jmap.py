# jmap.py PROG PAIRS_FILE OUT.c: the GAME -> PROG data map ("J map") from twin code in the two programs.
# PAIRS_FILE lines: "PROGFUN:GAMEFUN" (Ghidra names) or "pstart-pend:gstart" (code offsets, hex).
# Operands of instructions with identical shapes are paired, equal ones included (from 0x40 up);
# offsets paired with more than one are left out unless given as GAMEOFF=PROGOFF after OUT.c.
import struct, re, sys, difflib
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
SEG = {'GAME': 0xf70, 'CODE': 0xb40, 'BUG': 0xe80, 'CHASE': 0xdf0, 'TAC': 0xe80, 'FINAL': 0x1000}
def load(p):
    d = open('/home/claude/work/ghidra/%s_unp.exe' % p, 'rb').read()
    img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
    fns = {}
    for line in open('/home/claude/work/ghidra/out/%s.functions.txt' % p):
        a, name, size = line.split('\t')[:3]
        seg, off = (int(x, 16) for x in a.split(':'))
        fns[name] = ((seg - 0x1000) * 16 + off, int(size))
    return img, fns
prog, pairs_file, out = sys.argv[1:4]
# usage: jmap.py PROG PAIRS_FILE OUT.c [GAMEOFF=PROGOFF ...]
pi, pf = load(prog); gi, gf = load('GAME')
def descent(img, seg, start):
    """A function's instructions by recursive descent from its entry (code offset), switch
    tables followed: Ghidra's function sizes stop short of code after a jump table (the tail
    of GAME's FUN_3FA6, the clue function, with the rumours)."""
    seen, todo = {}, [start]
    while todo:
        a = todo.pop()
        while a not in seen:
            ins = next(md.disasm(img[seg + a: seg + a + 16], a), None)
            if ins is None: break
            seen[a] = ins
            m, op = ins.mnemonic, ins.op_str
            if m in ('ret', 'retf', 'iret'): break
            if m == 'jmp':
                t = re.match(r'word ptr cs:\[bx ([-+]) 0x([0-9a-f]+)\]', op)
                if t:
                    T = (int(t.group(2), 16) * (-1 if t.group(1) == '-' else 1)) & 0xffff
                    n = None        # MSC's switch: cmp ax, N-1; jbe ...; add ax, ax; xchg bx, ax; jmp cs:[bx+T]
                    for b in sorted((x for x in seen if x < a), reverse=True)[:8]:
                        mm = re.match(r'cmp (ax|bx), (0x[0-9a-f]+|\d+)$', '%s %s' % (seen[b].mnemonic, seen[b].op_str))
                        if mm: n = int(mm.group(2), 0) + 1; break
                    if n is None: raise SystemExit('%04x: a switch without its count' % a)
                    todo += [struct.unpack_from('<H', img, seg + T + 2 * k)[0] for k in range(n)]
                    break
                if op.startswith('0x'): a = int(op, 16); continue
                break
            if (m.startswith('j') or m.startswith('loop')) and op.startswith('0x'): todo.append(int(op, 16))
            a += ins.size
    return [seen[k] for k in sorted(seen)]
def dis(img, a, n, seg, whole=False):
    res = []
    for ins in (descent(img, seg, a - seg) if whole else md.disasm(img[a:a + n], a - seg)):
        t = '%s %s' % (ins.mnemonic, ins.op_str)
        norm = re.sub(r'0x[0-9a-f]+', 'N', re.sub(r'[-+] 0x[0-9a-f]+', '+ N', t))
        if ins.mnemonic in ('call', 'lcall') or ins.mnemonic.startswith('j') or ins.mnemonic == 'loop': norm = ins.mnemonic
        res.append((norm, t, ins))
    return res
def imms(t):
    vals = []
    for m in re.finditer(r'([-+]) 0x([0-9a-f]+)|(?<![-+] )0x([0-9a-f]+)', t):
        v = int(m.group(2), 16) * (-1 if m.group(1) == '-' else 1) if m.group(2) else int(m.group(3), 16)
        vals.append(v & 0xffff)
    return vals
jm = {}
for line in open(pairs_file):
    line = line.split('#')[0].strip()
    if not line: continue
    whole = line.startswith(('FUN_', 'thunk_FUN_'))
    if whole:
        a, b = line.split(':')
        (pa, pn), (ga, gn) = pf[a], gf[b]
    else:
        r, g = line.split(':'); s, e = (int(x, 16) for x in r.split('-'))
        pa, pn, ga = SEG[prog] + s, e - s, SEG['GAME'] + int(g, 16); gn = pn
    x, y = dis(pi, pa, pn, SEG[prog], whole), dis(gi, ga, gn, SEG['GAME'], whole)
    sm = difflib.SequenceMatcher(None, [t[0] for t in x], [t[0] for t in y], autojunk=False)
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag != 'equal': continue
        for p, g in zip(x[i1:i2], y[j1:j2]):
            if p[0] in ('call', 'lcall') or p[0].startswith('j') or p[0] == 'loop': continue
            vp, vg = imms(p[1]), imms(g[1])
            if len(vp) != len(vg): continue
            for a, b in zip(vp, vg):
                if b >= 0x40: jm.setdefault(b, {}).setdefault(a, 0); jm[b][a] += 1
conf = {g: c for g, c in jm.items() if len(c) > 1}
for g, c in sorted(conf.items()): print('conflict GAME %04x -> %s' % (g, {('%04x' % k): v for k, v in c.items()}))
m = {g: next(iter(c)) for g, c in jm.items() if len(c) == 1}      # conflicts are left out
for g, a in [x.split('=') for x in sys.argv[4:]]: m[int(g, 16)] = int(a, 16)   # GAMEOFF=PROGOFF by hand
with open(out, 'w') as f:
    f.write('/* GAME.EXE -> %s.EXE data offsets for the GAME code %s shares (the J() map, see\n' % (prog, prog))
    f.write(' * prog.h). Generated by tools/re/jmap.py from twin code in the two programs. */\n')
    f.write('#include "%s_int.h"\n\n' % prog.lower())
    f.write('const CaDsMapEntry %s_gmap[] = {\n' % prog.lower())
    items = sorted(m.items())
    for k in range(0, len(items), 4):
        f.write('    ' + ' '.join('{0x%04x, 0x%04x},' % kv for kv in items[k:k + 4]) + '\n')
    f.write('};\nconst int %s_ngmap = (int)(sizeof %s_gmap / sizeof %s_gmap[0]);\n' % ((prog.lower(),) * 3))
print('%d GAME offsets, %d conflicts' % (len(m), len(conf)))
