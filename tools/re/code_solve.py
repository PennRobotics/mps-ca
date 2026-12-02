# code_solve.py DSFILE: the keys that decode CODE's message (cipher letter, reading), commonest first
import sys, struct
ds = open(sys.argv[1], 'rb').read()
cipher = ds[0x105a:0x105a + 26]; plain = ds[0x1078:0x1078 + 26]; guess = ds[0x1096:0x1096 + 26]
count = struct.unpack_from('<26h', ds, 0x1ac0)
pairs = []
for i in range(26):
    c = cipher[i] - 65
    if count[c] > 0 and guess[c] != plain[i]:
        pairs.append((count[c], chr(c + 97), chr(plain[i] + 32)))
pairs.sort(reverse=True)
print(','.join('%s,%s' % (a, b) for _, a, b in pairs))
print('level', struct.unpack_from('<h', ds, 0x1d72)[0], 'used', sum(1 for x in count if x > 0), file=sys.stderr)
