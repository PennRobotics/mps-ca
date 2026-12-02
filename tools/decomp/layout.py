"""Where things are in a program's load image: the MicroProse segment (MPS_TEXT), the game's code in
_TEXT, the runtime after it (Microsoft C 5.1's SLIBCR and LIBH, unmodified), and the game's share of
each DGROUP segment. All of it is worked out from the executable and the libraries, so the same code
serves each program; CODE.EXE's values are in the comments as an example."""
import struct

DOSSEG_NULL = 16          # LINK /DOSSEG keeps the first 16 bytes of _TEXT zero


class Layout:
    pass


def runtime_modules(img, start, libs):
    """The library modules whose _TEXT follows from start, in order, as LINK put them (library order).
    Returns [(image offset, module)]."""
    out, pos = [], start
    while True:
        best = None
        for m in libs:
            s = m.segment('_TEXT')
            if not s or not s.length or pos + s.length > len(img):
                continue
            mask = set()
            for f in s.fixups.values():
                mask.update(range(f.at, f.at + f.size))
            if all(k in mask or s.data[k] == img[pos + k] for k in range(s.length)):
                if best is None or s.length > best.segment('_TEXT').length:
                    best = m
        if best is None:
            return out
        out.append((pos, best))
        pos += best.segment('_TEXT').length
        if pos & 1:
            pos += 1


def find(exe, libs):
    """The layout of a program linked as: MPSLIB (far MPS_TEXT), the game's C, then the runtime."""
    L = Layout()
    img = L.img = exe.image
    L.exe = exe
    L.dgroup = exe.dgroup                                   # CODE: 0x36D0
    L.text = exe.cs * 16                                    # crt0's frame: _TEXT's (CODE: 0xB40)
    L.crt0 = L.text + exe.ip                                # CODE: 0x2AC0 (_TEXT:1F80)
    # MPS_TEXT is first; _TEXT starts after it, word aligned, with LINK's 16 zero bytes
    k = L.text
    while k < L.text + 16 and img[k:k + 16] != bytes(16):
        k += 1
    L.text_start = k                                        # CODE: 0xB4A
    L.game = (k + DOSSEG_NULL, L.crt0)                      # CODE: 0xB5A..0x2AC0
    L.mps = (0, L.text_start)
    L.runtime = runtime_modules(img, L.crt0, libs)
    # each runtime module's data, from its code's fixups into DGROUP segments
    bases = {}
    for pos, m in L.runtime:
        s = m.segment('_TEXT')
        for f in s.fixups.values():
            if f.kind == 'off' and not f.rel and f.target[0] == 'seg' and f.target[1] != '_TEXT':
                v = struct.unpack_from('<H', img, pos + f.at)[0]
                inner = struct.unpack_from('<H', s.data, f.at)[0]
                bases.setdefault((m.name, f.target[1]), set()).add((v - f.disp - inner) & 0xFFFF)
    L.runtime_data = bases
    first = {}                                              # segment -> the runtime's first byte in it
    for (mname, seg), vs in bases.items():
        first[seg] = min(first.get(seg, 0xFFFF), min(vs))
    ds_end = len(img) - L.dgroup                            # initialised data ends (CODE: 0x1A70)
    L.stack = exe.ss * 16 - L.dgroup                        # CODE: 0x1DF0
    # the game's parts: _DATA from DS:0042 up to crt0's; CONST between XCFE and HDR; _BSS from the
    # end of the initialised data to the runtime's; c_common from XOB to the stack
    L.data = {'_DATA': (0x42, first['_DATA'])}
    hdr = first.get('HDR')
    xcfe = first.get('XCFE')
    if hdr is not None and xcfe is not None and hdr > xcfe:
        L.data['CONST'] = (xcfe, hdr)
    rt_bss = first.get('_BSS')
    xob = first.get('XOB')
    L.data['_BSS'] = (ds_end, rt_bss if rt_bss is not None else xob)
    rt_bss_len = sum(m.segment('_BSS').length for _, m in L.runtime if m.segment('_BSS'))
    L.data['c_common'] = (xob, L.stack) if xob is not None else (L.data['_BSS'][1] + rt_bss_len, L.stack)
    # relocations: segment words in the image, and the frames they hold
    L.relocs = {a: exe.word(a) for a in exe.relocs}
    L.frames = {0: 'MPS_TEXT', L.dgroup >> 4: 'DGROUP', L.text >> 4: '_TEXT'}
    return L


def far_calls(L):
    """{image offset of a 9A instruction in the game code: (frame, offset)} for far calls with a
    relocated segment."""
    out = {}
    for a, frame in L.relocs.items():
        i = a - 3
        if L.game[0] <= i < L.game[1] and L.img[i] == 0x9A:
            out[i] = (frame, struct.unpack_from('<H', L.img, i + 1)[0])
    return out
