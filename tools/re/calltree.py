# callees of GAME functions (from Ghidra's callers lists), with sizes and FINAL twins
import sys, json
fl = '/home/claude/work/ghidra/out/%s.functions.txt' % (sys.argv[1] if len(sys.argv) > 1 else 'GAME')
size, callees = {}, {}
for line in open(fl):
    a, name, sz, callers = (line.rstrip('\n').split('\t') + [''])[:4]
    size[name] = int(sz)
    for c in callers.split(','):
        if c: callees.setdefault(c, set()).add(name)
twins = dict(json.load(open('/home/claude/work/scripts/dsmap.json'))['functions'])
seen = set()
def walk(n, depth, maxd):
    if n in seen or depth > maxd: return
    seen.add(n)
    t = twins.get(n)
    print('  ' * depth + '%s %d%s' % (n, size.get(n, 0), (' = ' + t) if t else ''))
    if t: return                     # shared: already ported or library
    for c in sorted(callees.get(n, ())): walk(c, depth + 1, maxd)
for root in sys.argv[2:]:
    walk(root, 0, 6)
tot = sum(size.get(n, 0) for n in seen if n not in twins)
print('not shared: %d functions, %d bytes' % (len([n for n in seen if n not in twins]), tot))
