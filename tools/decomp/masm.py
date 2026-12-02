"""MASM 5.10 text for 8086 instructions, written so MASM gives back the same bytes, with names for
code, data and segments where the program has them."""
from capstone import x86 as X

from . import x86

SEGPREFIX = {0x26: 'es', 0x2E: 'cs', 0x36: 'ss', 0x3E: 'ds'}
STRING_OPS = ('movs', 'cmps', 'lods', 'stos', 'scas', 'ins', 'outs')


def num(v):
    """A number as MASM reads it: decimal below 10, else hex with a leading digit."""
    if v < 10:
        return str(v)
    h = '%X' % v
    return ('0' + h if h[0] in 'ABCDEF' else h) + 'h'


def db(bs):
    return 'db      ' + ', '.join(num(b) for b in bs)


def size_ptr(n):
    return {1: 'byte ptr ', 2: 'word ptr ', 4: 'dword ptr '}.get(n, '')


class Context:
    """What the renderer asks the program about. Every method may return None (then numbers)."""
    def code_label(self, a):            # a near branch/call destination (image offset) -> name
        return None

    def data_ref(self, ds, kind):       # a DS offset used as an address -> 'name' or 'name+2'
        return None

    def far_label(self, frame, off):    # a far call/jump destination -> name
        return None

    def seg_name(self, frame):          # a relocated segment value -> 'DGROUP', 'MPS_TEXT'
        return None

    def reloc_at(self, a):              # image offset of a segment word that LINK relocates?
        return False

    def table_label(self, a):           # an image offset of a switch table in this code segment
        return None


def render(ins, ctx, base):
    """MASM text for one instruction, or None when only db reproduces it. base: the image offset of
    the code segment's frame (for cs: offsets of switch tables)."""
    b = bytes(ins.bytes)
    m = ins.mnemonic
    prefixes = b[:leading_prefixes(b)]
    seg_prefix = next((SEGPREFIX[p] for p in prefixes if p in SEGPREFIX), None)
    reloc = [k for k in range(len(b)) if ctx.reloc_at(ins.address + k)]
    # opcodes MASM spells its own way
    op0 = b[len(prefixes)] if len(prefixes) < len(b) else None
    if op0 == 0x98 and len(b) == 1:
        return 'cbw'
    if op0 == 0x99 and len(b) == 1:
        return 'cwd'
    if m == 'xlatb':
        return 'xlat'
    if m == 'int3':
        return 'int     3'
    if any(m.startswith(s) for s in STRING_OPS) or m.startswith(('rep ', 'repne ')):
        if seg_prefix:
            return None
        parts = m.split()
        return ' '.join(parts)
    if m == 'lcall' or m == 'ljmp':
        if op0 in (0x9A, 0xEA):
            if len(prefixes) + 3 in reloc:
                frame = ins.operands[0].imm & 0xFFFF
                off = ins.operands[1].imm & 0xFFFF
                name = ctx.far_label(frame, off)
                if name:
                    return '%s    far ptr %s' % ('call' if op0 == 0x9A else 'jmp ', name)
            return None
        # FF /3, FF /5: through a far pointer in memory
        mem = mem_text(ins, ins.operands[0], ctx, base, 4, seg_prefix)
        if mem is None:
            return None
        return '%s    %s' % ('call' if m == 'lcall' else 'jmp ', mem)
    if m in ('retf',):
        return 'retf' + ('    %s' % num(ins.operands[0].imm & 0xFFFF) if ins.operands else '')
    if reloc and not (op0 and 0xB8 <= op0 <= 0xBF):
        return None
    # near branches
    t = x86.target(ins)
    if t is not None:
        name = ctx.code_label(t)
        if name is None:
            return None
        if m == 'jmp':
            if op0 == 0xEB:
                return 'jmp     short %s' % name
            # E9: MASM shortens a jump that reaches; only db keeps E9 then
            disp = t - (ins.address + 2)
            if -128 <= disp <= 127:
                return None
            return 'jmp     %s' % name
        if m == 'call':
            return 'call    %s' % name
        return '%-7s %s' % (m, name)
    if m in ('call', 'jmp') and ins.operands and ins.operands[0].type == X.X86_OP_MEM:
        op = ins.operands[0]
        if m == 'jmp' and seg_prefix == 'cs' and op.mem.base == X.X86_REG_BX and not op.mem.index:
            tab = ctx.table_label(base + (op.mem.disp & 0xFFFF))
            if tab:
                return 'jmp     word ptr cs:%s[bx]' % tab
        mem = mem_text(ins, op, ctx, base, op.size, seg_prefix)
        return None if mem is None else '%-7s %s' % (m, mem)
    # everything else: operands one by one
    ops = []
    modrm = modrm_of(b, len(prefixes))
    if m == 'xchg' and op0 == 0x87 and modrm is not None and modrm >> 6 == 3:
        rr = [ins.reg_name(o.reg) for o in ins.operands]
        return 'xchg    %s, %s' % (rr[1], rr[0])
    for k, o in enumerate(ins.operands):
        if o.type == X.X86_OP_REG:
            ops.append(ins.reg_name(o.reg))
        elif o.type == X.X86_OP_IMM:
            v = o.imm
            width = o.size or 2
            if reloc and op0 and 0xB8 <= op0 <= 0xBF:
                frame = v & 0xFFFF
                name = ctx.seg_name(frame)
                if name is None:
                    return None
                ops.append(name)
                continue
            if m in ('in', 'out', 'int', 'ret', 'retf', 'enter'):
                ops.append(num(v & 0xFFFF))
                continue
            width = imm_width(ins, k)
            v &= (1 << (8 * width)) - 1
            if op0 and 0xB8 <= op0 <= 0xBF:
                ref = ctx.data_ref(v, 'imm')
                if ref:
                    ops.append('offset DGROUP:%s' % ref)
                    continue
            ops.append(num(v))
        elif o.type == X.X86_OP_MEM:
            size = o.size
            if m in ('les', 'lds'):
                size = 4
            t = mem_text(ins, o, ctx, base, size, seg_prefix)
            if t is None:
                return None
            ops.append(t)
    mnem = m
    return ('%-7s %s' % (mnem, ', '.join(ops))).rstrip()


