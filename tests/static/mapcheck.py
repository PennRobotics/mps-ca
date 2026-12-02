#!/usr/bin/env python3
"""mapcheck.py: every data offset a program can reach through shared code has an address there.

The library code is written against FINAL's data segment (offsets in K()), GAME's clue code
against GAME's (offsets in J()); each other program looks them up in its own map (dsmap.c,
gmap.c) and stops the game when one is missing ("... has no address in this program"). This
check preprocesses the sources, follows the calls (and any use of a function's name, which
covers function pointers) from each program's run function, and lists the K() and J()
offsets in reachable code that its maps do not have, and the calls of K() and J() with an
offset worked out at run time (looked up as they are; these are listed for review).

usage: mapcheck.py [--verbose]   (from the top of the source tree; exit 1 on a missing offset)"""
import os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, 'src')
PROGS = {'GAME': 'game', 'TAC': 'tac', 'BUG': 'bug', 'CHASE': 'chase', 'CODE': 'code'}
verbose = '--verbose' in sys.argv

def cfiles():
    for d, _, fs in os.walk(SRC):
        for f in sorted(fs):
            if f.endswith('.c'): yield os.path.join(d, f)

def preprocess(path):
    sdl = subprocess.run(['sdl2-config', '--cflags'], capture_output=True, text=True).stdout.split()
    out = subprocess.run(['cc', '-E', '-std=c11', '-I' + SRC] + sdl + [path], capture_output=True, text=True)
    if out.returncode: sys.exit('mapcheck: cannot preprocess %s\n%s' % (path, out.stderr))
    # keep the lines that come from the file itself
    keep, cur = [], None
    for line in out.stdout.split('\n'):
        m = re.match(r'# (\d+) "([^"]+)"', line)
        if m: cur = os.path.abspath(m.group(2)); continue
        keep.append(line if cur == os.path.abspath(path) else '')
    return '\n'.join(keep)

FUNC = re.compile(r'(?:^|\n)[ \t]*((?:static\s+|inline\s+|extern\s+)*)[A-Za-z_][\w\s\*]*?\b([A-Za-z_]\w*)\s*\(([^;{}()]*(?:\([^()]*\)[^;{}()]*)*)\)\s*\{')
def functions(text):
    """(name, static) -> body of each top-level function (brace matching; strings and chars skipped)."""
    res, pos = {}, 0
    while True:
        m = FUNC.search(text, pos)
        if not m: break
        name, i, depth = m.group(2), m.end(), 1
        static = 'static' in m.group(1)
        if name in ('if', 'while', 'for', 'switch', 'return', 'sizeof'):
            pos = m.end(); continue
        while depth and i < len(text):
            c = text[i]
            if c in '"\'':
                q = c; i += 1
                while i < len(text) and text[i] != q: i += 2 if text[i] == '\\' else 1
            elif c == '{': depth += 1
            elif c == '}': depth -= 1
            i += 1
        res.setdefault((name, static), []).append(text[m.end():i])
        pos = i
    return res

# calls that cannot happen in a program: (program, caller) -> callees
ADVISOR = {'f_ac84_start', 'f_add0_step', 'f_ad42_end', 'f_7afe_face'}
DEAD = {}
for p in ('TAC', 'BUG', 'CHASE', 'CODE'):
    # the dialog's talking head (DS:98E0, set only by FINAL's character creation): these
    # programs' copies of the dialog call empty functions there (TAC 10E8:D0AE-D0B0, BUG
    # 10E8:6E7A-6E7C, CHASE 10DF:403A-403C, CODE 10B4:1CAC-1CAE)
    DEAD[(p, 'f_8f74_dialog')] = ADVISOR

def table_offsets():
    """the data offsets in case.c's STATE_FIELDS (second numbers) and STATE_PARTS (first)"""
    t = open(os.path.join(SRC, 'game', 'final', 'case.c')).read()
    f = t[t.index('STATE_FIELDS[STATE_NFIELDS] = {'):]; f = f[:f.index('};')]
    q = t[t.index('STATE_PARTS[STATE_NPARTS] = {'):]; q = q[:q.index('};')]
    return sorted({int(b, 16) for a, b in re.findall(r'\{(0x[0-9a-f]+), (0x[0-9a-f]+)\}', f)} |
                  {int(a, 16) for a, b in re.findall(r'\{(0x[0-9a-f]+), (-?\w+)\}', q)})
