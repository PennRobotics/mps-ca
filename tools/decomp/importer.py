"""Write dos/<PROG>/: MASM sources that rebuild the program byte for byte, one file per function.

    python3 tools/decomp/importer.py CODE GAMEDIR [--force]

Run once per program; the files are then yours to edit (refuses to overwrite without --force).
MPS.ASM is the MicroProse segment, DATA.ASM the game's share of DGROUP, F<offset>.ASM a function of
_TEXT (offset = _TEXT:offset, as in the port and in DOSBox's debugger: CS = the PSP + 0x10 + frame).
Everything else comes from Microsoft C 5.1's SLIBCR and LIBH, which the original used unchanged."""
import csv
import os
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from decomp import layout, masm, mz, omf, x86          # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
TABLE = os.path.join(ROOT, 'docs', 'memory', 'memory_map.csv')

# Port names: functions of the program itself (src/game/<prog>/), and FINAL's library functions
# (f_<FINAL offset>_...), matched by their code.
FINAL_TEXT = 0x1000


def libs(msc):
    out = []
    for n in ('SLIBCR.LIB', 'LIBH.LIB'):
        out += omf.library(open(os.path.join(msc, 'LIB', n), 'rb').read())
    return out


def port_names(prog):
    """{_TEXT offset: name} from the port's c_<offset>_<what> functions of this program."""
    out = {}
    d = os.path.join(ROOT, 'src', 'game', prog.lower())
    for n in os.listdir(d) if os.path.isdir(d) else []:
        if n.endswith('.c'):
            for off, what in re.findall(r'\bc_([0-9a-f]{4})_(\w+)\s*\(', open(os.path.join(d, n)).read()):
                out[int(off, 16)] = 'c_%s_%s' % (off, what)
    return out


def final_twins(gamedir, funcs, img, base, lo, hi):
    """{entry: name} for functions whose code is FINAL's: the port's f_<FINAL offset>_<what>, or
    f_<FINAL offset> for ones the port has no name for."""
    try:
        fin = mz.Exe(open(os.path.join(gamedir, 'FINAL.EXE'), 'rb').read())
    except OSError:
        return {}
    src = subprocess.run(['grep', '-rhoE', r'\bf_[0-9a-f]{4}_[a-z0-9_]+', os.path.join(ROOT, 'src')],
                         capture_output=True, text=True).stdout
    named = {int(a, 16): 'f_%s_%s' % (a, w) for a, w in re.findall(r'\bf_([0-9a-f]{4})_([a-z0-9_]+)', src)}

    def sig(i, b, e, l, h):
        f = x86.descend(i, b, e, (l, h))
        return tuple((f.code[a].mnemonic, f.code[a].size) for a in sorted(f.code))

    ffuncs, _ = x86.functions(fin.image, FINAL_TEXT, FINAL_TEXT + 0x1A, fin.cs * 16 + fin.ip, [FINAL_TEXT + 0x1A])
    by_sig = {}
    for e in sorted(ffuncs):
        by_sig.setdefault(sig(fin.image, FINAL_TEXT, e, FINAL_TEXT, fin.dgroup), []).append(e - FINAL_TEXT)
    out, used = {}, set()
    for e in sorted(funcs):
        s = sig(img, base, e, lo, hi)
        if len(s) < 3:
            continue                                  # a lone ret matches anything
        cands = [c for c in by_sig.get(s, []) if c not in used]
        if cands:
            c = next((c for c in cands if c in named), cands[0])
            used.add(c)
            out[e] = named.get(c, 'f_%04x' % c)
    return out


def mgr_names():
    """{slot: name} for the MicroProse driver functions (src/gfx/mgraphic.h)."""
    t = open(os.path.join(ROOT, 'src', 'gfx', 'mgraphic.h')).read()
    return {int(n): 'mgr_%s_%s' % (n, w) for n, w in re.findall(r'\bmgr_(\d+)_(\w+)', t)}


# ------------------------------------------------------------------------------------- data
class Row:
    def __init__(self, r):
        self.ds = int(r['ds_offset'], 16)
        self.length = int(r['length'])
        self.kind = r['kind']
        self.name = r['name']
        self.ctype = r['type']
        self.desc = r['description']
        self.seg = r['segment']
        self.sharing = r['sharing']


def table_rows(prog):
    if not os.path.exists(TABLE):
        return []
    return sorted((Row(r) for r in csv.DictReader(open(TABLE, encoding='utf-8')) if r['program'] == prog),
                  key=lambda r: r.ds)


C_KEYWORDS = {'int', 'char', 'long', 'short', 'float', 'double', 'void', 'if', 'else', 'for', 'while', 'do',
              'switch', 'case', 'default', 'break', 'continue', 'return', 'goto', 'struct', 'union', 'enum',
              'typedef', 'static', 'extern', 'const', 'volatile', 'register', 'auto', 'signed', 'unsigned',
              'sizeof', 'far', 'near', 'huge', 'cdecl', 'pascal', 'interrupt', 'fortran'}