def leading_prefixes(b):
    """How many prefix bytes (segment, LOCK, REP) the instruction starts with."""
    k = 0
    while k < len(b) - 1 and (b[k] in SEGPREFIX or b[k] in (0xF0, 0xF2, 0xF3)):
        k += 1
    return k


def modrm_of(b, p):
    """The ModRM byte of an instruction whose opcode is at b[p] (one-byte opcodes), or None."""
    if p >= len(b):
        return None
    op = b[p]
    one = {0x00, 0x01, 0x02, 0x03, 0x08, 0x09, 0x0A, 0x0B, 0x10, 0x11, 0x12, 0x13, 0x18, 0x19, 0x1A, 0x1B,
           0x20, 0x21, 0x22, 0x23, 0x28, 0x29, 0x2A, 0x2B, 0x30, 0x31, 0x32, 0x33, 0x38, 0x39, 0x3A, 0x3B,
           0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E, 0x8F,
           0xC4, 0xC5, 0xC6, 0xC7, 0xD0, 0xD1, 0xD2, 0xD3, 0xF6, 0xF7, 0xFE, 0xFF}
    return b[p + 1] if op in one and p + 1 < len(b) else None


def imm_width(ins, k):
    """The width the immediate stands for (bytes): 1 for byte operations, else 2."""
    for o in ins.operands:
        if o.type in (X.X86_OP_REG,):
            return 1 if ins.reg_name(o.reg) in ('al', 'ah', 'bl', 'bh', 'cl', 'ch', 'dl', 'dh') else 2
        if o.type == X.X86_OP_MEM:
            return o.size
    return 2


def mem_text(ins, o, ctx, base, size, seg_prefix):
    """A memory operand, with the data's name for DS addresses."""
    mem = o.mem
    regs = [ins.reg_name(r) for r in (mem.base, mem.index) if r]
    disp = mem.disp
    seg = ins.reg_name(mem.segment) if mem.segment else None
    if seg and seg != seg_prefix:
        seg = None                                 # capstone's es:[di] of string ops
    b = bytes(ins.bytes)
    modrm = modrm_of(b, leading_prefixes(b))
    mod = modrm >> 6 if modrm is not None else None
    if not regs:
        # a direct address: always 16 bits
        if seg in (None, 'ds'):
            ref = ctx.data_ref(disp & 0xFFFF, 'mem')
            if ref:
                return '%s%s%s' % (size_ptr(size), 'ds:' if seg == 'ds' else '', ref)
            if seg == 'ds':
                return None                        # MASM would drop the redundant ds:
            return '%sds:[%s]' % (size_ptr(size), num(disp & 0xFFFF))
        return '%s%s:[%s]' % (size_ptr(size), seg, num(disp & 0xFFFF))
    if seg == 'ds' and 'bp' not in regs or seg == 'ss' and 'bp' in regs:
        return None                                # an override MASM leaves out
    inner = '+'.join(regs)
    if mod == 2:
        # a 16-bit displacement: MASM picks 8 bits when it fits, unless it is a name
        d = disp & 0xFFFF
        if 'bp' not in regs and seg in (None, 'ds'):
            ref = ctx.data_ref(d, 'disp')
            if ref:
                name, _, off = ref.partition('+')
                return '%s%s[%s%s]' % (size_ptr(size), name, inner, '+' + off if off else '')
        if -128 <= disp <= 127:
            return None
        text = '[%s%s%s]' % (inner, '-' if disp < 0 else '+', num(abs(disp)))
    elif mod == 1:
        if disp == 0 and inner not in ('bp',):
            return None                            # [bx+0]: MASM writes [bx]
        text = '[%s%s%s]' % (inner, '-' if disp < 0 else '+', num(abs(disp))) if disp else '[%s+0]' % inner
    else:
        text = '[%s]' % inner
    return '%s%s%s' % (size_ptr(size), seg + ':' if seg else '', text)
