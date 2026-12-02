#!/usr/bin/env python3
"""Run the ORIGINAL Covert Action programs under Unicorn, for differential
tests of the port. This is a small model of what the game sees on a PC:
real-mode memory, the BIOS keyboard and clock, VGA mode 13h, enough DOS for
the C runtime and the game's file access, and what COVERT.EXE sets up before
it runs a program (the overlays, the shared block, pages 0-2).

Nothing from the game is stored here: every program is read from the user's
game folder at run time. Files the program writes go to a separate folder.

Determinism (the port's --test-keys mode uses the same rules):
  * keys come from a list. A key is released when the program polls the
    keyboard (INT 16h AH=01) and finds it empty twice in a row, or reads it
    (AH=00) while it is empty. The screen is captured at each release.
    kbhit (INT 21h AH=0Bh) reports a key already typed; with --kbhit N it
    also releases one after N calls in a row found nothing (CODE.EXE).
  * the BIOS clock (INT 1Ah) advances one tick per read; retrace polls
    (port 3DA) toggle on every read. Time of day is fixed (--time).
  * DOS memory is a chain of MCBs laid out and managed as DOSBox 0.74-3 does
    when COVERT.EXE runs a program (graphics "MCGA"; measured in DOSBox with
    a probe in place of FINAL.EXE): the program's PSP is 38DA with AdLib, and
    memory runs out where it does there.

Debugging (environment): DOSRUN_POLLLOG=1 logs each keyboard poll (numbered,
with CS:IP and the stack); DOSRUN_HOOKS=NAME=IMAGEOFS,... logs when code at
those offsets of the program's image runs (with the poll count); DOSRUN_MEMLOG=1
logs DOS memory calls; DOSRUN_MEMDUMP=START,LEN (hex, physical) writes
memdump.bin at the end. The port's CAE_POLLLOG=1 logs its polls and the
events the programs report the same way.

usage: dosrun.py GAMEDIR KEYS OUTDIR [--program final] [--state 11] [--time HH:MM:SS]
       KEYS: comma-separated names (enter,esc,space,up,down,left,right,
       alt-q, f1, a single character, or 0xNNNN BIOS words); "idle" is
       released like a key but types nothing (lets an animation run on).
"""
import os, sys, struct, zlib, shutil, subprocess, tempfile
from unicorn import Uc, UcError, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR, UC_HOOK_INSN, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.x86_const import *

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TRAP_SEG = 0x0050                  # hlt: end of a call from Python
GFX_SEG, MISC_SEG, SND_SEG = 0x0080, 0x0300, 0x0340
# per program: data segment paragraph of the unpacked image, the overlay thunk
# table (slot k at +7k), where it keeps its random seed
PROGRAMS = {'final.exe': {'dgroup': 0x10D8, 'thunk': 0x196, 'seed': 0x9E8A, 'seed_first': True,
                          'anim': (0xBE0B, 0xBD42, 0xBCA2)},
            'game.exe': {'dgroup': 0x1206, 'thunk': 0x10A, 'seed': 0x7898, 'anim': (0xC559, 0xC490, 0xC3F0)},
            'code.exe': {'dgroup': 0x036D, 'thunk': 0x10A, 'seed': 0x1D76},
            'bug.exe': {'dgroup': 0x0A63, 'thunk': 0x196, 'seed': 0x5C20},
            'chase.exe': {'dgroup': 0x0663, 'thunk': 0x10A, 'seed': 0x455C},
            'tac.exe': {'dgroup': 0x10E3, 'thunk': 0x196, 'seed': 0x9B66}}
# FINAL seeds first and may load a state over the variable afterwards (after
# a case); GAME loads the state first and seeds after it. 'anim': image offsets
# of the animation code's reset (a file loaded, FUN_AE0B), end (FUN_AD42) and
# failed load (FUN_AC84 after FUN_BA76 returned 0)
DGROUPS = {k: v['dgroup'] for k, v in PROGRAMS.items()}
COVERT_DS = 0x0800                 # fake COVERT.EXE data segment; shared block at +0x4C0
BLOCK = COVERT_DS * 16 + 0x4C0     # 400h bytes, then the state programs pass on (ENV.SVE)
BLOCK_SIZE = 0x4000
# DOS memory as DOSBox 0.74-3 has it when COVERT.EXE runs a program (measured with a
# probe in place of FINAL.EXE, graphics "MCGA"): DOS, COVERT.EXE (PSP 0192) and its
# MGRAPHIC and MISC blocks end where the sound driver's block starts (MCB 1580); the
# chain ends at 9FFF. The sound drivers' blocks (paragraphs):
COVERT_PSP, SND_MCB, MEM_TOP = 0x0192, 0x1580, 0x9FFF
SND_PARAS = {'N': 0x12, 'I': 0x174, 'T': 0x231, 'A': 0x40B, 'R': 0x470}
ENV_PARAS = 0xA                    # the environment DOSBox copies for each program COVERT.EXE runs

KEYNAMES = {'enter': 0x1C0D, 'esc': 0x011B, 'space': 0x3920, 'up': 0x4800, 'down': 0x5000,
            'left': 0x4B00, 'right': 0x4D00, 'home': 0x4700, 'end': 0x4F00, 'pgup': 0x4900,
            'pgdn': 0x5100, 'backspace': 0x0E08, 'tab': 0x0F09, 'ins': 0x5200, 'del': 0x5300}
ROWS = [('1234567890-=', 0x02), ('qwertyuiop[]', 0x10), ("asdfghjkl;'`", 0x1E), ('\\zxcvbnm,./', 0x2B)]

IDLE = -1                          # "idle": a release that types nothing (the program runs on, a capture)

# the joystick test keys (as src/game/machine.c): released like keys, typing
# nothing: jc centred, jn .. jnw pushed that way, jb1/jb2 a button down, jb1u/jb2u up
JOY_KEYS = ['jc', 'jn', 'jne', 'je', 'jse', 'js', 'jsw', 'jw', 'jnw', 'jb1', 'jb1u', 'jb2', 'jb2u']
JOY_DIRS = [(0, 0), (0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)]
JOY = -100                        # key words JOY - index

