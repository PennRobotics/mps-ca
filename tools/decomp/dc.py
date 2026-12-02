#!/usr/bin/env python3
"""The DOS decompilation: build, check, progress. See dos/DECOMP.md.

  python3 tools/decomp/dc.py build CODE [GAME=DIR]   build dos/CODE in DOSBox, check it, write PROGRESS.md
  python3 tools/decomp/dc.py diff CODE NAME|OFFSET   the C version beside the original, instruction by instruction
  python3 tools/decomp/dc.py new CODE NAME|OFFSET    start a C version: C<offset>.C with the assembly in a comment
  python3 tools/decomp/dc.py rename CODE OLD NEW     rename a function or a variable everywhere in dos/CODE
  python3 tools/decomp/dc.py progress                the summary of every program (dos/PROGRESS.md)

GAME is the folder with your Covert Action files (CODE.EXE and the rest); give it once, it is
remembered (build/decomp.json). The compiler is dos/MSC51 (tools/dosbuild.py install), or MSC=DIR.

States of a function: asm (its .ASM gives the original bytes; every function starts here),
C nn% (a C version, C<offset>.C, used in CODEF.EXE; nn = how much of it matches the original's
instructions), C 100% (it compiles to the original bytes) and linked (CODE.EXE uses it)."""
import difflib
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from decomp import compare, mz, omf, x86          # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
DOS = os.path.join(ROOT, 'dos')
STATE = os.path.join(ROOT, 'build', 'decomp.json')
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import dosbuild                                          # noqa: E402


# ------------------------------------------------------------------------------------- settings
def settings():
    try:
        return json.load(open(STATE))
    except (OSError, ValueError):
        return {}


def save_settings(s):
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    json.dump(s, open(STATE, 'w'), indent=1, sort_keys=True)


def args_and_options(argv):
    opts, rest = {}, []
    for a in argv:
        if '=' in a and a.split('=')[0].upper() in ('GAME', 'MSC'):
            k, v = a.split('=', 1)
            opts[k.upper()] = v
        else:
            rest.append(a)
    return rest, opts


def game_dir(opts, prog):
    s = settings()
    d = opts.get('GAME') or os.environ.get('GAME') or s.get('game')
    if not d:
        sys.exit('where are your Covert Action files? add GAME=/path/to/them (it is remembered)')
    d = os.path.abspath(os.path.expanduser(d))
    if not os.path.exists(os.path.join(d, prog + '.EXE')):
        sys.exit('%s: no %s.EXE there' % (d, prog))
    if s.get('game') != d:
        s['game'] = d
        save_settings(s)
    return d


# ------------------------------------------------------------------------------------- the program
class Func:
    def __init__(self, off, size, name):
        self.off, self.size, self.name = off, size, name
        self.c = None                  # the C file that defines it
        self.state = 'asm'
        self.match = None              # percent
        self.linked = False
        self.note = ''


class Prog:
    def __init__(self, prog):
        self.prog = prog.upper()
        self.dir = os.path.join(DOS, self.prog)
        if not os.path.exists(os.path.join(self.dir, 'FUNCS.TXT')):
            sys.exit('%s: no FUNCS.TXT (import the program first: python3 tools/decomp/importer.py %s GAMEDIR)'
                     % (self.dir, self.prog))
        self.funcs = []
        for ln in open(os.path.join(self.dir, 'FUNCS.TXT')):
            ln = ln.split('#')[0].split()
            if len(ln) >= 3:
                self.funcs.append(Func(int(ln[0], 16), int(ln[1]), ln[2]))
        self.by_name = {f.name: f for f in self.funcs}
        self.by_off = {f.off: f for f in self.funcs}
        self.out = os.path.join(ROOT, 'build', 'dos', self.prog)
        self.mps_files = sorted(n[:-4] for n in os.listdir(self.dir) if re.match(r'MPS[A-Z]?\.ASM$', n))

    def find(self, key):
        if key in self.by_name:
            return self.by_name[key]
        try:
            return self.by_off[int(key, 16)]
        except ValueError:
            sys.exit('%s: no function %s in FUNCS.TXT' % (self.prog, key))
        except KeyError:
            sys.exit('%s: no function at _TEXT:%s in FUNCS.TXT' % (self.prog, key))

    def c_files(self):
        return sorted(n for n in os.listdir(self.dir) if re.match(r'C[0-9A-F]{4}\.C$', n, re.I))

    def link_file(self, exe, objs):
        text = '+\n'.join(objs) + '\n%s.EXE\n%s.MAP /MAP /NOD /EXEPACK\nSLIBCR+LIBH\n;\n' % (exe, exe)
        path = os.path.join(self.dir, exe + '.LNK')
        if not os.path.exists(path) or open(path, newline='').read().replace('\r\n', '\n') != text:
            open(path, 'w', newline='\r\n').write(text)


