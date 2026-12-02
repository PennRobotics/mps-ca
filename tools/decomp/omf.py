"""Object modules (OMF) as Microsoft C 5.1 and MASM 5.10 write them, and libraries of them (LIB):
each segment's bytes, which bytes LINK fills in (fixups) and with what, and the public names."""
import struct


class Segment:
    def __init__(self, name, cls, align, length):
        self.name, self.cls, self.align, self.length = name, cls, align, length
        self.data = bytearray(length)
        self.fixups = {}                       # offset -> Fixup


class Fixup:
    """A place LINK fills in: kind 'off', 'seg', 'ptr', 'lo' or 'hi'; self-relative or not; the
    target as ('ext', name), ('seg', name) or ('grp', name), and a displacement."""
    def __init__(self, at, kind, rel, target, disp, frame):
        self.at, self.kind, self.rel, self.target, self.disp, self.frame = at, kind, rel, target, disp, frame

    @property
    def size(self):
        return {'lo': 1, 'hi': 1, 'off': 2, 'seg': 2, 'ptr': 4}[self.kind]

    def __repr__(self):
        return 'Fixup(%04X %s%s %s%+d)' % (self.at, self.kind, ' rel' if self.rel else '', self.target, self.disp)


KINDS = {0: 'lo', 1: 'off', 2: 'seg', 3: 'ptr', 4: 'hi', 5: 'off'}