def key_word(n):
    if n.lower() == 'idle': return IDLE
    if n.lower() in JOY_KEYS: return JOY - JOY_KEYS.index(n.lower())
    if n.lower() in KEYNAMES: return KEYNAMES[n.lower()]
    if n[0] in 'fF' and n[1:].isdigit() and 1 <= int(n[1:]) <= 10: return (0x3A + int(n[1:])) << 8
    if n.lower().startswith('alt-') and len(n) == 5:
        c = n[4].lower()
        for row, base in ROWS:
            if c in row and c.isalpha(): return (base + row.index(c)) << 8
    if n.startswith('0x'): return int(n, 16)
    if len(n) == 1:
        c = n.lower()
        for row, base in ROWS:
            if c in row: return ((base + row.index(c)) << 8) | ord(n)
        return 0x3920 if n == ' ' else ord(n)
    raise ValueError('unknown key ' + n)

def program_for_state(game, state):
    """the program COVERT.EXE runs for a launcher state (its table at DS:0124)"""
    d = open(find_file(game, 'COVERT.EXE'), 'rb').read()
    img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
    ds = 0x17A0
    p = ds + struct.unpack_from('<H', img, ds + 0x124 + 2 * state)[0]
    return img[p:img.index(b'\0', p)].decode()

def dos_name(name):
    """what DOS makes of a file name: no path, 8.3, trailing blanks dropped, upper case"""
    base = name.replace('\\', '/').split('/')[-1].split(':')[-1].strip(' ')
    stem, dot, ext = base.partition('.')
    stem, ext = stem.rstrip(' ')[:8], ext.strip(' ')[:3]
    return (stem + ('.' + ext if ext else '')).upper()

def find_file(d, name):
    want = dos_name(name)
    for f in os.listdir(d):
        if f.upper() == want: return os.path.join(d, f)
    return None

class Mz:
    def __init__(self, data):
        self.d = data
        (self.last, self.pages, self.nrel, self.hdr, self.minalloc, self.maxalloc,
         self.ss, self.sp, _, self.ip, self.cs, self.lfarlc) = struct.unpack_from('<12H', data, 2)
        size = (self.pages - 1) * 512 + (self.last or 512) if self.pages else len(data)
        self.image = data[self.hdr * 16:size]
        self.relocs = [struct.unpack_from('<HH', data, self.lfarlc + 4 * i) for i in range(self.nrel)]
    def loaded(self, base):
        img = bytearray(self.image)
        for off, seg in self.relocs:
            p = seg * 16 + off
            struct.pack_into('<H', img, p, (struct.unpack_from('<H', img, p)[0] + base) & 0xFFFF)
        return bytes(img)

