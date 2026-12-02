#!/usr/bin/env python3
"""Differential test: the C port of MGRAPHIC against the original driver
code (run under Unicorn). Random inputs, byte-exact comparison of pages,
caller memory, sprite pool, return values and DAC.

usage: test_mgr.py GAMEDIR [cases_per_routine] [routine ...]
Needs: build/libmgrshim.so (make difftest), pip unicorn."""
import ctypes, os, random, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
from mgr_emu import Driver, CALLER_DS, PAGE_SEGS

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SPR_SEG = 0x5000
REGIONS = [(s, 0x10000) for s in PAGE_SEGS] + [(CALLER_DS, 0xFF00), (SPR_SEG, 0x10000), (0x4000, 0x10000)]

class Port:
    def __init__(self, exe, fonts):
        self.lib = ctypes.CDLL(os.path.join(ROOT, 'build', 'libmgrshim.so'))
        self.exe, self.fonts = exe, fonts
        self.mem = (ctypes.c_uint8 * 0x100000)()
    def reset(self):
        ctypes.memset(self.mem, 0, 0x100000)
        ok = self.lib.shim_init(self.exe, len(self.exe), self.fonts, len(self.fonts), self.mem)
        assert ok
    def write(self, seg, off, data):
        base = seg * 16 + off
        ctypes.memmove(ctypes.addressof(self.mem) + base, bytes(data), len(data))
    def read(self, seg, off, n):
        return bytes(self.mem[seg * 16 + off: seg * 16 + off + n])
    def call(self, r, args):
        a = (ctypes.c_uint16 * 8)(*([x & 0xFFFF for x in args] + [0] * (8 - len(args))))
        out = (ctypes.c_uint16 * 8)()
        assert self.lib.shim_call(r, a, out), 'shim lacks routine %d' % r
        return list(out)
    def dac(self):
        b = (ctypes.c_uint8 * 768)()
        self.lib.shim_dac(b)
        return bytes(b)

def load(game, name):
    for f in os.listdir(game):
        if f.lower() == name.lower():
            return open(os.path.join(game, f), 'rb').read()
    raise FileNotFoundError(name)

# ----------------------------------------------------------------- inputs
def rand_page(rng):
    kind = rng.random()
    if kind < 0.3: return bytes([rng.randrange(16)]) * 0x10000
    if kind < 0.6: return bytes(rng.randrange(16) for _ in range(256)) * 256
    return bytes(rng.getrandbits(8) & 15 for _ in range(0x10000))

def rand_view(rng, page=None):
    p = rng.randrange(4) if page is None else page
    x0, y0 = rng.choice([0, 0, rng.randrange(0, 100)]), rng.choice([0, 0, rng.randrange(0, 80)])
    x1 = rng.choice([319 - x0, rng.randrange(-3, 320 - x0)])
    y1 = rng.choice([199 - y0, rng.randrange(-3, 200 - y0)])
    mode = rng.choice([0, 1, 1, 3, 2])
    font = rng.choice([1, 1, 2, 3, 0, 4])
    return struct.pack('<12h', p, x0, y0, x1, y1, mode, rng.randrange(16), rng.randrange(16), font, 0, 0, 0)

def rand_text(rng, n=None):
    n = rng.randrange(0, 40) if n is None else n
    out = bytearray()
    for _ in range(n):
        r = rng.random()
        out.append(rng.randrange(0x80, 0x90) if r < 0.08 else rng.randrange(32, 127) if r < 0.97 else rng.randrange(1, 32))
    return bytes(out) + b'\0\0'

def rand_sprite(rng, w=None, h=None):
    w = rng.randrange(1, 60) if w is None else w
    h = rng.randrange(1, 50) if h is None else h
    out = bytearray(struct.pack('<HH', w, h))
    for _ in range(h):
        skip = rng.randrange(0, w)
        cnt = rng.randrange(0, w - skip + 1)
        out += struct.pack('<HH', cnt, skip)
        out += bytes(0 if rng.random() < 0.15 else rng.randrange(1, 16) for _ in range(cnt))
    return bytes(out)

# ------------------------------------------------------------------ cases
def setup(rng, drv, port):
    for k, seg in enumerate(PAGE_SEGS):
        pg = rand_page(rng)
        drv.write(seg, 0, pg); port.write(seg, 0, pg)
    ds = bytes(rng.getrandbits(8) for _ in range(0x8000)) + bytes(0x7F00)
    drv.write(CALLER_DS, 0, ds); port.write(CALLER_DS, 0, ds)

def put(drv, port, seg, off, data):
    drv.write(seg, off, data); port.write(seg, off, data)

V1, V2, STR, BUF, TAB, BLK = 0x100, 0x120, 0x200, 0x600, 0x1000, 0x180

