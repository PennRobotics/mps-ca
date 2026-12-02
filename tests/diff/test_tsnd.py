#!/usr/bin/env python3
"""Differential test: the C port of TSOUND.CA (src/snd/tsound.c) against the
original driver run under Unicorn (tsnd_emu.py). Random sequences of sound
requests and timer interrupts; after every step the bytes written to the
sound chip, the timer mode, the BIOS chaining, the return values, the
driver's data segment and its code-segment variables must be identical.

usage: test_tsnd.py GAMEDIR [sequences] [first_seed]
Needs: build/libtsndshim.so (make difftest), pip unicorn."""
import ctypes, os, random, sys
sys.path.insert(0, os.path.dirname(__file__))
from tsnd_emu import TsndDriver

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

class Port:
    def __init__(self, file):
        lib = ctypes.CDLL(os.path.join(ROOT, 'build', 'libtsndshim.so'))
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
        assert self.h, 'the port does not accept this TSOUND.CA'
    def call(self, r, a1=0, a2=0, a3=0): return self.lib.shim_call(self.h, r, a1, a2, a3) & 0xFFFF
    def irq(self): return bool(self.lib.shim_irq(self.h))
    def handler(self): return self.lib.shim_handler(self.h)
    def divisor(self): return self.lib.shim_divisor(self.h)
    def ds(self): return ctypes.string_at(self.lib.shim_ds(self.h), 0x10000)
    def cs_vars(self): return ctypes.string_at(self.lib.shim_cs(self.h), 3)
    def log(self):
        buf = ctypes.create_string_buffer(1 << 20)
        n = self.lib.shim_log(self.h, buf, 1 << 20)
        return list(buf.raw[:n])

MUSIC = [2, 39, 40, 41, 42, 43]
SPECIAL = [0, 1, 3, 4, 12, 13, 15, 18, 23, 26, 27, 30, 33, 34, 37, 38, 44, 44, 44, 46]

def sequence(rnd):
    """a random session: init, then sound requests and interrupts"""
    steps = [('call', 0, 0, 0, 0)]
    for _ in range(rnd.randint(5, 25)):
        r = rnd.random()
        if r < 0.6:
            q = rnd.random()
            n = (rnd.choice(MUSIC) if q < 0.2 else rnd.choice(SPECIAL) if q < 0.55
                 else rnd.randint(0, 50))
            a2 = rnd.choice([0, 1, 2, 3, 4, 5, 6, rnd.randint(0, 20), rnd.randint(0, 0xFFFF)])
            a3 = rnd.choice([0, 1, 2, 3, rnd.randint(0, 20), rnd.randint(0, 0xFFFF)])
            # what the programs send: TAC the tension level 1-5 and 1-3, CHASE
            # the gear for the engines (the driver loops forever inside the
            # timer interrupt on some other values)
            if n == 44: a2, a3 = rnd.choice([0, 1, 2, 3, 4, 5, 5, 6]), rnd.choice([0, 1, 2, 3, 4])
            if n in (26, 27): a2 = rnd.choice([0, 1, 2, 3, 4, 5])
            steps.append(('call', 1, n, a2, a3))
        elif r < 0.64: steps.append(('call', 5, 0, 0, 0))
        elif r < 0.67: steps.append(('call', 3, 0, 0, 0))
        elif r < 0.70: steps.append(('call', 2, 0, 0, 0)); steps.append(('call', 0, 0, 0, 0))
        steps.append(('irq', rnd.choice([1, 2, 3, 5, 7, 17, 60, 200, 600, 1500])))
    return steps