MASM_RESERVED = {'length', 'size', 'type', 'offset', 'seg', 'mask', 'width', 'this', 'short', 'ptr', 'byte',
                 'word', 'dword', 'name', 'page', 'title', 'end', 'org', 'label', 'proc', 'endp', 'group',
                 'segment', 'ends', 'assume', 'public', 'extrn', 'comm', 'include', 'db', 'dw', 'dd', 'dup',
                 'equ', 'high', 'low', 'mod', 'shl', 'shr', 'and', 'or', 'not', 'xor', 'eq', 'ne', 'lt',
                 'gt', 'le', 'ge', 'far', 'near', 'at', 'stack', 'common', 'memory', 'para', 'out', 'in',
                 'cmp', 'str', 'loop', 'stosb', 'count', 'test', 'mul', 'div', 'neg', 'inc', 'dec', 'rep'}


class Data:
    """The game's share of DGROUP, with a label wherever the code or the memory table needs one."""
    def __init__(self, L, rows, runtime_syms):
        self.L = L
        self.rows = [r for r in rows if any(lo <= r.ds < hi for lo, hi in L.data.values())]
        self.labels = {}                              # DS offset -> name
        self.types = {}                               # name -> 'word' / 'byte'
        self.runtime = runtime_syms                   # DS offset -> runtime name
        self.refs = set()
        used = set()
        for r in self.rows:
            if r.name:
                n = re.sub(r'\W', '_', r.name)
                if n.lower() in C_KEYWORDS or n.lower() in MASM_RESERVED or n in used:
                    n = 'g_%s' % n
                used.add(n)
                self.labels[r.ds] = n
                self.types[n] = 'word' if r.length == 2 or r.ctype in ('int', 'unsigned') else 'byte'

    def inside(self, ds):
        return any(lo <= ds < hi for lo, hi in self.L.data.values())

    def row_of(self, ds):
        for r in self.rows:
            if r.ds <= ds < r.ds + max(r.length, 1):
                return r
        return None

    def ref(self, ds, kind):
        """'name' or 'name+n' for a DS offset the code uses as an address; None leaves the number."""
        if ds in self.runtime:
            return self.runtime[ds]
        if not self.inside(ds):
            return None
        if kind == 'imm' and ds not in self.labels:
            r = self.row_of(ds)
            if not r or r.ds != ds or r.kind not in ('string', 'buffer', 'table', 'struct', 'variable'):
                return None
        r = self.row_of(ds)
        if r and r.ds != ds and (r.name or r.kind in ('string', 'struct', 'table', 'buffer')):
            base = self.label(r.ds, r)
            return '%s+%d' % (base, ds - r.ds)
        return self.label(ds, r)

    def label(self, ds, r=None):
        if ds not in self.labels:
            r = r or self.row_of(ds)
            pre = 's' if r is not None and r.kind == 'string' and r.ds == ds else 'g'
            self.labels[ds] = '%s_%04X' % (pre, ds)
        self.refs.add(ds)
        return self.labels[ds]


# ------------------------------------------------------------------------------------- import
class Program:
    def __init__(self, prog, gamedir, msc):
        self.prog = prog
        self.exe = mz.Exe(open(os.path.join(gamedir, prog + '.EXE'), 'rb').read(), prog)
        self.libs = libs(msc)
        L = self.L = layout.find(self.exe, self.libs)
        img = self.img = L.img
        self.funcs, self.pads = x86.functions(img, L.text, L.game[0], L.game[1], [L.game[0]])
        # names
        pn = port_names(prog)
        tw = final_twins(gamedir, self.funcs, img, L.text, *L.game)
        self.names = {}
        for e in sorted(self.funcs):
            off = e - L.text
            if e == L.game[0]:
                self.names[e] = 'main'
            elif off in pn:
                self.names[e] = pn[off]
            elif e in tw:
                self.names[e] = tw[e]
            else:
                self.names[e] = 'c_%04x' % off
        # the runtime's publics: code (image offset) and data (DS offset)
        self.rt_code, self.rt_data = {}, {}
        for pos, m in L.runtime:
            for n, (seg, off) in m.publics.items():
                if seg == '_TEXT':
                    self.rt_code[pos + off] = n
        for (mname, seg), bases in L.runtime_data.items():
            m = next(m for _, m in L.runtime if m.name == mname)
            for n, (s, off) in m.publics.items():
                if s == seg and len(bases) == 1:
                    self.rt_data[min(bases) + off] = n
        self.data = Data(L, table_rows(prog), self.rt_data)
        self.mps = MPS(self)

    # names the renderer asks for
    def func_name(self, a):
        if a in self.names:
            return '_' + self.names[a]
        if a in self.rt_code:
            return self.rt_code[a]
        return None


class FuncContext(masm.Context):
    def __init__(self, P, f):
        self.P, self.f = P, f
        self.externs_near, self.externs_far, self.externs_data = set(), set(), set()
        self.locals = set()

    def code_label(self, a):
        if a in self.f.code and a != self.f.entry:
            self.locals.add(a)
            return 'L%04X' % (a - self.P.L.text)
        n = self.P.func_name(a)
        if n and a != self.f.entry:
            self.externs_near.add(n)
        return n

    def data_ref(self, ds, kind):
        r = self.P.data.ref(ds, kind)
        if r:
            self.externs_data.add(r.split('+')[0])
            return '_' + r if not r.startswith('_') and r not in self.P.rt_data.values() else r
        return None

    def far_label(self, frame, off):
        if frame == 0:
            n = self.P.mps.label(off)
            if n:
                self.externs_far.add(n)
            return n
        return None

    def seg_name(self, frame):
        return self.P.L.frames.get(frame)

    def reloc_at(self, a):
        return a in self.P.L.relocs

    def table_label(self, a):
        return 'T%04X' % (a - self.P.L.text) if a in self.f.tables else None


