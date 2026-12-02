#!/usr/bin/env python3
"""Differential test: the C port of ASOUND.CA (src/snd/asound.c) against the
original driver run under Unicorn (snd_emu.py). Random sequences of sound
requests and timer interrupts; after every step the OPL register writes,
the timer mode, the BIOS chaining, the return values, the driver's data
segment and its code-segment variables must be identical.

usage: test_snd.py GAMEDIR [sequences] [first_seed]
Needs: build/libsndshim.so (make difftest), pip unicorn."""
import ctypes, os, random, sys
sys.path.insert(0, os.path.dirname(__file__))
from snd_emu import SndDriver

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# data segment bytes that may differ: the driver's own stack (it switches to
# DS:226A in its interrupt code) and the timing-loop measurements
IGNORE = [(0x206a, 0x226a)]
# CS:0BB4.. : old INT 8 vector (4), saved SS:SP (0BBE..0BC5) are machine-specific
CS_COMPARE = [4, 5, 6, 7, 8, 9]

class Port:
    def __init__(self, file):
        lib = ctypes.CDLL(os.path.join(ROOT, 'build', 'libsndshim.so'))
        lib.shim_create.restype = ctypes.c_void_p
        lib.shim_create.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        for f in ('shim_destroy',): getattr(lib, f).argtypes = [ctypes.c_void_p]
        for f in ('shim_irq', 'shim_divisor', 'shim_handler'):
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
        assert self.h, 'the port does not accept this ASOUND.CA'
    def call(self, r, a1=0, a2=0, a3=0): return self.lib.shim_call(self.h, r, a1, a2, a3) & 0xFFFF
    def irq(self): return bool(self.lib.shim_irq(self.h))
    def handler(self): return self.lib.shim_handler(self.h)
    def divisor(self): return self.lib.shim_divisor(self.h)
    def ds(self): return ctypes.string_at(self.lib.shim_ds(self.h), 0x10000)
    def cs_vars(self): return ctypes.string_at(self.lib.shim_cs(self.h), 0x12)
    def log(self):
        buf = ctypes.create_string_buffer(1 << 20)
        n = self.lib.shim_log(self.h, buf, 1 << 20)
        b = buf.raw[:n]
        return [(b[i], b[i + 1]) for i in range(0, n, 2)]

def diff_ds(a, b):
    out = []
    for k in range(0x10000):
        if a[k] != b[k] and not any(lo <= k < hi for lo, hi in IGNORE):
            out.append(k)
    return out

FINAL_SOUNDS = [1, 2, 19, 20, 40, 41, 42, 43]
SPECIAL = [26, 27, 35, 36, 37, 38, 44, 44, 44]       # engines, pause/resume, tension music

def sequence(rnd):
    """a random session: init, then sound requests and interrupts"""
    steps = [('call', 0, rnd.randint(0, 3), 0, 0)]
    for _ in range(rnd.randint(5, 25)):
        r = rnd.random()
        if r < 0.55:
            q = rnd.random()
            n = (rnd.choice(FINAL_SOUNDS) if q < 0.35 else rnd.choice(SPECIAL) if q < 0.6
                 else rnd.randint(0, 46))
            a2 = rnd.choice([0, 1, 2, 3, 5, 8, rnd.randint(0, 20)])
            a3 = rnd.choice([0, 1, 2, rnd.randint(0, 9)])
            if n == 44: a2 = rnd.randint(0, 5)
            steps.append(('call', 1, n, a2, a3))
        elif r < 0.6: steps.append(('call', 5, 0, 0, 0))
        elif r < 0.63: steps.append(('call', 2, 0, 0, 0)); steps.append(('call', 0, 0, 0, 0))
        steps.append(('irq', rnd.choice([1, 2, 5, 17, 60, 200, 600])))
    return steps

def main():
    game = sys.argv[1]
    nseq = int(sys.argv[2]) if len(sys.argv) > 2 else 40
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    drv = SndDriver(game)
    port = Port(drv.file)
    bad = 0
    total_irq = total_writes = 0
    for s in range(first, first + nseq):
        rnd = random.Random(s)
        drv.reset(); port.reset()
        for i, st in enumerate(sequence(rnd)):
            if st[0] == 'call':
                ax_o = drv.call(st[1], st[2], st[3], st[4])
                ax_p = port.call(st[1], st[2], st[3], st[4])
                if st[1] in (0, 2, 5) and ax_o != ax_p:
                    print('seq %d step %d %s: AX %04x vs %04x' % (s, i, st, ax_o, ax_p)); bad += 1; break
                chains_o = chains_p = 0
            else:
                chains_o = chains_p = 0
                before = drv.chains
                for _ in range(st[1]):
                    chains_p += port.irq()
                    drv.irq()
                chains_o = drv.chains - before
                total_irq += st[1]
            lo, lp = drv.opl, port.log()
            total_writes += len(lo)
            err = None
            if lo != lp:
                k = next((j for j in range(min(len(lo), len(lp))) if lo[j] != lp[j]), min(len(lo), len(lp)))
                err = 'OPL writes differ at %d of %d/%d: %s vs %s' % (k, len(lo), len(lp), lo[k:k + 4], lp[k:k + 4])
            elif chains_o != chains_p: err = 'BIOS chains %d vs %d' % (chains_o, chains_p)
            elif drv.handler() != port.handler(): err = 'handler %d vs %d' % (drv.handler(), port.handler())
            elif drv.handler() and drv.divisor() != port.divisor(): err = 'PIT %04x vs %04x' % (drv.divisor(), port.divisor())
            else:
                dd = diff_ds(drv.ds(), port.ds())
                co, cp = drv.cs_vars(), port.cs_vars()
                if dd: err = 'DS differs at %s' % ', '.join('%04X:%02x/%02x' % (k, drv.ds()[k], port.ds()[k]) for k in dd[:8])
                elif any(co[k] != cp[k] for k in CS_COMPARE): err = 'CS vars %s vs %s' % (co.hex(), cp.hex())
            drv.opl.clear()
            if err:
                print('seq %d step %d %s: %s' % (s, i, st, err)); bad += 1; break
    print('%d of %d sequences identical (%d interrupts, %d OPL writes)' % (nseq - bad, nseq, total_irq, total_writes))
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