# sequences written over sounds 19 and 20 (in both drivers' data) that use
# every command, a loop forever (F0) and a random byte written into the next
# note's length (F5), which no sound of the game's own has all of
def synthetic():
    a = bytearray([0xC0, 0x04, 0xA0, 0x21, 0xB0, 0x03, 0xD0, 0x0C, 0x90, 0x02, 0x05, 0x00,
                   0xF1, 0x03, 0x0A, 0x34, 0x01, 0xF4, 0x06, 0x00, 0x02, 0xE0, 0xF2,
                   0x05, 0xFF, 0xFF, 0x80, 0x00, 0x04, 0x10, 0x01, 0x80, 0x02,
                   0xF3, 0x00, 0x03, 0x20, 0x01, 0xF3, 0x01, 0xA0, 0x13, 0xF1, 0x01,
                   0xF5, 0x0F, 0x02, 0x00, 0x00, 0x05, 0x30, 0x01, 0x00])
    at = 0x17EC
    k = len(a) - 4                                     # the last note's length byte
    a[k - 2], a[k - 1] = (at + k) & 0xFF, (at + k) >> 8
    b = bytes([0xC0, 0x02, 0x02, 0x50, 0x01, 0xB0, 0x01, 0xF0])
    return [(at, bytes(a)), (0x17DE, b)]

def patch(drv, port, items):
    from tsnd_emu import DRV, DS_PARA
    for addr, data in items:
        drv.uc.mem_write((DRV + DS_PARA) * 16 + addr, data)
        ctypes.memmove(ctypes.addressof(port.lib.shim_ds(port.h).contents) + addr, data, len(data))

def directed(rnd):
    """the tension music through its levels, up and down, with the synthetic sounds"""
    steps = [('call', 0, 0, 0, 0)]
    for lvl in [1, 3, 5, 4, 5, 6, 2, 5, 1, 0, 4]:
        steps.append(('call', 1, 44, lvl, rnd.choice([1, 2, 3])))
        steps.append(('irq', rnd.choice([30, 200, 700])))
        steps.append(('call', 1, rnd.choice([19, 20, 19, 26, 27, 37]), rnd.choice([0, 1, 2, 3]), 0))
        steps.append(('irq', rnd.choice([1, 20, 300])))
        if steps[-2][2] == 37: steps.append(('call', 1, 38, 0, 0))
    return steps

def main():
    game = sys.argv[1]
    nseq = int(sys.argv[2]) if len(sys.argv) > 2 else 60
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    drv = TsndDriver(game)
    port = Port(drv.file)
    bad = 0
    total_irq = total_bytes = 0
    nsyn = max(1, nseq // 4)
    for s in range(first, first + nseq + nsyn):
        rnd = random.Random(s)
        drv.reset(); port.reset()
        steps = sequence(rnd)
        if s >= first + nseq:                          # the synthetic sounds and the tension levels
            steps = directed(rnd) + steps[1:]
        for i, st in enumerate(steps):
            if s >= first + nseq and i == 1: patch(drv, port, synthetic())
            chains_o = chains_p = 0
            err = None
            if st[0] == 'call':
                ax_o = drv.call(st[1], st[2], st[3], st[4])
                ax_p = port.call(st[1], st[2], st[3], st[4])
                if st[1] in (0, 2, 3, 5) and ax_o != ax_p: err = 'AX %04x vs %04x' % (ax_o, ax_p)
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
                err = 'chip writes differ at %d of %d/%d: %s vs %s' % (k, len(lo), len(lp),
                      [hex(x) for x in lo[max(0, k - 2):k + 6]], [hex(x) for x in lp[max(0, k - 2):k + 6]])
            elif chains_o != chains_p: err = 'BIOS chains %d vs %d' % (chains_o, chains_p)
            elif bool(drv.handler()) != bool(port.handler()): err = 'handler %d vs %d' % (drv.handler(), port.handler())
            elif drv.handler() and drv.divisor() != port.divisor(): err = 'PIT %04x vs %04x' % (drv.divisor(), port.divisor())
            else:
                do, dp = drv.ds(), port.ds()
                dd = [] if do == dp else [k for k in range(0x10000) if do[k] != dp[k]]
                if dd: err = 'DS differs at %s' % ', '.join('%04X:%02x/%02x' % (k, do[k], dp[k]) for k in dd[:8])
                elif drv.cs_vars() != port.cs_vars(): err = 'CS vars %s vs %s' % (drv.cs_vars().hex(), port.cs_vars().hex())
            drv.log.clear()
            if err:
                print('seq %d step %d %s: %s' % (s, i, st, err), flush=True); bad += 1; break
    print('%d of %d sequences identical (%d with synthetic sounds; %d interrupts, %d chip writes)'
          % (nseq + nsyn - bad, nseq + nsyn, nsyn, total_irq, total_bytes))
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
