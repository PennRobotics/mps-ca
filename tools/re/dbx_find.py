# find the FINAL and CODE seeds of the DOSBox run: the port's CODE screen must match ref_b5.png (clock left out)
import subprocess, os, sys, numpy as np, tempfile, shutil
from PIL import Image
G = '/home/claude/game_zip/covertac'; C = '/home/claude/covert-engine/build/covert'
ref = np.asarray(Image.open('/tmp/dbxcap/ref_b5.png').convert('RGB')).astype(int)
mask = np.ones((200, 320), bool); mask[0:9, 0xf8:0x140] = False     # the clock
t1, t2 = int(open('/tmp/dbx_t1').read()), int(open('/tmp/dbx_t2').read())
env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
def run(args, d):
    os.makedirs(d, exist_ok=True)
    subprocess.run([C, G, '--save-dir', d] + args + ['--capture', d], env=env, capture_output=True)
best = None
for d1 in range(-5, 25):
    s1 = (t1 + d1 + 28800) & 0x7fff
    fd = tempfile.mkdtemp()
    run(['--test-keys', 'space,down,down,enter,down,enter,down,down,enter', '--seed', str(s1)], fd)
    for d2 in range(-3, 8):
        s2 = (t2 + d2 + 28800) & 0x7fff
        cd = tempfile.mkdtemp()
        run(['--test-keys', 'esc', '--kbhit', '1', '--seed', str(s2), '--env', os.path.join(fd, 'block.bin')], cd)
        p = os.path.join(cd, '000.png')
        if os.path.exists(p):
            a = np.asarray(Image.open(p).convert('RGB')).astype(int)
            n = int((np.any(a != ref, axis=2) & mask).sum())
            if best is None or n < best[0]: best = (n, s1, s2, d1, d2)
            if n == 0: print('match: FINAL seed', s1, 'CODE seed', s2, 'offsets', d1, d2); shutil.copy(p, '/tmp/dbx_port_match.png'); sys.exit(0)
        shutil.rmtree(cd)
    shutil.rmtree(fd)
print('no exact match; best', best)
