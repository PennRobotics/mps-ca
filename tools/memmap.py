#!/usr/bin/env python3
"""Memory map of Covert Action's data: each program's data segment (DGROUP) address by address, the block
COVERT.EXE passes between the programs, and the structs the records in them suggest.

usage: memmap.py GAMEDIR [OUTDIR]          (OUTDIR: docs/memory)

Writes OUTDIR/memory_map.csv (one row per address range, no overlaps, every byte of every DGROUP covered)
and OUTDIR/structs.h (the records, proposed as C structs for Microsoft C). OUTDIR/README.md explains the
columns and the addresses.

What it knows comes from, best first:
  - the save editor (tools/cvsave.py): FINAL's case state, its tables and their records, documented;
  - a few facts kept here (KNOWN);
  - #define NAME 0xADDR /* comment */ and record macros (SITE(s, f) ...) in the port's sources;
  - every place the port reads or writes data (W, B, SW, STR, K, J, ds_strcpy ...), with the comments on
    those lines and "DS:XXXX what" comments;
  - the address maps of the library code the programs share (src/game/*/dsmap.c, gmap.c);
  - the executables: the strings in the initialised data, the runtime's copyright, the stack.
What none of these explains is listed too ("unidentified")."""
import bisect
import csv
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import cvsave as cv  # noqa: E402

PORTED = ['FINAL', 'GAME', 'TAC', 'CHASE', 'CODE', 'BUG']
ORDER = ['COVERT', 'INTRO'] + PORTED
SHARED_BLOCK = 0x04C0             # COVERT.EXE DS: the shared block
BDA_POINTER = 0x004F0             # 0040:00F0, the BIOS inter-application area: a far pointer to it

ACCESS = {'W': 'w', 'UW': 'w', 'SW': 'w', 'B': 'b', 'SB': 'b', 'STR': 's', 'VIEW_AT': 'view', 'VIEWP': 'ptr'}
STRING_CALLS = {'ds_strcpy': ('buf', 'str'), 'ds_strcat': ('buf', 'str'), 'ds_sprintf': ('buf',),
                'ds_sprintf_noargs': ('buf', 'str')}

# what the port's sources don't say well enough. (program, DS offset, length, name, C type, description);
# FINAL's offsets also give the same variable in the programs that share it (dsmap.c)
KNOWN = [
    ('FINAL', 0x79E2, 0x400, 'g_text', 'char[1024]',
     'The text buffer: dialogs, menus, reports and names are put together here (ds_strcpy, ds_strcat, '
     'ds_sprintf) and drawn from here'),
    ('CHASE', 0x3E86, 0x400, 'g_text', 'char[1024]', 'The text buffer (as FINAL DS:79E2)'),
    ('FINAL', 0x79E0, 2, 'g_joy_axes', 'int',
     "MISC#7's joystick reading: x in the low byte, y in the high (f_9bc2_direction)"),
]

STRUCTS = {                       # the save editor's records -> struct names
    'site': 'site', 'city': 'city', 'org': 'org', 'participant': 'participant', 'intel': 'intel',
    'event': 'event', 'clue': 'clue', 'log': 'log_entry', 'item': 'item', 'building': 'building',
    'activity': 'activity', 'career': 'career',
}
MACRO_STRUCTS = {                 # record macros -> struct names (structs.h)
    'SITE': 'site', 'CITY': 'city', 'ORG': 'org', 'PART': 'participant', 'EVT': 'event', 'GSITE': 'site',
    'GCITY': 'city', 'GORG': 'org', 'GPART': 'participant', 'GEVT': 'event', 'LOG': 'log_entry', 'ITEM': 'item',
    'ROOM': 'tac_room', 'DOOR': 'tac_door', 'OBJ': 'tac_furniture', 'MIS': 'tac_missile', 'MAN': 'tac_man',
}

NUM = re.compile(r'0x[0-9a-fA-F]+|\d+')


# ------------------------------------------------------------------------------------------- expressions
def strip_casts(e):
    return re.sub(r'\((?:u8|s8|u16|s16|u32|s32|int|unsigned|size_t|char \*|const char \*)\)\s*', '', e).strip()


def call_args(text, at):
    """The arguments of the call whose '(' is at text[at]: (list, index after ')'), or (None, at + 1)."""
    depth, i, start, args = 0, at, at + 1, []
    while i < len(text):
        ch = text[i]
        if ch == '(':
            depth += 1
        elif ch == ')':
            depth -= 1
            if depth == 0:
                args.append(text[start:i])
                return [a.strip() for a in args], i + 1
        elif ch == ',' and depth == 1:
            args.append(text[start:i])
            start = i + 1
        elif ch in '"\'':
            q = ch
            i += 1
            while i < len(text) and text[i] != q:
                i += 2 if text[i] == '\\' else 1
        i += 1
    return None, at + 1


def as_call(e):
    """(name, [args]) when e is exactly one call name(args), else None."""
    m = re.match(r'(\w+)\s*\(', e)
    if not m:
        return None
    args, end = call_args(e, m.end() - 1)
    if args is None or end != len(e):
        return None
    return m.group(1), [a for a in args if a]


def strip_outer(e):
    e = strip_casts(e)
    while e.startswith('(') and e.endswith(')') and call_args('f' + e, 1)[1] == len(e) + 1:
        e = strip_casts(e[1:-1])
    return e


def split_top(e, sep):
    out, depth, cur = [], 0, ''
    for ch in e:
        if ch in '([':
            depth += 1
        elif ch in ')]':
            depth -= 1
        if ch == sep and depth == 0:
            out.append(cur)
            cur = ''
        else:
            cur += ch
    out.append(cur)
    return [x.strip() for x in out]


# ------------------------------------------------------------------------------------------- the executables
class Exe:
    def __init__(self, name, data):
        self.name = name
        self.image = cv.exe_image(data)
        at = self.image.find(b'MS Run-Time Library')
        if at < 8:
            raise ValueError('%s: no Microsoft C runtime' % name)
        self.dgroup = at - 8                                 # the runtime's copyright is at DS:0008
        m = re.match(rb'MS Run-Time Library - Copyright \(c\) (\d+)', self.image[at:])
        self.runtime = m.group(1).decode() if m else '?'
        hdr = struct.unpack_from('<H', data, 8)[0] * 16
        ss, sp, _, ip, cs = struct.unpack_from('<5H', data, 14)
        raw = data[hdr:]
        if raw[cs * 16 + (14 if ip == 16 else 16):][:2] == b'RB':   # EXEPACK: the real SS:SP is in its header
            sp, ss = struct.unpack_from('<2H', raw, cs * 16 + 8)
        self.init_end = len(self.image) - self.dgroup        # DS: the initialised data ends here
        self.stack_lo, self.stack_len = ss * 16 - self.dgroup, sp
        self.end = self.stack_lo + sp                       # DGROUP's size when the program starts
        self.ds = self.image[self.dgroup:]
        self.null_end = 8 + len(self.cstring(8)) + 1

    def cstring(self, off):
        """The NUL-terminated bytes at DS:off in the initialised data, or None."""
        if not 0 <= off < self.init_end:
            return None
        end = self.ds.find(b'\0', off, self.init_end)
        return self.ds[off:end] if end >= 0 else None

    def word(self, off):
        return struct.unpack_from('<H', self.ds, off)[0] if 0 <= off and off + 2 <= self.init_end else None

    def segment(self, off):
        if off < self.null_end:
            return 'NULL'
        if off < self.init_end:
            return 'DATA'
        if off < self.stack_lo:
            return 'BSS'
        if off < self.end:
            return 'STACK'
        return 'above'