def lines_for(P, ctx, f, base, start, end, comments=True):
    """The function's body: labels, instructions (db where MASM would not give the bytes back),
    switch tables. Returns (lines, [(address, size)] of the db'd instructions)."""
    img = P.img
    out, dbs = [], []
    a = start
    texts = {}
    for addr in sorted(f.code):
        texts[addr] = masm.render(f.code[addr], ctx, base)
    # second pass: labels known now (a backward branch may have named a label late)
    for addr in sorted(f.code):
        texts[addr] = masm.render(f.code[addr], ctx, base)
    while a < end:
        if a in f.tables:
            out.append('T%04X%s' % (a - P.L.text, ' label word' if True else ''))
            for c in f.tables[a]:
                out.append('        dw      %s' % ctx.code_label(c))
            a += 2 * len(f.tables[a])
            continue
        if a in f.code:
            ins = f.code[a]
            if a in ctx.locals:
                out.append('L%04X:' % (a - P.L.text))
            t = texts[a] if a not in P.force_db else None
            if t is None:
                t = db_text(P, ctx, ins)
                dbs.append((a, ins.size))
                t += '%s; %s %s' % (' ' * max(1, 40 - len(t)), ins.mnemonic, ins.op_str)
            out.append('        ' + t)
            a += ins.size
            continue
        out.append('        ' + masm.db([img[a]]) + '   ; not reached')
        a += 1
    return out, dbs


def db_text(P, ctx, ins):
    """An instruction as data, keeping what LINK must fill in or what moves: near branch and call
    displacements (dw label-$-2) and relocated segment words (dw SEGMENT)."""
    b = bytes(ins.bytes)
    a = ins.address
    parts, k = [], 0
    t = x86.target(ins)
    while k < len(b):
        if a + k in P.L.relocs:
            parts.append(('dw', ctx.seg_name(P.L.relocs[a + k]) or masm.num(P.L.relocs[a + k])))
            k += 2
        elif t is not None and b[0] in (0xE8, 0xE9) and k == 1:
            parts.append(('dw', '%s-$-2' % ctx.code_label(t)))
            k += 2
        else:
            parts.append(('db', masm.num(b[k])))
            k += 1
    out, cur = [], None
    for kind, v in parts:
        if cur and cur[0] == kind:
            cur[1].append(v)
        else:
            cur = (kind, [v])
            out.append(cur)
    return ' / '.join('%s %s' % (k, ', '.join(v)) for k, v in out).replace(' / ', '\n        ')


# ------------------------------------------------------------------------------------- MPS_TEXT
class MPS:
    """The MicroProse segment: hand-written assembly, far. Its driver jump table: slot k at
    0x010A + 7k, either 2 bytes and JMP FAR (patched at start-up; called at +2) or CALL to the
    dispatcher and 4 bytes."""
    def __init__(self, P):
        self.P = P
        L = P.L
        img = P.img
        lo, hi = L.mps
        fc = layout.far_calls(L)
        entries = set(o for fr, o in fc.values() if fr == 0)
        for a in L.relocs:
            if a < hi and img[a - 3] == 0x9A and L.relocs[a] == 0:
                entries.add(struct.unpack_from('<H', img, a - 2)[0])
        # the critical-error handler: mov dx,OFF before INT 21h AH=25h (push cs/pop ds)
        for m in re.finditer(rb'\xba(..)', img[lo:hi], re.S):
            o = struct.unpack_from('<H', m.group(1))[0]
            if lo < o < hi and img[m.end():m.end() + 6].find(b'\xcd\x21') >= 0:
                entries.add(o)
        self.slots = {}
        names = mgr_names()
        base = 0x010A
        k = 0
        while base + 7 * k + 7 <= hi:
            e = base + 7 * k
            if img[e] == 0xE8:
                self.slots[e] = k
            elif img[e + 2] == 0xEA:
                self.slots[e + 2] = k
            elif e > 0x400 and not any(img[e:e + 7]):
                pass
            k += 1
            if k > 128:
                break
        self.slot_names = {a: '_' + names.get(k, 'mps_slot%d' % k) for a, k in self.slots.items()}
        # a slot's CALL goes to the dispatcher, which takes the 4 bytes after it and never returns
        self.noreturn = set()
        for a in self.slots:
            if img[a] == 0xE8:
                self.noreturn.add(a + 3 + struct.unpack_from('<h', img, a + 1)[0])
        self.code, self.fn = {}, {}
        self.table = (base, base + 7 * (max(self.slots.values()) + 1)) if self.slots else (base, base)
        todo = sorted(entries)
        for _ in range(32):
            while todo:
                e = todo.pop()
                if e in self.fn:
                    continue
                f = x86.descend(img, 0, e, (lo, hi), self.noreturn)
                self.fn[e] = f
                self.code.update(f.code)
                todo.extend(c for c in f.calls if lo <= c < hi and c not in self.fn)
            todo = self.unreached(L, img, lo, hi)
            if not todo:
                break
        self.entries = sorted(self.fn)

    def unreached(self, L, img, lo, hi):
        """Starts of code nothing here calls (routines other programs use, or that the C code reaches
        through the jump table): a gap holding a relocated segment word is code from its first
        non-zero byte on, if the instructions from there line up with it; a gap that starts with
        push bp/mov bp,sp or mov bx,sp is a routine."""
        cov = set()
        for a, i in self.code.items():
            cov.update(range(a, a + i.size))
        cov.update(range(*self.table))
        out, a = [], lo
        while a < hi:
            if a in cov:
                a += 1
                continue
            g0 = a
            while a < hi and a not in cov:
                a += 1
            g1 = a
            s = g0
            while s < g1 and img[s] in (0, 0x90):
                s += 1
            if s >= g1:
                continue
            rel = sorted(r for r in L.relocs if s <= r < g1)
            if img[s:s + 3] == b'\x55\x8b\xec' or img[s:s + 2] == b'\x8b\xdc':
                out.append(s)
            elif rel and self.lines_up(img, s, g1, rel):
                out.append(s)
            elif g1 - s >= 4 and self.ends_well(img, s, g1):
                out.append(s)
        return out

    @staticmethod
    def ends_well(img, s, end):
        """Instructions all the way from s to end, the last a return or a jump."""
        a, last = s, None
        while a < end:
            last = x86.insn(img, a)
            if last is None:
                return False
            a += last.size
        return a == end and last.mnemonic in ('ret', 'retf', 'iret', 'jmp', 'ljmp')

    @staticmethod
    def lines_up(img, s, end, rel):
        a, want = s, list(rel)
        while a < end and want:
            ins = x86.insn(img, a)
            if ins is None:
                return False
            while want and want[0] < a + ins.size:
                r = want.pop(0)
                if not (a + 1 <= r and r + 2 <= a + ins.size):
                    return False
            a += ins.size
        return not want

    def label(self, off):
        if off in self.slot_names:
            return self.slot_names[off]
        if off in self.entries:
            return '_mps_%04x' % off
        return None