# ------------------------------------------------------------------------------------- symbols
def map_publics(path):
    """{name: linear image address} from a LINK /MAP file."""
    out = {}
    if not os.path.exists(path):
        return out
    text = open(path, encoding='latin-1').read().replace('\r', '')
    part = text.split('Publics by Value')[-1] if 'Publics by Value' in text else text
    for seg, off, name in re.findall(r'^ ([0-9A-F]{4}):([0-9A-F]{4})\s+(?:Abs\s+)?(\S+)\s*$', part, re.M):
        out[name] = (int(seg, 16), int(off, 16))
    return out


class Places:
    """Where the original has each name: the matching build's map (its layout is the original's)."""
    def __init__(self, P, exe):
        self.syms = map_publics(os.path.join(P.out, P.prog + '.MAP'))
        self.exe = exe
        self.text = exe.cs * 16
        self.dgroup = exe.dgroup

    def linear(self, name):
        s = self.syms.get(name)
        return None if s is None else s[0] * 16 + s[1]

    def frame_of(self, name):
        s = self.syms.get(name)
        return None if s is None else s[0]


def placed(P, places, obj, start_lin):
    """The C object's _TEXT as LINK would make it at image offset start_lin, and the image offsets
    it relocates. Returns (bytes, relocs, problems)."""
    s = obj.segment('_TEXT')
    data = bytearray(s.data)
    relocs, problems = set(), []
    for seg in obj.segments:
        if seg.name in ('_DATA', 'CONST', '_BSS') and seg.length:
            problems.append('it defines %d bytes in %s (string literals or static/initialised variables): '
                            'use names from %s.H instead' % (seg.length, seg.name, P.prog))
    for name, size, _ in obj.communals:
        problems.append('it defines %s (a variable without extern)' % name)
    for at, f in sorted(s.fixups.items()):
        kind, tgt = f.target
        if kind == 'ext':
            T = places.linear(tgt)
            tframe = places.frame_of(tgt)
            if T is None:
                problems.append('%s is not in the original (no such public in %s.MAP)' % (tgt, P.prog))
                continue
        elif kind == 'seg' and tgt == '_TEXT':
            T = start_lin + f.disp
            tframe = places.text >> 4
        elif kind == 'grp' and tgt == 'DGROUP':
            T = places.dgroup + f.disp
            tframe = places.dgroup >> 4
        else:
            problems.append('a reference to %s %s' % (kind, tgt))
            continue
        if kind == 'ext':
            T += f.disp
        fm = f.frame[0] if f.frame else 5
        if fm == 1:
            fbase = places.dgroup
        elif fm == 4:
            fbase = places.text
        else:
            fbase = tframe * 16
        loc = start_lin + at
        old = struct.unpack_from('<H', data, at)[0] if f.size >= 2 else data[at]
        if f.kind == 'off':
            v = (T - (loc + 2) if f.rel else T - fbase) + old
            struct.pack_into('<H', data, at, v & 0xFFFF)
        elif f.kind == 'seg':
            struct.pack_into('<H', data, at, tframe)
            relocs.add(loc)
        elif f.kind == 'ptr':
            struct.pack_into('<HH', data, at, (T - fbase + old) & 0xFFFF, tframe)
            relocs.add(loc + 2)
        elif f.kind == 'lo':
            data[at] = ((T - (loc + 1)) if f.rel else (T - fbase)) & 0xFF
        else:
            problems.append('a fixup MSC does not write (%s)' % f.kind)
    return bytes(data), relocs, problems