def find_file(game, name):
    for f in os.listdir(game):
        if f.upper() == name:
            return os.path.join(game, f)
    return None


# ------------------------------------------------------------------------------------------- the maps
def read_map(path):
    if not os.path.exists(path):
        return {}
    return {int(a, 16): int(b, 16) for a, b in re.findall(r'\{0x([0-9a-f]+), 0x([0-9a-f]+)\}', open(path).read())}


class Maps:
    """The port's maps of the shared library code: FINAL's offsets (dsmap.c) and GAME's (gmap.c) in the
    other programs."""
    def __init__(self):
        self.fin = {p: read_map(os.path.join(ROOT, 'src', 'game', p.lower(), 'dsmap.c')) for p in PORTED[1:]}
        self.gam = {p: read_map(os.path.join(ROOT, 'src', 'game', p.lower(), 'gmap.c')) for p in PORTED[2:]}
        self.inv_fin = {p: {} for p in self.fin}
        self.inv_gam = {p: {} for p in self.gam}
        for p, m in self.fin.items():
            for a, b in m.items():
                self.inv_fin[p].setdefault(b, []).append(a)
        for p, m in self.gam.items():
            for a, b in m.items():
                self.inv_gam[p].setdefault(b, []).append(a)

    def to(self, p, prog, off):
        """FINAL's or GAME's offset off in program p, or None."""
        if prog == p:
            return off
        if prog == 'FINAL':
            return self.fin.get(p, {}).get(off)
        if prog == 'GAME':
            return self.gam.get(p, {}).get(off)
        return None

    def equivalents(self, p, off):
        """The same variable in the other programs, as the maps give it: {(program, offset)}."""
        finals = {off} if p == 'FINAL' else set(self.inv_fin.get(p, {}).get(off, []))
        games = {off} if p == 'GAME' else set(self.inv_gam.get(p, {}).get(off, []))
        for g in list(games):
            finals |= set(self.inv_fin['GAME'].get(g, []))
        for f in list(finals):
            if f in self.fin['GAME']:
                games.add(self.fin['GAME'][f])
        out = {('FINAL', f) for f in finals} | {('GAME', g) for g in games}
        for f in finals:
            out |= {(q, m[f]) for q, m in self.fin.items() if f in m}
        for g in games:
            out |= {(q, m[g]) for q, m in self.gam.items() if g in m}
        out.discard((p, off))
        return out


# ------------------------------------------------------------------------------------------- the sources
class Ref:
    def __init__(self, prog, off, how, width, stride, record, file, line, func, comment):
        self.prog, self.off, self.how, self.width, self.stride, self.record = prog, off, how, width, stride, record
        self.file, self.line, self.func, self.comment = file, line, func, comment


class Macro:
    def __init__(self, name, params, base, stride, width, comment, alias=None):
        self.name, self.params, self.base, self.stride = name, params, base, stride
        self.width, self.comment, self.alias = width, comment, alias


def comment_of(line):
    m = re.search(r'/\*(.*?)(\*/|$)', line)
    if m:
        return m.group(1).strip()
    m = re.search(r'//(.*)$', line)
    return m.group(1).strip() if m else ''


FUNC_RE = re.compile(r'^(?!typedef|return|else|if|for|while|switch|do\b)[A-Za-z_][\w \*]*?\b([A-Za-z_]\w*)\s*\(')