class MPSContext(masm.Context):
    def __init__(self, P):
        self.P = P
        self.mps = P.mps
        self.locals = set()
        self.far_refs = set()
        self.externs_data = set()

    def code_label(self, a):
        if a in self.mps.slot_names:
            self.locals.add(a)
            return self.mps.slot_names[a]
        if a in self.mps.entries:
            self.locals.add(a)
            return '_mps_%04x' % a
        if a in self.mps.code:
            self.locals.add(a)
            return 'M%04X' % a
        return None

    def data_ref(self, ds, kind):
        r = self.P.data.ref(ds, kind)
        if r:
            self.externs_data.add(r.split('+')[0])
            return '_' + r if r not in self.P.rt_data.values() else r
        return None

    def far_label(self, frame, off):
        if frame == 0:
            self.far_refs.add(off)
            return self.mps.label(off)
        return None

    def seg_name(self, frame):
        return self.P.L.frames.get(frame)

    def reloc_at(self, a):
        return a in self.P.L.relocs

    def table_label(self, a):
        return None


HEADER = '''; %s - %s
;
; Generated by tools/decomp/importer.py from %s.EXE; yours to edit. MASM 5.10:
;   masm /ML /T %s;
'''


def mps_parts(P):
    """MPS_TEXT was more than one module: LINK lists the first one's relocations before the C
    code's and the rest after (the rest came later in the link, a library most likely). The
    first ends where LINK left a zero byte to align the next one (an odd address)."""
    lo, hi = P.L.mps
    order = P.exe.reloc_order
    first = []
    for r in order:
        if not lo <= r < hi:
            break
        first.append(r)
    if not first or len(first) == len([r for r in order if lo <= r < hi]):
        return [(lo, hi)]
    cov = set()
    for a, i in P.mps.code.items():
        cov.update(range(a, a + i.size))
    cov.update(range(*P.mps.table))
    for a in range(max(first) + 2, hi):
        if a & 1 and a not in cov and P.img[a] == 0 and a + 1 in cov:
            return [(lo, a), (a + 1, hi)]
    return [(lo, hi)]


