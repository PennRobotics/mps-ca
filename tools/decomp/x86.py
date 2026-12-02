"""8086 code as Microsoft C 5.1 and MASM 5.10 left it: instructions, functions by recursive descent
(with MSC's switch tables) and their extents."""
import struct

import capstone
from capstone import x86 as X

_md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_16)
_md.detail = True

ENDS = {'ret', 'retf', 'iret', 'ljmp'}
JCC = {'jo', 'jno', 'jb', 'jae', 'je', 'jne', 'jbe', 'ja', 'js', 'jns', 'jp', 'jnp', 'jl', 'jge', 'jle', 'jg',
       'jcxz', 'loop', 'loope', 'loopne'}


def insn(img, a):
    """The instruction at image offset a (capstone, addresses = image offsets), or None."""
    return next(_md.disasm(img[a:a + 16], a), None)


def target(ins):
    """A near branch's destination (image offset), or None."""
    if ins.mnemonic in JCC or (ins.mnemonic in ('jmp', 'call') and ins.bytes[0] in (0xE8, 0xE9, 0xEB)) \
            or ins.mnemonic in JCC:
        return ins.operands[0].imm & 0xFFFFF
    return None


class Function:
    def __init__(self, entry):
        self.entry = entry
        self.code = {}            # image offset -> instruction
        self.tables = {}          # image offset of a switch table -> [image offsets of the cases]
        self.calls = set()        # near call destinations (image offsets)
        self.end = entry

    def span(self):
        return self.entry, self.end


def switch_table(img, base, f, a, ins):
    """MSC's switch: cmp ax,N / ja default / add ax,ax / xchg ax,bx / jmp cs:[bx+T] (T a _TEXT
    offset). Returns (table image offset, count) or None."""
    if ins.bytes[:2] != b'\x2e\xff' or len(ins.operands) != 1:
        return None
    op = ins.operands[0]
    if op.type != X.X86_OP_MEM or op.mem.base != X.X86_REG_BX or op.mem.index:
        return None
    t = base + (op.mem.disp & 0xFFFF)
    prev = sorted((x for x in f.code if x < a), reverse=True)[:8]
    for b in prev:
        p = f.code[b]
        if p.mnemonic == 'cmp' and p.operands[1].type == X.X86_OP_IMM:
            return t, (p.operands[1].imm & 0xFFFF) + 1
    return t, None


def descend(img, base, entry, limit, noreturn=()):
    """A function from its entry: every instruction reachable by near branches (calls are not
    followed into), switch tables included. base: the image offset of the segment's frame (for
    switch tables); limit: (lo, hi) the code may not leave."""
    f = Function(entry)
    work = [entry]
    lo, hi = limit
    while work:
        a = work.pop()
        while lo <= a < hi and a not in f.code:
            ins = insn(img, a)
            if ins is None:
                break
            f.code[a] = ins
            m = ins.mnemonic
            t = target(ins)
            if m == 'call':
                if t is not None:
                    f.calls.add(t)
                    if t in noreturn:
                        break
            elif m in ENDS:
                break
            elif m == 'jmp':
                if t is not None:
                    work.append(t)
                else:
                    sw = switch_table(img, base, f, a, ins)
                    if sw:
                        tab, n = sw
                        cases = []
                        k = 0
                        while n is None and len(cases) < 256 or n is not None and k < n:
                            c = base + struct.unpack_from('<H', img, tab + 2 * k)[0]
                            if not lo <= c < hi:
                                break
                            cases.append(c)
                            k += 1
                        f.tables[tab] = cases
                        work.extend(cases)
                break
            elif m in JCC:
                work.append(t)
            a += ins.size
    ends = [a + i.size for a, i in f.code.items()] + [t + 2 * len(c) for t, c in f.tables.items()]
    f.end = max(ends) if ends else entry
    return f


def functions(img, base, lo, hi, seeds):
    """Every function in [lo, hi): from the seeds (and the calls they make), then from each gap
    between them that is more than the 0x90 MSC pads a module's odd-length _TEXT with.
    Returns ({entry: Function}, [pad offsets])."""
    funcs = {}
    todo = sorted(set(s for s in seeds if lo <= s < hi))
    while True:
        while todo:
            e = todo.pop()
            if e in funcs:
                continue
            f = descend(img, base, e, (lo, hi))
            funcs[e] = f
            todo.extend(c for c in f.calls if lo <= c < hi and c not in funcs)
        # gaps
        entries = sorted(funcs)
        new, pads, pos = [], [], lo
        for e in entries + [hi]:
            if e > pos:
                g = pos
                if img[g] == 0x90 and g & 1 and (g + 1 == e or g + 1 < e):
                    pads.append(g)
                    g += 1
                if g < e:
                    new.append(g)
            if e < hi:
                pos = max(pos, funcs[e].end)
        if not new:
            return funcs, pads
        todo = new