def instructions(code, base):
    out = []
    a = 0
    while a < len(code):
        ins = x86.insn(code, a)
        if ins is None:
            out.append('db %02x' % code[a])
            a += 1
            continue
        out.append('%s %s' % (ins.mnemonic, ins.op_str))
        a += ins.size
    return out


def similarity(orig, new):
    a, b = instructions(orig, 0), instructions(new, 0)
    return difflib.SequenceMatcher(None, a, b, autojunk=False).ratio() * 100


# ------------------------------------------------------------------------------------- build
def check_c(P, exe, places, objdir):
    """Each C version against the original; {C file: (objects it replaces, whole match, placeable)}."""
    img = exe.image
    out = {}
    for cf in P.c_files():
        start = int(cf[1:5], 16)
        objp = os.path.join(objdir, cf[:-2].upper() + '.OBJ')
        first = P.by_off.get(start)
        if first is None:
            print('%s: FUNCS.TXT has no function at _TEXT:%04X' % (cf, start))
            continue
        if not os.path.exists(objp):
            first.note = '%s did not compile' % cf
            continue
        obj = omf.Module(open(objp, 'rb').read())
        if obj.segment('_TEXT') is None:
            first.note = '%s has no code' % cf
            continue
        pubs = sorted((off, n[1:]) for n, (seg, off) in obj.publics.items() if seg == '_TEXT')
        covered = []
        k = P.funcs.index(first)
        for i, (off, name) in enumerate(pubs):
            f = P.by_name.get(name)
            if f is None:
                print('%s: %s is not in FUNCS.TXT (rename it there too, or use its name)' % (cf, name))
                continue
            covered.append((off, f))
        covered.sort(key=lambda x: x[0])
        names = [f.name for _, f in covered]
        expect = [f.name for f in P.funcs[k:k + len(covered)]]
        if names != expect:
            print('%s: it must hold %s in this order, starting at _TEXT:%04X (it has %s)'
                  % (cf, ', '.join(expect) or 'the function', start, ', '.join(names)))
            continue
        start_lin = places.text + start
        code, relocs, problems = placed(P, places, obj, start_lin)
        total = sum(f.size for _, f in covered)
        orig = img[start_lin:start_lin + total]
        orig_rel = set(r for r in exe.relocs if start_lin <= r < start_lin + total)
        whole = code == orig and relocs == orig_rel and not problems
        for i, (off, f) in enumerate(covered):
            last = i + 1 == len(covered)
            end = covered[i + 1][0] if not last else len(code)
            mine = code[off:end]
            theirs = img[start_lin + (f.off - start):start_lin + (f.off - start) + f.size]
            f.c = cf
            f.state = 'C'
            notes = list(problems)
            if last and len(code) % 2 == 0 and mine == theirs + b'\x90':
                mine = mine[:-1]                       # the pad the compiler gives an odd-sized module
                notes.append('it ends at an odd address in the middle of its module: it links once the '
                             'next function is in the same C file')
            if mine == theirs and not problems:
                f.match = 100.0
            else:
                f.match = min(99.9, similarity(theirs, mine))
            f.note = '; '.join(notes)
        placeable = whole and len(code) == total
        out[cf] = ([f for _, f in covered], placeable)
    return out


def objects(P, use_c):
    """The link order: MPS's first part, DATA, the functions (asm or C), MPS's other parts."""
    objs, done = [P.mps_files[0], 'DATA'], set()
    for f in P.funcs:
        if f.name in done:
            continue
        cf = use_c.get(f.name)
        if cf:
            objs.append(cf[:-2].upper())
            done.update(g.name for g in use_c['#' + cf])
        else:
            objs.append('F%04X' % f.off)
    return objs + P.mps_files[1:]


