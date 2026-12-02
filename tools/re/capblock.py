# capblock.py GAME CAP OUTDIR: run the original for a recorded check; OUTDIR/block.bin is the block it leaves
import sys, os
sys.path.insert(0, '/home/claude/covert-engine/tests/emu')
import record
game, cap, out = sys.argv[1:4]
c = record.read_cap(cap)
os.makedirs(out, exist_ok=True)
record.emulate(game, c, os.path.dirname(os.path.abspath(cap)), out)
print(open(os.path.join(out, 'captures.txt')).read().splitlines()[-1])
