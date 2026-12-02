#!/usr/bin/env python3
"""Run routines of the ORIGINAL MGRAPHIC.EXE under Unicorn (8086 real mode)
with a minimal BIOS/DOS/VGA environment, for differential tests against the
C port. Nothing from the game is stored here: the driver and FONTS.CV are
read from the user's game folder at runtime.

Memory map (paragraphs):
  0x1000  caller data segment (view structs, buffers)       CALLER_DS
  0x2000  MGRAPHIC load segment (code, tables)              DRV
  DRV+0x124 driver data; FONTS.CV appended at data+0x630
  0x4000  DOS allocation pool (AH=48h)
  0x6000.. test pages (64000 bytes each, 0xFA0 paras)      PAGE_SEGS
  stack: top of the caller data segment (SS == DS)
  0xA000  VRAM (page 0)
"""
import os, struct
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR, UC_HOOK_INSN
from unicorn.x86_const import *

CALLER_DS, DRV, POOL = 0x1000, 0x2000, 0x4000
STACK = CALLER_DS          # MSC: SS == DS (DGROUP); the driver relies on it
PAGE_SEGS = [0xA000, 0x6000, 0x7000, 0x8000]
RET_SEG, RET_OFF = 0x0050, 0x0000          # far return lands here (hlt)

