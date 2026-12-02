# rngaudit.py: every random-number call in the six programs and in the port, with its range.
# The originals: each call of random(n) (FINAL's 1100:C169, n * rand() >> 15, and its copies, found by
# their code) and of rand() itself, by the function it is in (whole functions: recursive descent from
# Ghidra's entry points, switch tables followed) and n as the code pushes it. The port: each
# f_c169_random(n) and msc_rand() call, by function. Lined up by hand (tools/re/README.md); the result
# is in docs/NOTES.md ("Random numbers").
import struct, re, sys, os, collections, subprocess
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
md = Cs(CS_ARCH_X86, CS_MODE_16)
SEG = {'GAME': 0xf70, 'CODE': 0xb40, 'BUG': 0xe80, 'CHASE': 0xdf0, 'TAC': 0xe80, 'FINAL': 0x1000}
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
def load(p):
    d = open('/home/claude/work/ghidra/%s_unp.exe' % p, 'rb').read()
    img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
    fns = {}
    for line in open('/home/claude/work/ghidra/out/%s.functions.txt' % p):
        a, name, size = line.split('\t')[:3]
        seg, off = (int(x, 16) for x in a.split(':'))
        fns[name] = (seg - 0x1000) * 16 + off - SEG[p]
    return img, fns
def descent(img, seg, start):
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
                    n = None
                    for b in sorted((x for x in seen if x < a), reverse=True)[:8]:
                        mm = re.match(r'cmp (ax|bx), (0x[0-9a-f]+|\d+)$', '%s %s' % (seen[b].mnemonic, seen[b].op_str))
                        if mm: n = int(mm.group(2), 0) + 1; break
                    todo += [struct.unpack_from('<H', img, seg + T + 2 * k)[0] for k in range(n or 0)]
                    break
                if op.startswith('0x'): a = int(op, 16); continue
                break
            if (m.startswith('j') or m.startswith('loop')) and op.startswith('0x'): todo.append(int(op, 16))
            a += ins.size
    return [seen[k] for k in sorted(seen)]
SHAPE = ['push bp', 'mov bp, sp', 'mov ax, word ptr [bp + 4]', 'cdq', 'push dx', 'push ax', 'call', 'cdq', 'push dx',
         'push ax', 'call', 'mov cl, 0xf', 'call', 'pop bp', 'ret']
def originals(prog):
    img, fns = load(prog); seg = SEG[prog]
    rnd = rand = None
    for name, off in fns.items():
        ins = list(md.disasm(img[seg + off: seg + off + 40], off))[:15]
        if ['call' if i.mnemonic == 'call' else ('%s %s' % (i.mnemonic, i.op_str)).strip() for i in ins] == SHAPE:
            rnd, rand = off, int(ins[6].op_str, 16) & 0xffff
    calls, seen = collections.defaultdict(list), set()
    for name, off in sorted(fns.items(), key=lambda kv: kv[1]):
        if off == rnd: continue
        ins = descent(img, seg, off)
        for k, i in enumerate(ins):
            if i.mnemonic != 'call' or not i.op_str.startswith('0x') or i.address in seen: continue
            t = int(i.op_str, 16) & 0xffff
            if t not in (rnd, rand): continue
            seen.add(i.address)
            if t == rand: calls[name].append('rand()'); continue
            p = ['%s %s' % (j.mnemonic, j.op_str) for j in ins[max(0, k - 4):k]]
            if len(p) >= 2 and p[-1] == 'push ax' and re.match(r'mov ax, (0x[0-9a-f]+|\d+)$', p[-2]):
                calls[name].append(str(int(p[-2].split(', ')[1], 0)))
            elif p and p[-1].startswith('push word ptr ['): calls[name].append(p[-1][len('push word ptr '):])
            else: calls[name].append('(' + '; '.join(p[-3:-1]) + ')')
    return rnd, rand, calls
def port():
    sys.argv = [sys.argv[0]]
    mc = {'__file__': os.path.join(ROOT, 'tests', 'static', 'mapcheck.py')}
    exec(compile(open(mc['__file__']).read().replace('sys.exit(main())', ''), 'mapcheck.py', 'exec'), mc)
    res = {}
    for path in mc['cfiles']():
        rel = os.path.relpath(path, ROOT)
        for (name, static), bodies in mc['functions'](mc['preprocess'](path)).items():
            args = []
            for b in bodies:
                for m in re.finditer(r'\b(f_c169_random|msc_rand)\s*\(', b):
                    i, depth = m.end(), 1
                    while depth: depth += {'(': 1, ')': -1}.get(b[i], 0); i += 1
                    a = re.sub(r'\s+', ' ', b[m.end():i - 1]).strip()
                    try: a = str(int(a, 0))
                    except ValueError: pass
                    args.append(a if m.group(1) == 'f_c169_random' else 'rand()')
            if args: res['%s %s' % (rel.split('/')[2], name)] = args
    return res
if __name__ == '__main__':
    for prog in ('FINAL', 'GAME', 'TAC', 'BUG', 'CHASE', 'CODE'):
        rnd, rand, calls = originals(prog)
        print('== %s: random(n) %04X, rand() %04X; %d calls in %d functions' % (prog, rnd, rand, sum(map(len, calls.values())), len(calls)))
        for f, a in sorted(calls.items()): print('  %-18s %s' % (f, ', '.join(a)))
    print('== the port')
    for f, a in sorted(port().items()): print('  %-34s %s' % (f, ', '.join(a)))