def run_make(P, msc):
    for n in (P.prog + '.EXE', P.prog + 'F.EXE'):
        p = os.path.join(P.out, n)
        if os.path.exists(p):
            os.remove(p)
    rc = dosbuild.make(msc, ['/I'], src=P.dir, out=P.out, quiet=True)     # /I: on past errors
    log = open(os.path.join(P.out, 'MAKE.LOG'), encoding='latin-1').read().replace('\r', '') \
        if os.path.exists(os.path.join(P.out, 'MAKE.LOG')) else ''
    return rc, log


def build(prog, opts):
    P = Prog(prog)
    gd = game_dir(opts, P.prog)
    msc = dosbuild.find_msc(opts['MSC']) if 'MSC' in opts else dosbuild.DEFAULT_MSC
    if not dosbuild.has_compiler(msc):
        sys.exit('no compiler in %s: python3 tools/dosbuild.py install ARCHIVE (or MSC=DIR)' % msc)
    orig_bytes = open(os.path.join(gd, P.prog + '.EXE'), 'rb').read()
    exe = mz.Exe(orig_bytes)
    prev = settings().get('linked', {}).get(P.prog, {})
    # 1. objects, and both programs with the link lists of last time
    use_c = {}
    for cf in P.c_files():
        start = int(cf[1:5], 16)
        if start in P.by_off:
            use_c[P.by_off[start].name] = cf
    funcs_of_c = {cf: n for cf, n in prev.items() if cf in P.c_files()}
    prev_f = settings().get('functional', {}).get(P.prog, {})
    first_f = {}
    for cf in P.c_files():
        if int(cf[1:5], 16) in P.by_off:
            first_f[cf] = prev_f.get(cf) or [P.by_off[int(cf[1:5], 16)].name]
    P.link_file(P.prog, objects(P, link_map(P, funcs_of_c)))
    P.link_file(P.prog + 'F', objects(P, link_map(P, first_f)))
    rc, log = run_make(P, msc)
    compile_errors = [ln for ln in log.split('\n') if re.search(r'\.(c|asm|h|inc)\(\d+\)\s*:.*\b(error|fatal)', ln, re.I)]
    places = Places(P, exe)
    if not places.syms:
        print(log)
        sys.exit('%s.MAP is missing: the build failed (see %s)' % (P.prog, os.path.join(P.out, 'MAKE.LOG')))
    # 2. the C versions
    res = check_c(P, exe, places, P.out)
    linked = {cf: [f.name for f in fs] for cf, (fs, ok) in res.items() if ok}
    functional = {cf: [f.name for f in fs] for cf, (fs, ok) in res.items()}
    again = linked != funcs_of_c or functional != first_f or \
        not os.path.exists(os.path.join(P.out, P.prog + 'F.EXE'))
    P.link_file(P.prog, objects(P, link_map(P, linked)))
    P.link_file(P.prog + 'F', objects(P, link_map(P, functional)))
    if again:
        rc, log = run_make(P, msc)
    errors = compile_errors + [ln for ln in log.split('\n') if re.search(r'\berror\b|fatal', ln, re.I)
                               and 'Errors' not in ln and ln not in compile_errors]
    s = settings()
    s.setdefault('linked', {})[P.prog] = linked
    s.setdefault('functional', {})[P.prog] = functional
    save_settings(s)
    for cf, names in linked.items():
        for n in names:
            P.by_name[n].linked = True
    # 3. the programs
    built = os.path.join(P.out, P.prog + '.EXE')
    if os.path.exists(built):
        r = compare.compare(orig_bytes, open(built, 'rb').read())
        verdict = compare.describe(r, P.prog + '.EXE')
    else:
        r, verdict = None, '%s.EXE: not built (see %s)' % (P.prog, os.path.join(P.out, 'MAKE.LOG'))
    fx = os.path.join(P.out, P.prog + 'F.EXE')
    if os.path.exists(fx):
        bad = calls_land(fx, os.path.join(P.out, P.prog + 'F.MAP'))
        fverdict = '%sF.EXE: built (C wherever there is C); every near call lands on a function' % P.prog \
            if not bad else '%sF.EXE: built, but %d calls land where no function starts (%s)' % (
                P.prog, len(bad), ', '.join(bad[:4]))
    else:
        fverdict = '%sF.EXE: not built' % P.prog
    for ln in errors[:20]:
        print(ln)
    report(P, verdict, fverdict, r)
    print(verdict)
    print(fverdict)
    print('progress: %s' % os.path.relpath(os.path.join(P.dir, 'PROGRESS.md')))
    for f in P.funcs:
        if f.note:
            print('%s (%s): %s' % (f.name, f.c or 'C', f.note))
    return 0 if r and r['same_program'] and not errors else 1