class Source:
    """Every data reference in the port's sources."""
    def __init__(self, maps):
        self.maps = maps
        self.refs = []
        self.defines = {p: {} for p in PORTED}             # name -> (value, comment)
        self.macros = {p: {} for p in PORTED}              # name -> Macro
        self.ds_notes = []                                 # (program, offset, text)

    def files(self, p):
        d = os.path.join(ROOT, 'src', 'game', p.lower())
        return [os.path.join(d, f) for f in sorted(os.listdir(d))
                if f.endswith(('.c', '.h')) and not f.endswith('map.c')]

    def scan(self):
        for p in PORTED:
            for f in self.files(p):
                self.scan_defines(p, open(f, encoding='latin-1').read())
        for p in PORTED:
            for f in self.files(p):
                self.scan_file(p, f)

    def scan_defines(self, p, text):
        for m in re.finditer(r'^#define\s+([A-Z][A-Z0-9_]*)\s+(0x[0-9a-fA-F]+)\b([^\n]*)', text, re.M):
            name, val = m.group(1), int(m.group(2), 16)
            if not name.endswith(('_CRC', '_DGROUP', '_SIZE', '_LEN')) and 0x40 <= val < 0x10000:
                self.defines[p][name] = (val, comment_of(m.group(3)))
        for m in re.finditer(r'^#define\s+([A-Z][A-Z0-9_]*)\(([^)]*)\)[ \t]+([^\n]*)', text, re.M):
            mac = self.parse_macro(m.group(1), [x.strip() for x in m.group(2).split(',')], m.group(3))
            if mac:
                self.macros[p][mac.name] = mac

    def parse_macro(self, name, params, rest):
        comment = comment_of(rest)
        body = re.split(r'/\*|//', rest)[0].strip()
        width = None
        c = as_call(body)
        if c and c[0] in ('W', 'UW', 'SW', 'B', 'SB') and c[1]:
            width = 'w' if c[0] in ('W', 'UW', 'SW') else 'b'
            body = c[1][0]
        body = strip_outer(body)
        c = as_call(body)
        if c and re.fullmatch(r'[A-Z][A-Z0-9_]*', c[0]) and c[0] not in ('K', 'J'):
            return Macro(name, params, None, None, width, comment, alias=c[0])
        stride, base = None, None
        for t in split_top(body, '+'):
            t = strip_outer(t)
            prod = split_top(t, '*')
            if len(prod) == 2:
                a, b = strip_outer(prod[0]), strip_outer(prod[1])
                num, par = (a, b) if NUM.fullmatch(a) else (b, a) if NUM.fullmatch(b) else (None, None)
                if num and par == params[0] and stride is None:
                    stride = int(num, 0)
                continue
            if t in params:
                continue
            if base is None:
                base = t
        if base is None or not (re.fullmatch(r'0x[0-9a-fA-F]+', base) and int(base, 16) >= 0x40 or
                                re.fullmatch(r'[KJ]\(\s*0x[0-9a-fA-F]+\s*\)', base)):
            return None
        return Macro(name, params, base, stride, width, comment)

    def macro(self, p, name):
        for q in (p, 'FINAL', 'GAME'):
            if name in self.macros[q]:
                return self.macros[q][name]
        return None

    def macro_base(self, p, mac, depth=0):
        """(program, offset, how, stride) of a macro's table."""
        if mac.alias:
            target = self.macro(p, mac.alias)
            return self.macro_base(p, target, depth + 1) if target and depth < 4 else None
        got = self.resolve(p, mac.base)
        return (got[0], got[1], got[2], mac.stride) if got else None

    def resolve(self, p, e, depth=0):
        """An address expression -> (program, offset, how, stride, record) or None."""
        if depth > 6:
            return None
        e = strip_outer(e)
        call = as_call(e)
        if call:
            if call[0] in ('K', 'J'):
                inner = strip_outer(call[1][0]) if call[1] else ''
                if re.fullmatch(r'0x[0-9a-fA-F]+', inner):
                    return ('FINAL' if call[0] == 'K' else 'GAME'), int(inner, 16), call[0], None, None
                return None
            mac = self.macro(p, call[0])
            if mac and not mac.width:
                got = self.macro_base(p, mac)
                return got + (call[0],) if got else None
            return None                                      # a value (W(...)) or a function's result
        bases, stride = [], None
        for t in split_top(e, '+'):
            t = strip_outer(t)
            prod = split_top(t, '*')
            if len(prod) == 2:
                k = [x for x in prod if NUM.fullmatch(strip_outer(x))]
                if k and stride is None:
                    stride = int(strip_outer(k[0]), 0)
                continue
            if re.fullmatch(r'0x[0-9a-fA-F]+', t):
                if int(t, 16) >= 0x40 or not bases:
                    bases.append((p, int(t, 16), 'raw'))
            elif NUM.fullmatch(t):
                continue
            elif t in self.defines[p]:
                bases.append((p, self.defines[p][t][0], 'define:' + t))
            elif as_call(t):
                got = self.resolve(p, t, depth + 1)
                if got and got[3] is None and got[4] is None:
                    bases.append(got[:3])
                elif got:
                    return got
                else:
                    return None
            else:
                continue                                     # an index variable
        big = [b for b in bases if b[1] >= 0x40 or b[2] != 'raw']
        if len(big) == 1:
            return big[0] + (stride, None)
        return None

    def scan_file(self, p, path):
        text = open(path, encoding='latin-1').read()
        rel = os.path.relpath(path, ROOT)
        lines = text.split('\n')
        starts = [0]
        for ln in lines:
            starts.append(starts[-1] + len(ln) + 1)
        funcs, cur = [], ''
        for ln in lines:
            m = FUNC_RE.match(ln)
            if m and not ln.rstrip().endswith(';') and not ln.startswith('#'):
                cur = m.group(1)
            funcs.append(cur)

        def line_of(i):
            return bisect.bisect_right(starts, i)

        names = set(ACCESS) | set(STRING_CALLS) | {'K', 'J'}
        for q in (p, 'FINAL', 'GAME'):
            names |= set(self.macros[q])
        pat = re.compile(r'\b(%s)\(' % '|'.join(re.escape(n) for n in sorted(names, key=len, reverse=True)))
        covered = []                                         # spans of address arguments already taken

        def taken(i):
            return any(a <= i < b for a, b in covered[-50:])
        for m in pat.finditer(text):
            name = m.group(1)
            ln = line_of(m.start())
            line = lines[ln - 1]
            if line.lstrip().startswith('#define') and re.match(r'\s*#define\s+%s\b' % re.escape(name), line):
                continue                                     # the macro being defined
            if taken(m.start()):
                continue
            args, end = call_args(text, m.end() - 1)
            if not args:
                continue
            first_end = m.end() + len(args[0]) + 1
            com, func = comment_of(line), funcs[ln - 1]

            def add(got, width, role=None):
                prog, off, how, stride, record = got
                self.refs.append(Ref(prog, off, how, 'buf' if role == 'buf' else width, stride, record, rel, ln,
                                     func, com))
            if name in STRING_CALLS:
                covered.append((m.start(), end))
                for role, a in zip(STRING_CALLS[name], args):
                    got = self.resolve(p, a)
                    if got:
                        add(got, 's', role)
                continue
            if name in ('K', 'J'):
                got = self.resolve(p, '%s(%s)' % (name, args[0]))
                if got:
                    add(got, '?')
                continue
            mac = self.macro(p, name)
            if mac and name not in ACCESS:
                covered.append((m.start(), end))
                got = self.macro_base(p, mac)
                if got:
                    add(got + (name,), mac.width or '?')
                continue
            covered.append((m.start(), first_end))
            got = self.resolve(p, args[0])
            if got:
                add(got, ACCESS[name])
        # calls that take a string by its offset, its text in the comment: f(0x22cf, 1); /* "sneakin.pic" */
        for i, s in enumerate(lines, 1):
            c = re.search(r'/\*\s*"', s)
            if not c:
                continue
            for h in re.finditer(r'(?<![\w.])(0x[0-9a-fA-F]{3,4})\b', s[:c.start()]):
                self.refs.append(Ref(p, int(h.group(1), 16), 'raw', 's?', None, None, rel, i, funcs[i - 1],
                                     comment_of(s)))
        for m in re.finditer(r'\b(FINAL |GAME )?DS:([0-9A-Fa-f]{4})\b([^*;\n]*)', text):
            before = text[text.rfind('\n', 0, m.start()) + 1:m.start()].rstrip()
            if not before.endswith(('/*', '*', '(', ',', ';', ':')):
                continue                                     # "appended to DS:79E2 as ...": about something else
            prog = m.group(1).strip() if m.group(1) else p
            what = re.split(r'[)(;]|\*/|DS:', m.group(3))[0].strip(' ,:.-=>')
            if len(what) > 3:
                self.ds_notes.append((prog, int(m.group(2), 16), what))


# ------------------------------------------------------------------------------------------- rows
PRIO_FACT, PRIO_TABLE, PRIO_VIEW, PRIO_MACRO, PRIO_STRING, PRIO_REF, PRIO_DATA = range(7)


class Row:
    def __init__(self, prog, off, length, kind, desc='', name='', ctype='', exact=True, prio=PRIO_REF):
        self.prog, self.off, self.length, self.kind = prog, off, length, kind
        self.desc, self.name, self.ctype, self.exact, self.prio = desc, name, ctype, exact, prio
        self.sharing = set()
        self.also = set()
        self.notes = []
        self.refs = []
        self.struct = ''
        self.segment = ''
        self.start = 0

    @property
    def end(self):
        return self.off + self.length


