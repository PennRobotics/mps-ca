"""Annotated disassembly of a Covert Action program (unpacked MZ).
usage: annot.py PROGRAM.EXE functions.txt DGROUP_PARA <func-name-or-imgofs> [...]
Annotates far calls into the thunk table (slot -> overlay routine), near/far
calls to known functions, and immediates that point at strings in DGROUP."""
import sys, struct, re
from capstone import Cs, CS_ARCH_X86, CS_MODE_16
exe, flist, dgroup = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
THUNK = 0x196 if ('FINAL' in exe.upper() or 'BUG' in exe.upper() or 'TAC' in exe.upper()) else 0x10A
CODESEG = {'GAME': 0xF70, 'CODE': 0xB40, 'BUG': 0xE80, 'CHASE': 0xDF0, 'TAC': 0xE80}.get(next((k for k in ('GAME', 'CODE', 'BUG', 'CHASE', 'TAC') if k in exe.upper()), None), None)
d = open(exe, 'rb').read()
img = d[struct.unpack_from('<H', d, 8)[0] * 16:]
DS = dgroup * 16
funcs = {}
for line in open(flist):
    a, name, size, callers = (line.rstrip('\n').split('\t') + [''])[:4]
    seg, off = (int(x, 16) for x in a.split(':'))
    funcs[(seg - 0x1000) * 16 + off] = (name, int(size))
byname = {v[0]: k for k, v in funcs.items()}
def slot_name(target):
    rel = target - THUNK
    if rel < 0 or rel >= 7 * 111: return None
    k, r = divmod(rel, 7)
    if r == 2 or (r == 0 and img[target] == 0xE8):
        if k <= 50: return 'GFX#%d' % k
        if 90 <= k <= 97: return 'MISC#%d' % (k - 90)
        if 100 <= k <= 110: return 'SND#%d' % (k - 100)
        return 'SLOT%d' % k
    return None
def string_at(off):
    if not (0 <= off < 0x8000): return None
    p = DS + off
    if p >= len(img): return None
    b = img[p:p + 60].split(b'\0')[0]
    if len(b) >= 3 and all(32 <= c < 127 or c in (10, 13) for c in b):
        return b.decode('latin1').replace('\n', '\\n')
    return None
md = Cs(CS_ARCH_X86, CS_MODE_16)
for arg in sys.argv[4:]:
    end = None
    if '-' in arg and not arg.startswith('FUN'):
        arg, end = arg.split('-'); end = int(end, 0)
    start = byname.get(arg, None)
    if start is None: start = int(arg, 0)
    name, size = funcs.get(start, ('?', 0x200))
    if end is not None: size = end - start
    seg_base = (start // 0x1000) * 0x1000 if start >= 0x1000 else 0  # code seg of this function (1100 -> 0x1000)
    seg_base = 0x1000 if start >= 0x1000 else 0
    if CODESEG is not None: seg_base = CODESEG if start >= CODESEG else 0   # GAME: code segment 10F7, CODE: 10B4
    print('==== %s @ image %05x (seg-off %04x) size %d' % (name, start, start - seg_base, size))
    for ins in md.disasm(img[start:start + size], start - seg_base):
        txt = '%s %s' % (ins.mnemonic, ins.op_str)
        note = ''
        m = re.match(r'lcall 0, (0x[0-9a-f]+|\d+)', txt)
        if m:
            t = int(m.group(1), 0)
            sn = slot_name(t)
            note = sn if sn else funcs.get(t, ('far %x' % t,))[0]
        elif ins.mnemonic == 'lcall':
            m2 = re.match(r'lcall (0x[0-9a-f]+), (0x[0-9a-f]+)', txt)
            if m2:
                sg, of = int(m2.group(1), 16), int(m2.group(2), 16)
                tgt = sg * 16 + of
                note = funcs.get(tgt, ('far %05x' % tgt,))[0]
        elif ins.mnemonic == 'call':
            m3 = re.match(r'(0x[0-9a-f]+)$', ins.op_str)
            if m3:
                tgt = (int(m3.group(1), 16) & 0xFFFF) + seg_base
                note = funcs.get(tgt, ('?%05x' % tgt,))[0]
        else:
            for imm in re.findall(r'0x[0-9a-f]+', ins.op_str):
                s = string_at(int(imm, 16))
                if s and ('mov ax' in txt or 'push' in txt or 'mov word ptr' in txt or 'lea' in txt):
                    note = '"%s"' % s[:50]; break
        if ins.mnemonic in ('call', 'jmp') or ins.mnemonic.startswith('j') or ins.mnemonic == 'loop':
            m4 = re.match(r'(0x[0-9a-f]+)$', ins.op_str)
            if m4:
                txt = '%s 0x%04x' % (ins.mnemonic, int(m4.group(1), 16) & 0xFFFF)
        print('%04x: %-28s %s' % (ins.address, txt, ('; ' + note) if note else ''))
