#!/usr/bin/env python3
"""Run the ORIGINAL ASOUND.CA (Covert Action's AdLib driver) under Unicorn,
for differential tests against the C port (src/snd/asound.c). The driver is
read from the user's game folder; nothing from the game is stored here.

Model: the sound slots are far calls with C stack arguments; IRQ 0 is
delivered by calling whatever INT 8 points to (the driver hooks it; the
"BIOS" handler is a stub that counts the times it is reached). The PIT and
the AdLib status port are emulated just enough: counter 0 reads give 100
counts per timing loop, and the status port shows the timer-1 flags once
timer 1 has been started (so the driver finds its card).

Memory (paragraphs): 0050 return stub (hlt), 0060 BIOS INT 8 stub (iret),
0800 caller stack, 2000 driver load segment (its DS is 2000h + 1ACh)."""
import os, struct
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INSN, UC_HOOK_CODE
from unicorn.x86_const import *

DRV, STACK = 0x2000, 0x0800
RET_SEG, BIOS_SEG = 0x0050, 0x0060
DS_PARA = 0x1AC

class SndDriver:
    def __init__(self, game_dir):
        name = next(f for f in os.listdir(game_dir) if f.lower() == 'asound.ca')
        d = open(os.path.join(game_dir, name), 'rb').read()
        hdr = struct.unpack_from('<H', d, 8)[0] * 16
        nrel, lfarlc = struct.unpack_from('<H', d, 6)[0], struct.unpack_from('<H', d, 24)[0]
        img = bytearray(d[hdr:])
        for i in range(nrel):
            off, seg = struct.unpack_from('<HH', d, lfarlc + 4 * i)
            p = seg * 16 + off
            struct.pack_into('<H', img, p, (struct.unpack_from('<H', img, p)[0] + DRV) & 0xFFFF)
        self.file = d
        self.img = bytes(img)
        cnt = struct.unpack_from('<H', img, 0x30)[0]
        self.routines = struct.unpack_from('<%dH' % cnt, img, 0x32)
        self.reset()

    def reset(self):
        uc = Uc(UC_ARCH_X86, UC_MODE_16)
        uc.mem_map(0, 0x100000)
        uc.mem_write(DRV * 16, self.img)
        uc.mem_write(RET_SEG * 16, b'\xf4')                # hlt
        uc.mem_write(BIOS_SEG * 16, b'\xcf')               # iret
        uc.mem_write(8 * 4, struct.pack('<HH', 0, BIOS_SEG))
        self.uc = uc
        self.opl = []                                      # (reg, value)
        self.pit = []                                      # bytes written to 0x40/0x43
        self.chains = 0
        self.reg = 0
        self.timer1 = False
        self.latches = 0
        self.pit_byte = 0
        uc.hook_add(UC_HOOK_INSN, self._in, None, 1, 0, UC_X86_INS_IN)
        uc.hook_add(UC_HOOK_INSN, self._out, None, 1, 0, UC_X86_INS_OUT)
        uc.hook_add(UC_HOOK_CODE, self._bios, None, BIOS_SEG * 16, BIOS_SEG * 16)

    def _bios(self, uc, addr, size, user):
        self.chains += 1

    def _in(self, uc, port, size, user):
        if port == 0x388:
            return 0xC0 if self.timer1 else 0x00
        if port == 0x40:                                   # latched count: 1000, then 900, ...
            v = 1000 - 100 * ((self.latches - 1) & 1)
            b = (v >> (8 * self.pit_byte)) & 0xFF
            self.pit_byte ^= 1
            return b
        return 0

    def _out(self, uc, port, size, value, user):
        value &= 0xFF
        if port == 0x388: self.reg = value
        elif port == 0x389:
            self.opl.append((self.reg, value))
            if self.reg == 4:
                self.timer1 = (value & 0x80) == 0 and (value & 1) == 1
        elif port == 0x43:
            self.pit.append(('ctl', value))
            if value == 0: self.latches += 1; self.pit_byte = 0
        elif port == 0x40: self.pit.append(('cnt', value))

    # ------------------------------------------------------------ calls
    def _run(self, cs, ip, max_ins=20_000_000):
        self.uc.reg_write(UC_X86_REG_CS, cs); self.uc.reg_write(UC_X86_REG_IP, ip)
        self.uc.emu_start(cs * 16 + ip, RET_SEG * 16, count=max_ins)

    def call(self, routine, *args):
        """far call to sound slot 100 + routine with word arguments; returns AX"""
        uc = self.uc
        sp = 0xFFF0
        for w in [a & 0xFFFF for a in args][::-1]:
            sp -= 2; uc.mem_write(STACK * 16 + sp, struct.pack('<H', w))
        sp -= 4; uc.mem_write(STACK * 16 + sp, struct.pack('<HH', 0, RET_SEG))
        uc.reg_write(UC_X86_REG_SS, STACK); uc.reg_write(UC_X86_REG_SP, sp)
        uc.reg_write(UC_X86_REG_BP, 0x1234)
        uc.reg_write(UC_X86_REG_DS, 0x0900); uc.reg_write(UC_X86_REG_ES, 0x0900)
        self._run(DRV, self.routines[routine])
        return uc.reg_read(UC_X86_REG_AX)

    def irq(self):
        """one IRQ 0; returns True if the BIOS handler ran"""
        uc = self.uc
        off, seg = struct.unpack('<HH', uc.mem_read(8 * 4, 4))
        before = self.chains
        sp = 0xFF00
        sp -= 6; uc.mem_write(STACK * 16 + sp, struct.pack('<HHH', 0, RET_SEG, 0x0202))
        uc.reg_write(UC_X86_REG_SS, STACK); uc.reg_write(UC_X86_REG_SP, sp)
        uc.reg_write(UC_X86_REG_DS, 0x0900)
        self._run(seg, off)
        return self.chains != before

    def handler(self):
        off, seg = struct.unpack('<HH', self.uc.mem_read(8 * 4, 4))
        if seg == BIOS_SEG: return 0
        return {0x1036: 1, 0x0F80: 2}.get(off, -1)

    def divisor(self):
        cnt = [v for k, v in self.pit if k == 'cnt']
        return (cnt[-2] | cnt[-1] << 8) if len(cnt) >= 2 else 0

    def ds(self): return bytes(self.uc.mem_read((DRV + DS_PARA) * 16, 0x10000))
    def cs_vars(self): return bytes(self.uc.mem_read(DRV * 16 + 0xBB4, 0x12))

if __name__ == '__main__':
    import sys
    drv = SndDriver(sys.argv[1])
    print('init ->', hex(drv.call(0, 0)), 'handler', drv.handler(), 'divisor %04x' % drv.divisor())
    drv.opl.clear()
    drv.call(1, 2)
    for i in range(200): drv.irq()
    print('title music, 200 IRQs: %d OPL writes, %d chains, handler %d' % (len(drv.opl), drv.chains, drv.handler()))