def c_type(f):
    if f.kind == 'text':
        return 'char[%d]' % f.size
    if f.kind in ('raw', 'career'):
        return 'unsigned char[%d]' % f.size
    if f.size == 1:
        return 'char' if f.signed else 'unsigned char'
    if f.size == 4:
        return 'long' if f.signed else 'unsigned long'
    return 'int' if f.signed else 'unsigned'


def first_sentence(doc):
    doc = ' '.join(doc.split())
    depth = 0
    for i, ch in enumerate(doc):
        depth += ch == '('
        depth -= ch == ')'
        if ch in '.;' and depth == 0 and (i + 1 == len(doc) or doc[i + 1] == ' '):
            return doc[:i]
    return doc


def ident(text):
    return re.sub(r'\W+', '_', text).strip('_')


def show_text(b):
    t = b.decode('latin-1')
    return t.replace('\\', '\\\\').replace('\n', '\\n').replace('\r', '\\r').replace('\t', '\\t')


STRING_OK = set(range(0x20, 0x7F)) | {0x0A, 0x0D, 0x09}
RUNTIME_STRING = re.compile(rb';C_FILE_INFO$|<<NMSG>>$|R6\d\d\d\r\n|run-time error $')


def scan_strings(exe, lo):
    """Runs of text ending in NUL in the initialised data from DS:lo: [(offset, bytes, likely)]; likely:
    enough letters and digits to be text rather than numbers that happen to be printable."""
    out, ds, i = [], exe.ds, lo
    while i < exe.init_end:
        if ds[i] in STRING_OK:
            j = i
            while j < exe.init_end and ds[j] in STRING_OK:
                j += 1
            if j < exe.init_end and ds[j] == 0 and j - i >= 2:
                s = ds[i:j]
                t = s.decode('latin-1')
                letters, digits = sum(c.isalpha() for c in t), sum(c.isdigit() for c in t)
                likely = len(s) >= 4 and letters and (letters + digits) * 2 >= len(s) or len(s) >= 2 and s.isalpha()
                out.append((i, s, bool(likely)))
            i = j + 1
        else:
            i += 1
    return out


DS_TOKEN = re.compile(r'\b(?:FINAL |GAME )?DS:([0-9A-Fa-f]{4})\b\s*')


def join_comments(rs, names):
    """What the comments on the lines that use a place say about it. names: its offsets as 4 hex digits
    (here and in the programs that share it). A clause naming another DS:XXXX is about that one; a clause
    naming none counts when the line uses nothing else (or nothing better is found)."""
    sure, maybe = [], []
    for r in sorted(rs, key=lambda r: (r.file, r.line)):
        for clause in r.comment.split(';'):
            clause = clause.strip()
            if not clause or clause.startswith('"'):
                continue
            tokens = [t.upper() for t in DS_TOKEN.findall(clause)]
            if tokens:
                if any(t in names for t in tokens):
                    sure.append(DS_TOKEN.sub('', clause, count=1).strip(' ,:-'))
            elif r.alone:
                sure.append(clause)
            else:
                maybe.append(clause)
    out = []
    for c in sure or maybe:
        if c and c not in out:
            out.append(c)
    text = '; '.join(out)
    return text if len(text) <= 200 else text[:197].rsplit(' ', 1)[0] + ' ..'


def width_of(rs):
    return max((2 if r.width in ('w', 'ptr') else 1 for r in rs if r.width in ('w', 'b', 'ptr')), default=0)


def shape(rs):
    """(kind, length, C type, exact) from how a place is used."""
    stride = next((r.stride for r in rs if r.stride), None)
    w = width_of(rs)
    if any(r.width in ('buf', 's') for r in rs):
        return 'buffer', 1, 'char[]', False
    if stride:
        return 'table', stride, {2: 'int[]', 1: 'unsigned char[]'}.get(stride, '') if stride == w or not w else '', \
            False
    if w:
        return 'variable', w, 'int' if w == 2 else 'unsigned char', True
    return 'data', 1, '', False                              # only its address is passed on: length unknown