def write_mps(P, out):
    """MPSA.ASM, MPSB.ASM, ...: the parts of MPS_TEXT (see mps_parts)."""
    mps = P.mps
    img = P.img
    parts = mps_parts(P)
    P.mps_files = []
    owner = {}
    for k, (p0, p1) in enumerate(parts):
        for a in range(p0, p1):
            owner[a] = k
    ctxs = [MPSContext(P) for _ in parts]
    for a in sorted(mps.code):
        masm.render(mps.code[a], ctxs[owner[a]], 0)
    defined = [set() for _ in parts]
    for k, ctx in enumerate(ctxs):
        p0, p1 = parts[k]
        for a in range(p0, p1):
            if a in mps.slot_names or a in mps.entries:
                defined[k].add(a)
    used_elsewhere = set()
    for k, ctx in enumerate(ctxs):
        for a in ctx.locals | ctx.far_refs:
            if owner.get(a) != k:
                used_elsewhere.add(a)
    for k, (p0, p1) in enumerate(parts):
        ctx = ctxs[k]
        name = 'MPS%s' % chr(ord('A') + k) if len(parts) > 1 else 'MPS'
        P.mps_files.append(name)
        body, pend = [], []

        def flush():
            while pend:
                chunk = pend[:12]
                del pend[:12]
                body.append('        ' + masm.db([img[x] for x in chunk]))

        def label_of(a):
            if a in mps.slot_names:
                return mps.slot_names[a]
            if a in mps.entries:
                return '_mps_%04x' % a
            if a in ctx.locals or a in used_elsewhere:
                return 'M%04X' % a
            return None
        a = p0
        while a < p1:
            lab = label_of(a)
            public = a in mps.slot_names or a in mps.entries or a in used_elsewhere
            if lab:
                flush()
                if a in mps.slots:
                    body.append('')
                    body.append('; driver function %d' % mps.slots[a])
                elif a in mps.entries:
                    body.append('')
                if public:
                    body.append('        public  %s' % lab)
                body.append('%s:' % lab)
            if a in mps.code:
                flush()
                ins = mps.code[a]
                t = masm.render(ins, ctx, 0) if a not in P.force_db else None
                if t is None:
                    t = db_text(P, ctx, ins)
                    t += '%s; %s %s' % (' ' * max(1, 40 - len(t)), ins.mnemonic, ins.op_str)
                body.append('        ' + t)
                a += ins.size
            else:
                pend.append(a)
                a += 1
        flush()
        ext_near = sorted(x for x in ctx.locals | ctx.far_refs if owner.get(x) != k)
        text = HEADER % (name + '.ASM', 'part %d of the MicroProse segment of %s.EXE (MPS_TEXT, far)' % (k + 1, P.prog),
                         P.prog, name + '.ASM')
        text += ''';
; The program-side half of the MicroProse Graphics Library, written in assembly: the
; critical-error handler, the graphics and sound drivers' jump table (driver function k is at
; 010Ah + 7k; the C code calls the JMP FAR or the CALL in it) and its dispatcher, the overlay
; loader, lines, fills. cs:[n] are places in this segment (some are patched while it runs).

MPS_TEXT segment %s public 'CODE'
MPS_TEXT ends
        include %s.INC

''' % ('para' if k == 0 else 'word', P.prog)
        if ctx.externs_data:
            text += '_DATA   segment\n' + ''.join('        extrn   %s:%s\n' % (
                '_' + n if n not in P.rt_data.values() else n, P.data.types.get(n, 'byte'))
                for n in sorted(ctx.externs_data)) + '_DATA   ends\n\n'
        text += 'MPS_TEXT segment\n        assume  cs:MPS_TEXT, ds:DGROUP\n'
        for x in ext_near:
            text += '        extrn   %s:%s\n' % (label_of_any(P, x), 'far' if x in ctx.far_refs else 'near')
        text += '\n'.join(body) + '\nMPS_TEXT ends\n        end\n'
        open(os.path.join(out, name + '.ASM'), 'w', newline='\r\n').write(text)


def label_of_any(P, a):
    mps = P.mps
    if a in mps.slot_names:
        return mps.slot_names[a]
    if a in mps.entries:
        return '_mps_%04x' % a
    return 'M%04X' % a


def write_function(P, f, out):
    ctx = FuncContext(P, f)
    name = '_' + P.names[f.entry]
    off = f.entry - P.L.text
    lines, dbs = lines_for(P, ctx, f, P.L.text, f.entry, f.end)
    lines, dbs = lines_for(P, ctx, f, P.L.text, f.entry, f.end)
    P.dbs[f.entry] = dbs
    pad = f.end in P.pads
    fname = 'F%04X' % off
    text = HEADER % (fname + '.ASM', '%s, _TEXT:%04X, %d bytes' % (P.names[f.entry], off, f.end - f.entry + pad),
                     P.prog, fname + '.ASM')
    text += '\n        include %s.INC\n\n' % P.prog
    if ctx.externs_data:
        text += '_DATA   segment\n'
        for n in sorted(ctx.externs_data):
            sym = n if n in P.rt_data.values() else '_' + n
            text += '        extrn   %s:%s\n' % (sym, P.data.types.get(n, 'byte'))
        text += '_DATA   ends\n\n'
    for n in sorted(ctx.externs_far):
        text += '        extrn   %s:far\n' % n
    if ctx.externs_far:
        text += '\n'
    text += '_TEXT   segment\n'
    for n in sorted(ctx.externs_near):
        text += '        extrn   %s:near\n' % n
    text += '        public  %s\n%s proc near\n' % (name, name)
    text += '\n'.join(lines) + '\n'
    if pad:
        text += '        db      90h                     ; the compiler pads the module to an even size\n'
    text += '%s endp\n_TEXT   ends\n        end\n' % name
    open(os.path.join(out, fname + '.ASM'), 'w', newline='\r\n').write(text)
    return fname