def case(rng, r, drv, port):
    """returns (args, regs) and writes the inputs; regs != None => register call"""
    if r == 2:
        return [rng.randrange(-3, 4), rng.randrange(0, 300), rng.randrange(0, 190), rng.randrange(0, 60), rng.randrange(0, 40)], None
    if r == 3:
        put(drv, port, CALLER_DS, V1, rand_view(rng))
        return [V1, rng.randrange(0, 200), rng.randrange(0, 150), rng.randrange(1, 100), rng.randrange(1, 40), rng.randrange(16), rng.randrange(16)], None
    if r == 4: return [rng.randrange(-1, 5), rng.randrange(-5, 140)], None
    if r == 5: return [rng.randrange(4), rng.randrange(256)], None
    if r in (6, 31):
        put(drv, port, CALLER_DS, V1, rand_view(rng))
        put(drv, port, SPR_SEG, 0, rand_sprite(rng))
        return [V1, rng.randrange(-70, 330), rng.randrange(-60, 210), SPR_SEG], None
    if r == 10: return [rng.randrange(-1, 5)], None
    if r == 11: return [BUF, rng.randrange(4), rng.randrange(200), rng.randrange(320), rng.randrange(0, 200)], None
    if r == 12: return [rng.randrange(4), rng.randrange(320), rng.randrange(200)], None
    if r == 16: return [rng.randrange(0, 8)], None
    if r == 18: return [BUF, rng.randrange(4), rng.randrange(200), rng.randrange(320), rng.randrange(0, 200)], None
    if r == 19:
        put(drv, port, CALLER_DS, V1, rand_view(rng)); put(drv, port, CALLER_DS, V2, rand_view(rng))
        return [V1, rng.randrange(0, 160), rng.randrange(0, 100), rng.randrange(0, 160), rng.randrange(0, 100), V2, rng.randrange(0, 160), rng.randrange(0, 100)], None
    if r == 20:
        put(drv, port, CALLER_DS, V1, rand_view(rng))
        put(drv, port, CALLER_DS, STR, rand_text(rng))
        return [V1, rng.randrange(-60, 320), rng.randrange(-12, 205), STR], None
    if r == 25: return [rng.randrange(256), rng.randrange(128)], None
    if r == 26:
        blk = bytes(rng.randrange(128) for _ in range(16)) + bytes([rng.randrange(128)])
        put(drv, port, CALLER_DS, BLK, blk)
        return [BLK], None
    if r == 30: return [rng.randrange(4)], None
    if r == 9: return [rng.randrange(1, 4)], None
    if r == 29:
        put(drv, port, SPR_SEG, 0, rand_sprite(rng, rng.randrange(1, 20), rng.randrange(1, 20)))
        return [rng.randrange(-25, 330), rng.randrange(-25, 210), SPR_SEG], None
    if r == 14: return [], None
    if r == 50: return [], None
    if r == 35: return [rng.randrange(4)], None
    if r == 41:
        # absolute rows stay within what the port models (0..213 plus the DS line vars)
        return None, dict(ax=rng.randrange(-20, 340), bx=rng.randrange(-6, 140), cx=rng.randrange(-20, 340), dx=rng.randrange(-6, 140))
    if r == 37: return None, dict(ax=rng.randrange(0, 320), bx=rng.randrange(0, 200))
    if r in (38, 49):
        tab = bytearray(0x400)
        for y in range(220):
            l = rng.randrange(0, 320); rr = rng.choice([l, l + rng.randrange(0, 320 - l), rng.randrange(0, 320)])
            struct.pack_into('<h', tab, 2 * y, l)
            struct.pack_into('<h', tab, 2 * y + (0x1b8 if r == 38 else 0x190), rr)
        put(drv, port, CALLER_DS, TAB, tab)
        y0 = rng.randrange(-2, 200); y1 = rng.randrange(max(y0, 0), 200)
        if r == 38: return None, dict(ax=y0, bx=TAB, cx=y1)
        return None, dict(ax=y0, bx=TAB, cx=y1, si=rng.randrange(4), di=rng.randrange(4))
    raise ValueError(r)

PRE = {   # state set up identically before the routine under test
    37: lambda rng: [(40, None, dict(ax=rng.randrange(16) | rng.randrange(4) << 8)), (47, None, dict(ax=rng.randrange(4)))],
    38: lambda rng: [(40, None, dict(ax=rng.randrange(16) | rng.randrange(4) << 8)), (47, None, dict(ax=rng.randrange(4)))],
    41: lambda rng: [(40, None, dict(ax=rng.randrange(16) | rng.randrange(4) << 8)), (48, 'view', None)],
    2: lambda rng: [(17, [], None)],
    30: lambda rng: [(26, 'block', None)],
    14: lambda rng: [(29, 'cursor', None)],
    50: lambda rng: [(28, [rng.randrange(0, 4)], None)] + [(50, [], None)] * rng.randrange(0, 5),
}