class Builder:
    def __init__(self, game):
        self.exes = {}
        for p in ORDER:
            path = find_file(game, p + '.EXE')
            if not path:
                raise SystemExit('%s: no %s.EXE' % (game, p))
            self.exes[p] = Exe(p, open(path, 'rb').read())
        self.maps = Maps()
        self.src = Source(self.maps)
        self.src.scan()
        self.cands = {p: [] for p in ORDER}
        self.refs_in = {p: {} for p in ORDER}          # offset -> [Ref]
        self.state_final = set()                       # FINAL offsets whose contents go between programs

    def add(self, row):
        self.cands[row.prog].append(row)
        return row

    def from_final(self, off, make):
        """make(program, offset) for FINAL's offset and each program the maps put it in."""
        for p in PORTED:
            o = self.maps.to(p, 'FINAL', off)
            if o is not None:
                r = make(p, o)
                if p != 'FINAL':
                    r.notes.append('FINAL DS:%04X' % off)

    def facts(self):
        for p in ORDER:
            exe = self.exes[p]
            self.add(Row(p, 0, 8, 'runtime', 'Microsoft C runtime: the NULL segment, zeros; a write through a null '
                         'pointer changes it (R6001 at exit)', '', 'unsigned char[8]', True, PRIO_FACT))
            self.add(Row(p, 8, exe.null_end - 8, 'runtime', 'Microsoft C runtime: "%s"' % show_text(exe.cstring(8)),
                         '', 'char[%d]' % (exe.null_end - 8), True, PRIO_FACT))
        for prog, off, n, name, ctype, desc in KNOWN:
            kind = 'buffer' if 'char[' in ctype else 'variable'
            if prog == 'FINAL':
                self.from_final(off, lambda p, o: self.add(Row(p, o, n, kind, desc, name, ctype, True, PRIO_FACT)))
            else:
                self.add(Row(prog, off, n, kind, desc, name, ctype, True, PRIO_FACT))
        # FINAL's case state (the save editor) and its copy in the shared block
        for f in cv.BLOCK.fields:
            if f.ds:
                self.state_final.add(f.ds)
                name = 'g_' + ident(f.name)
                self.from_final(f.ds, lambda p, o: self.add(Row(p, o, f.size, 'variable', first_sentence(f.doc),
                                                                name, c_type(f), True, PRIO_FACT)))
        for sec in cv.SECTIONS:
            if not sec.ds:
                continue
            self.state_final.add(sec.ds)
            n = sec.count if isinstance(sec.count, int) else None
            sname = STRUCTS[sec.key]
            if n == 1:
                kind, ctype, length, desc = 'struct', 'struct %s' % sname, sec.rec.size, sec.title
            elif n:
                kind, ctype, length = 'table', 'struct %s[%d]' % (sname, n), sec.rec.size * n
                desc = '%s: %d of 0x%X bytes' % (sec.title, n, sec.rec.size)
            else:
                kind, ctype, length = 'table', 'struct %s[]' % sname, sec.rec.size
                desc = '%s: 0x%X bytes each, as many as %s says' % (sec.title, sec.rec.size, sec.count)
            name = 'g_' + sec.key + ('s' if n != 1 else '')
            self.from_final(sec.ds, lambda p, o: self.add(Row(p, o, length, kind, desc, name, ctype, n is not None,
                                                              PRIO_TABLE)))
        self.shared_block()

    def shared_block(self):
        exe = self.exes['COVERT']
        launcher = [(0, 'state', "the next program: an index into COVERT's program table; 0xFF quits"),
                    (1, 'sub', "the next program's sub-state"),
                    (2, 'gfx', 'the graphics: M MCGA/VGA, E EGA, T Tandy, C CGA'),
                    (3, 'snd', 'the sound card: A AdLib, I PC speaker, N none, R MT-32, T Tandy'),
                    (4, 'joy', 'nonzero: joystick and keyboard')]
        rows = []
        for off, name, desc in launcher:
            rows.append(Row('COVERT', SHARED_BLOCK + off, 1, 'variable', 'Shared block +%02X: %s' % (off, desc),
                            'env_' + name, 'unsigned char', True, PRIO_FACT))
        for f in cv.BLOCK.fields:
            r = Row('COVERT', SHARED_BLOCK + 0x10 + f.off, f.size, 'variable',
                    'Shared block +%02X: %s' % (0x10 + f.off, first_sentence(f.doc)), 'env_' + ident(f.name),
                    c_type(f), True, PRIO_FACT)
            if f.ds:
                r.notes.append('FINAL DS:%04X' % f.ds)
            rows.append(r)
        at = SHARED_BLOCK + 0x400
        rows.append(Row('COVERT', at, 0x28E, 'struct', "Shared state +400: the career (FINAL DS:7DF2), the save's"
                        ' first part after the block', 'env_career', 'struct career', True, PRIO_FACT))
        parts = []
        for off, n in [(0x9fa6, -1), (0xad6c, -2), (0x8bca, -3), (0x8294, 0x220), (0xa7be, 0x240), (0x188, 0x400),
                       (0x588, 0xc00), (0x1188, 0x3c0), (0x84b8, 0x700), (0xac20, 0x48), (0xae38, 0x40)]:
            sec = next(s for s in cv.SECTIONS if s.ds == off)
            parts.append('%s (FINAL DS:%04X, %s)' % (sec.title.lower(), off, {
                -1: 'participants x 0x30', -2: 'participants x 6', -3: 'events x 0x2C'}.get(n, '0x%X bytes' % n)))
        rows.append(Row('COVERT', at + 0x28E, exe.stack_lo - at - 0x28E, 'buffer',
                        'Shared state +68E: the rest of the state FINAL and GAME pass, in this order: ' + ', '.join(parts)
                        + ". The participants and events vary in number, so where each part begins does too; a big"
                        " case runs into COVERT's stack", 'env_parts', 'unsigned char[]', True, PRIO_FACT))
        for r in rows:
            r.sharing.add('block')
            self.add(r)

    def views(self):
        """The graphics library's views (0x12 bytes: page, x0, y0, x1, y1, mode, fg, bg, font) and the near
        pointers to them that the programs pass around: VIEWP(x) reads one at x; most follow their view."""
        for p in PORTED:
            exe = self.exes[p]
            views, ptrs = {}, {}

            def plausible(t):
                if not (0x40 <= t and t + 0x12 <= exe.init_end):
                    return False
                page, x0, y0, x1, y1 = struct.unpack_from('<5h', exe.ds, t)
                return 0 <= page < 16 and 0 <= x1 < 320 and 0 <= y1 < 200
            for off in range(0x40, exe.init_end - 0x14, 2):
                if exe.word(off + 0x12) == off and plausible(off):
                    views[off], ptrs[off + 0x12] = True, off
            for off, rs in self.refs_in[p].items():
                for r in rs:
                    t = exe.word(off) if r.width == 'ptr' else None
                    if t is not None and plausible(t):
                        views[t], ptrs[off] = True, t
                    elif r.width == 'view':
                        views.setdefault(off, plausible(off))
            for t, data in sorted(views.items()):
                what = 'A view (graphics library)'
                if data:
                    page, x0, y0, x1, y1 = struct.unpack_from('<5h', exe.ds, t)
                    what = 'A view of page %d at (%d,%d), %dx%d' % (page, x0, y0, x1 + 1, y1 + 1)
                self.add(Row(p, t, 0x12, 'struct', what, 'view_%04x' % t, 'struct view', True, PRIO_VIEW))
            for x, t in sorted(ptrs.items()):
                self.add(Row(p, x, 2, 'variable', 'Points to the view at DS:%04X%s' % (
                    t, ', right before it' if x == t + 0x12 else ''), 'pview_%04x' % t, 'struct view *', True,
                    PRIO_VIEW))

    def macro_rows(self):
        for p in PORTED:
            done = set()
            for name in list(self.src.macros[p]) + [n for q in ('FINAL', 'GAME') for n in self.src.macros[q]]:
                mac = self.src.macro(p, name)
                if not mac or mac.alias:
                    continue
                got = self.src.macro_base(p, mac)
                if not got or not got[3]:
                    continue
                o = self.maps.to(p, got[0], got[1])
                if o is None or (o, got[3]) in done:
                    continue
                if not any(r.record == name for r in self.refs_in[p].get(o, [])):
                    continue                                   # not used in this program
                done.add((o, got[3]))
                sname = MACRO_STRUCTS.get(name, '')
                self.add(Row(p, o, got[3], 'table', '%s (records of 0x%X bytes: %s())' % (
                    mac.comment or 'a table', got[3], name), 'g_' + (sname or name.lower()) + 's',
                    'struct %s[]' % sname if sname else '', False, PRIO_MACRO))
        for p in PORTED:
            for name, (val, com) in self.src.defines[p].items():
                rs = [r for r in self.refs_in[p].get(val, []) if r.how == 'define:' + name]
                if not rs:
                    continue
                kind, n, ctype, exact = shape(rs)
                self.add(Row(p, val, n, kind, com or name.lower().replace('_', ' '), name.lower(), ctype, exact,
                             PRIO_MACRO))

    def references(self):
        per_line = {}
        for r in self.src.refs:
            per_line.setdefault((r.file, r.line), set()).add((r.prog, r.off))
        for r in self.src.refs:
            r.alone = len(per_line[(r.file, r.line)]) == 1
            for p in PORTED:
                o = self.maps.to(p, r.prog, r.off)
                if o is None:
                    continue
                if r.how not in ('K', 'J') and (p != r.prog or not r.file.startswith('src/game/%s/' % p.lower())):
                    continue
                self.refs_in[p].setdefault(o, []).append(r)

    def ref_rows(self):
        for p in PORTED:
            exe = self.exes[p]
            for off, rs in sorted(self.refs_in[p].items()):
                text = exe.cstring(off)
                if all(r.width == 's?' for r in rs):
                    if text and any(show_text(text)[:10] in r.comment for r in rs):
                        self.add(Row(p, off, len(text) + 1, 'string', '"%s"' % show_text(text), '',
                                     'char[%d]' % (len(text) + 1), True, PRIO_STRING))
                    continue
                rs = [r for r in rs if r.width != 's?']
                if text is not None and any(r.width == 's' for r in rs) and \
                        not any(r.width in ('w', 'b', 'buf', 'ptr') for r in rs):
                    self.add(Row(p, off, len(text) + 1, 'string', '"%s"' % show_text(text), '',
                                 'char[%d]' % (len(text) + 1), True, PRIO_STRING))
                    continue
                if any(r.width == 'view' for r in rs):
                    continue                                    # views()
                kind, n, ctype, exact = shape(rs)
                if off >= exe.end:
                    kind = 'port'
                names = {'%04X' % off} | {'%04X' % o for q, o in self.maps.equivalents(p, off)}
                self.add(Row(p, off, n, kind, join_comments(rs, names), '', ctype, exact, PRIO_REF))

    def data_strings(self):
        for p in ORDER:
            exe = self.exes[p]
            used = sorted(self.refs_in[p])
            for off, s, likely in scan_strings(exe, exe.null_end):
                i = bisect.bisect_left(used, off)
                patched = i < len(used) and used[i] <= off + len(s)
                if not likely and not patched:
                    continue
                at = s.find(b';C_FILE_INFO')
                if at > 0:                                      # a byte of something else before it
                    off, s = off + at, s[at:]
                if RUNTIME_STRING.match(s):
                    self.add(Row(p, off, len(s) + 1, 'runtime', 'Microsoft C runtime: "%s"' % show_text(s), '',
                                 'char[%d]' % (len(s) + 1), True, PRIO_DATA))
                    continue
                self.add(Row(p, off, len(s) + 1, 'string', '"%s"' % show_text(s), '', 'char[%d]' % (len(s) + 1), True,
                             PRIO_STRING if patched else PRIO_DATA))

    def build(self):
        self.references()
        self.facts()
        self.views()
        self.macro_rows()
        self.ref_rows()
        self.data_strings()
        notes = {}
        for prog, off, what in self.src.ds_notes:
            for p in PORTED:
                o = self.maps.to(p, prog, off)
                if o is not None:
                    lst = notes.setdefault((p, o), [])
                    if what not in lst:
                        lst.append(what)
        out = []
        for p in ORDER:
            out += self.place(p, notes)
        out.append(self.bda_row())
        return out

    def bda_row(self):
        r = Row('BIOS', BDA_POINTER, 4, 'variable', "BIOS inter-application area (0040:00F0): a far pointer to "
                "COVERT's shared block (COVERT DS:04C0), which COVERT sets and every program reads", 'env_pointer',
                'unsigned char far *', True, PRIO_FACT)
        r.sharing.add('block')
        r.segment = 'BIOS data area'
        r.start = BDA_POINTER
        return r

    def place(self, p, notes):
        exe = self.exes[p]
        placed, starts = [], []

        def hits(r):
            i = bisect.bisect_left(starts, r.off)
            return [q for q in placed[max(0, i - 1):i + 1] if r.off < q.end and q.off < r.end]

        def put(r):
            i = bisect.bisect_left(starts, r.off)
            placed.insert(i, r)
            starts.insert(i, r.off)
        for r in sorted(self.cands[p], key=lambda r: (r.prio, r.off, -r.length)):
            if r.length <= 0:
                continue
            hit = hits(r)
            if not hit:
                put(r)
                continue
            q = hit[0]
            if q.off <= r.off and r.end <= q.end:              # inside a row placed before: a note there
                if q.prio >= PRIO_VIEW and r.prio <= PRIO_REF and r.desc and r.kind != 'string' and r.off != q.off:
                    note = '+%X: %s' % (r.off - q.off, r.desc[:100])
                    if note not in q.notes and len(q.notes) < 6:
                        q.notes.append(note)
                elif not q.desc and r.desc and r.prio <= PRIO_REF:
                    q.desc = r.desc
                continue
            if r.off < q.off and not r.exact:                  # a guess that runs into a known row: cut it
                r.length = q.off - r.off
                if not hits(r):
                    put(r)
            elif r.kind == 'string' and q.off <= r.off < q.end < r.end - 2:   # text after a known row's end
                cut = q.end - r.off
                r.off, r.length = q.end, r.length - cut
                text = exe.cstring(r.off)
                r.desc, r.ctype = '"%s"' % show_text(text), 'char[%d]' % r.length
                if not hits(r):
                    put(r)
        # rows of unknown length run to the next row, but not into another segment
        for i, r in enumerate(placed):
            if r.exact:
                continue
            nxt = placed[i + 1].off if i + 1 < len(placed) else 0x10000
            for limit in (exe.init_end, exe.stack_lo, exe.end):
                if r.off < limit:
                    nxt = min(nxt, limit)
            r.length = max(r.length, nxt - r.off)
        rows, pos = [], 0
        bounds = sorted({exe.null_end, exe.init_end, exe.stack_lo, exe.end})
        top = exe.end if p in ('COVERT', 'INTRO') else 0x10000
        for r in placed + [None]:
            stop = r.off if r is not None else top
            while pos < stop:
                cut = min([b for b in bounds if pos < b < stop] + [stop])
                rows.append(self.gap(p, exe, pos, cut))
                pos = cut
            if r is not None:
                rows.append(r)
                pos = max(pos, r.end)
        for r in rows:
            r.segment = exe.segment(r.off)
            r.start = exe.dgroup + r.off
            if r.off >= exe.end and r.kind != 'heap':
                r.kind, r.exact = 'port', False
                r.desc = "Port only, for a local (stack) variable of the original" + (': ' + r.desc if r.desc else '')
            others = self.maps.equivalents(p, r.off) if p in PORTED else set()
            if others:
                r.also |= {'%s:%04X' % x for x in others}
                r.sharing.add('library')
            fin = {r.off} if p == 'FINAL' else {f for q, f in others if q == 'FINAL'}
            if fin & self.state_final:
                r.sharing.add('state')
            ds = [n for n in notes.get((p, r.off), [])[:3] if n not in r.desc]
            if ds and r.prio >= PRIO_STRING and r.kind != 'string':
                r.desc = '; '.join(ds + ([r.desc] if r.desc else []))
            elif ds:
                r.notes += [n for n in ds if n not in r.notes]
            if not r.desc and r.notes:
                r.desc = r.notes.pop(0)
            if r.kind not in ('unidentified', 'heap', 'stack'):
                r.refs = [x for o in range(r.off, min(r.end, r.off + 0x1000)) for x in self.refs_in[p].get(o, [])]
        return rows

    def gap(self, p, exe, a, b):
        if exe.stack_lo <= a < exe.end:
            return Row(p, a, b - a, 'stack', 'The stack (SP from the header: %d bytes)%s' % (
                exe.stack_len, "; a big case's state runs into it" if p == 'COVERT' else ''), '', '', True, PRIO_FACT)
        if a >= exe.end:
            return Row(p, a, b - a, 'heap', "Above the stack: the near heap (malloc) can grow into it. The port "
                       "keeps the original's stack buffers at its top (kind: port)", '', '', True, PRIO_FACT)
        if a < exe.init_end:
            data = exe.ds[a:b]
            what = 'zeros' if not data.strip(b'\0') else ' '.join('%02X' % x for x in data[:8]) + \
                (' ..' if len(data) > 8 else '')
            return Row(p, a, b - a, 'unidentified', 'not identified (initialised: %s)' % what, '', '', True, PRIO_DATA)
        return Row(p, a, b - a, 'unidentified', 'not identified (uninitialised)', '', '', True, PRIO_DATA)