def calls_land(exe_path, map_path):
    """The near calls in a built program that go where its map has no public: what a code address
    written as a number in the assembly would do once C versions of other sizes move things."""
    e = mz.Exe(open(exe_path, 'rb').read())
    pubs = {}
    for name, (seg, off) in map_publics(map_path).items():
        pubs[seg * 16 + off] = name
    text = e.cs * 16
    starts = sorted(a for a in pubs if a < e.dgroup and pubs[a].startswith('_') and a >= text)
    bad = []
    for i, a in enumerate(starts):
        if a >= text + e.ip:
            break                                       # the runtime
        end = starts[i + 1] if i + 1 < len(starts) else text + e.ip
        p = a
        while p < end:
            ins = x86.insn(e.image, p)
            if ins is None:
                break
            if ins.bytes[0] == 0xE8 and x86.target(ins) not in pubs:
                bad.append('%s+%X' % (pubs[a], p - a))
            p += ins.size
    return bad


def link_map(P, sets):
    """{function name: C file, '#C file': [functions]} for objects()."""
    out = {}
    for cf, names in sets.items():
        fs = [P.by_name[n] for n in names if n in P.by_name]
        if not fs:
            continue
        for f in fs:
            out[f.name] = cf
        out['#' + cf] = fs
    return out


# ------------------------------------------------------------------------------------- report
def report(P, verdict, fverdict, r):
    total = sum(f.size for f in P.funcs)
    in_c = [f for f in P.funcs if f.state == 'C']
    exact = [f for f in in_c if f.match == 100.0]
    linked = [f for f in P.funcs if f.linked]

    def pct(fs):
        return 100.0 * sum(f.size for f in fs) / total if total else 0
    lines = ['# %s.EXE: decompilation progress' % P.prog, '',
             'Written by `python3 tools/decomp/dc.py build %s`; see [../DECOMP.md](../DECOMP.md).' % P.prog, '',
             '| | functions | bytes of C code | |',
             '|---|---|---|---|',
             '| assembly that gives the original bytes | %d of %d | %d | 100%% |' % (len(P.funcs), len(P.funcs), total),
             '| C version (CODEF.EXE uses it) | %d | %d | %.1f%% |' % (len(in_c), sum(f.size for f in in_c), pct(in_c)),
             '| C that compiles to the original bytes | %d | %d | %.1f%% |' % (len(exact), sum(f.size for f in exact), pct(exact)),
             '| ... and linked into %s.EXE | %d | %d | %.1f%% |' % (P.prog, len(linked), sum(f.size for f in linked), pct(linked)),
             '', verdict.replace('\n  ', '; '), '', fverdict, '',
             'The MicroProse segment (%s) was assembly in the original too.' % ', '.join(n + '.ASM' for n in P.mps_files), '',
             '| _TEXT | bytes | function | state | match | |', '|---|---|---|---|---|---|']
    for f in P.funcs:
        st = 'linked' if f.linked else ('C 100%' if f.match == 100.0 else ('C' if f.state == 'C' else 'asm'))
        m = '' if f.match is None else '%.1f%%' % f.match
        lines.append('| %04X | %d | %s | %s | %s | %s |' % (f.off, f.size, f.name, st, m, f.note.replace('|', '/')))
    open(os.path.join(P.dir, 'PROGRESS.md'), 'w').write('\n'.join(lines) + '\n')
    data = {'program': P.prog, 'bytes': total, 'functions': len(P.funcs), 'c': len(in_c), 'c_bytes': sum(f.size for f in in_c),
            'exact': len(exact), 'exact_bytes': sum(f.size for f in exact), 'linked': len(linked),
            'linked_bytes': sum(f.size for f in linked), 'verdict': verdict, 'same_program': bool(r and r['same_program']),
            'identical_file': bool(r and r['file']),
            'per_function': [{'off': f.off, 'size': f.size, 'name': f.name, 'match': f.match, 'linked': f.linked}
                             for f in P.funcs]}
    s = settings()
    s.setdefault('progress', {})[P.prog] = data
    save_settings(s)
    summary()