def write_inc(P, out):
    text = '''; %s.INC - the segments of %s.EXE, as Microsoft C 5.1 and the MicroProse library declare them.
; Included by every .ASM of the program.

_TEXT   segment byte public 'CODE'
_TEXT   ends
_DATA   segment word public 'DATA'
_DATA   ends
CONST   segment word public 'CONST'
CONST   ends
_BSS    segment word public 'BSS'
_BSS    ends
DGROUP  group   CONST, _BSS, _DATA
        assume  cs:_TEXT, ds:DGROUP, ss:DGROUP
''' % (P.prog, P.prog)
    open(os.path.join(out, P.prog + '.INC'), 'w', newline='\r\n').write(text)


def quote_runs(bs):
    """db operands: printable runs as 'text', the rest as numbers."""
    parts, run = [], ''
    for b in bs:
        if 32 <= b < 127 and b != 0x27:
            run += chr(b)
            if len(run) >= 60:
                parts.append("'%s'" % run)
                run = ''
        else:
            if run:
                parts.append("'%s'" % run)
                run = ''
            parts.append(masm.num(b))
    if run:
        parts.append("'%s'" % run)
    return parts


def write_data(P, out):
    L, D, img = P.L, P.data, P.img
    dg = img[L.dgroup:]
    text = HEADER % ('DATA.ASM', "the game's data in %s.EXE's DGROUP" % P.prog, P.prog, 'DATA.ASM')
    text += ''';
; DGROUP as LINK lays it out: NULL (the runtime's), _DATA (this file's, then the runtime's), the
; runtime's CDATA and initialiser tables, CONST (this file's), the runtime's messages, _BSS (this
; file's, then the runtime's), XOB-XOE (the runtime's, declared here only to keep their place),
; c_common (this file's: the C modules' uninitialised globals, which LINK placed as communal
; variables), STACK. Names come from docs/memory/memory_map.csv; g_XXXX / s_XXXX = DS:XXXX.

'''
    # labels: named rows, every referenced address
    labels = dict(D.labels)
    rows = {r.ds: r for r in D.rows}
    segs = [('_DATA', "word public 'DATA'"), ('CONST', "word public 'CONST'"), ('_BSS', "word public 'BSS'"),
            ('XOB', "word public 'BSS'"), ('XO', "word public 'BSS'"), ('XOE', "word public 'BSS'"),
            ('c_common', "para public 'BSS'")]
    for s, attrs in segs:
        text += '%-8s segment %s\n%-8s ends\n' % (s, attrs, s)
    text += 'DGROUP  group   _DATA, CONST, _BSS, XOB, XO, XOE, c_common\n'
    text += '        assume  ds:DGROUP               ; the publics are DGROUP-relative, as C code needs them\n\n'
    for s, _ in segs:
        if s not in L.data:
            continue
        lo, hi = L.data[s]
        bss = s in ('_BSS', 'c_common')
        text += '%s segment\n' % s
        a = lo
        while a < hi:
            # up to the next label or table row
            nxt = min([x for x in labels if a < x < hi] + [x for x in rows if a < x < hi] + [hi])
            if a in labels:
                n = labels[a]
                r = rows.get(a)
                note = ('    ; %s' % r.desc.replace('\n', ' '))[:96 - len(n)] if r and r.desc else ''
                text += '        public  _%s%s\n' % (n, note)
                if bss:
                    text += '_%-15s db      %d dup (?)\n' % (n, nxt - a)
                    a = nxt
                    continue
                text += '_%s label %s\n' % (n, D.types.get(n, 'byte'))
            elif bss:
                text += '        db      %d dup (?)\n' % (nxt - a)
                a = nxt
                continue
            chunk = dg[a:nxt]
            r = D.row_of(a)
            if a in rows and a not in labels and r.desc:
                text += '                                ; DS:%04X %s\n' % (a, r.desc.replace('\n', ' ')[:70])
            if r is not None and r.kind == 'string':
                # strings: text runs, a line per zero
                k = 0
                while k < len(chunk):
                    e = chunk.find(b'\0', k)
                    e = len(chunk) if e < 0 else e + 1
                    piece = chunk[k:e]
                    ops = quote_runs(piece)
                    line = []
                    for o in ops + [None]:
                        if o is None or line and (len(line) >= 12 or len(', '.join(line + [o])) > 90):
                            if line:
                                text += '        db      %s\n' % ', '.join(line)
                            line = []
                        if o is not None:
                            line.append(o)
                    k = e
            else:
                for j in range(0, len(chunk), 16):
                    text += '        %s\n' % masm.db(chunk[j:j + 16])
            a = nxt
        text += '%s ends\n\n' % s
    text += '        end\n'
    open(os.path.join(out, 'DATA.ASM'), 'w', newline='\r\n').write(text)


def write_build(P, out, fnames):
    objs = P.mps_files[:1] + ['DATA'] + fnames + P.mps_files[1:]
    lnk = '+\n'.join(objs) + '\n%s.EXE\n%s.MAP /MAP /NOD /EXEPACK\nSLIBCR+LIBH\n;\n' % (P.prog, P.prog)
    open(os.path.join(out, P.prog + '.LNK'), 'w', newline='\r\n').write(lnk)


def generate(P, out):
    os.makedirs(out, exist_ok=True)
    P.dbs, P.mps_dbs = {}, []
    fnames = []
    for e in sorted(P.funcs):
        fnames.append(write_function(P, P.funcs[e], out))
    write_mps(P, out)
    write_inc(P, out)
    write_data(P, out)
    write_build(P, out, fnames)
    return fnames


