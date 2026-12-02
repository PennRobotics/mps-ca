#!/usr/bin/env python3
"""Run the ORIGINAL ISOUND.CA (Covert Action's PC speaker driver) under
Unicorn, for differential tests against the C port (src/snd/isound.c). The
driver is read from the user's game folder; nothing from the game is stored
here.

Model: as snd_emu.py (sound slots are far calls with C stack arguments, IRQ 0
calls whatever INT 8 points to, the "BIOS" handler is a counting stub).
Writes to the PC speaker's ports are logged as (port, value): 42h, 43h
(channel 2's mode only) and 61h. Port 61h reads give the last value written
(0 at first). Interrupts start with the carry clear.

Sound 28 loops in the driver until its sound has played (CS:05A5). There the
emulator runs IRQ 0s in between, as the timer would, and counts them.

Memory (paragraphs): 0050 return stub (hlt), 0060 BIOS INT 8 stub (iret),
0800 caller stack, 2000 driver load segment (its DS is 2000h + 6Fh)."""
import os, struct
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INSN, UC_HOOK_CODE
from unicorn.x86_const import *

DRV, STACK = 0x2000, 0x0800
RET_SEG, BIOS_SEG = 0x0050, 0x0060
DS_PARA = 0x6F
WAIT_JNE = 0x05BB                 # JNE 05A5: sound 28's loop
MAX_WAIT = 20000                  # interrupts after which sound 28 is taken to wait forever

class IsndDriver:
    def __init__(self, game_dir):
        name = next(f for f in os.listdir(game_dir) if f.lower() == 'isound.ca')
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
        self.log = []                                      # (port, value)
        self.pit = []                                      # channel 0: ('ctl'|'cnt', value)
        self.p61 = 0
        self.chains = 0
        self.wait_irqs = 0                                 # IRQs run inside the last call
        self.at_wait = False
        uc.hook_add(UC_HOOK_INSN, self._in, None, 1, 0, UC_X86_INS_IN)
        uc.hook_add(UC_HOOK_INSN, self._out, None, 1, 0, UC_X86_INS_OUT)
        uc.hook_add(UC_HOOK_CODE, self._bios, None, BIOS_SEG * 16, BIOS_SEG * 16)
        uc.hook_add(UC_HOOK_CODE, self._wait, None, DRV * 16 + WAIT_JNE, DRV * 16 + WAIT_JNE)

    def _bios(self, uc, addr, size, user):
        self.chains += 1

    def _wait(self, uc, addr, size, user):
        if uc.reg_read(UC_X86_REG_BX) != 0:                # still playing: let the timer run
            self.at_wait = True
            uc.emu_stop()

    def _in(self, uc, port, size, user):
        if port == 0x61: return self.p61
        return 0

    def _out(self, uc, port, size, value, user):
        value &= 0xFF
        if port == 0x61:
            self.p61 = value
            self.log.append((0x61, value))
        elif port == 0x42: self.log.append((0x42, value))
        elif port == 0x43:
            if value & 0xC0 == 0x80: self.log.append((0x43, value))
            else: self.pit.append(('ctl', value))
        elif port == 0x40: self.pit.append(('cnt', value))

    # ------------------------------------------------------------ calls
    def _run(self, cs, ip, max_ins=20_000_000):
        self.uc.reg_write(UC_X86_REG_CS, cs); self.uc.reg_write(UC_X86_REG_IP, ip)
        self.uc.emu_start(cs * 16 + ip, RET_SEG * 16, count=max_ins)
        pc = self.uc.reg_read(UC_X86_REG_CS) * 16 + self.uc.reg_read(UC_X86_REG_IP)
        if pc != RET_SEG * 16 and not getattr(self, 'at_wait', False):
            raise RuntimeError('the driver did not return (%d instructions)' % max_ins)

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
        uc.reg_write(UC_X86_REG_EFLAGS, 0x0202)
        self.wait_irqs = 0
        self.at_wait = False
        self.hung = False
        self._run(DRV, self.routines[routine])
        while self.at_wait:                                # sound 28: IRQs until it has played
            self.at_wait = False
            ctx = uc.context_save()
            self.irq()
            self.wait_irqs += 1
            uc.context_restore(ctx)
            if self.wait_irqs >= MAX_WAIT:                 # paused while a sound played: forever
                self.hung = True
                return None
            self._run(DRV, 0x05A5)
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
        uc.reg_write(UC_X86_REG_EFLAGS, 0x0002)
        self._run(seg, off)
        return self.chains != before

    def handler(self):
        off, seg = struct.unpack('<HH', self.uc.mem_read(8 * 4, 4))
        if seg == BIOS_SEG: return 0
        return {(DRV, 0x05C2): 1, (DRV, 0x05FC): 2}.get((seg, off), -1)

    def divisor(self):
        cnt = [v for k, v in self.pit if k == 'cnt']
        return (cnt[-2] | cnt[-1] << 8) if len(cnt) >= 2 else 0

    def ds(self): return bytes(self.uc.mem_read((DRV + DS_PARA) * 16, 0x10000))
    def cs_vars(self): return bytes(self.uc.mem_read(DRV * 16 + 0x1A6, 2))

if __name__ == '__main__':
    import sys
    drv = IsndDriver(sys.argv[1])
    print('init ->', hex(drv.call(0)), 'handler', drv.handler(), 'divisor %04x' % drv.divisor())
    drv.log.clear()
    drv.call(1, 5)
    for i in range(200): drv.irq()
    print('sound 5, 200 IRQs: %d speaker writes, %d chains' % (len(drv.log), drv.chains))
    drv.call(1, 28)
    print('sound 28: %d IRQs inside the call' % drv.wait_irqs)