def run_one(rng, r, drv, port):
    drv.reset(); port.reset(); setup(rng, drv, port)
    log = []
    def both(rr, args, regs):
        if regs is not None:
            drv.call(rr, regs=regs)
            port.call(rr, [regs.get(k, 0) for k in ('ax', 'bx', 'cx', 'dx', 'si', 'di')])
            return None, None
        ax, dx, _ = drv.call(rr, args)
        out = port.call(rr, args)
        return (ax, dx), out
    for rr, args, regs in (PRE.get(r, lambda g: [])(rng)):
        if args == 'view':
            put(drv, port, CALLER_DS, V2, rand_view(rng)); regs = dict(bx=V2); args = None
        elif args == 'cursor':
            put(drv, port, SPR_SEG, 0, rand_sprite(rng, rng.randrange(1, 20), rng.randrange(1, 20)))
            args = [rng.randrange(-25, 330), rng.randrange(-25, 210), SPR_SEG]
        elif args == 'block':
            put(drv, port, CALLER_DS, BLK, bytes(range(16)) + b'\0'); args = [BLK]
        both(rr, args, regs)
    args, regs = case(rng, r, drv, port)
    res, out = both(r, args, regs)
    problems = []
    if res is not None:
        ax, dx = res
        if r == 50:
            crtc = [v >> 8 for (pt, v) in drv.outs if pt == 0x3D4 and (v & 0xFF) == 0x0D]
            exp50 = crtc[-1] if crtc else 0
            if out[0] != exp50: problems.append('CRTC start %d vs original %d' % (out[0], exp50))
        if r in (4, 10, 12, 16, 20, 32, 33, 34, 2):
            exp = ax & (0xFF if r == 12 else 0xFFFF)
            if r == 2 and out[0] != exp:
                problems.append('return %04x vs %04x' % (out[0], exp))
            elif r != 2 and out[0] != exp:
                problems.append('return %04x vs original %04x' % (out[0], exp))
        if r == 6:
            info = drv.read(dx, ax, 8)
            got = struct.pack('<4H', *out[1:5])
            if info != got: problems.append('clip info %s vs %s' % (got.hex(), info.hex()))
    for seg, n in REGIONS:
        a, b = drv.read(seg, 0, n), port.read(seg, 0, n)
        if r == 9 and seg == 0xA000:          # calibration probe byte, timing dependent, invisible
            a, b = a[:0xFFFF], b[:0xFFFF]; n = 0xFFFF
        if a != b:
            diffs = [i for i in range(n) if a[i] != b[i]]
            problems.append('seg %04x: %d bytes differ, first at %04x (orig %02x, port %02x)' % (seg, len(diffs), diffs[0], a[diffs[0]], b[diffs[0]]))
    if r in (25, 26, 30):
        dac = bytearray(port.dac())
        exp = bytearray(768)
        for w in drv.dac_writes:
            if w[0] == 'block': exp[w[1] * 3: w[1] * 3 + len(w[2])] = w[2]
            elif w[0] == 'one': exp[(w[1] & 0xFF) * 3:(w[1] & 0xFF) * 3 + 3] = bytes(w[2])
        touched = set()
        for w in drv.dac_writes:
            if w[0] == 'block': touched |= set(range(w[1] * 3, w[1] * 3 + len(w[2])))
            elif w[0] == 'one': touched |= set(range((w[1] & 0xFF) * 3, (w[1] & 0xFF) * 3 + 3))
        bad = [i for i in touched if dac[i] != exp[i]]
        if bad: problems.append('DAC differs at %d entries' % len(bad))
    return problems, (args, regs)

def main():
    game = sys.argv[1]
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 60
    routines = [int(x) for x in sys.argv[3:]] or [2, 3, 4, 5, 6, 9, 10, 11, 12, 14, 16, 18, 19, 20, 25, 26, 29, 30, 31, 35, 37, 38, 41, 49, 50]
    exe, fonts = load(game, 'MGRAPHIC.EXE'), load(game, 'FONTS.CV')
    drv, port = Driver(game), Port(exe, fonts)
    total_fail = 0
    for r in routines:
        fails = 0
        for i in range(n):
            rng = random.Random(r * 100000 + i)
            problems, inp = run_one(rng, r, drv, port)
            if problems:
                fails += 1
                if fails <= 2: print('  routine %d case %d %s: %s' % (r, i, inp, '; '.join(problems)))
        total_fail += fails
        print('routine %2d: %d/%d cases identical' % (r, n - fails, n))
    print('ALL IDENTICAL' if total_fail == 0 else '%d failing cases' % total_fail)
    return 1 if total_fail else 0

if __name__ == '__main__':
    sys.exit(main())
