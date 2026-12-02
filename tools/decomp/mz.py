"""MZ executables as LINK wrote them: the load image (EXEPACK undone), the relocations, the entry
point and stack, and DGROUP (the Microsoft C runtime's copyright is at its offset 8)."""
import struct


class Exe:
    def __init__(self, data, name=''):
        if data[:2] != b'MZ':
            raise ValueError('%s: not an MZ executable' % name)
        self.name, self.data = name, data
        cblp, cp, crlc, hdr, self.minalloc, self.maxalloc, ss, sp, self.csum, ip, cs, lfarlc = \
            struct.unpack_from('<12H', data, 2)
        self.header = hdr * 16
        raw = data[self.header:(cp - 1) * 512 + (cblp or 512)]
        self.packed = not crlc and len(raw) > cs * 16 + 18 and \
            raw[cs * 16 + (14 if ip == 16 else 16):][:2] == b'RB'
        if self.packed:
            pk = cs * 16
            self.ip, self.cs, _, self.pack_size, self.sp, self.ss, self.dest_len = struct.unpack_from('<7H', raw, pk)
            self.image = unpack(raw, pk, self.dest_len * 16)
            self.relocs = exepack_relocs(raw, pk)
        else:
            self.ip, self.cs, self.sp, self.ss = ip, cs, sp, ss
            self.image = bytes(raw)
            self.relocs = [struct.unpack_from('<2H', data, lfarlc + 4 * i)[::-1] for i in range(crlc)]
        self.reloc_order = [s * 16 + o for s, o in self.relocs]      # as stored (LINK's order)
        self.relocs = sorted(self.reloc_order)                       # linear addresses of segment words
        at = self.image.find(b'MS Run-Time Library')
        self.dgroup = at - 8 if at >= 8 else None

    def word(self, a):
        return struct.unpack_from('<H', self.image, a)[0]

    def frames(self):
        """{frame: number of relocations naming it}: the segments the code and data refer to."""
        out = {}
        for a in self.relocs:
            f = self.word(a)
            out[f] = out.get(f, 0) + 1
        return out


def unpack(raw, pk, size):
    """EXEPACK's data, unpacked from the end backwards."""
    out = bytearray(size)
    pos, o = pk - 1, size
    while pos >= 0 and raw[pos] == 0xFF:
        pos -= 1
    while True:
        cmd, n = raw[pos], raw[pos - 2] | raw[pos - 1] << 8
        pos -= 3
        if cmd & 0xFE == 0xB0:
            o -= n
            out[o:o + n] = bytes([raw[pos]]) * n
            pos -= 1
        elif cmd & 0xFE == 0xB2:
            o -= n
            out[o:o + n] = raw[pos - n + 1:pos + 1]
            pos -= n
        else:
            raise ValueError('EXEPACK data corrupt')
        if cmd & 1:
            break
    out[:o] = raw[:o]
    return bytes(out)


def exepack_relocs(raw, pk):
    """EXEPACK's relocation table: 16 groups, one per 64 KB, each a count and offsets."""
    msg = raw.find(b'Packed file is corrupt', pk)
    pos = msg + len(b'Packed file is corrupt')
    out = []
    for i in range(16):
        n, = struct.unpack_from('<H', raw, pos)
        pos += 2
        for _ in range(n):
            out.append((i * 0x1000, struct.unpack_from('<H', raw, pos)[0]))
            pos += 2
    return out
