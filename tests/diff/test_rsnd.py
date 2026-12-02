#!/usr/bin/env python3
"""Differential test: the C port of RSOUND.CA (src/snd/rsound.c) against the
original driver run under Unicorn (rsnd_emu.py). Random sequences of sound
requests and timer interrupts; after every step the bytes written to the
MPU-401 (MIDI data and commands), the timer mode, the BIOS chaining, the
return values, the driver's data segment and its code-segment variables must
be identical.

usage: test_rsnd.py GAMEDIR [sequences] [first_seed]
Needs: build/librsndshim.so (make difftest), pip unicorn."""
import ctypes, os, random, sys
sys.path.insert(0, os.path.dirname(__file__))
from rsnd_emu import RsndDriver

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# data segment bytes that may differ: the driver's own stack (its timer code
# switches to DS:17E6)
IGNORE = [(0x15e6, 0x17e6)]
# CS:0048.. : old INT 8 and 0Ah vectors (8 bytes) and the saved SS:SP
# (CS:0055..0058) are machine-specific
CS_COMPARE = [8, 9, 10, 11, 12, 17, 18]

class Port:
    def __init__(self, file):
        lib = ctypes.CDLL(os.path.join(ROOT, 'build', 'librsndshim.so'))
        lib.shim_create.restype = ctypes.c_void_p
        lib.shim_create.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        for f in ('shim_destroy', 'shim_irq', 'shim_divisor', 'shim_handler'):
            getattr(lib, f).argtypes = [ctypes.c_void_p]
        lib.shim_call.argtypes = [ctypes.c_void_p] + [ctypes.c_int] * 4
        lib.shim_ds.restype = lib.shim_cs.restype = ctypes.POINTER(ctypes.c_uint8)
        lib.shim_ds.argtypes = lib.shim_cs.argtypes = [ctypes.c_void_p]
        lib.shim_log.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        self.lib, self.file = lib, file
        self.h = None
    def reset(self):
        if self.h: self.lib.shim_destroy(self.h)
        self.h = self.lib.shim_create(self.file, len(self.file))
        assert self.h, 'the port does not accept this RSOUND.CA'
    def call(self, r, a1=0, a2=0, a3=0): return self.lib.shim_call(self.h, r, a1, a2, a3) & 0xFFFF
    def irq(self): return bool(self.lib.shim_irq(self.h))
    def handler(self): return self.lib.shim_handler(self.h)
    def divisor(self): return self.lib.shim_divisor(self.h)
    def ds(self): return ctypes.string_at(self.lib.shim_ds(self.h), 0x10000)
    def cs_vars(self): return ctypes.string_at(self.lib.shim_cs(self.h), 0x13)
    def log(self):
        buf = ctypes.create_string_buffer(1 << 20)
        n = self.lib.shim_log(self.h, buf, 1 << 20)
        b = buf.raw[:n]
        return [(b[i], b[i + 1]) for i in range(0, n, 2)]

def diff_ds(a, b):
    return [k for k in range(0x10000) if a[k] != b[k] and not any(lo <= k < hi for lo, hi in IGNORE)]

MUSIC = [1, 2, 19, 20, 39, 40, 41, 42, 43]
SPECIAL = [26, 27, 35, 36, 37, 38, 44, 44, 44, 0]       # engines, pause/resume, tension music, stop

def sequence(rnd):
    """a random session: init, then sound requests and interrupts"""
    steps = [('call', 0, 0, 0, 0)]
    for _ in range(rnd.randint(5, 25)):
        r = rnd.random()
        if r < 0.55:
            q = rnd.random()
            n = (rnd.choice(MUSIC) if q < 0.3 else rnd.choice(SPECIAL) if q < 0.6
                 else rnd.randint(0, 54))
            a2 = rnd.choice([0, 1, 2, 3, 5, 8, rnd.randint(0, 20)])
            a3 = rnd.choice([0, 1, 2, rnd.randint(0, 9)])
            if n == 44: a2 = rnd.randint(0, 5)
            steps.append(('call', 1, n, a2, a3))
        elif r < 0.6: steps.append(('call', 5, 0, 0, 0))
        elif r < 0.62: steps.append(('call', 3, 0, 0, 0))
        elif r < 0.65: steps.append(('call', 2, 0, 0, 0)); steps.append(('call', 0, 0, 0, 0))
        steps.append(('irq', rnd.choice([1, 2, 5, 17, 60, 200, 600, 1500])))
    return steps

def main():
    game = sys.argv[1]
    nseq = int(sys.argv[2]) if len(sys.argv) > 2 else 40
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    drv = RsndDriver(game)
    port = Port(drv.file)
    bad = 0
    total_irq = total_bytes = 0
    for s in range(first, first + nseq):
        rnd = random.Random(s)
        drv.reset(); port.reset()
        for i, st in enumerate(sequence(rnd)):
            chains_o = chains_p = 0
            if st[0] == 'call':
                ax_o = drv.call(st[1], st[2], st[3], st[4])
                ax_p = port.call(st[1], st[2], st[3], st[4])
                if st[1] in (0, 2, 3, 5) and ax_o != ax_p:
                    print('seq %d step %d %s: AX %04x vs %04x' % (s, i, st, ax_o, ax_p)); bad += 1; break
            else:
                before = drv.chains
                for _ in range(st[1]):
                    chains_p += port.irq()
                    drv.irq()
                chains_o = drv.chains - before
                total_irq += st[1]
            lo, lp = drv.mpu, port.log()
            total_bytes += len(lo)
            err = None
            if lo != lp:
                k = next((j for j in range(min(len(lo), len(lp))) if lo[j] != lp[j]), min(len(lo), len(lp)))
                err = 'MPU writes differ at %d of %d/%d: %s vs %s' % (k, len(lo), len(lp), lo[k:k + 6], lp[k:k + 6])
            elif chains_o != chains_p: err = 'BIOS chains %d vs %d' % (chains_o, chains_p)
            elif drv.handler() != port.handler(): err = 'handler %d vs %d' % (drv.handler(), port.handler())
            elif drv.handler() and drv.divisor() != port.divisor(): err = 'PIT %04x vs %04x' % (drv.divisor(), port.divisor())
            else:
                do, dp = drv.ds(), port.ds()
                dd = diff_ds(do, dp)
                co, cp = drv.cs_vars(), port.cs_vars()
                if dd: err = 'DS differs at %s' % ', '.join('%04X:%02x/%02x' % (k, do[k], dp[k]) for k in dd[:8])
                elif any(co[k] != cp[k] for k in CS_COMPARE): err = 'CS vars %s vs %s' % (co.hex(), cp.hex())
            drv.mpu.clear()
            if err:
                print('seq %d step %d %s: %s' % (s, i, st, err)); bad += 1; break
    print('%d of %d sequences identical (%d interrupts, %d MPU-401 writes)' % (nseq - bad, nseq, total_irq, total_bytes))
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