def summary():
    s = settings().get('progress', {})
    lines = ['# Decompilation progress', '', 'Per program: `python3 tools/decomp/dc.py build PROG`; see [DECOMP.md](DECOMP.md).', '',
             '| program | functions | in C | C exact | linked | bytes in C | exact | the build |', '|---|---|---|---|---|---|---|---|']
    for p in sorted(s):
        d = s[p]
        b = d['bytes'] or 1
        lines.append('| [%s](%s/PROGRESS.md) | %d | %d | %d | %d | %.1f%% | %.1f%% | %s |' % (
            p, p, d['functions'], d['c'], d['exact'], d['linked'], 100.0 * d['c_bytes'] / b,
            100.0 * d['exact_bytes'] / b,
            'identical file' if d['identical_file'] else ('same program' if d['same_program'] else 'differs')))
    open(os.path.join(DOS, 'PROGRESS.md'), 'w').write('\n'.join(lines) + '\n')


# ------------------------------------------------------------------------------------- diff, new
def diff(prog, key, opts):
    P = Prog(prog)
    f = P.find(key)
    gd = game_dir(opts, P.prog)
    exe = mz.Exe(open(os.path.join(gd, P.prog + '.EXE'), 'rb').read())
    places = Places(P, exe)
    cf = None
    for c in P.c_files():
        p = os.path.join(P.out, c[:-2].upper() + '.OBJ')
        if os.path.exists(p) and '_' + f.name in omf.Module(open(p, 'rb').read()).publics:
            cf = c
    if not cf:
        if any(int(c[1:5], 16) == f.off for c in P.c_files()):
            sys.exit('C%04X.C: not compiled yet, or it does not define %s (dc.py build %s)' % (f.off, f.name, P.prog))
        sys.exit('%s has no C version yet: python3 tools/decomp/dc.py new %s %s' % (f.name, P.prog, f.name))
    objp = os.path.join(P.out, cf[:-2].upper() + '.OBJ')
    obj = omf.Module(open(objp, 'rb').read())
    start = int(cf[1:5], 16)
    code, relocs, problems = placed(P, places, obj, places.text + start)
    pubs = sorted((off, n[1:]) for n, (seg, off) in obj.publics.items() if seg == '_TEXT')
    off = next((o for o, n in pubs if n == f.name), None)
    if off is None:
        sys.exit('%s does not define %s' % (cf, f.name))
    nxt = min([o for o, n in pubs if o > off] + [len(code)])
    mine = code[off:nxt]
    lin = places.text + f.off
    theirs = exe.image[lin:lin + f.size]
    a = listing(theirs, lin - places.text)
    b = listing(mine, lin - places.text)
    sm = difflib.SequenceMatcher(None, [x[1] for x in a], [x[1] for x in b], autojunk=False)
    print('%s: _TEXT:%04X, %d bytes; C: %d bytes; %s' % (f.name, f.off, f.size, len(mine),
                                                         'the same bytes' if mine == theirs else 'differs'))
    print('%-46s | %s' % ('original', cf))
    for op, i1, i2, j1, j2 in sm.get_opcodes():
        n = max(i2 - i1, j2 - j1)
        for k in range(n):
            left = a[i1 + k] if i1 + k < i2 else None
            right = b[j1 + k] if j1 + k < j2 else None
            mark = ' ' if op == 'equal' else ('|' if left and right else ('<' if left else '>'))
            lt = '%04X %s' % left if left else ''
            rt = '%04X %s' % right if right else ''
            print('%-46s %s %s' % (lt[:46], mark, rt))
    for p in problems:
        print('note:', p)