class Machine:
    def __init__(self, game, outdir, keys, time_hms=(12, 0, 0), log=None):
        self.game, self.out = game, outdir
        self.wdir = os.path.join(outdir, 'files')     # files the program writes
        os.makedirs(self.wdir, exist_ok=True)
        self.keys = list(keys)
        self.names = None                            # with a bot: every key's name, for keys.txt
        self.bot = None                              # --bot: asks for keys when the list runs out
        self.files_out = True                        # --no-files: no .png/.ds per capture
        self.kbuf, self.empty_polls = [], 0
        self.kbhit_n, self.kbhit_polls = 0, 0        # --kbhit: kbhit() releases after n empty calls
        self.polls = 2                               # --polls: a key comes after this many empty polls
        self.time_hms, self.ticks, self.status = time_hms, 0, 0
        self.log = log or (lambda *a: None)
        self.dac = [[0, 0, 0] for _ in range(256)]
        self.dac_index, self.dac_sub = 0, 0
        self.captures = []
        self.pit_count, self.pit_latch, self.pit_byte = 0xFFFF, 0, 0
        self.joy_x = self.joy_y = self.joy_b = 0       # the joystick: centred, no button
        self.joy_reads = 0x10000                       # port 201h reads since its timers started
        self.joy_polls = 0                             # the program's port 201h reads since a keyboard poll
        self.sndlog = []                               # (captures so far, routine, first argument)
        self.files = {}                                # handle -> [path, data, pos, writable]
        self.first_handle = 5                          # DOS hands out the lowest free handle
        self.seed = None
        self.mcbs, self.psp = [], COVERT_PSP
        self.notes = []                  # events comparisons should know of (notes.txt)
        self.dta = 0
        self.exit_code = None
        self.dgroup_seg = None
        self.seed_var = None
        self.seed_first = False
        self.time_asked = False
        uc = Uc(UC_ARCH_X86, UC_MODE_16)
        uc.mem_map(0, 0x100000)
        uc.mem_write(TRAP_SEG * 16, b'\xf4')
        uc.hook_add(UC_HOOK_INTR, self._intr)
        uc.hook_add(UC_HOOK_INSN, self._in, None, 1, 0, UC_X86_INS_IN)
        uc.hook_add(UC_HOOK_INSN, self._out, None, 1, 0, UC_X86_INS_OUT)
        self.uc = uc

    # ----------------------------------------------------------- helpers
    def r(self, reg): return self.uc.reg_read(reg)
    def w(self, reg, v): self.uc.reg_write(reg, v & 0xFFFF)
    def rd(self, lin, n): return bytes(self.uc.mem_read(lin, n))
    def wr(self, lin, data): self.uc.mem_write(lin, bytes(data))
    def cstr(self, lin):
        b = self.rd(lin, 128)
        return b.split(b'\0')[0].decode('latin1')
    def flags(self, cf=None, zf=None):
        f = self.r(UC_X86_REG_EFLAGS)
        if cf is not None: f = (f | 1) if cf else (f & ~1)
        if zf is not None: f = (f | 0x40) if zf else (f & ~0x40)
        self.uc.reg_write(UC_X86_REG_EFLAGS, f)
    # DOS memory: a chain of memory control blocks [mcb, size, owner] (owner 0 = free),
    # allocated, resized and freed the way DOSBox 0.74-3 does it (first fit; free
    # neighbours are joined when memory is allocated or resized, not when it is freed)
    def mem_init(self, first_mcb):
        self.mcbs = [[first_mcb, MEM_TOP - first_mcb - 1, 0]]
        self.psp = COVERT_PSP
        self.mcb_write_all()
    def mcb_write(self, i, name=None):
        mcb, size, owner = self.mcbs[i]
        self.wr(mcb * 16, bytes([0x5A if i == len(self.mcbs) - 1 else 0x4D]) + struct.pack('<HH', owner, size))
        if name is not None: self.wr(mcb * 16 + 8, name.encode()[:8].ljust(8, b'\0'))
    def mcb_write_all(self):
        for i in range(len(self.mcbs)): self.mcb_write(i)
    def mem_compress(self):
        out = []
        for b in self.mcbs:
            if out and out[-1][2] == 0 and b[2] == 0: out[-1][1] += b[1] + 1
            else: out.append(b)
        self.mcbs = out
        self.mcb_write_all()
    def mem_name(self):
        for mcb, size, owner in self.mcbs:
            if mcb + 1 == self.psp: return self.rd(mcb * 16 + 8, 8).split(b'\0')[0].decode('latin1')
        return ''
    def alloc(self, paras):
        """INT 21h AH=48h: the data segment, or None (self.largest() then says what is free)"""
        self.mem_compress()
        for i, b in enumerate(self.mcbs):
            mcb, size, owner = b
            if owner or size < paras: continue
            if size > paras:                         # split: the rest becomes a free block
                self.mcbs[i:i + 1] = [[mcb, paras, self.psp], [mcb + paras + 1, size - paras - 1, 0]]
                self.mcb_write(i, self.mem_name()); self.mcb_write(i + 1)
            else:
                b[2] = self.psp; self.mcb_write(i)
            return mcb + 1
        return None
    def largest(self):
        self.mem_compress()
        return max([size for _, size, owner in self.mcbs if not owner] + [0])
    def index_of(self, seg):
        for i, b in enumerate(self.mcbs):
            if b[0] + 1 == seg: return i
        return None
    def free(self, seg):
        i = self.index_of(seg)
        if i is None: return False
        self.mcbs[i][2] = 0; self.mcb_write(i)
        return True
    def free_owner(self, owner):
        for b in self.mcbs:
            if b[2] == owner: b[2] = 0
        self.mem_compress()
    def resize(self, seg, paras):
        """INT 21h AH=4Ah: (done, paragraphs available). A block that cannot grow
        enough grows as far as it can (DOSBox)."""
        i = self.index_of(seg)
        if i is None: return False, 0
        self.mem_compress()
        i = self.index_of(seg)
        b = self.mcbs[i]
        total = b[1]
        if paras <= total:
            if paras < total:
                self.mcbs[i + 1:i + 1] = [[b[0] + paras + 1, total - paras - 1, 0]]
                b[1] = paras
            b[2] = self.psp; self.mcb_write_all()
            return True, paras
        nxt = self.mcbs[i + 1] if i + 1 < len(self.mcbs) else None
        if nxt and nxt[2] == 0:
            total += nxt[1] + 1
            del self.mcbs[i + 1]
        if paras < total:
            self.mcbs[i + 1:i + 1] = [[b[0] + paras + 1, total - paras - 1, 0]]
            b[1] = paras
            b[2] = self.psp; self.mcb_write_all()
            return True, paras
        b[1] = total; b[2] = self.psp; self.mcb_write_all()
        return paras == total, total

    # ------------------------------------------------------------ screen
    def screen_rgb(self):
        vram = self.rd(0xA0000, 64000)
        pal = [bytes(((c[0] & 63) << 2 | (c[0] & 63) >> 4, (c[1] & 63) << 2 | (c[1] & 63) >> 4,
                      (c[2] & 63) << 2 | (c[2] & 63) >> 4)) for c in self.dac]
        return b''.join(pal[p] for p in vram)
    def _seed_write(self, uc, access, address, size, value, user):
        if self.seed is None and self.seed_first and self.time_asked and not self.captures:
            sa = self.dgroup_seg * 16 + self.seed_var
            if address == sa and size >= 2: self.seed = value & 0xFFFF
            elif address == sa and size == 1: self.seed_lo = value & 0xFF
            elif address == sa + 1 and size == 1 and hasattr(self, 'seed_lo'): self.seed = self.seed_lo | (value & 0xFF) << 8
    def write_notes(self):
        if self.notes:
            open(os.path.join(self.out, 'notes.txt'), 'w').write(''.join(n + '\n' for n in self.notes))

    def capture(self, why):
        rgb = self.screen_rgb()
        crc = zlib.crc32(rgb) & 0xFFFFFFFF
        n = len(self.captures)
        self.captures.append((why, crc))
        if self.dgroup_seg:                              # the program's data segment, for diffs
            ds = self.rd(self.dgroup_seg * 16, 0x10000)
            if self.files_out: open(os.path.join(self.out, '%03d.ds' % n), 'wb').write(ds)
            if self.seed is None and self.seed_var:      # the random seed (FINAL DS:9E8A), set before any key;
                self.seed = struct.unpack_from('<H', ds, self.seed_var)[0]   # loading a game changes it later
        if self.files_out:
            try:
                from PIL import Image
                Image.frombytes('RGB', (320, 200), rgb).save(os.path.join(self.out, '%03d.png' % n))
            except ImportError:
                pass
        self.log('capture %03d %08x %s' % (n, crc, why))

    # ---------------------------------------------------------- keyboard
    def release(self, why):
        if not self.keys and self.bot and self.dgroup_seg:
            more = self.bot.next(self, self.rd(self.dgroup_seg * 16, 0x10000)) or []
            self.keys += [key_word(k) for k in more]
            self.names += more
        if not self.keys:
            raise StopRun('keys used up (%s)' % why)
        self.capture(why)
        k = self.keys.pop(0)
        if JOY - len(JOY_KEYS) < k <= JOY:              # the joystick moves (or a button)
            j = JOY - k
            if j < 9: self.joy_x, self.joy_y = JOY_DIRS[j]
            elif j == 9: self.joy_b |= 1
            elif j == 10: self.joy_b &= ~1
            elif j == 11: self.joy_b |= 2
            else: self.joy_b &= ~2
        elif k != IDLE: self.kbuf.append(k)
        self.empty_polls = self.kbhit_polls = self.joy_polls = 0

    # -------------------------------------------------------------- ports
    def _in(self, uc, port, size, user):
        if port == 0x3DA:
            self.status ^= 0x09
            return self.status
        if port == 0x201:                               # the joystick (see machine_joy_port)
            if self.r(UC_X86_REG_CS) != MISC_SEG:       # a program's own read (its buttons): one that
                self.joy_polls += 1                     # spins on them without polling the keyboard
                if self.joy_polls >= 4 and (not self.keys or self.keys[0] == IDLE
                                            or JOY - len(JOY_KEYS) < self.keys[0] <= JOY):
                    self.release('joy')                 # gets the next joystick key or idle (a button let go)
            n = self.joy_reads
            self.joy_reads += 1
            v = 0xF0 & ~(self.joy_b << 4)              # buttons: 0 while pressed
            if n < 512 + 480 * self.joy_x: v |= 1      # each axis's timer runs as long as its
            if n < 512 + 480 * self.joy_y: v |= 2      # count: 32 pushed left/up, 512 centred, 992
            return v
        if port == 0x60: return 0
        if port == 0x40:                                # PIT counter 0, latched (low byte, then high)
            b = (self.pit_latch >> (8 * self.pit_byte)) & 0xFF
            self.pit_byte ^= 1
            return b
        return 0xFF
    def _out(self, uc, port, size, value, user):
        if port == 0x201: self.joy_reads = 0            # the joystick's timers start
        if port == 0x43 and (value & 0xF0) == 0:        # latch counter 0: it moves on between latches
            self.pit_count = (self.pit_count - 113) & 0xFFFF
            self.pit_latch, self.pit_byte = self.pit_count, 0
        if port == 0x3C8: self.dac_index, self.dac_sub = value & 0xFF, 0
        elif port == 0x3C9:
            self.dac[self.dac_index][self.dac_sub] = value & 63
            self.dac_sub += 1
            if self.dac_sub == 3: self.dac_sub, self.dac_index = 0, (self.dac_index + 1) & 0xFF

    # --------------------------------------------------------- interrupts
    def _intr(self, uc, intno, user):
        ax = self.r(UC_X86_REG_AX); ah = ax >> 8
        if intno == 0x16: return self._int16(ah)
        if intno == 0x21: return self._int21(ax, ah)
        if intno == 0x10: return self._int10(ax, ah)
        if intno == 0x1A:
            if ah == 0:
                self.ticks += 1
                self.w(UC_X86_REG_CX, self.ticks >> 16); self.w(UC_X86_REG_DX, self.ticks & 0xFFFF)
                self.w(UC_X86_REG_AX, ax & 0xFF00)
            return
        if intno == 0x33: self.w(UC_X86_REG_AX, 0); return          # no mouse
        if intno == 0x13:                                            # BIOS disk: reset/verify succeed
            self.w(UC_X86_REG_AX, ax & 0x00FF if ah == 4 else 0); self.flags(cf=False); return
        if intno == 0x11: self.w(UC_X86_REG_AX, 0x0021); return     # one floppy, 80x25 colour
        if intno == 0x12: self.w(UC_X86_REG_AX, 640); return
        raise RuntimeError('INT %02Xh AX=%04X at %04X:%04X' % (intno, ax, self.r(UC_X86_REG_CS), self.r(UC_X86_REG_IP)))

    def _int16(self, ah):
        self.joy_polls = 0
        if ah in (0x01, 0x11): self.npolls = getattr(self, 'npolls', 0) + 1
        if ah in (0x01, 0x11) and os.environ.get('DOSRUN_POLLLOG'):
            sp, ss = self.r(UC_X86_REG_SP), self.r(UC_X86_REG_SS)
            st = self.rd(ss * 16 + sp, 16)
            sys.stderr.write('poll %d kbuf %d cs:ip %04x:%04x stack %s\n' % (self.npolls, len(self.kbuf), self.r(UC_X86_REG_CS), self.r(UC_X86_REG_IP), st.hex(' ')))
        if ah in (0x01, 0x11):
            if not self.kbuf:
                self.empty_polls += 1
                if self.empty_polls >= self.polls: self.release('poll')     # stops the run when no keys are left
            if self.kbuf:
                self.w(UC_X86_REG_AX, self.kbuf[0]); self.flags(zf=False)
            else:
                self.flags(zf=True)
        elif ah in (0x00, 0x10):
            while not self.kbuf: self.release('read')
            self.w(UC_X86_REG_AX, self.kbuf.pop(0)); self.empty_polls = self.kbhit_polls = 0
        elif ah in (0x02, 0x12):
            self.w(UC_X86_REG_AX, self.rd(0x417, 1)[0])
        else:
            raise RuntimeError('INT 16h AH=%02X' % ah)

    def _int10(self, ax, ah):
        if ah == 0x00:
            self.mode = ax & 0xFF
            if (ax & 0x7F) == 0x13 and not (ax & 0x80): self.wr(0xA0000, bytes(65536))
        elif ah == 0x0F:                                  # AL = mode (bit 7 as set), AH = columns, BH = page
            self.w(UC_X86_REG_AX, 0x2800 | getattr(self, 'mode', 3))
            self.w(UC_X86_REG_BX, self.r(UC_X86_REG_BX) & 0x00FF)
        elif ax == 0x1010:
            bx, cx, dx = self.r(UC_X86_REG_BX), self.r(UC_X86_REG_CX), self.r(UC_X86_REG_DX)
            self.dac[bx & 0xFF] = [dx >> 8 & 63, cx >> 8 & 63, cx & 63]
        elif ax == 0x1012:
            es, dx, bx, cx = self.r(UC_X86_REG_ES), self.r(UC_X86_REG_DX), self.r(UC_X86_REG_BX), self.r(UC_X86_REG_CX)
            data = self.rd(es * 16 + dx, cx * 3)
            for i in range(cx): self.dac[(bx + i) & 0xFF] = [data[3 * i] & 63, data[3 * i + 1] & 63, data[3 * i + 2] & 63]
        elif ax in (0x1001, 0x1000, 0x1002, 0x1003): pass
        elif ah == 0x02 or ah == 0x09 or ah == 0x0E or ah == 0x01: pass
        elif ah == 0x03:                                  # read the cursor (TAC's int86(0x10) meant for INT 16h)
            self.w(UC_X86_REG_CX, 0x0607)
            self.w(UC_X86_REG_DX, 0x0000)
        else:
            raise RuntimeError('INT 10h AX=%04X' % ax)

    def _path_for_read(self, name):
        return find_file(self.wdir, name) or find_file(self.game, name)

    def _int21(self, ax, ah):
        r, w = self.r, self.w
        if os.environ.get('DOSRUN_TRACE21'):
            self.log('int21 AX=%04X BX=%04X CX=%04X DX=%04X DS=%04X' % (ax, r(UC_X86_REG_BX), r(UC_X86_REG_CX), r(UC_X86_REG_DX), r(UC_X86_REG_DS)))
        ds, dx = r(UC_X86_REG_DS), r(UC_X86_REG_DX)
        ok = lambda: self.flags(cf=False)
        def err(code): w(UC_X86_REG_AX, code); self.flags(cf=True)
        if ah == 0x30: w(UC_X86_REG_AX, 0x1E03); w(UC_X86_REG_BX, 0); w(UC_X86_REG_CX, 0)   # DOS 3.30
        elif ah == 0x4A:
            good, size = self.resize(r(UC_X86_REG_ES), r(UC_X86_REG_BX))
            if os.environ.get('DOSRUN_MEMLOG'): sys.stderr.write('mem resize %04x to %04x: %s %04x\n' % (r(UC_X86_REG_ES), r(UC_X86_REG_BX), good, size))
            if good: ok()
            else: w(UC_X86_REG_BX, size); err(8)
        elif ah == 0x48:
            want = r(UC_X86_REG_BX)
            s = self.alloc(want)
            if s is None: w(UC_X86_REG_BX, self.largest()); err(8)
            else: w(UC_X86_REG_AX, s); ok()
            if os.environ.get('DOSRUN_MEMLOG'): sys.stderr.write('mem alloc %04x: %s largest %04x\n' % (want, '%04x' % s if s is not None else 'fail', max([b[1] for b in self.mcbs if not b[2]] + [0])))
        elif ah == 0x49:
            good = self.free(r(UC_X86_REG_ES))
            if os.environ.get('DOSRUN_MEMLOG'): sys.stderr.write('mem free %04x: %s\n' % (r(UC_X86_REG_ES), good))
            if good: ok()
            else: err(9)
        elif ah == 0x35:
            n = ax & 0xFF
            off, seg = struct.unpack('<HH', self.rd(n * 4, 4))
            w(UC_X86_REG_ES, seg); w(UC_X86_REG_BX, off)
        elif ah == 0x25: self.wr((ax & 0xFF) * 4, struct.pack('<HH', dx, ds))
        elif ah == 0x2A: w(UC_X86_REG_CX, 1990); w(UC_X86_REG_DX, 0x0601); w(UC_X86_REG_AX, (ax & 0xFF00) | 5)
        elif ah == 0x2C:
            self.time_asked = True                      # (the seed is stored after this)
            h, m, s = self.time_hms
            w(UC_X86_REG_CX, h << 8 | m); w(UC_X86_REG_DX, s << 8)
        elif ah == 0x44:
            bx = r(UC_X86_REG_BX)
            if (ax & 0xFF) == 0:
                w(UC_X86_REG_DX, 0x80D3 if bx < 5 else 0x0000); ok()
            else: ok()
        elif ah == 0x3D or ah == 0x3C:
            name = self.cstr(ds * 16 + dx)
            if ah == 0x3C:
                path = os.path.join(self.wdir, dos_name(name))
                data, writable = bytearray(), True
            else:
                path = self._path_for_read(name)
                if path is None: return err(2)
                data, writable = bytearray(open(path, 'rb').read()), (ax & 3) != 0
                if writable and not path.startswith(self.wdir):
                    path = os.path.join(self.wdir, os.path.basename(path).upper())
            h = self.first_handle
            while h in self.files: h += 1
            self.files[h] = [path, data, 0, writable]
            self.log('open %s -> %d' % (name, h))
            w(UC_X86_REG_AX, h); ok()
        elif ah == 0x3E:
            f = self.files.pop(r(UC_X86_REG_BX), None)
            if f and f[3]:
                open(f[0], 'wb').write(f[1])
            ok()
        elif ah == 0x3F:
            bx, cx = r(UC_X86_REG_BX), r(UC_X86_REG_CX)
            f = self.files.get(bx)
            if f is None: return err(6)
            chunk = f[1][f[2]:f[2] + cx]
            self.wr(ds * 16 + dx, chunk); f[2] += len(chunk)
            w(UC_X86_REG_AX, len(chunk)); ok()
        elif ah == 0x40:
            bx, cx = r(UC_X86_REG_BX), r(UC_X86_REG_CX)
            if bx in (1, 2): w(UC_X86_REG_AX, cx); return ok()
            f = self.files.get(bx)
            if f is None: return err(6)
            data = self.rd(ds * 16 + dx, cx)
            if cx == 0: del f[1][f[2]:]
            else:
                f[1][f[2]:f[2] + len(data)] = data
            f[2] += len(data)
            w(UC_X86_REG_AX, cx); ok()
        elif ah == 0x42:
            bx, cx = r(UC_X86_REG_BX), r(UC_X86_REG_CX)
            f = self.files.get(bx)
            if f is None: return err(6)
            off = struct.unpack('<i', struct.pack('<HH', dx, cx))[0]
            base = [0, f[2], len(f[1])][ax & 3]
            f[2] = base + off
            w(UC_X86_REG_AX, f[2] & 0xFFFF); w(UC_X86_REG_DX, f[2] >> 16); ok()
        elif ah == 0x43:
            name = self.cstr(ds * 16 + dx)
            if self._path_for_read(name) is None: return err(2)
            w(UC_X86_REG_CX, 0x20); ok()
        elif ah == 0x41:
            name = os.path.basename(self.cstr(ds * 16 + dx))
            p = find_file(self.wdir, name)
            if p: os.remove(p)
            ok()
        elif ah == 0x1A: self.dta = ds * 16 + dx
        elif ah == 0x2F: w(UC_X86_REG_ES, self.dta >> 4); w(UC_X86_REG_BX, self.dta & 15)
        elif ah == 0x19: w(UC_X86_REG_AX, (ax & 0xFF00) | 2)              # C:
        elif ah == 0x0E: w(UC_X86_REG_AX, (ax & 0xFF00) | 5)
        elif ah == 0x29:                                  # parse file name into FCB at ES:DI
            si, es, di = r(UC_X86_REG_SI), r(UC_X86_REG_ES), r(UC_X86_REG_DI)
            name = self.cstr(ds * 16 + si)
            b, _, e = name.upper().partition('.')
            fcb = bytes([0]) + b[:8].ljust(8).encode() + e[:3].ljust(3).encode()
            self.wr(es * 16 + di, fcb)
            w(UC_X86_REG_SI, si + len(name)); w(UC_X86_REG_AX, ax & 0xFF00)
        elif ah == 0x11:                                  # FCB find first
            fcb = self.rd(ds * 16 + dx, 12)
            name = fcb[1:9].decode().strip() + '.' + fcb[9:12].decode().strip()
            w(UC_X86_REG_AX, (ax & 0xFF00) | (0 if self._path_for_read(name) else 0xFF))
        elif ah == 0x4E or ah == 0x4F:                    # find first / next (DTA)
            if ah == 0x4E:
                pat = os.path.basename(self.cstr(ds * 16 + dx)).upper()
                import fnmatch
                names = sorted({f.upper() for d in (self.wdir, self.game) for f in os.listdir(d)
                                if fnmatch.fnmatch(f.upper(), pat)})
                self.find = names
            if not self.find: return err(0x12)
            n = self.find.pop(0)
            p = self._path_for_read(n)
            ent = bytes(21) + bytes([0x20]) + struct.pack('<HHI', 0, 0, os.path.getsize(p)) + n.encode()[:12].ljust(13, b'\0')
            self.wr(self.dta, ent); ok()
        elif ah == 0x4C:
            self.exit_code = ax & 0xFF
            raise StopRun('exit %d' % self.exit_code)
        elif ah == 0x0B:                                  # kbhit: a key already typed; with --kbhit N the
            self.joy_polls = 0
            if not self.kbuf and self.kbhit_n:            # next one after N empty calls (else the player waits)
                self.kbhit_polls += 1
                if self.kbhit_polls >= self.kbhit_n: self.release('kbhit')
            w(UC_X86_REG_AX, (ax & 0xFF00) | (0xFF if self.kbuf else 0))
        elif ah == 0x01:                                  # getche (MISC#2)
            if not self.kbuf: self.release('getche')
            w(UC_X86_REG_AX, (ax & 0xFF00) | (self.kbuf.pop(0) & 0xFF))
        else:
            raise RuntimeError('INT 21h AH=%02X at %04X:%04X' % (ah, r(UC_X86_REG_CS), r(UC_X86_REG_IP)))

    # ------------------------------------------------------------ running
    def far_call(self, seg, off, args=(), ds=COVERT_DS, sp=0x04C0):
        uc = self.uc
        for a in reversed(args):
            sp -= 2; self.wr(ds * 16 + sp, struct.pack('<H', a & 0xFFFF))
        sp -= 4; self.wr(ds * 16 + sp, struct.pack('<HH', 0, TRAP_SEG))
        for reg in (UC_X86_REG_SS, UC_X86_REG_DS, UC_X86_REG_ES): self.w(reg, ds)
        self.w(UC_X86_REG_SP, sp)
        self.w(UC_X86_REG_CS, seg); self.w(UC_X86_REG_IP, off)
        uc.emu_start(seg * 16 + off, TRAP_SEG * 16)
        return self.r(UC_X86_REG_AX)

    def load_overlay(self, name, seg, extra=None):
        mz = Mz(open(find_file(self.game, name), 'rb').read())
        img = mz.loaded(seg)
        self.wr(seg * 16, img)
        if extra: self.wr(seg * 16 + (len(img) + 15) // 16 * 16, extra)   # next paragraph
        # overlay header: +28 code paragraph (relative to the load segment),
        # +2E first slot, +30 routine count, +32 routine offsets
        cseg = seg + struct.unpack_from('<H', mz.image, 0x28)[0]
        first, count = struct.unpack_from('<HH', mz.image, 0x2E)
        offs = struct.unpack_from('<%dH' % count, mz.image, 0x32)
        return {first + k: (cseg, o) for k, o in enumerate(offs)}

    def _snd_slot(self, uc, addr, size, routine):
        sp = self.r(UC_X86_REG_SS) * 16 + self.r(UC_X86_REG_SP)
        arg = struct.unpack('<h', self.rd(sp + 4, 2))[0]
        self.sndlog.append((len(self.captures), routine, arg))

    def setup_covert(self, gfx='M', snd='N', joy=0):
        """What COVERT.EXE does before it runs a program (see docs/NOTES.md)."""
        fonts = open(find_file(self.game, 'FONTS.CV'), 'rb').read()
        self.gfx = self.load_overlay('%sGRAPHIC.EXE' % gfx, GFX_SEG, fonts)
        self.load_overlay('MISC.EXE', MISC_SEG)
        self.snd = self.load_overlay('%sSOUND.CA' % snd, SND_SEG)
        self.wr(0x4F0, struct.pack('<HH', 0x4C0, COVERT_DS))
        blk = bytearray(BLOCK_SIZE)
        blk[2], blk[3], blk[4] = ord(gfx), ord(snd), joy
        struct.pack_into('<HHH', blk, 0x60, GFX_SEG, MISC_SEG, SND_SEG)
        self.wr(BLOCK, blk)
        self.mem_init(SND_MCB + 1 + SND_PARAS.get(snd.upper(), 0x40B))   # COVERT.EXE's own blocks end here
        call = lambda slots, k, *a: self.far_call(*slots[k], args=a)
        call(self.gfx, 36, 0)
        for i in range(3):
            s = call(self.gfx, 0, i)
            call(self.gfx, 24, i, s)
        call(self.snd, 100)

    def run_program(self, name, state, max_ins=int(os.environ.get('DOSRUN_MAX', '400000000'))):
        self.wr(BLOCK, bytes([state]))
        mz = Mz(open(find_file(self.game, name), 'rb').read())
        if mz.image[:2] != b'MZ' and mz.nrel == 0 and b'RB' in mz.d[:0x40]:
            pass
        self.psp = COVERT_PSP                     # DOS (DOSBox) makes the environment, then gives
        envseg = self.alloc(ENV_PARAS)            # the program all the free memory
        psp = self.alloc(self.largest())
        for b in self.mcbs:
            if b[0] + 1 in (envseg, psp): b[2] = psp
        self.mcb_write_all()
        self.mcb_write(self.index_of(psp), os.path.splitext(name.upper())[0])
        self.psp = psp
        load = psp + 0x10
        img = mz.loaded(load)
        self.wr(load * 16, img)
        self.wr(envseg * 16, b'PATH=C:\\\0\0\x01\0C:\\COVERT\\' + name.upper().encode() + b'\0')
        p = bytearray(256)
        p[0:2] = b'\xcd\x20'
        struct.pack_into('<H', p, 2, psp + self.mcbs[self.index_of(psp)][1])
        struct.pack_into('<H', p, 0x2C, envseg)
        p[0x80], p[0x81] = 0, 0x0D
        self.wr(psp * 16, p)
        for reg, v in ((UC_X86_REG_DS, psp), (UC_X86_REG_ES, psp), (UC_X86_REG_SS, load + mz.ss)):
            self.w(reg, v)
        self.w(UC_X86_REG_SP, mz.sp)
        self.load_seg = load
        info = PROGRAMS.get(name.lower(), {'thunk': 0x196})
        for k in range(11):                       # the program's sound slots 100-110 (far call lands at +2)
            a = load * 16 + info['thunk'] + 7 * (100 + k) + 2
            self.uc.hook_add(UC_HOOK_CODE, self._snd_slot, k, a, a)
        if 'dgroup' in info:
            self.dgroup_seg = load + info['dgroup']
            self.seed_var = info['seed']
            self.seed_first = info.get('seed_first', False)
            sa = self.dgroup_seg * 16 + self.seed_var   # the seed as first stored: a state loaded later
            self.uc.hook_add(UC_HOOK_MEM_WRITE, self._seed_write, None, sa, sa + 1)   # rewrites the variable
        if 'anim' in info:
            # An animation whose file did not load goes on with the byte code of the one
            # before. If that one was ended (its memory freed: a later pool may have been
            # put over it), it runs whatever is there now, which the port does not do
            # (it ends the animation). If it still plays, the images of the new file that
            # did not fit are left as the file's raw words, which the original draws as
            # sprites from whatever memory they point at (the port draws nothing there).
            # Both noted (the first of each), so comparisons know.
            self.anim_live = False
            loaded, ended, failed = (load * 16 + a for a in info['anim'])
            noted = set()
            def anim_event(uc, addr, size, kind):
                if kind == 'failed' and self.anim_live not in noted:
                    noted.add(self.anim_live)
                    self.notes.append('%03d animation load failed %s' % (len(self.captures), (
                        'while one plays: the images that did not fit are drawn from whatever memory '
                        'the file\'s raw words point at' if self.anim_live else
                        'after the last one ended: the original runs freed memory as byte code')))
                self.anim_live = kind == 'loaded' or (kind == 'failed' and self.anim_live)
            for a, kind in ((loaded, 'loaded'), (ended, 'ended'), (failed, 'failed')):
                self.uc.hook_add(UC_HOOK_CODE, anim_event, kind, a, a)
        self.npolls = 0
        for spec in filter(None, os.environ.get('DOSRUN_HOOKS', '').split(',')):   # debugging: NAME=IMAGEOFS
            hn, _, ho = spec.partition('=')
            a = load * 16 + int(ho, 16)
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, addr, size, hn: sys.stderr.write(
                'hook %s polls %d ticks %d\n' % (hn, self.npolls, self.ticks)), hn, a, a)
        if self.bot is not None and hasattr(self.bot, 'attach'):   # a bot that watches the program run
            self.bot.attach(self, name, load)
        self.w(UC_X86_REG_CS, load + mz.cs); self.w(UC_X86_REG_IP, mz.ip)
        try:
            self.uc.emu_start((load + mz.cs) * 16 + mz.ip, 0xFFFFF, count=max_ins)
            raise StopRun('instruction limit at %04X:%04X' % (self.r(UC_X86_REG_CS), self.r(UC_X86_REG_IP)))
        except StopRun as e:
            self.capture('end: ' + str(e))
            self.write_notes()
            if os.environ.get('DOSRUN_MEMDUMP'):                 # debugging: physical START,LENGTH
                st, ln = (int(x, 16) for x in os.environ['DOSRUN_MEMDUMP'].split(','))
                open(os.path.join(self.out, 'memdump.bin'), 'wb').write(self.rd(st, ln))
            return str(e)
        except UcError as e:
            self.write_notes()
            raise RuntimeError('%s at %04X:%04X (load segment %04X)' % (e, self.r(UC_X86_REG_CS), self.r(UC_X86_REG_IP), load))

