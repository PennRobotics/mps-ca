# portcalls.py ROOT... : the GAME port functions (g_XXXX_*) reachable from ROOT in src/game/game/*.c,
# with the files they live in (the code a program sharing GAME's code runs)
import re, sys, glob
defs = {}
for path in glob.glob('src/game/game/*.c'):
    src = open(path).read()
    for m in re.finditer(r'^(?:static )?[a-zA-Z0-9_ \*]+?\b(g_[0-9a-f]{4}_[a-z0-9_]+)\(([^)]*)\)\s*\{', src, re.M):
        start = m.end(); depth = 1; i = start
        while depth and i < len(src):
            depth += {'{': 1, '}': -1}.get(src[i], 0); i += 1
        defs[m.group(1)] = (path, src[start:i])
seen, todo = set(), list(sys.argv[1:])
while todo:
    f = todo.pop()
    if f in seen or f not in defs: continue
    seen.add(f)
    todo += re.findall(r'\b(g_[0-9a-f]{4}_[a-z0-9_]+)\(', defs[f][1])
for f in sorted(seen, key=lambda f: (defs[f][0], f)): print(defs[f][0].split('/')[-1], f)