def listing(code, base):
    out, a = [], 0
    while a < len(code):
        ins = x86.insn(code, a)
        if ins is None:
            out.append((base + a, 'db %02x' % code[a]))
            a += 1
            continue
        t = '%s %s' % (ins.mnemonic, ins.op_str)
        out.append((base + a, t))
        a += ins.size
    return out


def new(prog, key):
    P = Prog(prog)
    f = P.find(key)
    path = os.path.join(P.dir, 'C%04X.C' % f.off)
    if os.path.exists(path):
        sys.exit('%s exists' % path)
    asm = open(os.path.join(P.dir, 'F%04X.ASM' % f.off), newline='').read().replace('\r\n', '\n')
    body = asm[asm.index('proc near'):asm.index('endp')] if 'proc near' in asm else asm
    body = '\n'.join(' * ' + ln.rstrip() for ln in body.split('\n')[1:-1])
    text = '''/* C%04X.C - %s, _TEXT:%04X (%d bytes): the C version of F%04X.ASM.
 * Build and check: python3 tools/decomp/dc.py build %s; compare: dc.py diff %s %s
 *
%s
 */
#include "%s.H"

int %s()
{
}
''' % (f.off, f.name, f.off, f.size, f.off, P.prog, P.prog, f.name, body, P.prog, f.name)
    open(path, 'w', newline='\r\n').write(text)
    print('wrote %s' % os.path.relpath(path))


# ------------------------------------------------------------------------------------- rename
def rename(prog, old, new_name):
    P = Prog(prog)
    if not re.match(r'^[A-Za-z_][A-Za-z0-9_]*$', new_name):
        sys.exit('%s: not a C name' % new_name)
    pat_c = re.compile(r'\b%s\b' % re.escape(old))
    pat_a = re.compile(r'\b_%s\b' % re.escape(old))
    hit = 0
    for n in sorted(os.listdir(P.dir)):
        path = os.path.join(P.dir, n)
        if not os.path.isfile(path) or not n.upper().endswith(('.ASM', '.C', '.H', '.TXT', '.INC')):
            continue
        t = open(path, newline='').read()
        u = pat_a.sub('_' + new_name, t)
        if n.upper().endswith(('.C', '.H', '.TXT')):
            u = pat_c.sub(new_name, u)
        else:                                          # .ASM comments name it without the _
            u = ''.join(pat_c.sub(new_name, ln) if ln.lstrip().startswith(';') else ln
                        for ln in u.splitlines(True))
        if u != t:
            open(path, 'w', newline='').write(u)
            hit += 1
    print('%s -> %s in %d files' % (old, new_name, hit))


def main():
    rest, opts = args_and_options(sys.argv[1:])
    cmd = rest[0] if rest else ''
    if cmd == 'build' and len(rest) == 2:
        sys.exit(build(rest[1], opts))
    elif cmd == 'diff' and len(rest) == 3:
        diff(rest[1], rest[2], opts)
    elif cmd == 'new' and len(rest) == 3:
        new(rest[1], rest[2])
    elif cmd == 'rename' and len(rest) == 4:
        rename(rest[1], rest[2], rest[3])
    elif cmd == 'progress':
        summary()
        print(open(os.path.join(DOS, 'PROGRESS.md')).read())
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