# ------------------------------------------------------------------------------------------- struct proposals
STOP = {'the', 'a', 'an', 'of', 'to', 'in', 'on', 'for', 'and', 'or', 'is', 'it', 'its', 'at', 'by', 'with', 'from',
        'as', 'be', 'this', 'that', 'when', 'if', 'not', 'fun', 'ds', 'he', 'his', 'one', 'then', 'so', 'no'}


def proposals(rows, maps):
    """Runs of neighbouring variables that the same functions use: likely one struct in the original (or
    globals declared together). The library's appear once (FINAL's, else GAME's), with where else they are.
    Returns [(program, name, rows, also)] and fills the rows' proposed_struct."""
    out, canon = [], {}                                  # (program, first offset) -> proposal
    for p in PORTED:
        rs = [r for r in rows if r.prog == p and r.kind == 'variable' and r.prio == PRIO_REF and r.refs]
        run = []

        def flush():
            if len(run) < 3:
                return
            span = run[-1].end - run[0].off
            same = maps.equivalents(p, run[0].off)
            for key in same:
                c = canon.get(key)
                if c and c[2][-1].end - c[2][0].off == span:  # the same variables in another program
                    c[3].append('%s DS:%04X' % (p, run[0].off))
                    members = {q.off - c[2][0].off: q.struct for q in c[2]}
                    for r in run:
                        r.struct = members.get(r.off - run[0].off, c[1] + '+%02X' % (r.off - run[0].off))
                    return
            funcs = {}
            for r in run:
                for f in {x.func for x in r.refs if x.func}:
                    funcs[f] = funcs.get(f, 0) + 1
            top = max(funcs, key=lambda f: (funcs[f], f)) if funcs else ''
            base = re.sub(r'^[a-z]+\d*_[0-9a-f]{4}_', '', top) or 'block'
            name = '%s_%s_%04x' % (p.lower(), ident(base).lower(), run[0].off)
            prop = (p, name, list(run), [])
            out.append(prop)
            canon[(p, run[0].off)] = prop
            used = set()
            for r in run:
                r.struct = '%s+%02X %s' % (name, r.off - run[0].off, member_name(r, r.off - run[0].off, used))
        for r in rs:
            fs = {x.func for x in r.refs if x.func}
            near = run and r.off - run[-1].end <= 2 and r.segment == run[-1].segment
            if near and fs & {x.func for q in run for x in q.refs if x.func}:
                run.append(r)
            else:
                flush()
                run = [r]
        flush()
    return out