def obj_mismatches(P, out, fnames):
    """Instructions whose assembled bytes differ from the original's (fixup bytes aside)."""
    bad = []
    for fn in fnames + P.mps_files:
        path = os.path.join(out, fn + '.OBJ')
        if not os.path.exists(path):
            raise SystemExit('%s did not assemble: see the MASM output' % fn)
        m = omf.Module(open(path, 'rb').read())
        if fn.startswith('MPS'):
            s = m.segment('MPS_TEXT')
            start = mps_parts(P)[P.mps_files.index(fn)][0]
            code = P.mps.code
        else:
            s = m.segment('_TEXT')
            start = P.L.text + int(fn[1:], 16)
            code = P.funcs[start].code
        mask = set()
        for f in s.fixups.values():
            mask.update(range(f.at, f.at + f.size))
        orig = P.img[start:start + s.length]
        for k in range(s.length):
            if k not in mask and (k >= len(orig) or s.data[k] != orig[k]):
                a = start + k
                ins = max((x for x in code if x <= a), default=None)
                bad.append((fn, a, ins))
                break                                  # what follows has moved: one at a time
    return bad


def snapshot(d):
    out = {}
    if os.path.isdir(d):
        for n in os.listdir(d):
            out[n] = open(os.path.join(d, n), 'rb').read()
    return out


def write_if_changed(path, text):
    if os.path.exists(path) and open(path, newline='').read() == text:
        return
    open(path, 'w', newline='').write(text)


def main():
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    if len(a) < 2:
        sys.exit(__doc__)
    prog, gamedir = a[0].upper(), a[1]
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    import dosbuild
    msc = dosbuild.DEFAULT_MSC if len(a) < 3 else a[2]
    out = os.path.join(ROOT, 'dos', prog)
    if os.path.exists(os.path.join(out, 'FUNCS.TXT')) and '--force' not in sys.argv:
        sys.exit('%s exists: these files are yours now (--force writes them again)' % out)
    P = Program(prog, gamedir, msc)
    P.force_db = set()
    work = os.path.join(ROOT, 'build', 'import', prog)
    bdir = os.path.join(ROOT, 'build', 'import', prog + '.dos')
    for rnd in range(12):
        before = snapshot(work)
        fnames = generate(P, work)
        after = snapshot(work)
        for n in after:                                # MAKE sees time in 2-second steps
            if before.get(n) != after[n] and n.endswith('.ASM'):
                obj = os.path.join(bdir, n[:-4] + '.OBJ')
                if os.path.exists(obj):
                    os.remove(obj)
        mk = '.asm.obj:\n\tmasm /ML /T $*.asm;\n\n' + ''.join(
            '%s.OBJ: %s.ASM\n\n' % (n, n) for n in P.mps_files + ['DATA'] + fnames)
        write_if_changed(os.path.join(work, 'MAKEFILE'), mk)
        dosbuild.make(msc, [], src=work, out=bdir, quiet=True)
        log = open(os.path.join(bdir, 'MAKE.LOG'), encoding='latin-1').read()
        errs = [ln for ln in log.splitlines() if 'error' in ln.lower() and 'Severe' not in ln and 'Warning' not in ln]
        if errs:
            print('\n'.join(errs[:30]))
            sys.exit('MASM errors (round %d): see %s' % (rnd, os.path.join(bdir, 'MAKE.LOG')))
        bad = obj_mismatches(P, bdir, fnames)
        print('round %d: %d instructions to write as db' % (rnd, len(bad)))
        if not bad:
            break
        for fn, at, ins_at in bad:
            if ins_at is None or ins_at in P.force_db:
                sys.exit('%s: cannot match at %05X' % (fn, at))
            P.force_db.add(ins_at)
    finish(P, work, out, fnames)
    print('wrote %s: %d functions, %s, DATA.ASM' % (os.path.relpath(out, ROOT), len(fnames), ', '.join(P.mps_files)))
    print('next: python3 tools/decomp/dc.py build %s' % prog)


