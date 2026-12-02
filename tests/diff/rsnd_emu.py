#!/usr/bin/env python3
"""Run the ORIGINAL RSOUND.CA (Covert Action's Roland MT-32 driver) under
Unicorn, for differential tests against the C port (src/snd/rsound.c). The
driver is read from the user's game folder; nothing from the game is stored
here.

Model: as snd_emu.py (sound slots are far calls with C stack arguments, IRQ 0
calls whatever INT 8 points to, the "BIOS" handler is a counting stub, PIT
counter 0 reads give 100 counts per timing loop). The MPU-401 at 330h/331h is
always ready to take a byte and acknowledges every command with FEh; what
the driver writes to it is logged as (port & 1, value).

Memory (paragraphs): 0050 return stub (hlt), 0060 BIOS INT 8 and INT 0Ah
stubs (iret), 0800 caller stack, 2000 driver load segment (its DS is 2000h +
178h)."""
import os, struct
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INSN, UC_HOOK_CODE
from unicorn.x86_const import *

DRV, STACK = 0x2000, 0x0800
RET_SEG, BIOS_SEG = 0x0050, 0x0060
DS_PARA = 0x178
MPU = 0x330

class RsndDriver:
    def __init__(self, game_dir):
        name = next(f for f in os.listdir(game_dir) if f.lower() == 'rsound.ca')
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
        uc.mem_write(BIOS_SEG * 16, b'\xcf\xcf')           # iret (INT 8), iret (INT 0Ah)
        uc.mem_write(8 * 4, struct.pack('<HH', 0, BIOS_SEG))
        uc.mem_write(0xA * 4, struct.pack('<HH', 1, BIOS_SEG))
        self.uc = uc
        self.mpu = []                                      # (port & 1, value)
        self.pending = []                                  # MPU-401 input bytes
        self.pit = []                                      # bytes written to 0x40/0x43
        self.chains = 0
        self.latches = 0
        self.pit_byte = 0
        uc.hook_add(UC_HOOK_INSN, self._in, None, 1, 0, UC_X86_INS_IN)
        uc.hook_add(UC_HOOK_INSN, self._out, None, 1, 0, UC_X86_INS_OUT)
        uc.hook_add(UC_HOOK_CODE, self._bios, None, BIOS_SEG * 16, BIOS_SEG * 16)

    def _bios(self, uc, addr, size, user):
        self.chains += 1

    def _in(self, uc, port, size, user):
        if port == MPU + 1:                                # DRR (bit 6) always clear; DSR (bit 7) clear with input
            return 0x3F if self.pending else 0xBF
        if port == MPU:
            return self.pending.pop(0) if self.pending else 0
        if port == 0x40:                                   # latched count: 1000, then 900, ...
            v = 1000 - 100 * ((self.latches - 1) & 1)
            b = (v >> (8 * self.pit_byte)) & 0xFF
            self.pit_byte ^= 1
            return b
        return 0

    def _out(self, uc, port, size, value, user):
        value &= 0xFF
        if port == MPU: self.mpu.append((0, value))
        elif port == MPU + 1:
            self.mpu.append((1, value))
            self.pending.append(0xFE)
        elif port == 0x43:
            self.pit.append(('ctl', value))
            if value == 0: self.latches += 1; self.pit_byte = 0
        elif port == 0x40: self.pit.append(('cnt', value))

    # ------------------------------------------------------------ calls
    def _run(self, cs, ip, max_ins=50_000_000):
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
        return 1 if (seg, off) == (DRV, 0x029D) else -1

    def divisor(self):
        cnt = [v for k, v in self.pit if k == 'cnt']
        return (cnt[-2] | cnt[-1] << 8) if len(cnt) >= 2 else 0

    def ds(self): return bytes(self.uc.mem_read((DRV + DS_PARA) * 16, 0x10000))
    def cs_vars(self): return bytes(self.uc.mem_read(DRV * 16 + 0x48, 0x13))

if __name__ == '__main__':
    import sys
    drv = RsndDriver(sys.argv[1])
    print('init ->', hex(drv.call(0)), 'handler', drv.handler(), 'divisor %04x' % drv.divisor(),
          '%d MPU writes' % len(drv.mpu))
    drv.mpu.clear()
    drv.call(1, 2)
    for i in range(200): drv.irq()
    print('title music, 200 IRQs: %d MIDI bytes, %d chains' % (len(drv.mpu), drv.chains))