def member_name(r, rel, used):
    words = [w.lower() for w in re.findall(r'[A-Za-z][a-z]+', r.desc.split(';')[0]) if w.lower() not in STOP][:3]
    n = ident(r.name or '_'.join(words))[:24] or 'w%02x' % rel
    if n in used:
        n = '%s_%02x' % (n, rel)
    used.add(n)
    return n


# ------------------------------------------------------------------------------------------- the outputs
COLUMNS = ['start_address', 'length', 'multiple_exes', 'description', 'program', 'ds_offset', 'segment', 'kind', 'length_is',
           'name', 'type', 'proposed_struct', 'sharing', 'also_in', 'notes', 'refs', 'first_ref']


def write_csv(rows, path):
    with open(path, 'w', newline='') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(COLUMNS)
        for r in rows:
            first = min(r.refs, key=lambda x: (x.file, x.line)) if r.refs else None
            w.writerow(['0x%05X' % r.start, r.length, 'true' if r.sharing else 'false', r.desc, r.prog,
                        '0x%04X' % r.off if r.prog != 'BIOS' else '', r.segment, r.kind,
                        'exact' if r.exact else 'at most', r.name, r.ctype, r.struct, ' '.join(sorted(r.sharing)),
                        ' '.join(sorted(r.also)), '; '.join(r.notes), len(r.refs),
                        '%s:%d' % (first.file, first.line) if first else ''])


HAND_STRUCTS = '''
/* The graphics library's view of a page, 0x12 bytes in the programs' initialised data (memory_map.csv:
 * rows "view_XXXX"). Most are followed by a near pointer to themselves ("pview_XXXX"), which is what the
 * programs pass to the library; the port's CaView (src/gfx/mgraphic.h) takes in that pointer as "self"
 * and 4 more bytes that nothing uses. */
struct view {
    int page;                   /* +00 index into the page table */
    int x0, y0;                 /* +02 +04 origin on the page */
    int x1, y1;                 /* +06 +08 clip limits relative to the origin (w-1, h-1) */
    int mode;                   /* +0A text: 1 opaque; bit 0 also draws the vpad rows */
    int fg;                     /* +0C text colour (colour codes in strings change it) */
    int bg;                     /* +0E opaque text's background */
    int font;                   /* +10 font number, from 1 (0: none) */
};

/* TAC.EXE: a room of the building (DS:A05E, 0x0E bytes each; tac_int.h ROOM) */
struct tac_room {
    unsigned char x, y, w, h;   /* +00 the room's cells */
    int opens_on[2];            /* +04 +06 rooms it opens on */
    int flags;                  /* +08 1 empty, 2 known, 0x10 ... */
    int type;                   /* +0A */
    int unknown_0c;             /* +0C */
};

/* TAC.EXE: a door (DS:96F8, 5 bytes each; tac_int.h DOOR) */
struct tac_door {
    unsigned char room[2];      /* +00 the rooms on its sides */
    unsigned char x, y;         /* +02 its cell */
    unsigned char direction;    /* +04 */
};

/* TAC.EXE: a kind of furniture (DS:019A, 0x14 bytes each; its name is the 12 bytes before; tac_int.h OBJ) */
struct tac_furniture {
    int sprite_x, sprite_y;     /* +00 +02 */
    int flags;                  /* +04 1 in the way, 2 opens, 4 bug, 8 photo, 0x10 door, 0x20 hides, 0x200 terminal */
    int room_types;             /* +06 */
    unsigned char unknown_08[12];
};

/* TAC.EXE: a grenade or trap (DS:9D78, 16 of 10 bytes; tac_int.h MIS) */
struct tac_missile {
    int x, y;                   /* +00 +02 pixels */
    int direction;              /* +04 */
    int frames;                 /* +06 to go (then -0x3F the bang .. 0; -9999 remote-controlled, -9998 booby trap) */
    int type;                   /* +08 0-2, +0x80 the guards'; -1 free */
};

/* TAC.EXE: a person (DS:C870, 0x1C bytes each: 0 the player, 1-8 the guards; tac_int.h MAN) */
struct tac_man {
    int flags;                  /* +00 0x80 in the building, 1 leaving the room, 2 hit, 4 crouching, 8 out of sight */
    int x, y;                   /* +02 +04 pixels: cell x 16 + 8 */
    int goal_x, goal_y;         /* +06 +08 the cell he goes to (-1 none) */
    int frame;                  /* +0A sprite frame */
    int facing;                 /* +0C 1 north .. 8 */
    int doing;                  /* +0E */
    int shooting;               /* +10 */
    int room;                   /* +12 */
    int waiting;                /* +14 */
    int noticed;                /* +16 has noticed the player for */
    int seen;                   /* +18 has seen him for */
    int out;                    /* +1A out of it for (9999: for good) */
};
'''