class Driver:
    def __init__(self, game_dir):
        def load(name):
            for f in os.listdir(game_dir):
                if f.lower() == name.lower():
                    return open(os.path.join(game_dir, f), 'rb').read()
            raise FileNotFoundError(name)
        d = load('MGRAPHIC.EXE')
        hdr = struct.unpack_from('<H', d, 8)[0] * 16
        nrel, lfarlc = struct.unpack_from('<H', d, 6)[0], struct.unpack_from('<H', d, 24)[0]
        size = (struct.unpack_from('<H', d, 4)[0] - 1) * 512 + (struct.unpack_from('<H', d, 2)[0] or 512)
        img = bytearray(d[hdr:size])
        for i in range(nrel):
            off, seg = struct.unpack_from('<HH', d, lfarlc + 4 * i)
            p = seg * 16 + off
            v = struct.unpack_from('<H', img, p)[0]
            struct.pack_into('<H', img, p, (v + DRV) & 0xFFFF)
        self.img = bytes(img)
        self.fonts = load('FONTS.CV')
        self.routines = struct.unpack_from('<51H', img, 0x32)
        self.reset()

    def reset(self):
        uc = Uc(UC_ARCH_X86, UC_MODE_16)
        uc.mem_map(0, 0x100000)
        uc.mem_write(DRV * 16, self.img)
        uc.mem_write(DRV * 16 + 0x1240 + 0x630, self.fonts)
        uc.mem_write(RET_SEG * 16 + RET_OFF, b'\xf4')            # hlt
        # page table: page 0 = A000 (as shipped), pages 1..3 -> test buffers
        for k, s in enumerate(PAGE_SEGS):
            uc.mem_write(DRV * 16 + 0x17f0 + 2 * k, struct.pack('<H', s))
        self.uc = uc
        self.dac_writes = []
        self.pool_next = POOL
        self.status = 0
        self.outs = []
        uc.hook_add(UC_HOOK_INTR, self._intr)
        uc.hook_add(UC_HOOK_INSN, self._in, None, 1, 0, UC_X86_INS_IN)
        uc.hook_add(UC_HOOK_INSN, self._out, None, 1, 0, UC_X86_INS_OUT)

    # ---------------------------------------------------------------- env
    def _in(self, uc, port, size, user):
        if port == 0x3DA:                     # VGA input status 1: toggle retrace bits
            self.status ^= 0x09
            return self.status
        return 0
    def _out(self, uc, port, size, value, user):
        self.outs.append((port, value))
    def _intr(self, uc, intno, user):
        r = lambda reg: uc.reg_read(reg)
        ax = r(UC_X86_REG_AX); ah = ax >> 8
        if intno == 0x10:
            if ah == 0x0F: uc.reg_write(UC_X86_REG_AX, (ax & 0xFF00) | 0x13)
            elif ax == 0x1012:                # set DAC block ES:DX, BX=first, CX=count
                es, dx, bx, cx = r(UC_X86_REG_ES), r(UC_X86_REG_DX), r(UC_X86_REG_BX), r(UC_X86_REG_CX)
                data = bytes(uc.mem_read(es * 16 + dx, cx * 3))
                self.dac_writes.append(('block', bx, data))
            elif ax == 0x1010:
                self.dac_writes.append(('one', r(UC_X86_REG_BX), (r(UC_X86_REG_DX) >> 8, r(UC_X86_REG_CX) >> 8, r(UC_X86_REG_CX) & 0xFF)))
            elif ax == 0x1001:
                self.dac_writes.append(('overscan', r(UC_X86_REG_BX) >> 8))
        elif intno == 0x21:
            if ah == 0x48:
                want = r(UC_X86_REG_BX)
                if want == 0xFFFF:            # size query: report 0x2000 paragraphs free
                    uc.reg_write(UC_X86_REG_BX, 0x2000)
                    uc.reg_write(UC_X86_REG_EFLAGS, r(UC_X86_REG_EFLAGS) | 1)
                else:
                    uc.reg_write(UC_X86_REG_AX, self.pool_next); self.pool_next += want
                    uc.reg_write(UC_X86_REG_EFLAGS, r(UC_X86_REG_EFLAGS) & ~1)
            elif ah in (0x49, 0x4A):
                uc.reg_write(UC_X86_REG_EFLAGS, r(UC_X86_REG_EFLAGS) & ~1)
            elif ah == 0x4C or ah == 0x09:
                raise RuntimeError('driver aborted via INT 21h AH=%02x' % ah)

    # ------------------------------------------------------------ memory
    def write(self, seg, off, data): self.uc.mem_write(seg * 16 + off, bytes(data))
    def read(self, seg, off, n): return bytes(self.uc.mem_read(seg * 16 + off, n))
    def page(self, k): return self.read(PAGE_SEGS[k], 0, 64000)
    def set_page(self, k, data): self.write(PAGE_SEGS[k], 0, data)
    def drv_data(self, off, n): return self.read(DRV + 0x124, off, n)
    def drv_cs(self, off, n): return self.read(DRV, off, n)

    # -------------------------------------------------------------- calls
    def call(self, routine, args=(), regs=None, ds=CALLER_DS, max_ins=5_000_000):
        """Far-call routine (index or ('ofs', n)) with C stack args (words).
        Returns (ax, dx, regs-after)."""
        uc = self.uc
        off = self.routines[routine] if isinstance(routine, int) else routine[1]
        sp = 0xFFF0
        words = [a & 0xFFFF for a in args] [::-1]
        for w in words:
            sp -= 2; uc.mem_write(STACK * 16 + sp, struct.pack('<H', w))
        sp -= 4; uc.mem_write(STACK * 16 + sp, struct.pack('<HH', RET_OFF, RET_SEG))
        uc.reg_write(UC_X86_REG_SS, STACK); uc.reg_write(UC_X86_REG_SP, sp)
        uc.reg_write(UC_X86_REG_DS, ds); uc.reg_write(UC_X86_REG_ES, ds)
        for name, v in (regs or {}).items():
            uc.reg_write(globals()['UC_X86_REG_' + name.upper()], v & 0xFFFF)
        uc.reg_write(UC_X86_REG_CS, DRV); uc.reg_write(UC_X86_REG_IP, off)
        uc.emu_start(DRV * 16 + off, RET_SEG * 16 + RET_OFF, count=max_ins)
        names = ['AX', 'BX', 'CX', 'DX', 'SI', 'DI', 'BP', 'DS', 'ES']
        out = {n: uc.reg_read(globals()['UC_X86_REG_' + n]) for n in names}
        return out['AX'], out['DX'], out

if __name__ == '__main__':
    import sys
    drv = Driver(sys.argv[1])
    print('routines:', len(drv.routines))
    # smoke test: GFX#5 clear page 1 to colour 7, then GFX#12 get pixel
    drv.call(5, [1, 7])
    print('page1[1234] =', drv.page(1)[1234])
    ax, _, _ = drv.call(12, [1, 10, 20])
    print('getpixel ->', ax & 0xFF)
    drv.call(36, [0]); print('mode set DAC writes:', [(w[0], w[1], len(w[2])) for w in drv.dac_writes])