class Module:
    def __init__(self, data, name=''):
        self.name = name
        self.segments, self.publics, self.externs, self.groups, self.communals = [], {}, [], {}, []
        self.comments = []
        names, grpnames = [''], ['']
        threads = {('t', i): None for i in range(4)}
        threads.update({('f', i): None for i in range(4)})
        last = None
        i = 0
        while i + 3 <= len(data):
            t, n = data[i], struct.unpack_from('<H', data, i + 1)[0]
            body = data[i + 3:i + 2 + n]               # without the checksum byte
            i += 3 + n
            if t == 0x80:
                self.name = self.name or body[1:1 + body[0]].decode('latin-1')
            elif t == 0x88:
                self.comments.append(bytes(body))
            elif t == 0x96:                            # LNAMES
                j = 0
                while j < len(body):
                    ln = body[j]
                    names.append(body[j + 1:j + 1 + ln].decode('latin-1'))
                    j += 1 + ln
            elif t == 0x98:                            # SEGDEF
                acbp = body[0]
                j = 1 + (3 if acbp >> 5 == 0 else 0)
                length = struct.unpack_from('<H', body, j)[0] + (0x10000 if acbp & 2 else 0)
                j += 2
                sn, j = index(body, j)
                cn, j = index(body, j)
                self.segments.append(Segment(names[sn], names[cn], acbp >> 5, length))
            elif t == 0x9A:                            # GRPDEF
                gn, j = index(body, 0)
                members = []
                while j < len(body):
                    s, j = index(body, j + 1)
                    members.append(self.segments[s - 1].name)
                self.groups[names[gn]] = members
                grpnames.append(names[gn])
            elif t in (0x8C, 0xB4):                    # EXTDEF
                j = 0
                while j < len(body):
                    ln = body[j]
                    self.externs.append(body[j + 1:j + 1 + ln].decode('latin-1'))
                    _, j = index(body, j + 1 + ln)
            elif t == 0xB0:                            # COMDEF: communal variables
                j = 0
                while j < len(body):
                    ln = body[j]
                    nm = body[j + 1:j + 1 + ln].decode('latin-1')
                    _, j = index(body, j + 1 + ln)
                    kind = body[j]
                    j += 1
                    size, j = comlen(body, j)
                    if kind == 0x61:                   # FAR: count and element size
                        el, j = comlen(body, j)
                        size *= el
                    self.communals.append((nm, size, 'far' if kind == 0x61 else 'near'))
                    self.externs.append(nm)
            elif t in (0x90, 0xB6):                    # PUBDEF
                grp, j = index(body, 0)
                seg, j = index(body, j)
                if seg == 0:
                    j += 2
                while j < len(body):
                    ln = body[j]
                    name = body[j + 1:j + 1 + ln].decode('latin-1')
                    off = struct.unpack_from('<H', body, j + 1 + ln)[0]
                    _, j = index(body, j + 3 + ln)
                    self.publics[name] = (self.segments[seg - 1].name if seg else None, off)
            elif t == 0xA0:                            # LEDATA
                seg, j = index(body, 0)
                off = struct.unpack_from('<H', body, j)[0]
                s = self.segments[seg - 1]
                s.data[off:off + len(body) - j - 2] = body[j + 2:]
                last = (s, off)
            elif t == 0xA2:                            # LIDATA
                seg, j = index(body, 0)
                off = struct.unpack_from('<H', body, j)[0]
                s = self.segments[seg - 1]
                j += 2
                while j < len(body):
                    blob, j = lidata(body, j)
                    s.data[off:off + len(blob)] = blob
                    off += len(blob)
                last = None
            elif t == 0x9C:                            # FIXUPP
                j = 0
                while j < len(body):
                    b = body[j]
                    if b & 0x80 == 0:                  # THREAD
                        method = (b >> 2) & 7
                        j += 1
                        datum = None
                        if b & 0x40:                   # frame thread
                            if method < 3:
                                datum, j = index(body, j)
                            threads[('f', b & 3)] = (method, datum)
                        else:
                            datum, j = index(body, j)
                            threads[('t', b & 3)] = (method & 3, datum)
                        continue
                    rel = not b & 0x40
                    loc = (b >> 2) & 0xF
                    at = ((b & 3) << 8) | body[j + 1]
                    fix = body[j + 2]
                    j += 3
                    if fix & 0x80:
                        frame = threads[('f', (fix >> 4) & 3)]
                    else:
                        fm = (fix >> 4) & 7
                        fd = None
                        if fm < 3:
                            fd, j = index(body, j)
                        frame = (fm, fd)
                    if fix & 0x08:
                        tm, td = threads[('t', fix & 3)]
                        tm |= fix & 4
                    else:
                        tm = fix & 7
                        td, j = index(body, j)
                    disp = 0
                    if not tm & 4:
                        disp = struct.unpack_from('<H', body, j)[0]
                        j += 2
                    tm &= 3
                    if tm == 0:
                        target = ('seg', self.segments[td - 1].name)
                    elif tm == 1:
                        target = ('grp', grpnames[td])
                    else:
                        target = ('ext', self.externs[td - 1])
                    if last:
                        s, base = last
                        s.fixups[base + at] = Fixup(base + at, KINDS.get(loc, 'off'), rel, target, disp,
                                                    frame)
            elif t == 0x8A:
                break
        self.size = i

    def segment(self, name):
        return next((s for s in self.segments if s.name == name), None)


def index(body, j):
    """An OMF index: one byte, or two with the top bit of the first set."""
    b = body[j]
    if b & 0x80:
        return ((b & 0x7F) << 8) | body[j + 1], j + 2
    return b, j + 1


def comlen(body, j):
    b = body[j]
    if b <= 0x80:
        return b, j + 1
    n = {0x81: 2, 0x84: 3, 0x88: 4}[b]
    return int.from_bytes(body[j + 1:j + 1 + n], 'little'), j + 1 + n


def lidata(body, j):
    """An LIDATA block (repeat count, block count, then data or nested blocks): (bytes, next index)."""
    rep, blocks = struct.unpack_from('<HH', body, j)
    j += 4
    if blocks == 0:
        n = body[j]
        out = bytes(body[j + 1:j + 1 + n])
        j += 1 + n
    else:
        out = b''
        for _ in range(blocks):
            part, j = lidata(body, j)
            out += part
    return out * rep, j


def library(data):
    """The modules of a LIB file, in library order."""
    page = struct.unpack_from('<H', data, 1)[0] + 3
    dict_at = struct.unpack_from('<I', data, 3)[0]
    out, pos = [], page
    while pos < dict_at and data[pos] == 0x80:
        m = Module(data[pos:dict_at])
        out.append(m)
        pos += m.size
        pos = (pos + page - 1) // page * page
    return out