def struct_text(sname, rec, title):
    lines = ['/* %s (0x%X bytes; tools/cvsave.py) */' % (title, rec.size), 'struct %s {' % sname]
    fields = sorted(rec.fields, key=lambda f: f.off)
    i, pos = 0, 0
    while i < len(fields):
        f = fields[i]
        if f.off > pos:
            lines.append('    unsigned char gap_%02x[%d];' % (pos, f.off - pos))
        m = re.fullmatch(r'(\w+)\[0\]', f.name)
        if m:                                           # name[0], name[1], ... -> an array
            group = [f]
            while i + 1 < len(fields) and re.fullmatch(re.escape(m.group(1)) + r'\[\d+\]', fields[i + 1].name) and \
                    fields[i + 1].size == f.size and fields[i + 1].off == group[-1].off + f.size:
                i += 1
                group.append(fields[i])
            decl = '%s %s[%d];' % (c_type(f), m.group(1), len(group))
            end = group[-1].off + f.size
        else:
            t = c_type(f)
            base, dim = (t.split('[')[0], '[' + t.split('[')[1]) if '[' in t else (t, '')
            decl = '%s %s%s;' % (base, ident(f.name), dim)
            end = f.off + f.size
        lines.append('    %-28s /* +%02X %s */' % (decl, f.off, first_sentence(f.doc).replace('*/', '* /')))
        pos = max(pos, end)
        i += 1
    if pos < rec.size:
        lines.append('    unsigned char gap_%02x[%d];' % (pos, rec.size - pos))
    lines.append('};')
    return '\n'.join(lines)


def proposal_text(p, name, run, also):
    funcs = sorted({x.func for r in run for x in r.refs if x.func})
    odd = any(r.length == 2 and (r.off - run[0].off) % 2 for r in run)
    lines = ['/* %s DS:%04X..%04X%s; used by %s%s */' % (
        p, run[0].off, run[-1].end - 1, ''.join(', ' + a for a in also),
        ', '.join(funcs[:4]) + (' ..' if len(funcs) > 4 else ''),
        '. Words at odd offsets: /Zp1, or keep it in assembly' if odd else ''), 'struct %s {' % name]
    pos = run[0].off
    for r in run:
        if r.off > pos:
            lines.append('    unsigned char gap_%02x[%d];' % (pos - run[0].off, r.off - pos))
        decl = '%s %s;' % ('int' if r.length == 2 else 'unsigned char', r.struct.split(' ', 1)[1])
        lines.append('    %-28s /* +%02X %s */' % (decl, r.off - run[0].off,
                                                   (r.desc or '?')[:90].replace('*/', '* /')))
        pos = r.end
    lines.append('};')
    return '\n'.join(lines)


def write_structs(path, props):
    out = ["/* Covert Action's records as C structs for Microsoft C: 16-bit (int 2 bytes, long 4). In parts 1 and 2",
           " * no word lies at an odd offset, so C 5.1's default packing lays them out as here (no /Zp needed);",
           " * a proposal that has one says so.",
           ' * Generated by tools/memmap.py; memory_map.csv says where each one is in each program.',
           ' *',
           " * 1. The records the save editor documents: FINAL's case state, which GAME and the others share.",
           " * 2. The graphics library's view and TAC's records, from the port's macros.",
           ' * 3. Proposals: neighbouring variables the same functions use. Likely one struct in the original,',
           ' *    or globals declared one after the other; the member names are guesses from the comments. */', '']
    for key, sname in STRUCTS.items():
        sec = cv.SECTION.get(key)
        rec = sec.rec if sec else cv.CAREER
        out.append(struct_text(sname, rec, 'FINAL: ' + (sec.title if sec else key)))
        out.append('')
    out.append(struct_text('shared_block', cv.RecType('block', cv.BLOCK.size, cv.BLOCK.fields),
                           "COVERT.EXE DS:04D0: the shared block from +10 (the save's first 0x3F0 bytes)"))
    out.append(HAND_STRUCTS)
    out.append('/* ---------------------------------------------------------------- proposals */')
    for p, name, run, also in props:
        out.append('')
        out.append(proposal_text(p, name, run, also))
    open(path, 'w').write('\n'.join(out) + '\n')


def summary(builder, rows):
    out = []
    for p in ORDER:
        exe = builder.exes[p]
        rs = [r for r in rows if r.prog == p]
        known = sum(min(r.end, exe.end) - r.off for r in rs if r.off < exe.end and r.kind != 'unidentified')
        out.append((p, exe, len(rs), known))
    return out


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    game = sys.argv[1]
    outdir = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, 'docs', 'memory')
    os.makedirs(outdir, exist_ok=True)
    b = Builder(game)
    rows = b.build()
    props = proposals(rows, b.maps)
    write_csv(rows, os.path.join(outdir, 'memory_map.csv'))
    write_structs(os.path.join(outdir, 'structs.h'), props)
    print('program  DGROUP   data ends  stack          rows  identified')
    for p, exe, n, known in summary(b, rows):
        print('%-7s  0x%05X  DS:%04X    DS:%04X+%04X  %4d  %3d%% of DS:0000..%04X' % (
            p, exe.dgroup, exe.init_end, exe.stack_lo, exe.stack_len, n, 100 * known // exe.end, exe.end - 1))
    print('%d proposed structs; written to %s' % (len(props), outdir))


if __name__ == '__main__':
    main()
