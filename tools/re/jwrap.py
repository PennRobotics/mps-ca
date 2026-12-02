# jwrap.py GMAP.c FUNC... : wrap the GAME data offsets (keys of the J map in GMAP.c) found in the named
# GAME port functions (src/game/game/*.c) in J(), so the code also runs in a program that shares it.
# Prints the wrapped constants whose offset differs in that program, for review.
import re, sys, glob
gm = {int(a, 16): int(b, 16) for a, b in re.findall(r'\{0x([0-9a-f]+), 0x([0-9a-f]+)\}', open(sys.argv[1]).read())}
want = set(sys.argv[2:])
for path in sorted(glob.glob('src/game/game/*.c')):
    src = open(path).read(); out = []; pos = 0; changed = False
    for m in re.finditer(r'^(?:static )?[a-zA-Z0-9_ \*]+?\b(g_[0-9a-f]{4}_[a-z0-9_]+)\(([^)]*)\)\s*\{', src, re.M):
        if m.group(1) not in want: continue
        start = m.end(); depth = 1; i = start
        while depth and i < len(src):
            depth += {'{': 1, '}': -1}.get(src[i], 0); i += 1
        body = src[start:i]
        def rep(t):
            v = int(t.group(0), 16)
            if v < 0x40 or v not in gm or gm[v] == v: return t.group(0)   # equal: a value, most likely
            if gm[v] != v:
                line = body[:t.start()].count('\n')
                print('%s %s: 0x%04x -> 0x%04x   %s' % (path.split('/')[-1], m.group(1), v, gm[v],
                      body.split('\n')[line].strip()[:90]))
            return 'J(%s)' % t.group(0)
        nb = re.sub(r'(?<![KJ]\()(?<![\w])0x[0-9a-fA-F]+\b', rep, body)
        out.append(src[pos:start]); out.append(nb); pos = i; changed = changed or nb != body
    if changed:
        out.append(src[pos:]); open(path, 'w').write(''.join(out))
