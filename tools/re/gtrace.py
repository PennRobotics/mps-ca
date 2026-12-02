#!/usr/bin/env python3
"""Trace which functions of a program run under the emulator (first call order, counts).
usage: gtrace.py GAMEDIR PROGRAM KEYS OUT [--env block.bin] [--state N] [--time HH:MM:SS]"""
import os, sys, struct, shutil, subprocess, tempfile, argparse, collections
sys.path.insert(0, '/home/claude/covert-engine/tests/emu')
import dosrun
from unicorn import UC_HOOK_CODE
ap = argparse.ArgumentParser()
ap.add_argument('game'); ap.add_argument('program'); ap.add_argument('keys'); ap.add_argument('out')
ap.add_argument('--env'); ap.add_argument('--state', type=int, default=0); ap.add_argument('--time', default='12:00:00')
ap.add_argument('--sound', default='N')
ap.add_argument('--probe', default='', help='dump DS at each entry of these functions (comma list)')
ap.add_argument('--no-trace', action='store_true')
ap.add_argument('--calls', help='log every call (capture, function, caller) to this file, except FUN_1000_* and runtime')
a = ap.parse_args()
prog = a.program.upper()
flist = '/home/claude/work/ghidra/out/%s.functions.txt' % prog.split('.')[0]
funcs = {}
for line in open(flist):
    ad, name, size, *rest = line.rstrip('\n').split('\t')
    seg, off = (int(x, 16) for x in ad.split(':'))
    funcs[(seg - 0x1000) * 16 + off] = name
os.makedirs(a.out, exist_ok=True)
keys = [dosrun.key_word(k) for k in a.keys.split(',') if k]
m = dosrun.Machine(a.game, a.out, keys, tuple(int(x) for x in a.time.split(':')))
exe = os.path.join(a.out, 'unpacked_' + prog)
subprocess.run(['/home/claude/covert-engine/build/catool', a.game, 'unexe', prog, exe], check=True, stdout=subprocess.DEVNULL)
tmpgame = tempfile.mkdtemp()
for f in os.listdir(a.game): os.symlink(os.path.join(os.path.abspath(a.game), f), os.path.join(tmpgame, f))
os.remove(dosrun.find_file(tmpgame, prog)); shutil.copy(exe, os.path.join(tmpgame, prog))
m.game = tmpgame
m.setup_covert(snd=a.sound)
if a.env:
    blk = bytearray(open(a.env, 'rb').read()[:dosrun.BLOCK_SIZE].ljust(dosrun.BLOCK_SIZE, b'\0'))
    cur = m.rd(dosrun.BLOCK, dosrun.BLOCK_SIZE)
    blk[2:5] = cur[2:5]; blk[0x60:0x66] = cur[0x60:0x66]
    m.wr(dosrun.BLOCK, blk)
order, counts = [], collections.Counter()
orig_run = m.run_program
def hooked_run(name, state):
    # hooks need the load segment: patch alloc order by computing it the same way run_program does
    return orig_run(name, state)
# install hooks lazily: wrap uc.emu_start the first time it is called for the program
real_start = m.uc.emu_start
installed = [False]
def start(begin, until, timeout=0, count=0):
    if not installed[0] and getattr(m, 'load_seg', None):
        base = m.load_seg * 16
        probes = set(x for x in a.probe.split(',') if x)
        pdir = os.path.join(a.out, 'probe'); os.makedirs(pdir, exist_ok=True)
        pn = [0]
        calls = open(a.calls, 'w') if a.calls else None
        def hk(uc, addr, size, ud):
            n = funcs[addr - base]
            if n not in counts: order.append((len(m.captures), n))
            counts[n] += 1
            if calls and not n.startswith('FUN_1000') and not n.startswith('thunk') and addr - base < 0xF70 + 0xdb00:
                sp = m.r(dosrun.UC_X86_REG_SS) * 16 + m.r(dosrun.UC_X86_REG_SP)
                ret = struct.unpack('<H', m.rd(sp, 2))[0]
                args = struct.unpack('<4h', m.rd(sp + 2, 8))
                calls.write('%03d %s from %04x args %s\n' % (len(m.captures), n, ret, ' '.join(str(x) for x in args)))
            if n in probes:
                ds = m.rd(m.dgroup_seg * 16, 0x10000)
                open(os.path.join(pdir, '%04d_%s.ds' % (pn[0], n)), 'wb').write(ds); pn[0] += 1
        for off in funcs:
            if a.no_trace and funcs[off] not in probes: continue
            m.uc.hook_add(UC_HOOK_CODE, hk, None, base + off, base + off)
        installed[0] = True
    return real_start(begin, until, timeout=timeout, count=count)
m.uc.emu_start = start
why = m.run_program(prog.lower(), a.state)
open(os.path.join(a.out, 'block.bin'), 'wb').write(m.rd(dosrun.BLOCK, dosrun.BLOCK_SIZE))
with open(os.path.join(a.out, 'trace.txt'), 'w') as f:
    for cap, n in order: f.write('%03d %s %d\n' % (cap, n, counts[n]))
with open(os.path.join(a.out, 'captures.txt'), 'w') as f:
    for i, (w_, c) in enumerate(m.captures): f.write('%03d %08x %s\n' % (i, c, w_))
print(why, len(m.captures), 'captures', len(order), 'functions')
shutil.rmtree(tmpgame)
