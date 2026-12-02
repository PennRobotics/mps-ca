#!/usr/bin/env python3
"""Differential test: the C port of ISOUND.CA (src/snd/isound.c) against the
original driver run under Unicorn (isnd_emu.py). Random sequences of sound
requests and timer interrupts; after every step the bytes written to the PC
speaker's ports, the timer mode, the BIOS chaining, the return values, the
driver's data segment and its tick count must be identical. Sound 28 makes
the original wait inside the call while the timer runs: the port must want
the same number of interrupts before the program goes on.

usage: test_isnd.py GAMEDIR [sequences] [first_seed]
Needs: build/libisndshim.so (make difftest), pip unicorn."""
import ctypes, os, random, sys
sys.path.insert(0, os.path.dirname(__file__))
from isnd_emu import IsndDriver, MAX_WAIT

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

class Port:
    def __init__(self, file):
        lib = ctypes.CDLL(os.path.join(ROOT, 'build', 'libisndshim.so'))
        lib.shim_create.restype = ctypes.c_void_p
        lib.shim_create.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        for f in ('shim_destroy', 'shim_irq', 'shim_divisor', 'shim_handler', 'shim_waiting'):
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
        assert self.h, 'the port does not accept this ISOUND.CA'
    def call(self, r, a1=0, a2=0, a3=0): return self.lib.shim_call(self.h, r, a1, a2, a3) & 0xFFFF
    def waiting(self): return bool(self.lib.shim_waiting(self.h))
    def irq(self): return bool(self.lib.shim_irq(self.h))
    def handler(self): return self.lib.shim_handler(self.h)
    def divisor(self): return self.lib.shim_divisor(self.h)
    def ds(self): return ctypes.string_at(self.lib.shim_ds(self.h), 0x10000)
    def cs_vars(self): return ctypes.string_at(self.lib.shim_cs(self.h), 2)
    def log(self):
        buf = ctypes.create_string_buffer(1 << 20)
        n = self.lib.shim_log(self.h, buf, 1 << 20)
        b = buf.raw[:n]
        return [(b[i] + 0x40, b[i + 1]) for i in range(0, n, 2)]

TONES = [5, 13, 14, 15, 18, 19, 20, 30, 45]
SPECIAL = [0, 1, 26, 27, 28, 31, 35, 37, 38, 37, 38]   # stop, engines, wait, looping, pause/resume

def sequence(rnd):
    """a random session: init, then sound requests and interrupts"""
    steps = [('call', 0, 0, 0, 0)]
    for _ in range(rnd.randint(5, 25)):
        r = rnd.random()
        if r < 0.6:
            q = rnd.random()
            n = (rnd.choice(TONES) if q < 0.25 else rnd.choice(SPECIAL) if q < 0.5
                 else rnd.randint(0, 50))
            a2 = rnd.choice([0, 1, 2, 3, 4, 5, 8, rnd.randint(0, 20), rnd.randint(0, 0xFFFF)])
            steps.append(('call', 1, n, a2, 0))
        elif r < 0.64: steps.append(('call', 5, 0, 0, 0))
        elif r < 0.66: steps.append(('call', 3, 0, 0, 0))
        elif r < 0.69: steps.append(('call', 2, 0, 0, 0)); steps.append(('call', 0, 0, 0, 0))
        steps.append(('irq', rnd.choice([1, 2, 3, 5, 7, 17, 60, 200, 600, 1500])))
    return steps

def main():
    game = sys.argv[1]
    nseq = int(sys.argv[2]) if len(sys.argv) > 2 else 60
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    drv = IsndDriver(game)
    port = Port(drv.file)
    bad = hung = 0
    total_irq = total_bytes = total_wait = 0
    for s in range(first, first + nseq):
        rnd = random.Random(s)
        drv.reset(); port.reset()
        for i, st in enumerate(sequence(rnd)):
            chains_o = chains_p = 0
            err = None
            if st[0] == 'call':
                before = drv.chains
                ax_o = drv.call(st[1], st[2], st[3], st[4])
                ax_p = port.call(st[1], st[2], st[3], st[4])
                waits = 0
                while port.waiting() and waits < MAX_WAIT:     # sound 28: the timer runs on
                    chains_p += port.irq()
                    waits += 1
                chains_o = drv.chains - before
                total_wait += drv.wait_irqs
                if drv.hung:                                   # paused mid-sound: both wait forever
                    if not port.waiting(): err = 'the original waits forever, the port %d interrupts' % waits
                    else:
                        hung += 1
                        drv.log.clear(); port.log()
                        break
                elif st[1] in (0, 5) and ax_o != ax_p: err = 'AX %04x vs %04x' % (ax_o, ax_p)
                elif waits != drv.wait_irqs: err = 'waited %d vs %d interrupts' % (drv.wait_irqs, waits)
            else:
                before = drv.chains
                for _ in range(st[1]):
                    chains_p += port.irq()
                    drv.irq()
                chains_o = drv.chains - before
                total_irq += st[1]
            lo, lp = drv.log, port.log()
            total_bytes += len(lo)
            if err: pass
            elif lo != lp:
                k = next((j for j in range(min(len(lo), len(lp))) if lo[j] != lp[j]), min(len(lo), len(lp)))
                err = 'port writes differ at %d of %d/%d: %s vs %s' % (k, len(lo), len(lp), lo[k:k + 6], lp[k:k + 6])
            elif chains_o != chains_p: err = 'BIOS chains %d vs %d' % (chains_o, chains_p)
            elif bool(drv.handler()) != bool(port.handler()): err = 'handler %d vs %d' % (drv.handler(), port.handler())
            elif drv.handler() and drv.divisor() != port.divisor(): err = 'PIT %04x vs %04x' % (drv.divisor(), port.divisor())
            else:
                do, dp = drv.ds(), port.ds()
                dd = [] if do == dp else [k for k in range(0x10000) if do[k] != dp[k]]
                if dd: err = 'DS differs at %s' % ', '.join('%04X:%02x/%02x' % (k, do[k], dp[k]) for k in dd[:8])
                elif drv.cs_vars() != port.cs_vars(): err = 'ticks %s vs %s' % (drv.cs_vars().hex(), port.cs_vars().hex())
            drv.log.clear()
            if err:
                print('seq %d step %d %s: %s' % (s, i, st, err), flush=True); bad += 1; break
    print('%d of %d sequences identical (%d interrupts, %d in sound 28, %d speaker writes; '
          '%d end with sound 28 waiting forever in both)' % (nseq - bad, nseq, total_irq, total_wait, total_bytes, hung))
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