class StopRun(Exception):
    pass

def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument('game'); ap.add_argument('keys'); ap.add_argument('out')
    ap.add_argument('--program', help='program to run (default: the one COVERT.EXE runs for the state)')
    ap.add_argument('--state', type=int, help='launcher state (default: the --env block\'s, or 11)')
    ap.add_argument('--time', default='12:00:00')
    ap.add_argument('--unpacked', help='use this unpacked copy of the program (default: catool unexe)')
    ap.add_argument('--sound', default='N', help='sound card letter: N (default) or A (AdLib driver loaded)')
    ap.add_argument('--joy', action='store_true', help='"Joystick and Keyboard" (the shared block\'s byte 4)')
    ap.add_argument('--env', help='start with this shared block and state (a block.bin from an earlier run)')
    ap.add_argument('--file', action='append', default=[], metavar='SRC=NAME',
                    help='put a copy of SRC among the files the program finds (save folder) as NAME')
    ap.add_argument('--kbhit', type=int, default=0, help='kbhit() lets the next key come after N empty calls (default: never)')
    ap.add_argument('--polls', type=int, default=2, help='a key comes after N empty keyboard polls in a row (default 2)')
    ap.add_argument('--bot', help='a Python file with a class Bot(args): its next(machine, ds) gives the keys '
                                   'to go on with when the list runs out; keys.txt has them all')
    ap.add_argument('--bot-args', default='', help='for the bot')
    ap.add_argument('--no-files', action='store_true', help='no .png and .ds files for the captures')
    ap.add_argument('-v', action='store_true')
    a = ap.parse_args()
    if a.env and a.state is None: a.state = open(a.env, 'rb').read(1)[0]
    if a.state is None: a.state = 11
    if not a.program: a.program = program_for_state(a.game, a.state)
    os.makedirs(a.out, exist_ok=True)
    keys = [key_word(k) for k in a.keys.split(',') if k]
    hms = tuple(int(x) for x in a.time.split(':'))
    m = Machine(a.game, a.out, keys, hms, log=print if a.v else None)
    m.kbhit_n = a.kbhit
    m.polls = a.polls
    m.files_out = not a.no_files
    if a.bot:
        import importlib.util
        spec = importlib.util.spec_from_file_location('dosrun_bot', a.bot)
        mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
        m.bot = mod.Bot(a.bot_args)
        m.names = [k for k in a.keys.split(',') if k]
    # EXEPACKed programs are unpacked with catool (the C unpacker, checked by make check)
    exe = a.unpacked
    if not exe:
        exe = os.path.join(a.out, 'unpacked_' + a.program.upper())
        subprocess.run([os.path.join(ROOT, 'build', 'catool'), a.game, 'unexe', a.program, exe],
                       check=True, stdout=subprocess.DEVNULL)
    tmpgame = tempfile.mkdtemp()
    for f in os.listdir(a.game): os.symlink(os.path.join(os.path.abspath(a.game), f), os.path.join(tmpgame, f))
    os.remove(find_file(tmpgame, a.program)); shutil.copy(exe, os.path.join(tmpgame, a.program.upper()))
    m.game = tmpgame
    for spec in a.file:
        src, _, name = spec.partition('=')
        shutil.copy(src, os.path.join(m.wdir, (name or os.path.basename(src)).upper()))
    m.setup_covert(snd=a.sound.upper(), joy=1 if a.joy else 0)
    if a.env:                                     # keep this machine's overlay segments and hardware letters
        blk = bytearray(open(a.env, 'rb').read()[:BLOCK_SIZE].ljust(BLOCK_SIZE, b'\0'))
        cur = m.rd(BLOCK, BLOCK_SIZE)
        blk[2:5] = cur[2:5]; blk[0x60:0x66] = cur[0x60:0x66]
        m.wr(BLOCK, blk)
    why = m.run_program(a.program, a.state)
    blk = m.rd(BLOCK, BLOCK_SIZE)
    open(os.path.join(a.out, 'block.bin'), 'wb').write(blk)
    info = PROGRAMS.get(a.program.lower())
    if info:                                      # the program's random seed (FINAL DS:9E8A, GAME DS:7898)
        seed = m.seed if m.seed is not None else struct.unpack('<H', m.rd((m.load_seg + info['dgroup']) * 16 + info['seed'], 2))[0]
        open(os.path.join(a.out, 'seed.txt'), 'w').write('%d\n' % seed)
    with open(os.path.join(a.out, 'captures.txt'), 'w') as f:
        for i, (w_, c) in enumerate(m.captures): f.write('%03d %08x %s\n' % (i, c, w_))
    with open(os.path.join(a.out, 'sound.txt'), 'w') as f:      # sound requests: capture, slot, argument
        for n, k, arg in m.sndlog: f.write('%03d %d %d\n' % (n, k, arg))
    if m.names is not None:                       # the keys the program read, for compare.py
        used = len(m.names) - len(m.keys)
        open(os.path.join(a.out, 'keys.txt'), 'w').write(','.join(m.names[:used]) + '\n')
    print('%s; %d captures; next state %d' % (why, len(m.captures), blk[0]))
    shutil.rmtree(tmpgame)

if __name__ == '__main__':
    main()