TABLE_OFFS = table_offsets()

def load_map(path, sym):
    t = open(path).read()
    t = t[t.index(sym + '[]'):]
    t = t[:t.index('};')]
    return {int(a, 16): int(b, 16) for a, b in re.findall(r'\{0x([0-9a-fA-F]+), 0x([0-9a-fA-F]+)\}', t)}

def main():
    os.chdir(ROOT)
    # a function is its name, or file:name when static; a name used in a file means that
    # file's static function of the name if there is one
    bodies, statics, globs, home = {}, {}, set(), {}
    for path in cfiles():
        rel = os.path.relpath(path, ROOT)
        for (name, static), bs in functions(preprocess(path)).items():
            key = '%s:%s' % (rel, name) if static else name
            bodies.setdefault(key, []).extend(bs)
            home[key] = rel
            if static: statics.setdefault(rel, set()).add(name)
            else: globs.add(name)
    ident = re.compile(r'\b([A-Za-z_]\w*)\b')
    edges = {}
    for n, bs in bodies.items():
        rel, out = home[n], set()
        for b in bs:
            for x in ident.findall(b):
                if x in statics.get(rel, ()): k = '%s:%s' % (rel, x)
                elif x in globs: k = x
                else: continue
                if k != n: out.add(k)
        edges[n] = out
    lit = re.compile(r'\b([JK])\(\s*(0x[0-9a-fA-F]+|\d+)\s*\)')
    call = re.compile(r'\b([JK])\(')
    bad = 0
    for prog, d in PROGS.items():
        kmap = load_map('src/game/%s/dsmap.c' % d, '%s_dsmap' % d)
        gmap = load_map('src/game/%s/gmap.c' % d, '%s_gmap' % d) if os.path.exists('src/game/%s/gmap.c' % d) else None
        seen, todo, via = set(), ['%s_run' % d], {}
        while todo:
            n = todo.pop(0)
            if n in seen or n not in bodies: continue
            seen.add(n)
            for x in sorted(edges[n] - DEAD.get((prog, n), set())):
                via.setdefault(x, n)
                todo.append(x)
        def path(f):
            p = [f]
            while p[-1] in via and len(p) < 30: p.append(via[p[-1]])
            return ' <- '.join(p)
        missing, computed = {}, set()
        for n in sorted(seen):
            for b in bodies[n]:
                for kind, v in lit.findall(b):
                    off = int(v, 0)
                    m = kmap if kind == 'K' else gmap
                    if kind == 'J' and prog != 'GAME' and gmap is None:
                        missing.setdefault((kind, off), set()).add(n)    # GAME code without a GAME map
                    elif m is not None and off not in m:
                        missing.setdefault((kind, off), set()).add(n)
                if len(call.findall(b)) > len(lit.findall(b)): computed.add(n)
        # the state hand-off looks its fields and regions up from tables
        if seen & {'f_a2f6_save_state', 'f_a6dd_load_state'}:
            for off in TABLE_OFFS:
                if kmap is not None and off not in kmap:
                    missing.setdefault(('K', off), set()).add('STATE_FIELDS/STATE_PARTS')
            computed -= {'f_a2f6_save_state', 'f_a6dd_load_state'}
        for (kind, off), fs in sorted(missing.items()):
            bad += 1
            print('%s: %s(0x%04x) has no address (in %s)' % (prog, kind, off, ', '.join(sorted(fs))))
            if '--why' in sys.argv: print('    ' + path(sorted(fs)[0]))
        if verbose:
            print('%s: %d functions reachable; offsets worked out at run time in: %s' % (prog, len(seen), ', '.join(sorted(computed)) or '-'))
    print('mapcheck: %s' % ('%d offsets missing' % bad if bad else 'every reachable K() and J() offset has an address'))
    return 1 if bad else 0

sys.exit(main())