def finish(P, work, out, fnames):
    """The sources, and what the build and the C versions need, in dos/<PROG>."""
    import shutil
    os.makedirs(out, exist_ok=True)
    for n in os.listdir(work):
        if n.endswith(('.ASM', '.INC')):
            shutil.copy2(os.path.join(work, n), os.path.join(out, n))
    prog = P.prog
    # FUNCS.TXT
    rows = []
    for e in sorted(P.funcs):
        f = P.funcs[e]
        size = f.end - e + (1 if f.end in P.pads else 0)
        rows.append('%04X %5d  %s' % (e - P.L.text, size, P.names[e]))
    open(os.path.join(out, 'FUNCS.TXT'), 'w', newline='\r\n').write(
        '# %s.EXE: the functions of _TEXT in link order: _TEXT offset, bytes (with the 90h pad the\n'
        '# compiler adds to a module of odd size), name. F<offset>.ASM is the assembly of each,\n'
        '# C<offset>.C its C version once you write one. Rename with:\n'
        '#   python3 tools/decomp/dc.py rename %s OLD NEW\n' % (prog, prog) + '\n'.join(rows) + '\n')
    # MAKEFILE
    mk = ['''###########################################################################
#  %(p)s.EXE from its pieces, for MAKE 4.07 (Microsoft C 5.1). See README.md.
#
#      make MAKEFILE       build what is out of date
#
#  %(p)s.EXE   the assembly, and C where it gives the same bytes (%(p)s.LNK)
#  %(p)sF.EXE  C wherever there is C, assembly for the rest (%(p)sF.LNK)
#  python3 tools/decomp/dc.py build %(p)s writes both .LNK files, runs MAKE
#  in DOSBox and checks the result against your %(p)s.EXE.
#
#  A block whose source is missing is skipped: there is one for the C
#  version of every function, C<offset>.C, ready for when you write it.
###########################################################################

# /Os: the original's functions follow each other at odd addresses too (the
# default, /Ot, puts each on an even one).
AFLAGS=/ML /T
CFLAGS=/c /AS /Gs /Zl /W3
OPT=/Os

.asm.obj:
	masm $(AFLAGS) $*.asm;

.c.obj:
	cl $(CFLAGS) $(OPT) $*.c
''' % {'p': prog}]
    for n in P.mps_files:
        mk.append('%s.OBJ: %s.ASM %s.INC\n' % (n, n, prog))
    mk.append('DATA.OBJ: DATA.ASM\n')
    for n in fnames:
        mk.append('%s.OBJ: %s.ASM %s.INC\n' % (n, n, prog))
        mk.append('C%s.OBJ: C%s.C %s.H\n' % (n[1:], n[1:], prog))
    mk.append('%s.EXE: %s.LNK\n\tlink @%s.LNK\n' % (prog, prog, prog))
    mk.append('%sF.EXE: %sF.LNK\n\tlink @%sF.LNK\n' % (prog, prog, prog))
    open(os.path.join(out, 'MAKEFILE'), 'w', newline='\r\n').write('\n'.join(mk))
    # the .LNK files: all assembly to begin with
    objs = P.mps_files[:1] + ['DATA'] + fnames + P.mps_files[1:]
    for exe in (prog, prog + 'F'):
        open(os.path.join(out, exe + '.LNK'), 'w', newline='\r\n').write(
            '+\n'.join(objs) + '\n%s.EXE\n%s.MAP /MAP /NOD /EXEPACK\nSLIBCR+LIBH\n;\n' % (exe, exe))
    write_header(P, out)


def c_type(P, name, ds):
    r = P.data.row_of(ds)
    whole = r is not None and r.ds == ds
    if whole and r.kind in ('string', 'buffer', 'table', 'struct', 'data') or (whole and r.length > 2 and r.kind != 'variable'):
        return 'char', '[]'
    if whole and r.ctype in ('int', 'unsigned', 'unsigned int', 'char', 'unsigned char') and r.kind == 'variable':
        return r.ctype, ''
    return ('int', '') if P.data.types.get(name) == 'word' or (whole and r.length == 2) else ('char', '')


def write_header(P, out):
    prog = P.prog
    t = ['''/* %(p)s.H - what the C versions of %(p)s.EXE's functions (C<offset>.C) see: the data that
   DATA.ASM defines, the program's functions and the MicroProse library's (far, MPS*.ASM).
   Microsoft C 5.1, small model. Generated by tools/decomp/importer.py; yours to edit: give
   things their real types and names (rename with tools/decomp/dc.py, so the .ASM files follow).

   Until the data is in C too, a C version should only use what is declared here: a string
   literal or a static variable would add to DGROUP and move everything after it. */

#ifndef %(p)s_H
#define %(p)s_H

#include <stddef.h>
#include <dos.h>
#include <conio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

/* ---- data (DATA.ASM) */
''' % {'p': prog}]
    for ds in sorted(P.data.labels):
        name = P.data.labels[ds]
        if not P.data.inside(ds):
            continue
        ty, arr = c_type(P, name, ds)
        r = P.data.row_of(ds)
        note = (' /* DS:%04X %s */' % (ds, r.desc.replace('*/', '* /').replace('\n', ' ')[:60])) if r and r.ds == ds and r.desc \
            else ' /* DS:%04X */' % ds
        t.append('extern %s %s%s;%s' % (ty, name, arr, note))
    t.append('\n/* ---- functions (F<offset>.ASM, C<offset>.C) */')
    for e in sorted(P.funcs):
        n = P.names[e]
        if n == 'main':
            continue
        t.append('int %s();%s/* _TEXT:%04X */' % (n, ' ' * max(1, 32 - len(n)), e - P.L.text))
    t.append('\n/* ---- the MicroProse library (MPS*.ASM): far */')
    seen = set()
    for a in sorted(P.mps.entries) + sorted(P.mps.slot_names):
        lab = P.mps.label(a)
        if lab and lab not in seen:
            seen.add(lab)
            t.append('int far %s();%s/* MPS_TEXT:%04X */' % (lab[1:], ' ' * max(1, 28 - len(lab)), a))
    t.append('\n#endif\n')
    open(os.path.join(out, prog + '.H'), 'w', newline='\r\n').write('\n'.join(t))


if __name__ == '__main__':
    main()
