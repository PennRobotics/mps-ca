# wrap FINAL data-segment constants in K() inside the library functions GAME shares
import json, re, glob, sys
m = json.load(open('/home/claude/work/scripts/dsmap.json'))
m2 = json.load(open('/home/claude/work/scripts/dsmap_GAME.json'))
keys = {int(k, 16) for k in m['pairs']} | {int(k, 16) for k in m2['pairs']}
EXTRA_KEYS = {0xa7c4, 0x9faa, 0x1194, 0x4c8f, 0x4e47, 0x5003, 0x5005}
keys |= EXTRA_KEYS
shared = set()
names = [f for g, f in m['functions']] + [sp[5] for sp in m2['spans']] + ['FUN_1100_9443']
for f in names:
    mm = re.match(r'FUN_(\w{4})_(\w{4})$', f)
    if mm: shared.add(mm.group(2) if mm.group(1) == '1100' else '1000_' + mm.group(2))
dry = '--apply' not in sys.argv
NOT_ADDR = {('f_75f9_substitute', 0x100), ('f_8f74_dialog', 0x3b00), ('f_99b8_get_key', 0x4838)}   # sizes / key codes that look like addresses
report = []
for path in sorted(glob.glob('/home/claude/covert-engine/src/game/final/*.c')):
    src = open(path).read()
    out = []; pos = 0
    for fm in re.finditer(r'^[a-zA-Z][^\n;]*\b(f_([0-9a-f]{4})_\w+|f1000_([0-9a-f]{4})_\w+)\s*\([^;{]*\)\s*\{', src, re.M):
        key = fm.group(2) or ('1000_' + fm.group(3))
        if key not in shared: continue
        start = fm.end()
        depth, i = 1, start
        while depth:
            c = src[i]
            depth += c == '{'; depth -= c == '}'; i += 1
        body = src[start:i]
        def rep(mo):
            v = int(mo.group(0), 16)
            pre = body[max(0, mo.start() - 2):mo.start()]
            if pre.endswith('K('): return mo.group(0)
            if (fm.group(1), v) in NOT_ADDR: return mo.group(0)
            if v in keys and v >= 0x100:
                report.append((path.split('/')[-1], fm.group(1), mo.group(0), 'wrap'))
                return 'K(%s)' % mo.group(0)
            if v >= 0x100: report.append((path.split('/')[-1], fm.group(1), mo.group(0), 'left'))
            return mo.group(0)
        nb = re.sub(r'0x[0-9a-fA-F]+\b', rep, body)
        out.append(src[pos:start]); out.append(nb); pos = i
    out.append(src[pos:])
    if not dry: open(path, 'w').write(''.join(out))
from collections import Counter
print(Counter(r[3] for r in report))
for r in report:
    if r[3] == 'left': print('  left %-10s %-28s %s' % r[:3])
