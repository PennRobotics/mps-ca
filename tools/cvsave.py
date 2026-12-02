#!/usr/bin/env python3
"""Covert Action save editor: CV0.SVE .. CV3.SVE of release 447.01.

    python3 tools/cvsave.py [CV0.SVE]           the editor window (needs Tk: python3-tk)
    python3 tools/cvsave.py --check CV0.SVE     the problems the window's Check lists
    python3 tools/cvsave.py --json CV0.SVE      every field as JSON
    python3 tools/cvsave.py --diff A.SVE B.SVE  the fields that differ
    python3 tools/cvsave.py --fields            every field with its offset and meaning (Markdown)
    python3 tools/cvsave.py --schema            the fields for the web editor (web/format.js)

A saved game is the state the six programs hand each other: COVERT.EXE's
shared block from its byte 0x10 on (0x3F0 bytes), then twelve regions of
FINAL.EXE's data segment, copied byte for byte (FUN_A2F6 writes them,
FUN_A6DD reads them). Three regions are as long as the block's counts say.
The editor shows every byte, the unknown ones as "unused", and writes back
only the bytes of the fields you change: the rest stays as the game wrote it.
"""
import json
import os
import re
import struct
import sys

BLOCK_IN_FILE = 0x10            # a save starts at the shared block's byte 0x10
MAX_PARTICIPANTS = 32           # what the data segments have room for
MAX_EVENTS = 64
CAREER_RECORD_END = 0x1FC       # the game only adds a case while the end mark is before this


class FormatError(Exception):
    """Not a saved game this editor understands."""


# ------------------------------------------------------------------ fields

class Part:
    """A piece of a number field: a flag bit, a group of bits, a reference."""

    def __init__(self, name, shift, width=1, kind=None, ref=None, choices=None, doc='', when=0, alias=False):
        self.name, self.shift, self.width = name, shift, width
        self.kind = kind or ('bool' if width == 1 else 'num')     # bool, num, enum, ref; name: from the tables
        self.ref, self.choices, self.doc = ref, choices or {}, doc
        self.when = when            # a ref that counts only while one of these bits is set
        self.alias = alias          # another view of bits other parts cover (the name bits of a face)
        self.max = (1 << width) - 1
        self.mask = self.max << shift

    def get(self, v):
        return (v >> self.shift) & self.max

    def put(self, v, x):
        if not 0 <= x <= self.max:
            raise ValueError('%s takes 0 to %d' % (self.name, self.max))
        return (v & ~self.mask) | (x << self.shift)


class Bits:
    """One flag bit per record of a section (or per number, for a label pattern)."""

    def __init__(self, ref, count, shift=0, prefix='', names=None):
        self.ref, self.count, self.shift, self.prefix, self.names = ref, count, shift, prefix, names or {}


class Field:
    """One value in a record. kind: 'int', 'text' (NUL-terminated), 'raw' or 'career'."""

    def __init__(self, name, off, kind, size, signed=False, doc='', ds=None, ref=None, enum=None,
                 parts=(), bits=(), show=None, readonly=None):
        self.name, self.off, self.kind, self.size, self.signed = name, off, kind, size, signed
        self.doc, self.ds, self.ref, self.enum = doc, ds, ref, enum or {}
        self.parts, self.bits, self.show, self.readonly = list(parts), list(bits), show, readonly
        if kind == 'int':
            code = {1: 'b', 2: 'h', 4: 'i'}[size]
            self.fmt = '<' + (code if signed else code.upper())
            bits_ = 8 * size
            self.lo, self.hi = ((-(1 << (bits_ - 1)), (1 << (bits_ - 1)) - 1) if signed else (0, (1 << bits_) - 1))

    @property
    def flaglike(self):
        return bool(self.parts or self.bits)

    def read(self, buf):
        if self.kind == 'int':
            return struct.unpack_from(self.fmt, buf, self.off)[0]
        if self.kind == 'text':
            return text_decode(buf[self.off:self.off + self.size])
        return bytes(buf[self.off:self.off + self.size])

    def write(self, buf, value):
        if self.kind == 'int':
            if isinstance(value, bool) or not isinstance(value, int):
                raise ValueError('%s takes a number' % self.name)
            if not self.lo <= value <= self.hi:
                raise ValueError('%s takes %d to %d' % (self.name, self.lo, self.hi))
            struct.pack_into(self.fmt, buf, self.off, value)
        elif self.kind == 'text':
            if value == self.read(buf):
                return                              # keep what follows the old string's end as it was
            raw = text_encode(value)
            if len(raw) >= self.size:
                raise ValueError('%s holds at most %d characters' % (self.name, self.size - 1))
            buf[self.off:self.off + self.size] = raw + bytes(self.size - len(raw))
        else:
            value = hex_bytes(value) if isinstance(value, str) else bytes(value)
            if len(value) != self.size:
                raise ValueError('%s is %d bytes' % (self.name, self.size))
            buf[self.off:self.off + self.size] = value


def i8(name, off, doc='', **kw): return Field(name, off, 'int', 1, True, doc, **kw)
def u8(name, off, doc='', **kw): return Field(name, off, 'int', 1, False, doc, **kw)
def i16(name, off, doc='', **kw): return Field(name, off, 'int', 2, True, doc, **kw)
def u16(name, off, doc='', **kw): return Field(name, off, 'int', 2, False, doc, **kw)
def u32(name, off, doc='', **kw): return Field(name, off, 'int', 4, False, doc, **kw)
def text(name, off, size, doc='', **kw): return Field(name, off, 'text', size, False, doc, **kw)
def raw(name, off, size, doc='', **kw): return Field(name, off, 'raw', size, False, doc, **kw)


def text_decode(b):
    """The string up to its NUL; bytes outside printable ASCII as \\xNN, a newline as \\n."""
    s = bytes(b).split(b'\0', 1)[0]
    out = []
    for ch in s:
        if ch == 0x5C:
            out.append('\\\\')
        elif ch == 0x0A:
            out.append('\\n')
        elif 0x20 <= ch < 0x7F:
            out.append(chr(ch))
        else:
            out.append('\\x%02x' % ch)
    return ''.join(out)


def text_encode(s):
    out, i = bytearray(), 0
    while i < len(s):
        c = s[i]
        if c == '\\':
            if s[i + 1:i + 2] == '\\':
                out.append(0x5C); i += 2; continue
            if s[i + 1:i + 2] == 'n':
                out.append(0x0A); i += 2; continue
            m = re.match(r'\\x([0-9a-fA-F]{2})', s[i:])
            if not m:
                raise ValueError('a backslash starts \\\\, \\n or \\xNN')
            out.append(int(m.group(1), 16)); i += 4; continue
        if not 0x20 <= ord(c) < 0x7F:
            raise ValueError('the game has letters for plain ASCII only (write others as \\xNN)')
        out.append(ord(c)); i += 1
    if 0 in out:
        raise ValueError('a name cannot contain \\x00')
    return bytes(out)


def hex_bytes(s):
    s = re.sub(r'[\s,]', '', s)
    if s.lower().startswith('0x'):
        s = s[2:]
    if len(s) % 2 or re.search(r'[^0-9a-fA-F]', s):
        raise ValueError('write bytes as hex pairs: 00 1f a0 ...')
    return bytes.fromhex(s)


def B(off):
    return off - BLOCK_IN_FILE                      # block offset -> offset in the save


class RecType:
    def __init__(self, name, size, fields):
        self.name, self.size, self.fields = name, size, fields
        self.by_name = {f.name: f for f in fields}
        at = 0                                      # the fields tile the record: every byte is a field
        for f in sorted(fields, key=lambda f: f.off):
            assert f.off == at, '%s: %s at %#x, expected %#x' % (name, f.name, f.off, at)
            at += f.size
        assert at == size, '%s: fields cover %#x of %#x bytes' % (name, at, size)


DIFFICULTY = {0: 'Local', 1: 'National', 2: 'Regional', 3: 'Global'}
MONTHS = ['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September',
          'October', 'November', 'December']
LOG_TYPES = {0: 'plan event', 1: 'left a city', 4: 'Max flew', 5: 'Max broke in', 6: 'arrested',
             7: 'item found', 8: 'went into hiding', 9: 'released or out of hiding', 10: 'freed',
             11: 'INTERPOL sighting', 12: 'turned', 13: 'exchanged for Max'}
FACTS = [Part('face', 0), Part('name', 1), Part('organisation', 2), Part('city', 3)]
SITE_KNOWN = FACTS + [Part('participant', 4), Part('more information', 5), Part('jailbreak tried', 6),
                      Part('moved', 7), Part('rank', 8), Part('where recruited', 9), Part('who recruited', 10)]
GRID = [Part('x', 0, 4), Part('y', 4, 4), Part('high byte', 8, 8)]

FIRST_NAMES = [  # FINAL DS:4526: 64 women's names, then 64 men's
    'Georgina', 'Arkada', 'Yuria', 'Anatola', 'Andra', 'Nikola', 'Viktora', 'Ivana', 'Natasha', 'Svetlana',
    'Anna', 'Ludmilla', 'Lexandra', 'Katerina', 'Olga', 'Nadia', 'Leona', 'Pat', 'Carla', 'Bobbie', 'Jenny',
    'Frieda', 'Alice', 'Rose', 'Deirdre', 'Martha', 'Lisa', 'Erica', 'Liz', 'Emma', 'Isadora', 'Jane',
    'Omara', 'Alicia', 'Hasana', 'Leila', 'Yasria', 'Ailha', 'Yousfa', 'Aziza', 'Fatima', 'Benazir',
    'Ouida', 'Selima', 'Ismaila', 'Persis', 'Haurouna', 'Zara', 'Carlotta', 'Josita', 'Miguela', 'Ramona',
    'Luisa', 'Julia', 'Juanita', 'Raquel', 'Isabel', 'Maria', 'Elena', 'Linda', 'Carmen', 'Agnes',
    'Celeste', 'Phyllis', 'Georgi', 'Arkady', 'Yuri', 'Anatol', 'Andrei', 'Nikita', 'Viktor', 'Ivan',
    'Boris', 'Nikolai', 'Grigori', 'Pavel', 'Mischa', 'Petrov', 'Vladimir', 'Mikhail', 'Leon', 'Ian',
    'Carl', 'Bob', 'Jim', 'Fred', 'Alan', 'Ralph', 'Antoine', 'Heinrich', 'Eric', 'Gordon', 'David',
    'Pierre', 'Claude', 'Gerard', 'Omar', 'Ali', 'Hasan', 'Abdul', 'Yasr', 'Abu', 'Yousf', 'Saadi',
    'Achmet', 'Ibrahim', 'Selim', 'Ismail', 'Mahmoud', 'Haround', 'Suleiman', 'Yezid', 'Carlos', 'Jose',
    'Miguel', 'Ramon', 'Luis', 'Julio', 'Juan', 'Pedro', 'Enrique', 'Eduardo', 'Arturo', 'Jorge', 'Manuel',
    'Hector', 'Franco', 'Jaime']

SURNAMES = [  # FINAL DS:4626
    'Katkov', 'Gorny', 'Gromyko', 'Kormarov', 'Molotov', 'Charyk', 'Markov', 'Filatov', 'Badenov',
    'Chekhov', 'Gogol', 'Zhukov', 'Nevsky', 'Kemidov', 'Dubrovnik', 'Kerensky', 'Lorenz', 'Koch', 'Baader',
    'Brown', 'Jones', 'Bloom', 'Cahill', 'Grivas', 'Cook', 'Muller', 'Hansen', 'Olsen', 'Merrick',
    'Ballard', 'Verne', 'Konrad', 'Abbas', 'Said', 'Daoud', 'Moussa', 'Nidal', 'Khaled', 'Hammid', 'Afafat',
    'Agha', 'Murad', 'Akbar', 'Hosayn', 'Raisuli', 'Musafir', 'Nasr', 'Rashid', 'Munoz', 'Diaz', 'Munoz',
    'Perez', 'Ramirez', 'Alvarez', 'Garcia', 'Lopez', 'Santos', 'Diego', 'Cordoba', 'Valdez', 'Santiago',
    'Enriquez', 'Sanchez', 'Delarosa']

# The 26 MasterMinds: their organisation (FINAL DS:2D76, what the Career screen calls them), name, face
# (DS:1CFE through 1100:11B7), clothes for the portrait (DS:1D0C) and the nationality of their
# organisation in WORLDn.DTA.
MASTERMINDS = [
    ('PFO', 'Yezid Nidal', 0x249F, 1, 16),
    ('M18', 'Miguel Diego', 0x4925, 2, 24),
    ('Jamaican Gang', 'Ian Hansen', 0xAD43, 3, 8),
    ('Haitian Junta', 'Franco Delarosa', 0x15FD, 1, 24),
    ('Red September', 'Pierre Verne', 0x9243, 0, 14),
    ('Iraqi SP', 'Yezid Hammid', 0xB6DF, 2, 16),
    ('Muslim Jihad', 'Yezid Musafir', 0x33BF, 1, 16),
    ('Shining Way', 'Ramon Valdez', 0xDF67, 3, 24),
    ('Tupamaros', 'Julio Ramirez', 0xC88B, 1, 24),
    ('Colombian Cartel', 'Pedro Diaz', 0x9C2F, 3, 24),
    ('Mafia', 'Pierre Baader', 0x449F, 0, 7),
    ('Libyan Emb.', 'Omar Khaled', 0x0929, 1, 14),
    ('FLN', 'Jaime Enriquez', 0x53BF, 2, 24),
    ('Amazon Cartel', 'Franco Delarosa', 0x95FD, 3, 24),
    ('Mercenaries', 'Ian Olsen', 0xFF63, 0, 8),
    ('Death Squads', 'Jaime Garcia', 0xF6DF, 3, 24),
    ('Rev. Guards', 'Ismaila Daoud', 0x249C, 2, 15),
    ('UnionCorsique', 'Lisa Ballard', 0x6DB4, 3, 8),
    ('PIFA', 'Lexandra Kerensky', 0x9C60, 3, 6),
    ('Red Army', 'Ouida Konrad', 0xCA7C, 3, 14),
    ('Red Battalion', 'Bobbie Merrick', 0x2F86, 2, 8),
    ('Direct Action', 'Emma Ballard', 0x0732, 2, 10),
    ('Stassi', 'Pat Cahill', 0x54C2, 0, 8),
    ('PRC', 'Alicia Merrick', 0x924E, 0, 13),
    ('Marxists', 'Olga Baader', 0xA14C, 1, 4),
    ('Dignity Bttn', 'Isabel Ramirez', 0xFA90, 0, 24),
]

COLOURING = {0: 'blond', 1: 'brown hair', 2: 'black hair', 3: 'dark skin, black hair'}
# A person's identity word is their face, and bits 1-8 with their organisation's nationality n also pick
# the name: first name 2n + bits 1-4 of 16 (+64 for a man), surname 2n + bits 5-8 (FINAL 1100:8562).
IDENTITY = [Part('first name', 1, 4, 'name', alias=True, doc="bits 1-4, from the organisation's 16 names"),
            Part('surname', 5, 4, 'name', alias=True, doc="bits 5-8, from the organisation's 16 surnames"),
            Part('man', 0, doc='FACES.PIC and a man\'s first name; clear: FACESF.PIC, a woman\'s'),
            Part('head', 1), Part('colouring', 2, 2, 'enum', choices=COLOURING), Part('mouth', 4, 3),
            Part('nose', 7, 3), Part('eyes', 10, 3), Part('hair', 13, 3)]


# The 13 crimes (CRIMEn.DTA). The game gives them no names; these say what each file's participants, events
# and items do.
CRIMES = {
    0: 'Kidnapping: a hostage for a payoff', 1: 'Theft: stolen blueprints (five participants)',
    2: 'Assassination with a sniper rifle', 3: 'Drug ring: chemicals, processed drugs, distribution',
    4: 'Theft: blueprints and an alarm bypass, the goods to the MasterMind',
    5: 'Espionage: stolen blueprints photographed', 6: 'Bombing: explosives and blueprints make a bomb',
    7: 'Computer crime: stolen passwords, hacked data', 8: 'Terrorist attack: weapons and a stolen jeep',
    9: 'Forgery: a stolen sample copied for the MasterMind', 10: 'Jailbreak: a kidnapped pilot flies an escapee out',
    11: 'Blackmail: a black widow, photographs, an ultimatum',
    12: 'Illegal production: equipment and supplies make a product'}

# What a clue says a participant does: GAME DS:3042, eight words for each kind (the activity word's high
# byte, 0-7), then the number (low six bits + 1; money gets "00" or "000"). Kind 2 is a street address.
ACTIVITY_WORDS = [
    ['Ford Escort #', 'Chevy Nova #', 'Toyota Tercel #', 'VW Golf #', 'Mazda RX7 #', 'Honda Civic #', 'Peugot #',
     'Chrysler #'],
    ['Walther PPK #', 'Smith&Wesson 9mm #', 'Berreta M92S #', 'Browning 9mm #', 'Hechler&Koch VP #', 'Luger 9mm #',
     'Colt 45 #', '357 Magnum #'],
    ['Rue Laverne ', 'HochStrasse ', 'Main St. ', 'Webley Ct. ', 'Holmley Park ', 'ObensGrabbe ', 'La Paz Blvd. ',
     'North Ave. '],
    ['PanAm #', 'United #', 'Sabena #', 'Lufthansa #', 'El Al #', 'KLM #', 'SwissAir #', 'BOAC #'],
    ['W.Union #', 'RCA #', 'Telex #', 'AmTel #', 'InterTel #', 'SatComm #', 'TelTron #', 'ComLink #'],
    ['$'] * 8, ['$'] * 8,
    ['Swiss Passport #', 'InterPol ID#', 'Bahamian Passport #', 'Gold Card #', 'Swedish Passport #', 'Green Card #',
     'VISTA Card #', 'Liberian Passport #']]
ACTIVITY_KINDS = {0: 'a car', 1: 'a gun', 2: 'an address', 3: 'a flight', 4: 'a wire transfer', 5: 'money',
                  6: 'money', 7: 'papers'}
# How strongly an organisation shows in a city (FINAL 1100:8467), as the city menu words it (GAME DS:16E8).
PRESENCE = {1: ' hideout', 2: ' agent', 3: ' safehouse', 4: ' active cel', 5: ' office'}


def activity_text(v):
    """A clue's activity as the game writes it ('North Ave. 59', '$4500'), or None (none, or no such kind)."""
    kind = v >> 8 & 0xF
    if v == 0xFFFF or kind >= len(ACTIVITY_WORDS):
        return None
    return ACTIVITY_WORDS[kind][v >> 4 & 7] + str((v & 0x3F) + 1) + {5: '00', 6: '000'}.get(kind, '')


def _s16(x):
    return (x + 0x8000) % 0x10000 - 0x8000


def _cdiv(a, b):
    """C's integer division (towards zero)."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def grid_distance(a, b):
    """FINAL 1100:8327: distance between two grid places (low nibble x, next y)."""
    dx, dy = abs((a & 0xF) - (b & 0xF)), abs((a >> 4 & 0xF) - (b >> 4 & 0xF))
    return dx * 2 + dy if dy < dx else dy * 2 + dx


def person_name(identity, nat):
    """The name the game gives this identity in an organisation of nationality nat; None if it has none."""
    if nat is None or not 0 <= nat <= 24:
        return None
    return '%s %s' % (FIRST_NAMES[(64 if identity & 1 else 0) + 2 * nat + (identity >> 1 & 15)],
                      SURNAMES[2 * nat + (identity >> 5 & 15)])


def face_text(identity):
    return '%s, %s; head %d, mouth %d, nose %d, eyes %d, hair %d' % (
        'man' if identity & 1 else 'woman', COLOURING[identity >> 2 & 3], identity >> 1 & 1,
        identity >> 4 & 7, identity >> 7 & 7, identity >> 10 & 7, identity >> 13 & 7)


# ---- the game's own words, read from the player's files (none of them ships with the editor): FINAL.EXE
# and GAME.EXE of release 447.01 (their data segments), TEXT.DTA and CLUES.TXT. The comments give the
# shipped text, so it stays on record however the files are changed.
def exe_image(data):
    """The load image of an MZ executable; EXEPACK (GAME, FINAL) is unpacked (relocations aside)."""
    if len(data) < 0x1C or data[:2] != b'MZ':
        raise ValueError('not an MZ executable')
    cblp, cp, crlc, hdr = struct.unpack_from('<4H', data, 2)
    ip, cs = struct.unpack_from('<2H', data, 20)
    img = data[hdr * 16:min(len(data), (cp - 1) * 512 + (cblp or 512))]
    seg = cs * 16
    if crlc or seg + 18 > len(img) or img[seg + (14 if ip == 16 else 16):][:2] != b'RB':
        return bytes(img)
    out = bytearray(struct.unpack_from('<H', img, seg + 12)[0] * 16)
    pos, o = seg - 1, len(out)
    while pos >= 0 and img[pos] == 0xFF:
        pos -= 1
    while True:
        if pos < 2:
            raise ValueError('EXEPACK data corrupt')
        cmd, n = img[pos], img[pos - 2] | img[pos - 1] << 8
        pos -= 3
        if cmd & 0xFE == 0xB0:                      # a run of one byte
            o -= n
            out[o:o + n] = bytes([img[pos]]) * n
            pos -= 1
        elif cmd & 0xFE == 0xB2:                    # bytes as they are
            o -= n
            out[o:o + n] = img[pos - n + 1:pos + 1]
            pos -= n
        else:
            raise ValueError('EXEPACK data corrupt')
        if o < 0:
            raise ValueError('EXEPACK data corrupt')
        if cmd & 1:
            break
    out[:o] = img[:o]
    return bytes(out)


# (image length, DGROUP's offset in it): what the editor checks before it reads the strings below
EXES = {'FINAL.EXE': (0x18760, 0x10D80), 'GAME.EXE': (0x19260, 0x12060)}
FINAL_TEXTS = {                                     # FINAL.EXE DS offsets; the debrief's chronology (1100:1DA2)
    'by_role': 0x28C9,          # " ("
    'by_role_end': 0x28CC,      # ") "
    'by_nobody': 0x28CF,        # " "
    'by_slash': 0x28D1,         # "/"
    'own_message': 0x28D3,      # " sent message to "
    'own_open': 0x28E5,         # "^"  (FINAL's font draws '^' as a quotation mark)
    'own_close': 0x28E7,        # "^"
    'verb': 0x28E9,             # ""
    'sent_message': 0x28EA,     # "sent message to"
    'sent_package': 0x28FA,     # "sent package to"
    'with': 0x290A,             # ""
    'with_role': 0x290B,        # " ("
    'with_role_end': 0x290E,    # ") "
    'with_slash': 0x2911,       # "/"
    'msg_open': 0x2913,         # "^"
    'msg_close': 0x2915,        # "^"
    'has_role': 0x2917,         # " ("
    'has_role_end': 0x291A,     # ") "
    'now_has': 0x291D,          # "now has the "
    'leaving': 0x292A,          # ""
    'left': 0x292B,             # " left "
    'traveled': 0x2932,         # "You traveled to "
    'broke_in': 0x2943,         # "You broke in to "
    'broke_slash': 0x2954,      # "/"
    'arrested': 0x2956,         # "You arrested "
    'confiscated': 0x2964,      # "You confiscated "
    'hid': 0x2975,              # " went into hiding."
    'completed': 0x2988,        # "Mission completed."
    'unable': 0x299B,           # "Unable to"
    'unable2': 0x29A5,          # "complete mission."
    'came_out': 0x29B7,         # " came out of hiding."
    'escaped': 0x29CC,          # " escaped from jail."
    'exchanged': 0x29E0,        # " released by exchange."
    'turned': 0x29F7,           # "You turned "
    'name_space': 0x4523,       # " " (between first name and surname)
    'agent': 0x4013,            # "Agent A" (its last letter becomes A + site mod 26)
    'clearance': 0x3F00,        # "This information requires security clearance: "
    'msg_key': 0x3FBD,          # "*MSG0000" (TEXT.DTA: MSG, the crime, the step)
}
FINAL_TABLES = {                                    # FINAL.EXE DS offsets of tables of string pointers
    'months': (0x367C, 12),     # "Jan" ... "Dec"
    'placeholders': (0x3ECA, 7),  # "$VICTIM", "$SNDORG", "$RCVORG", "$SNDLOC", "$RCVLOC", "$HLPORG", "$OBJECT"
    'fillings': (0x3ED8, 7),    # their buffers: 25 spaces each until a text is put there
}
GAME_TEXTS = {                                      # GAME.EXE DS offsets; a clue's text (10F7:570D)
    'clue_key': 0x31EB,         # "*C00" (CLUES.TXT: C, the activity, the fact)
    'role_key': 0x31F0,         # "*C0000" (C, the crime, 0, the role)
    'decoy_key': 0x31F7,        # "*C0000" (C, 0, a face bit, 0, another)
    'clearance': 0x3A46,        # "This information requires security clearance: "
    'name_space': 0x1C27,       # " " (between first name and surname)
}
GAME_TABLES = {
    'placeholders': (0x31B8, 5),  # "$KEY", "$NAME", "$ORG", "$CITY", "$ROLE"
    'fillings': (0x3A1E, 5),    # their buffers (spaces at first)
    'methods': (0x317C, 8),     # "Clandestine Photo", "Electronic WireTap", "Covert Surveillance",
}                               # "File Record Search", "Local Informant", "INTERPOL Data Base", "Local Authorities", ""


class GameFiles:
    """The game files the editor reads words from. Any of them may be missing: what needs it says so."""
    NAMES = ('FINAL.EXE', 'GAME.EXE', 'TEXT.DTA', 'CLUES.TXT')

    def __init__(self):
        self.final = self.game = self.text = self.clues = None
        self.problems = {}

    @classmethod
    def from_folder(cls, folder):
        g = cls()
        if folder and os.path.isdir(folder):
            names = {n.upper(): n for n in os.listdir(folder)}
            for want in cls.NAMES:
                if want in names:
                    with open(os.path.join(folder, names[want]), 'rb') as f:
                        g.add(want, f.read())
        return g

    def add(self, name, data):
        """Takes one file by its name; returns False (with the reason in problems) if it does not fit."""
        name = name.upper()
        try:
            if name in EXES:
                img = exe_image(data)
                size, dgroup = EXES[name]
                if len(img) != size:
                    raise ValueError('not release 447.01 (its program is %d bytes, not %d)' % (len(img), size))
                texts, tables = (FINAL_TEXTS, FINAL_TABLES) if name == 'FINAL.EXE' else (GAME_TEXTS, GAME_TABLES)
                ds = img[dgroup:]
                cstr = lambda off: ds[off:ds.index(b'\0', off)].decode('latin-1')
                ptr = lambda off: struct.unpack_from('<H', ds, off)[0]
                got = {k: cstr(off) for k, off in texts.items()}
                for k, (off, n) in tables.items():
                    got[k] = [cstr(ptr(off + 2 * i)) for i in range(n)]
                setattr(self, 'final' if name == 'FINAL.EXE' else 'game', got)
            elif name in ('TEXT.DTA', 'CLUES.TXT'):
                setattr(self, 'text' if name == 'TEXT.DTA' else 'clues', text_lines(data))
            else:
                return False
        except (ValueError, IndexError, struct.error) as e:
            self.problems[name] = str(e)
            return False
        self.problems.pop(name, None)
        return True

    def missing(self, *names):
        """Why a view cannot show its text yet, or None."""
        have = {'FINAL.EXE': self.final, 'GAME.EXE': self.game, 'TEXT.DTA': self.text, 'CLUES.TXT': self.clues}
        lack = [n for n in names if have[n] is None]
        if not lack:
            return None
        return 'needs ' + ' and '.join(lack) + ''.join('; %s: %s' % (n, self.problems[n]) for n in lack
                                                      if n in self.problems)


def text_lines(data):
    """A text file as FINAL and GAME read it (MSC text mode: CR LF is LF, ^Z ends it)."""
    data = data.split(b'\x1a')[0].replace(b'\r\n', b'\n')
    return data.decode('latin-1')


def read_text(text, key, fillings):
    """FINAL 1100:750D (GAME's twin reads CLUES.TXT): the block under the line `key` in a text file, every
    line with its placeholders filled (the first of each, in table order) and a space after it. fillings:
    [(placeholder, text)]. None if the key is not there."""
    pos, n = 0, len(text)

    def line():                                     # fscanf("%[^\n]\n"): a line, then white space skipped
        nonlocal pos
        if pos >= n:
            return None
        end = text.find('\n', pos)
        end = n if end < 0 else end
        got = text[pos:end]
        pos = end + 1
        if got:
            while pos < n and text[pos] in ' \t\n\r\v\f':
                pos += 1
        return got
    while True:
        got = line()
        if got is None:
            return None
        if got == key:
            break
    got = line()
    while got is not None and got.startswith('*'):
        got = line()
    out = ''
    while got is not None and not got.startswith('*'):
        for ph, value in fillings:
            at = got.find(ph)
            if at >= 0:
                got = got[:at] + value + got[at + len(ph):]
        if len(out) + len(got) + 2 < 0x400:
            out += got + ' '
        got = line()
    return out


def mastermind_label(k):
    return '%s (%s)' % (MASTERMINDS[k][1], MASTERMINDS[k][0]) if 0 <= k < len(MASTERMINDS) else 'MasterMind %d' % k

BLOCK = RecType('block', 0x3F0, [
    raw('unused_10', B(0x10), 0x10, 'Nothing reads these bytes.'),
    i16('city', B(0x20), 'Where Max is.', ds=0xAE36, ref='city'),
    i16('org', B(0x22), 'The organisation whose building Max is at (1: the CIA).', ds=0xB374, ref='org'),
    u16('options', B(0x24), 'Choices and state. A load keeps the running joystick setting and clears '
        '"passed the face check"; "saved between cases" makes FINAL brief the next case instead of '
        'GAME carrying on with this one.', ds=0x8090, show='hex',
        parts=[Part('woman', 1, doc='playing as Maxine'), Part('sound', 2), Part('animations', 3),
               Part('joystick', 4), Part('practice', 5), Part('saved between cases', 6),
               Part('passed the face check', 7)]),
    i16('crime', B(0x26), "This case's CRIMEn.DTA: which crime it is (FINAL loads its participants, events "
        "and items).", ds=0x9E90, enum=CRIMES),
    i16('plot_org[0]', B(0x28), 'An organisation the participants come from (their placing flag 0x80).',
        ds=0x9E94, ref='org'),
    i16('plot_org[1]', B(0x2A), 'The other one (placing flag 0x40).', ds=0x9E98, ref='org'),
    i16('plot_city[0]', B(0x2C), 'A city the participants work in (placing flag 0x20).', ds=0x96DA, ref='city'),
    i16('plot_city[1]', B(0x2E), 'The other one (placing flag 0x10).', ds=0x96DC, ref='city'),
    i16('clock', B(0x30), 'Minutes since the case began.', ds=0x7DF0, show='time'),
    i16('nsites', B(0x32), 'Sites in use; the table always holds 64.', ds=0x84B6),
    i16('nbuildings', B(0x34), 'Buildings in use, up to 256.', ds=0x96D0),
    i16('phase', B(0x36), "Half days of the enemy's plan so far; -1 when the case begins.", ds=0x96D2),
    i16('unused_38', B(0x38), 'Set to -1 when a case begins; nothing reads it.', ds=0xB07E),
    i16('difficulty', B(0x3A), "The difficulty FINAL, the Load list and the debrief use. GAME carries on "
        "with game_difficulty instead and writes its own value back here, so keep the two equal.",
        ds=0x7DE6, enum=DIFFICULTY),
    u16('seed', B(0x3C), "FINAL's random seed when the case began; TAC builds every building's floor "
        "plan from it.", ds=0x9E8A, show='hex'),
    i16('nparticipants', B(0x3E), 'Participants, red herrings included. Change it with Add or Remove '
        'participant.', ds=0x9FA2, readonly='a count: use Add or Remove participant'),
    i16('nevents', B(0x40), 'Events, the end marker included. Change it with Add or Remove event.',
        ds=0x9E88, readonly='a count: use Add or Remove event'),
    i16('jailbreak', B(0x42), "A prisoner's site the enemy will try to break out; -1 none.", ds=0x1548,
        ref='site', enum={-1: 'none'}),
    i16('gfx_word', B(0x44), 'The graphics letter when the game was saved; a load keeps the running one.',
        show='char'),
    i16('nlog', B(0x46), 'How many entries the activity log has (up to 128): everything that happened in the '
        'case, which the dossiers, the clues and the debrief\'s chronology read back. GAME shows "NSYN Overflow" '
        'past 127; the plan waits for the first entries (solo events need 6, hiding 9).', ds=0x96CA),
    i16('suspicion', B(0x48), "GAME's last suspicion value for an action program (0-99); it works it out "
        "again before each one."),
    u16('double_agents', B(0x4A), 'Bit c: the CIA office in city c has a mole.', ds=0x9FA0, show='hex',
        bits=[Bits('city', 16)]),
    u16('documents', B(0x4C), "Bit 0: the master plan; bit o: organisation o's personnel file.", ds=0xAE78,
        show='hex', bits=[Bits('org', 16, names={0: 'the master plan'})]),
    u16('skills', B(0x4E), 'The four skills, 0-3 each, and the game speeds TAC and CHASE remember.',
        ds=0xA7B2, show='hex',
        parts=[Part('combat', 0, 2), Part('driving', 2, 2), Part('cryptography', 4, 2),
               Part('electronics', 6, 2), Part('break-in speed', 8, 2), Part('car chase speed', 10, 2),
               Part('bits 12-15', 12, 4)]),
    i16('game_difficulty', B(0x50), "GAME's own copy of the difficulty: it takes this one when it carries "
        "on with a saved case.", enum=DIFFICULTY),
    i16('heat', B(0x52), 'How much Max has stirred things up where he is; it fades over time and drops to a '
        'third after a flight.', ds=0x9F8C),
    raw('unused_54', B(0x54), 0x0C, 'Nothing reads these bytes.'),
    u16('overlay_seg[0]', B(0x60), "COVERT.EXE's segment of the graphics driver; a load keeps the running "
        "one.", show='hex'),
    u16('overlay_seg[1]', B(0x62), "COVERT.EXE's segment of MISC.EXE; a load keeps the running one.", show='hex'),
    u16('overlay_seg[2]', B(0x64), "COVERT.EXE's segment of the sound driver; a load keeps the running one.",
        show='hex'),
    raw('unused_66', B(0x66), 0x200 - 0x66, 'Nothing reads these bytes.'),
    text('message', B(0x200), 0x200, 'The last intercepted message CODE.EXE decoded; GAME writes a new one '
         'before each.'),
])

CAREER = RecType('career', 0x28E, [
    i16('mission_set', 0x000, 'The mission set being played (0-15); 0 is a new agent\'s first case.'),
    u16('plots_done', 0x002, "Bit p: the set's plot p succeeded for the enemy.", show='hex',
        parts=[Part('plot 0', 0), Part('plot 1', 1), Part('plot 2', 2)]),
    u16('mm_known', 0x004, "What the CIA knows of the set's MasterMind; site 0 starts each case with it.",
        show='hex', parts=FACTS),
    i16('mm_org', 0x006, "The MasterMind's organisation.", ref='org'),
    i16('mm_city', 0x008, "The MasterMind's city.", ref='city'),
    u16('mm_identity', 0x00A, "The MasterMind's face and name (site 0's identity): always the same for the "
        "same MasterMind.", show='identity', parts=IDENTITY),
    i16('mm_number', 0x00C, 'Which of the 26 MasterMinds (the bit in mm_caught).',
        enum={k: mastermind_label(k) for k in range(26)}),
    i16('plot', 0x00E, "The set's plot being played, 0-2."),
    i16('crime', 0x010, "The plot's CRIMEn.DTA: which crime it is.", enum=CRIMES),
    i16('world', 0x012, 'WORLDn.DTA, 0-2.'),
    i16('points', 0x014, 'Career points; each case adds EP x (difficulty + 1) / 16.'),
    i16('cases', 0x016, 'Cases played. Also the date: case n is in month n mod 12 of 1990 + n / 12. The '
        'career ends at 120.', show='date'),
    i16('saved_clock', 0x018, 'The clock when the game was saved: the Load list shows its day. The game '
        'sets it when it saves.', show='time'),
    text('saved_city', 0x01A, 12, 'The city the Load list shows. The game sets it when it saves.'),
    i16('rank', 0x026, "Max's number, 00<rank>: 99 at first, lower is better."),
    i16('unused_28', 0x028, 'Nothing reads it.'),
    text('plot_place', 0x02A, 40, "The plot's place, for the briefing and the messages."),
    text('plot_item', 0x052, 40, 'What the plot is after.'),
    text('code_name', 0x07A, 16, "The agent's code name (the game lets you type 15 letters)."),
    Field('record', 0x08A, 'career', 0x200, doc='The Career of Max: per case the mission set and plot, the '
          'arrests, whether the crime happened, the EP, and the MasterMind if caught. The Career screen '
          'shows the first 256 bytes.'),
    u32('mm_caught', 0x28A, 'Bit n: MasterMind n is arrested; all 26 end the game.', show='hex',
        bits=[Bits('mastermind', 26)]),
])

PARTICIPANT = RecType('participant', 0x30, [
    i16('site', 0x00, 'Where the participant lives.', ref='site'),
    i16('visibility', 0x02, 'How much of what they do shows: clues and seen events grow with it (the '
        'MasterMind 0, red herrings 3-6).'),
    text('role', 0x04, 32, 'Their role: "Organizer", "Courier", "Red Herring".'),
    u16('activity_seed', 0x24, 'Random; its low byte picks the details of the activity clues report.',
        show='hex'),
    u16('flags', 0x26, 'Where FINAL placed them (from CRIMEn.DTA), and two marks.', show='hex',
        parts=[Part('org near the CIA', 0), Part('city near the CIA', 1),
               Part('may move', 3, doc='may leave for another city once the CIA knows where they are'),
               Part('plot_city[1]', 4),
               Part('plot_city[0]', 5), Part('plot_org[1]', 6), Part('plot_org[0]', 7),
               Part('with the MasterMind', 8),
               Part('a woman', 9, doc="placing clears the man bit of the site's identity"),
               Part('listed (clue review)', 14),
               Part('debriefed', 15)]),
    u16('known', 0x28, 'The facts clues have revealed.', show='hex', parts=FACTS + [Part('role', 4)]),
    i16('activity', 0x2A, "The kind of activity clues report (the activity word's high byte)."),
    i16('rank', 0x2C, 'Their rank; the debrief pays (rank + 3) x ... EP for an arrest.'),
    i16('unused_2e', 0x2E, 'From CRIMEn.DTA; nothing reads it.'),
])

INTEL = RecType('intel', 6, [
    i16('first_phase', 0, 'The phase of their first event; -1 none yet (red herrings get a random one).',
        enum={-1: 'none yet'}),
    i16('evidence', 2, 'What the sources have gathered on them; clues come out as it grows.'),
    i16('unused_4', 4, 'Nothing reads it.'),
])

EVENT = RecType('event', 0x2C, [
    i8('participant', 0x00, 'Who does it; -1 marks the end of the list.', ref='participant',
       enum={-1: 'end marker'}),
    u8('unused_01', 0x01, 'Nothing reads it.'),
    i16('phase', 0x02, 'When it happened (a phase); 999 not yet, -1 called off.',
        enum={999: 'not yet', -1: 'called off'}),
    i16('step', 0x04, "The plan's step. Both sides of a message or meeting share it, and so do "
        "alternatives; when one happens the step's others are called off."),
    text('text', 0x06, 32, 'What the activity report says: "Sent msg to", "Met with".'),
    u16('kind', 0x26, 'The other participant (low byte), and what kind of event it is.', show='hex',
        parts=[Part('other participant', 0, 8, 'ref', ref='participant', when=0xA00,
                    doc='only for a message or a meeting'),
               Part('receiving side', 8, doc='a message: the receiver; a meeting: the one who travels'),
               Part('message', 9), Part('meeting', 11), Part('goes ahead without the other', 12),
               Part('public (news)', 13), Part('debriefed', 15)]),
    u16('items', 0x28, 'Bit k: the participant gets item k; bit 8 + k: uses it up.', show='hex',
        bits=[Bits('item', 4, 0, 'gets '), Bits('item', 4, 8, 'uses up ')]),
    i16('weight', 0x2A, 'How serious it is: 5 and up is the crime itself (the plot succeeds when it '
        'happens); the debrief pays up to 40 x weight EP.'),
])

CITY = RecType('city', 0x22, [
    text('name', 0x00, 12, 'The city.'),
    text('country', 0x0C, 12, 'Its country.'),
    u16('location', 0x18, 'Where it is on the 16 x 16 grid distances are measured on.', show='hex', parts=GRID),
    i16('size', 0x1A, 'How strongly organisations show here: presence = (size + 4) x strength / '
        '(distance + 1), then x 6 / presence_div + 1, at most 5.'),
    u16('orgs', 0x1C, 'Bit o: organisation o has a building here.', show='hex', bits=[Bits('org', 16)]),
    u16('entered', 0x1E, "GAME: bit o, Max went into organisation o's building since noon or midnight.",
        show='hex', bits=[Bits('org', 16)]),
    u8('map_x', 0x20, 'Where the airport map draws it (pixels).'),
    u8('map_y', 0x21, 'Where the airport map draws it (pixels).'),
])

ORG = RecType('org', 0x24, [
    text('short_name', 0x00, 6, 'The short name ("KGB").'),
    text('name', 0x06, 20, 'The full name.'),
    u16('location', 0x1A, 'Its home base on the grid.', show='hex', parts=GRID),
    i16('strength', 0x1C, 'Its presence in a city: (size + 4) x strength / (distance + 1) ...'),
    i16('presence_div', 0x1E, '... then x 6 / this + 1, at most 5.'),
    u16('flags', 0x20, 'Bit 0: the CIA knows of it. (WORLDn.DTA keeps its MasterMind and kinds of plot '
        'here; a new case clears them.)', show='hex', parts=[Part('known to the CIA', 0)]),
    i8('nationality', 0x22, "Its people's names are entries 2n to 2n + 15 of FINAL's name tables."),
    u8('unused_23', 0x23, 'Nothing reads it.'),
])

SITE = RecType('site', 0x10, [
    i16('org', 0x0, 'The organisation of the person here.', ref='org'),
    u16('identity', 0x2, "The person's face; bits 1-8 also pick the name, from the organisation's names. 0: "
        "a free slot.", show='identity', parts=IDENTITY),
    i16('city', 0x4, 'The city.', ref='city'),
    u16('known', 0x6, 'What the CIA knows of the person here.', show='hex', parts=SITE_KNOWN),
    u16('members', 0x8, 'Bit p: participant p lives here; bit 15: a red herring lives here.', show='hex',
        bits=[Bits('participant', 15)], parts=[Part('a red herring', 15)]),
    u16('members_known', 0xA, 'Bit p: the CIA knows participant p lives here.', show='hex',
        bits=[Bits('participant', 16)]),
    i16('exposure', 0xC, 'How much the sources see of this place; it grows near watched places and halves '
        'when the person moves. (The debrief reuses it.)'),
    i16('alert', 0xE, '0 and up: how alert they are; -1 arrested, -2 hiding, -3 turned into a double agent.',
        enum={-1: 'arrested', -2: 'hiding', -3: 'turned'}),
])

BUILDING = RecType('building', 0x0C, [
    i16('org', 0, 'Whose building it is.', ref='org'),
    i16('city', 2, 'Where it is.', ref='city'),
    u16('flags', 4, '0: a free slot.', show='hex',
        parts=[Part('owner known', 2), Part('found by Max', 3, doc='followed someone there, traced a car '
                                                                    'or broke in')]),
    i16('bugs', 6, "The bugs and phone taps in it: the odds, out of 50, of intercepting its people's "
        "messages."),
    u32('rooms_known', 8, "TAC: bit r, room r is on Max's floor plan from an earlier visit.", show='hex',
        bits=[Bits('room {}', 32)]),
])

CLUE = RecType('clue', 0x0C, [
    i8('source_org', 0, 'The organisation whose source found it.', ref='org'),
    i8('source_city', 1, 'Where it was found.', ref='city'),
    i16('participant', 2, 'Who it is about; -1: a free slot.', ref='participant', enum={-1: 'free'}),
    u16('subject', 4, 'What it reveals: a face or a name (of a site), an organisation, a city, or the '
        'role; 0xFFFF nothing.', show='hex',
        parts=[Part('which', 0, 8, doc='the site, organisation or city'),
               Part('what', 8, 8, 'enum', choices={1: 'face', 2: 'name', 4: 'organisation', 8: 'city',
                                                    0x10: 'role', 0xFF: 'nothing'})]),
    u16('activity', 6, 'What the participant does: high byte the kind (2: an address, which puts the place '
        'on the city menu of the city the subject names), low byte the details; 0xFFFF none.', show='activity'),
    raw('unused_8', 8, 4, 'Nothing reads these bytes.'),
])

LOG = RecType('log', 0x0E, [
    i16('type', 0, 'What happened.', enum=LOG_TYPES),
    i16('time', 2, 'When, in minutes since the case began.', show='time'),
    i16('arg', 4, 'By type: the event (0); site << 8 | the old city (1); the city (4); organisation << 8 '
        '| city (5); the site (6, 8, 9, 10, 12, 13); the item (7); item << 8 | city (11).'),
    u16('seen', 6, 'What the CIA saw of it; "read": the message was decoded.', show='hex',
        parts=FACTS + [Part('read', 15)]),
    i16('alert', 8, "The site's alert at the time."),
    i8('site', 0xA, 'Where it happened.', ref='site'),
    i8('city', 0xB, 'Its city.', ref='city'),
    i8('other_site', 0xC, 'The other side, if any.', ref='site'),
    i8('other_city', 0xD, "The other side's city.", ref='city'),
])

ITEM = RecType('item', 0x12, [
    text('name', 0, 16, 'The item the plot needs.'),
    u8('icon', 0x10, 'Its picture.'),
    i8('holder', 0x11, 'The site that has it; -1 nobody.', ref='site', enum={-1: 'nobody'}),
])

ACTIVITY = RecType('activity', 0x40,
                   [i16('city[%d]' % i, 2 * i, 'Activity reported in this city (starts at 2): '
                        "Sam's tips and the Activity Report Summary.", ref=None) for i in range(16)] +
                   [i16('org[%d]' % i, 0x20 + 2 * i, 'Activity reported of this organisation (starts at 2).',
                        ref=None) for i in range(16)])
for _i in range(16):
    ACTIVITY.by_name['city[%d]' % _i].label_of = ('city', _i)
    ACTIVITY.by_name['org[%d]' % _i].label_of = ('org', _i)


class Section:
    def __init__(self, key, rec, count, title, ds):
        self.key, self.rec, self.count, self.title, self.ds = key, rec, count, title, ds


SECTIONS = [
    Section('block', BLOCK, 1, 'Case state', None),
    Section('career', CAREER, 1, 'Career', 0x7DF2),
    Section('participant', PARTICIPANT, 'nparticipants', 'Participants', 0x9FA6),
    Section('intel', INTEL, 'nparticipants', 'Intel', 0xAD6C),
    Section('event', EVENT, 'nevents', 'Events', 0x8BCA),
    Section('city', CITY, 16, 'Cities', 0x8294),
    Section('org', ORG, 16, 'Organisations', 0xA7BE),
    Section('site', SITE, 64, 'Sites', 0x0188),
    Section('building', BUILDING, 256, 'Buildings', 0x0588),
    Section('clue', CLUE, 80, 'Clues', 0x1188),
    Section('log', LOG, 128, 'Activity log', 0x84B8),
    Section('item', ITEM, 4, 'Items', 0xAC20),
    Section('activity', ACTIVITY, 1, 'Activity reports', 0xAE38),
]
SECTION = {s.key: s for s in SECTIONS}
SINGLE = {'block', 'career', 'activity'}


def save_size(n, e):
    return sum(s.rec.size * (n if s.count == 'nparticipants' else e if s.count == 'nevents' else s.count)
               for s in SECTIONS)


# ------------------------------------------------------------------ the career record

class CareerCase:
    """One case of the Career of Max: 4 bytes, 5 when its MasterMind was caught."""

    def __init__(self, mission_set=0, plot=0, flags=0, ep=0, mastermind=0):
        self.mission_set, self.plot, self.flags, self.ep, self.mastermind = mission_set, plot, flags, ep, mastermind

    arrests = property(lambda self: self.flags & 0x0F)
    crime_happened = property(lambda self: bool(self.flags & 0x40))
    caught = property(lambda self: bool(self.flags & 0x80))

    def encode(self):
        if not (0 <= self.mission_set <= 15 and 0 <= self.plot <= 15):
            raise ValueError('a case has a mission set and a plot of 0-15')
        if self.mission_set == 15 and self.plot == 15:
            raise ValueError('mission set 15, plot 15 would be the end mark')
        if not 0 <= self.flags <= 0xFF or not -0x8000 <= self.ep <= 0x7FFF or not 0 <= self.mastermind <= 0xFF:
            raise ValueError('flags and the MasterMind are bytes, EP -32768 to 32767')
        ep = self.ep & 0xFFFF
        b = bytes([self.mission_set << 4 | self.plot, self.flags, ep >> 8, ep & 0xFF])
        return b + bytes([self.mastermind]) if self.caught else b

    def as_dict(self):
        return {'mission_set': self.mission_set, 'plot': self.plot, 'flags': self.flags, 'ep': self.ep,
                'mastermind': self.mastermind if self.caught else None}

    @classmethod
    def from_dict(cls, d):
        extra = set(d) - {'mission_set', 'plot', 'flags', 'ep', 'mastermind'}
        if extra:
            raise ValueError('a career case has no ' + ', '.join(sorted(extra)))
        return cls(d.get('mission_set', 0), d.get('plot', 0), d.get('flags', 0), d.get('ep', 0),
                   d.get('mastermind') or 0)

    def describe(self, n):
        out = 'Case #%d, %s %d: mission set %d, plot %d, %d arrest%s, %s, EP %d' % (
            n + 1, MONTHS[n % 12], 1990 + n // 12, self.mission_set, self.plot, self.arrests,
            '' if self.arrests == 1 else 's', 'the crime happened' if self.crime_happened else 'prevented',
            self.ep)
        return out + (', MasterMind %d %s caught' % (self.mastermind, mastermind_label(self.mastermind))
                      if self.caught else '')


def case_problem(c):
    """Why the Career screen could not show this case (its tables have 3 plots a set, 26 MasterMinds), or None."""
    if not 0 <= c.plot <= 2 or c.mission_set == 0 and c.plot:
        return 'mission set %d has no plot %d (%s)' % (c.mission_set, c.plot,
                                                       'set 0, the first case, has plot 0 only' if c.mission_set == 0
                                                       else 'a set has plots 0-2')
    if c.caught and not 0 <= c.mastermind <= 25:
        return 'MasterMind %d: there are 26 (0-25)' % c.mastermind
    return None


def career_decode(b):
    """(cases, where the end mark is) - like the game reads it."""
    cases, i = [], 0
    while i < len(b) and b[i] != 0xFF:
        if i + 4 > len(b):
            raise FormatError('the career record runs past its 512 bytes')
        c = CareerCase(b[i] >> 4, b[i] & 0x0F, b[i + 1], struct.unpack('>h', bytes(b[i + 2:i + 4]))[0])
        if c.caught:
            if i + 5 > len(b):
                raise FormatError('the career record runs past its 512 bytes')
            c.mastermind = b[i + 4]
        cases.append(c)
        i += 5 if c.caught else 4
    if i >= len(b):
        raise FormatError('the career record has no end mark (0xFF)')
    return cases, i


def career_encode(cases, old):
    """Writes the cases and the end mark over the old record; the bytes after the end mark stay."""
    out = bytearray(old)
    body = b''.join(c.encode() for c in cases)
    if len(body) >= CAREER_RECORD_END:
        raise ValueError('the record holds %d bytes of cases at most (the game stops adding at %d)' %
                         (CAREER_RECORD_END - 1, CAREER_RECORD_END))
    out[:len(body)] = body
    out[len(body)] = 0xFF
    return bytes(out)


# ------------------------------------------------------------------ the save

PATH_RE = re.compile(r'^([a-z]+)(?:\[(\d+)\])?\.([A-Za-z0-9_]+(?:\[\d+\])?)(?:\.(.+))?$')


class Problem:
    def __init__(self, level, path, text):
        self.level, self.path, self.text = level, path, text

    def __repr__(self):
        return '%s: %s: %s' % (self.level, self.path, self.text)


class Save:
    def __init__(self, data):
        data = bytes(data)
        if len(data) < B(0x42):
            raise FormatError('%d bytes is too short for a saved game' % len(data))
        n, e = struct.unpack_from('<hh', data, B(0x3E))
        if not 0 <= n <= MAX_PARTICIPANTS or not 0 <= e <= MAX_EVENTS:
            raise FormatError('not a Covert Action saved game: it says %d participants and %d events' % (n, e))
        if len(data) != save_size(n, e):
            raise FormatError('%d bytes, but a saved game with %d participants and %d events has %d '
                              '(this editor knows release 447.01)' % (len(data), n, e, save_size(n, e)))
        self.recs, at = {}, 0
        for s in SECTIONS:
            k = self._count(s, n, e)
            self.recs[s.key] = [bytearray(data[at + i * s.rec.size:at + (i + 1) * s.rec.size]) for i in range(k)]
            at += k * s.rec.size

    @staticmethod
    def _count(s, n, e):
        return n if s.count == 'nparticipants' else e if s.count == 'nevents' else s.count

    @classmethod
    def load(cls, path):
        with open(path, 'rb') as f:
            return cls(f.read())

    def to_bytes(self):
        return b''.join(bytes(r) for s in SECTIONS for r in self.recs[s.key])

    def copy(self):
        return Save(self.to_bytes())

    # ---- access
    def count(self, key):
        return len(self.recs[key])

    def get(self, key, i, name):
        return SECTION[key].rec.by_name[name].read(self.recs[key][i])

    def set(self, key, i, name, value):
        f = SECTION[key].rec.by_name[name]
        if f.readonly:
            raise ValueError('%s is %s' % (name, f.readonly))
        if f.kind == 'career':
            if not isinstance(value, (bytes, bytearray)):
                value = career_encode(value, self.recs[key][i][f.off:f.off + f.size])
        f.write(self.recs[key][i], value)

    def b(self, name):
        return self.get('block', 0, name)

    @staticmethod
    def parse_path(path):
        m = PATH_RE.match(path)
        if not m or m.group(1) not in SECTION:
            raise ValueError('no such field: %s' % path)
        key, idx, name, part = m.group(1), m.group(2), m.group(3), m.group(4)
        f = SECTION[key].rec.by_name.get(name)
        if f is None:
            raise ValueError('%s has no field %s' % (key, name))
        return key, int(idx) if idx is not None else 0, f, part

    @staticmethod
    def path(key, i, name, part=None):
        p = '%s.%s' % (key, name) if key in SINGLE else '%s[%d].%s' % (key, i, name)
        return p + ('.' + part if part else '')

    def find_part(self, f, name):
        for p in self.parts(f):
            if p.name == name:
                return p
        raise ValueError('%s has no part %s' % (f.name, name))

    def get_path(self, path):
        key, i, f, part = self.parse_path(path)
        if not 0 <= i < self.count(key):
            raise ValueError('%s has %d records' % (key, self.count(key)))
        v = f.read(self.recs[key][i])
        return self.find_part(f, part).get(v) if part else v

    def set_path(self, path, value):
        key, i, f, part = self.parse_path(path)
        if not 0 <= i < self.count(key):
            raise ValueError('%s has %d records' % (key, self.count(key)))
        if part:
            p = self.find_part(f, part)
            if isinstance(value, bool):
                value = int(value)
            value = p.put(f.read(self.recs[key][i]), value)
        self.set(key, i, f.name, value)

    def parts(self, f):
        """The field's parts: its own, one per record for bit sets, and 'bit n' for the bits left over."""
        out = list(f.parts)
        for g in f.bits:
            for k in range(g.count):
                if g.ref in SECTION:
                    label = g.names.get(k) or '%d %s' % (k, self.label(g.ref, k)) if k < self.count(g.ref) \
                        else g.names.get(k) or '%d (none)' % k
                elif g.ref == 'mastermind':
                    label = '%d %s' % (k, mastermind_label(k))
                else:
                    label = g.ref.format(k)
                out.append(Part(g.prefix + label, g.shift + k))
        if f.flaglike:
            used = 0
            for p in out:
                used |= p.mask
            out += [Part('bit %d' % k, k) for k in range(8 * f.size) if not used >> k & 1]
            out.sort(key=lambda p: (not p.alias, p.shift))
        return out

    def presence(self, c, o):
        """FINAL 1100:8467: how strongly organisation o shows in city c, 0 (not at all) to 5; None if the game
        would divide by zero. Run by GAME, so with GAME's difficulty."""
        d = grid_distance(self.get('city', c, 'location') & 0xFF, self.get('org', o, 'location') & 0xFF)
        v = _s16(_cdiv(_s16(_s16(self.get('city', c, 'size') + 4) * self.get('org', o, 'strength')), _s16(d + 1)))
        if v > 0:
            div = self.get('org', o, 'presence_div')
            if div == 0:
                return None
            v = min(_s16(_cdiv(_s16(6 * v), div) + 1), 5)
        if c == self.get('career', 0, 'mm_city') and o == self.get('career', 0, 'mm_org'):
            v = 1
        if v <= 0 and self.b('game_difficulty') == 0 and c == 1 and self.count('participant'):
            s = self.get('participant', 0, 'site')
            if 0 <= s < self.count('site') and self.get('site', s, 'org') == o:
                v = 1
        return v

    def building_of(self, o, c):
        """GAME 10F7:4E4F: the first building record of organisation o in city c, or None."""
        for k in range(min(self.b('nbuildings'), self.count('building'))):
            if self.get('building', k, 'org') == o and self.get('building', k, 'city') == c:
                return k
        return None

    def city_menu(self, c):
        """What GAME's "Do you go to ..." menu in city c offers besides the airport and the hotel (10F7:2C7B):
        the buildings on Max's map, by name when he knows whose they are, then the addresses clues gave him.
        Each: (text, organisation whose building it is, building record or None, clue or None)."""
        out = []
        for o in range(1, 16):
            k = self.building_of(o, c)
            if k is None or self.get('building', k, 'flags') == 0:
                continue
            if self.get('building', k, 'flags') & 4:
                text = self.get('org', o, 'name') + PRESENCE.get(self.presence(c, o), '') if o < self.count('org') \
                    else '?'
            else:
                text = 'unknown building'
            out.append((text, o, k, None))
        for i in range(self.count('clue')):
            p, act = self.get('clue', i, 'participant'), self.get('clue', i, 'activity')
            if p == -1 or act >> 8 != 2 or self.get('clue', i, 'subject') >> 8 != 8:
                continue
            if not 0 <= p < self.count('participant'):
                continue
            s = self.get('participant', p, 'site')
            if not 0 <= s < self.count('site') or self.get('site', s, 'city') != c:
                continue
            o = self.get('site', s, 'org')
            out.append((activity_text(act), o, self.building_of(o, c), i))
        return out

    def place_rows(self, org=None):
        """Every city's menu as rows (only organisation org's places, if given): (city, what the menu shows,
        whose building it is, its building record, how Max knows of it, the record to open)."""
        out = []
        for c in range(self.count('city')):
            for text, o, k, clue in self.city_menu(c):
                if org is not None and o != org:
                    continue
                whose = self.label('org', o) if 0 <= o < self.count('org') else 'organisation %d' % o
                record = 'building %d' % k if k is not None else 'none yet: not visited'
                if clue is None:
                    fl = self.get('building', k, 'flags')
                    how = ', '.join(p.name for p in self.parts(BUILDING.by_name['flags']) if p.get(fl)) or 'none'
                    target = 'building[%d]' % k
                else:
                    p = self.get('clue', clue, 'participant')
                    how = 'clue %d: where %d %s works' % (clue, p, self.label('participant', p))
                    target = 'clue[%d]' % clue
                out.append((self.label('city', c), text, whose, record, how, target))
        return out

    # ---- the plan: GAME's rules for what happens next (10F7:92B9, 10F7:8755)
    def plot_size(self):
        """How many participants take part in the plot; the rest (4 x GAME's difficulty) are red herrings."""
        return max(0, self.count('participant') - 4 * self.b('game_difficulty'))

    def alerts(self):
        return [self.get('site', k, 'alert') for k in range(self.count('site'))]

    def _plan_event(self, e):
        g = lambda n: self.get('event', e, n)
        return g('participant'), g('phase'), g('step'), g('kind'), g('weight'), g('items')

    def _who(self, P):
        return '%d %s' % (P, self.label('participant', P)) if 0 <= P < self.count('participant') else \
            'participant %d' % P

    def event_ready(self, e, alert):
        """GAME 10F7:92B9 for event e with the site alerts in the list alert: (result, why, out). result: -1 if
        it cannot happen now, else 1 or the other side's event; why: in words; out: the sites the check brings
        out of hiding (it changes alert, as the game does, even when the event does not happen then)."""
        P, phase, step, kind, weight, _ = self._plan_event(e)
        if phase != 999:
            return -1, 'done' if phase >= 0 else 'called off', []
        if not 0 <= P < self.count('participant'):
            return -1, 'nobody does it', []
        p = self.get('participant', P, 'site')
        if not 0 <= p < len(alert):
            return -1, 'lives at no site', []
        if alert[p] == -3 and weight != 0:
            return -1, 'turned: a double agent does not do this one', []
        for j in range(e):
            if self.get('event', j, 'phase') == 999 and self.get('event', j, 'participant') == P:
                return -1, 'after #%d' % j, []
        if kind & 0xFFF == 0:
            if self.b('nlog') <= 5:
                return -1, 'not before the activity log has 6 entries', []
            if alert[p] >= 0 or alert[p] == -3:
                return 1, 'can happen', []
            return -1, 'in jail' if alert[p] == -1 else 'in hiding', []
        q = kind & 0xFF
        if q >= self.count('participant'):
            return -1, 'the other side is no participant', []
        pq = self.get('participant', q, 'site')
        if not 0 <= pq < len(alert):
            return -1, 'the other side lives at no site', []
        gone = alert[pq] < 0 and alert[pq] != -3 and bool(kind & 0x1000)
        found = -1
        for j in range(self.count('event')):
            if self.get('event', j, 'participant') != q:
                continue
            if self.get('event', j, 'step') == step:
                found = j
                break
            if self.get('event', j, 'phase') == 999 and not gone:
                return -1, 'waits for %s (#%d first)' % (self._who(q), j), []
        if alert[p] == -1:
            return -1, 'in jail', []
        if alert[pq] == -1:
            return -1, '%s is in jail' % self._who(q), []
        out = []
        if alert[p] == -2 and alert[pq] != -1:
            alert[p] = 0
            out.append(p)
        if alert[pq] == -2 and alert[p] != -1:
            alert[pq] = 0
            out.append(pq)
        if found == -1:
            return -1, '%s has no side of it' % self._who(q), out
        return found, 'can happen' + (' without %s' % self._who(q) if gone else ''), out

    def next_turn(self):
        """What GAME's readiness check at the next half-day finds (10F7:8755): (the events that can happen
        then, why for each pending event, sites that come out of hiding, the alerts after, how many events
        the check counted). The count can be higher: an event that goes ahead without the other side passes
        while that side hides, brings them out, and then waits for their earlier events after all; if
        nothing else can happen, GAME keeps looking for an event for ever (it hangs)."""
        alert, counted, why, out = self.alerts(), 0, {}, []
        pending = [e for e in range(self.count('event') - 1) if self.get('event', e, 'phase') == 999]
        for e in pending:
            r, w, o = self.event_ready(e, alert)
            why[e] = w
            out += o
            counted += r != -1
        ready = []
        for e in pending:
            r, w, o = self.event_ready(e, list(alert))
            if r != -1:
                ready.append(e)
            else:
                why[e] = w
        return ready, why, out, alert, counted

    def blocked_events(self, alert, ways_out=None):
        """{event: why} for the pending events that can never happen with these alerts (an analysis of
        10F7:92B9 and 10F7:8755, not the game's code; jailbreaks aside). A message or meeting happens when
        either side's check passes (the other side's event is the first of that participant in the step,
        whatever it names), so it is lost only when no such check can ever pass. A check fails for
        good when its participant is in jail, is a double agent and the event has a weight, or comes after
        an event that never happens (unless an event of that step happens and calls it off); when the other
        side is in jail or its earlier events never happen (an event that goes ahead without the other
        side happens alone if that side is a double agent: in phase 0, unseen, its items staying put; the
        double agent must still do their side); and for someone's next event, if it is a solo
        one and they hide: a meeting or message brings people out, and only one that goes ahead without
        them gets to them past a solo event (its other side reaching it does). If ways_out is a set, it gets
        the participants whom some check can still bring out of hiding."""
        n, E = self.count('participant'), self.count('event')
        ev = [self._plan_event(e) for e in range(E)]
        pending = [e for e in range(E) if ev[e][1] == 999 and 0 <= ev[e][0] < n]
        site = lambda P: self.get('participant', P, 'site')
        ok_site = lambda k: 0 <= k < len(alert)
        dead = {}

        def blocks(j):
            return j in dead and not any(k != j and k not in dead and ev[k][2] == ev[j][2] and ev[k][3] & 0xFFF
                                         for k in pending)

        def match_of(e):
            return next((j for j in range(E) if ev[j][0] == ev[e][3] & 0xFF and ev[j][2] == ev[e][2]), None)

        def own(e):
            """Why e's own check can never pass, or None."""
            if e not in pending:
                return 'done'
            P, _, step, kind, weight, _ = ev[e]
            if not ok_site(site(P)):
                return 'lives at no site'
            a = alert[site(P)]
            if a == -1:
                return 'in jail'
            if a == -3 and weight != 0:
                return 'a double agent does not do this'
            j = next((j for j in pending if j < e and ev[j][0] == P and blocks(j)), None)
            if j is not None:
                return 'after #%d, which never happens' % j
            if not kind & 0xFFF:
                first = not any(j < e and ev[j][0] == P for j in pending)    # still hidden when it comes
                if a == -2 and first and not any(reaches(k) for k in pending if ev[k][3] & 0x1000 and
                                                 ev[k][3] & 0xFFF and ev[k][3] & 0xFF == P and ev[k][0] != P):
                    return 'in hiding, and nothing brings them out'
                return None
            q = kind & 0xFF
            if q >= n or not ok_site(site(q)):
                return 'the other side is no participant'
            aq = alert[site(q)]
            if aq == -1:
                return '%s is in jail' % self._who(q)
            m = match_of(e)
            if m is None:
                return '%s has no side of it' % self._who(q)
            j = next((j for j in pending if j < m and ev[j][0] == q and blocks(j)), None)
            if j is not None:
                return 'waits for %s\'s #%d, which never happens' % (self._who(q), j)
            return None

        def reaches(k):
            """Whether k's participant gets to k (and so its check to the other side's coming out)."""
            P = ev[k][0]
            return ok_site(site(P)) and alert[site(P)] != -1 and not (alert[site(P)] == -3 and ev[k][4]) and \
                not any(j < k and ev[j][0] == P and blocks(j) for j in pending)
        # the events whose check finds e as the other side's event (the first of e's participant in that step):
        # when one of those happens, e happens with it, unless it goes ahead without e's participant, a double
        # agent (then it happens alone, unseen)
        firsts = {}
        for j in range(E):
            firsts.setdefault((ev[j][0], ev[j][2]), j)
        triggers = {e: [x for x in pending if x != e and ev[x][3] & 0xFFF and ev[x][3] & 0xFF == ev[e][0] and
                        ev[x][2] == ev[e][2]] if firsts[(ev[e][0], ev[e][2])] == e else [] for e in pending}
        changed = True
        while changed:
            changed = False
            for e in pending:
                if e in dead:
                    continue
                why = own(e)
                if why is None or any(own(x) is None and not (ev[x][3] & 0x1000 and alert[site(ev[e][0])] == -3)
                                      for x in triggers[e]):
                    continue
                dead[e] = why
                changed = True
        if ways_out is not None:
            for P in range(n):
                first = next((e for e in pending if ev[e][0] == P), None)
                if first is not None and first not in dead or \
                        any(reaches(k) for k in pending if ev[k][3] & 0x1000 and ev[k][3] & 0xFFF and
                            ev[k][3] & 0xFF == P and ev[k][0] != P):
                    ways_out.add(P)
        return dead

    def event_text(self, e, mark=True):
        """An event as the plan guide says it: its text, the other side's role, and whether it is the crime."""
        text = self.get('event', e, 'text')
        kind = self.get('event', e, 'kind')
        if kind & 0xFFF and (kind & 0xFF) < self.count('participant'):
            text += ' ' + self.label('participant', kind & 0xFF)
        return text + ('  (the crime)' if mark and self.get('event', e, 'weight') >= 5 else '')

    def _items_text(self, bits):
        names = lambda m: ', '.join(self.get('item', k, 'name') or 'item %d' % k for k in range(4) if m >> k & 1)
        out = []
        if bits & 0xF:
            out.append('gets ' + names(bits & 0xF))
        if bits >> 8 & 0xF:
            out.append('uses up ' + names(bits >> 8 & 0xF))
        return '; '.join(out)

    def jailbreak_possible(self, p):
        """Whether GAME may plan a jailbreak for the prisoner at site p (10F7:951C): from difficulty 2, once per
        prisoner, and only while the participant with the MasterMind (flag 0x100) is free."""
        if self.b('game_difficulty') < 2 or self.get('site', p, 'known') & 0x40:
            return False
        helper = [self.get('participant', P, 'site') for P in range(self.plot_size())
                  if self.get('participant', P, 'flags') & 0x100]
        return not helper or not 0 <= helper[-1] < self.count('site') or self.get('site', helper[-1], 'alert') != -1

    def plan_rows(self):
        """The plan guide: rows (kind, who, what, items, state, outlook, record to open). Kinds: turn,
        participant, event, ifarrested, herrings, items, item, move."""
        rows = []
        n, real = self.count('participant'), self.plot_size()
        ready, why, out, after, counted = self.next_turn()
        now, exits = self.alerts(), set()
        dead = self.blocked_events(now, exits)
        crime = [e for e in range(self.count('event')) if self.get('event', e, 'phase') == 999 and
                 self.get('event', e, 'weight') >= 5]
        stuck = not counted
        nlog, diff = self.b('nlog'), self.b('game_difficulty')
        sites = [self.get('participant', P, 'site') for P in range(real)]
        free = [P for P in range(real) if 0 <= sites[P] < len(after) and after[sites[P]] >= 0]
        what = 'ready: ' + ', '.join('#%d' % e for e in ready) if ready else 'nothing can happen'
        if out:
            what += '; out of hiding: ' + ', '.join(self._who(P) for P in range(real) if sites[P] in out)
        rows.append(('turn', 'Next half-day', what, '', 'the enemy acts: ' + (
            'always (log under 6)' if nlog < 6 else 'always' if stuck else '%d in 10' % min(10, diff + 4)),
            'saved between cases: FINAL makes the next case, so this plan is over' if self.b('options') & 0x40 else
            'GAME hangs: it counts an event that cannot happen, and finds no other' if counted and not ready else
            'the case ends: nobody in the plot is free' if stuck and not free else
            'stuck: free participants go into hiding one by one%s; then the case ends' % (
                '' if nlog > 8 else ' (from 9 log entries)') if stuck else
            'one ready event happens, and its items move', 'block.nlog'))
        weights = [self.get('event', e, 'weight') for e in range(self.count('event') - 1)]
        crimes = [e for e in range(len(weights)) if weights[e] >= 5]
        done = [e for e in crimes if 0 <= self.get('event', e, 'phase') != 999]
        rows.append(('crime', 'The crime', ', '.join('#%d %s (weight %d)' % (e, self.event_text(e, False), weights[e])
                                                       for e in crimes) or 'no event: none has weight 5 or more',
                     '', 'happened' if done else 'not yet' if crimes else '',
                     'FINAL counts it as prevented whatever happens (CRIME12.DTA as shipped)' if not crimes else
                     'happened in phase %d' % self.get('event', done[0], 'phase') if done else
                     'can never happen now' if all(e in dead for e in crimes) else 'can still happen',
                     'event[%d]' % (crimes or [0])[0]))
        status = {-1: 'in jail', -2: 'in hiding', -3: 'turned (a double agent)'}
        for P in range(real):
            p = self.get('participant', P, 'site')
            ok = 0 <= p < self.count('site')
            a = now[p] if ok else 0
            mine = [e for e in range(self.count('event') - 1) if self.get('event', e, 'participant') == P]
            todo = [e for e in mine if self.get('event', e, 'phase') == 999]
            held = [self.get('item', k, 'name') for k in range(self.count('item')) if self.get('item', k, 'holder') == p
                    and ok and self.get('item', k, 'name')]
            if not ok:
                outlook = 'lives at no site'
            elif a == -1:
                needed = todo or any(self.get('event', e, 'phase') == 999 and self.get('event', e, 'kind') & 0xFFF and
                                     self.get('event', e, 'kind') & 0xFF == P for e in range(self.count('event') - 1))
                outlook = 'in jail' + ('; nothing left needs them' if not needed else
                                       '; a jailbreak may come when an event that needs them comes due'
                                       if self.jailbreak_possible(p) else '')
            elif a == -3:
                outlook = 'a double agent: does their part but for events with a weight, and reports each'
            elif a == -2:
                outlook = 'comes out of hiding at the next half-day' if p in out else \
                    'hidden until a meeting or message with them comes due' if P in exits else \
                    'hidden for good: nothing left to do' if not todo else \
                    'hidden for good: none of their events can happen'
            elif not todo:
                outlook = 'nothing left to do: may hide at an enemy turn' + ('' if nlog > 8 else
                                                                            ' (from 9 log entries)')
            elif stuck:
                outlook = 'nothing can happen next: may hide' + ('' if nlog > 8 else ' (from 9 log entries)')
            elif all(e in dead for e in todo):
                outlook = 'none of their events can happen: may hide once nothing else can'
            else:
                outlook = 'stays while the plan goes on'
            name = person_name(self.get('site', p, 'identity'), self.nationality('site', p)) if ok and \
                self.get('site', p, 'identity') else None
            rows.append(('participant', self._who(P), '%s, site %d' % (name or '?', p) if ok else '?',
                         ', '.join(held), status.get(a, 'free (alert %d)' % a), outlook, 'participant[%d]' % P))
            for e in mine:
                Pe, phase, step, kind, weight, items = self._plan_event(e)
                text = self.event_text(e)
                state = 'done, phase %d' % phase if phase >= 0 and phase != 999 else 'called off' if phase < 0 \
                    else 'to do'
                if phase != 999:
                    look = ''
                elif e in dead:
                    look = 'never: ' + dead[e]
                elif e in ready:
                    look = 'ready: may happen at the next enemy turn'
                elif why.get(e) == 'in hiding' and p in out:
                    look = 'in hiding until the next half-day'
                else:
                    look = why.get(e, '')
                rows.append(('event', '', '#%d %s' % (e, text), self._items_text(items), state, look, 'event[%d]' % e))
            if ok and (a >= 0 or a == -3):
                test = list(now)
                test[p] = -1
                gone = self.blocked_events(test)
                stop = sorted(set(gone) - set(dead))
                live = [e for e in crime if e not in gone]
                rest = [e for e in range(self.count('event')) if self.get('event', e, 'phase') == 999 and
                        0 <= self.get('event', e, 'participant') < n and e not in gone]
                rows.append(('ifarrested', '', 'If arrested now', '', '',
                             ('%d event%s could never happen (%s)' % (len(stop), '' if len(stop) == 1 else 's',
                                                                     ', '.join('#%d' % e for e in stop))
                              if stop else 'no other event depends on them') +
                             ('' if not crime else '; the crime cannot happen anyway' if all(e in dead for e in crime)
                              else '; the crime could still happen' if live else
                              '; the crime could not happen any more') +
                             ('' if rest or not stop else '; then nothing could happen: anyone free may hide, and '
                              'the case ends'), 'participant[%d]' % P))
        if real < n:
            rows.append(('herrings', 'Red herrings', 'participants %d-%d' % (real, n - 1), '', '',
                         'no events; never go into hiding', 'participant[%d]' % real))
        rows.append(('items', 'Items', 'where each goes, step by step', '', '', '', 'item'))
        for k in range(self.count('item')):
            name = self.get('item', k, 'name')
            if not name:
                continue
            h = self.get('item', k, 'holder')
            holder = 'nobody yet' if h == -1 else 'site %d: %s' % (h, ', '.join(
                self.label('participant', P) for P in range(n) if self.get('participant', P, 'site') == h) or '?')
            rows.append(('item', name, 'now: ' + holder, '', '', '', 'item[%d]' % k))
            moves = [e for e in range(self.count('event') - 1) if self.get('event', e, 'items') & (0x101 << k)]
            moves.sort(key=lambda e: (self.get('event', e, 'step'), e))
            for e in moves:
                Pe, phase, step, kind, weight, items = self._plan_event(e)
                what = ('gets it' if items >> k & 1 else '') + (' and ' if items >> k & 1 and items >> (8 + k) & 1
                                                               else '') + ('uses it up' if items >> (8 + k) & 1 else '')
                state = 'done, phase %d' % phase if 0 <= phase != 999 else 'called off' if phase < 0 else 'to do'
                rows.append(('move', '', '#%d %s: %s' % (e, self._who(Pe), self.event_text(e)), what,
                             state, 'never: ' + dead[e] if e in dead else '', 'event[%d]' % e))
        return rows

    # ---- the game's words (the strings come from the player's files: GameFiles)
    def _name(self, s, space, reveal):
        """FINAL 1100:851A / GAME 10F7:08A6: site s's person by name if the CIA knows it, else None. The
        debrief reveals everyone first (1100:2D63) but the MasterMind, site 0 (1100:175E puts its known bits
        back); the name tables are FINAL's."""
        ok = 0 <= s < self.count('site')
        ident = self.get('site', s, 'identity') if ok else 0
        known = 0xFFFF if ok and ident and s != 0 and reveal else self.get('site', s, 'known') if ok else 0
        nat = self.nationality('site', s) if ok else None
        if known & 2 and nat is not None and 0 <= nat <= 24:
            return FIRST_NAMES[(64 if ident & 1 else 0) + 2 * nat + (ident >> 1 & 15)] + space + \
                SURNAMES[2 * nat + (ident >> 5 & 15)]
        return None

    def _agent(self, s, T):
        name = self._name(s, T['name_space'], True)
        return name if name is not None else T['agent'][:-1] + chr(ord('A') + s - 26 * _cdiv(s, 26))

    def _org_name(self, o):
        return self.get('org', o, 'name') if 0 <= o < self.count('org') else ''

    def _city_name(self, c):
        return self.get('city', c, 'name') if 0 <= c < self.count('city') else ''

    def _role(self, P):
        return self.get('participant', P, 'role') if 0 <= P < self.count('participant') else ''

    def event_message(self, e, files):
        """FINAL 1100:7992: event e's message from TEXT.DTA ("*MSGaabb": the crime, the step), its
        placeholders filled as the debrief fills them: the case's place and object, the organisation and
        city of who does it; the receiver's and helper's keep their first filling (spaces)."""
        T = files.final
        if e >= 0:
            a, b = self.b('crime'), self.get('event', e, 'step')
        else:
            a, b = 99, _cdiv(-e, 2)
        digit = lambda v: chr(ord('0') + v)
        key = T['msg_key'][:4] + digit(_cdiv(a, 10)) + digit(a - 10 * _cdiv(a, 10)) + \
            digit(_cdiv(b, 10)) + digit(b - 10 * _cdiv(b, 10))
        fill = list(T['fillings'])
        fill[0] = self.get('career', 0, 'plot_place')
        fill[6] = self.get('career', 0, 'plot_item')
        P = self.get('event', e, 'participant') if 0 <= e < self.count('event') else -1
        if 0 <= P < self.count('participant'):
            site = self.get('participant', P, 'site')
            if 0 <= site < self.count('site'):
                fill[1] = self._org_name(self.get('site', site, 'org'))
                fill[3] = self._city_name(self.get('site', site, 'city'))
        text = read_text(files.text, key, list(zip(T['placeholders'], fill)))
        return T['clearance'] + key if text is None else text

    def timeline(self, files):
        """FINAL's chronology of the case (1100:1DA2), as the debrief would show it if the case ended now:
        rows (log record, date, line of text, what the CIA saw of it during the case). The debrief reveals
        every person first, and follows the items from nobody. Its screen also cuts lines too wide for it."""
        T = files.final
        rows = []
        month = T['months'][self.get('career', 0, 'cases') % 12]
        holder = [-1] * 4
        last = ''                                   # DS:79E2, which some types show again
        nev, n = self.count('event'), self.count('participant')
        q = lambda m: '"' + m.rstrip() + '"' if m else m
        for r in range(min(max(self.b('nlog'), 0), self.count('log'))):
            typ, arg, t = (self.get('log', r, f) for f in ('type', 'arg', 'time'))
            if typ == -1:
                continue
            day = _cdiv(_cdiv(t, 60), 24) + 1
            date = '%s %s%s' % (month, chr(ord('0') + _cdiv(day, 10)), chr(ord('0') + day - 10 * _cdiv(day, 10)))
            seen = self.get('log', r, 'seen')
            seen = 'read' if seen & 0x8000 else 'yes' if seen & 0xF else ''
            lines = []
            if typ == 0:
                e = arg
                ok = 0 <= e < nev
                kind = self.get('event', e, 'kind') if ok else 0
                P = self.get('event', e, 'participant') if ok else -1
                if not (e >= 0 and kind & 0x100):   # (the receiving side only moves its items)
                    site, other = self.get('log', r, 'site'), self.get('log', r, 'other_site')
                    line = self._agent(site, T) + (T['by_role'] + self._role(P) + T['by_role_end'] if e >= 0
                                                    else T['by_nobody'])
                    if site != 0 and 0 <= site < self.count('site'):
                        line += self._org_name(self.get('site', site, 'org')) + T['by_slash'] + \
                            self._city_name(self.get('site', site, 'city'))
                    lines.append(line)
                    if e < 0:
                        lines.append(T['own_message'] + self._agent(other, T))
                        lines.append(q(self.event_message(e, files)))
                    else:
                        verb = T['verb'] + (self.get('event', e, 'text') if ok else '')
                        if kind & 0x200:
                            verb = T['sent_message']
                        if kind & 0x400:
                            verb = T['sent_package']
                        lines.append(verb)
                        if kind & 0xF00:
                            line = T['with'] + self._agent(other, T) + T['with_role'] + self._role(kind & 0xFF) + \
                                T['with_role_end']
                            if other != 0 and 0 <= other < self.count('site'):
                                line += self._org_name(self.get('site', other, 'org')) + T['with_slash'] + \
                                    self._city_name(self.get('site', other, 'city'))
                            lines.append(line)
                            if not kind & 0x400:
                                lines.append(q(self.event_message(e, files)))
                if ok and 0 <= P < n:
                    h = self.get('participant', P, 'site')
                    bits = self.get('event', e, 'items')
                    for k in range(min(4, self.count('item'))):
                        if bits >> k & 1:
                            holder[k] = h
                            lines.append(self._agent(h, T) + T['has_role'] + self._role(P) + T['has_role_end'] +
                                         T['now_has'] + self.get('item', k, 'name'))
                        if bits >> (8 + k) & 1:
                            holder[k] = -1
            elif typ == 1:
                lines.append(T['leaving'] + self._agent(arg >> 8, T) + T['left'] + self._city_name(arg & 0xFF))
            elif typ == 4:
                lines.append(T['traveled'] + self._city_name(arg))
            elif typ == 5:
                lines.append(T['broke_in'] + self._org_name(arg >> 8) + T['broke_slash'] +
                             self._city_name(arg & 0xFF))
            elif typ == 6:
                lines.append(T['arrested'] + self._agent(arg, T))
            elif typ == 7:
                lines.append(T['confiscated'] + (self.get('item', arg, 'name') if 0 <= arg < self.count('item')
                                                 else ''))
                if 0 <= arg < 4:
                    holder[arg] = -1
            elif typ == 8:
                lines.append(self._agent(arg, T) + T['hid'])
                busy = any(self.get('event', j, 'phase') == 999 and 0 <= self.get('event', j, 'participant') < n and
                           self.get('participant', self.get('event', j, 'participant'), 'site') == arg
                           for j in range(nev))
                lines += [T['unable'], T['unable2']] if busy else [T['completed']]
            elif typ in (9, 10, 13):
                lines.append(self._agent(arg, T) + T[{9: 'came_out', 10: 'escaped', 13: 'exchanged'}[typ]])
            elif typ == 11:
                pass                                # (an INTERPOL sighting: the debrief skips it)
            elif typ == 12:
                lines.append(T['turned'] + self._agent(arg, T))
            else:
                lines.append(last)                  # (no program logs these: the last text again)
            for k, line in enumerate(lines):
                rows.append((r if k == 0 else None, date if k == 0 else '', line, seen if k == 0 else '',
                             'log[%d]' % r))
            if lines:
                last = lines[-1]
        return rows

    def clue_text(self, i, files):
        """GAME 10F7:570D: clue i as the CIA reads it, from CLUES.TXT ("*Cxy": x the kind of activity, y the
        fact it gives; a role has its own entries per crime): (method, text), None for a free slot. The
        entry's first character is the method (DS:968C)."""
        P = self.get('clue', i, 'participant')
        if P < 0:
            return None
        G = files.game
        key1, key2 = _s16(self.get('clue', i, 'subject')), self.get('clue', i, 'activity')
        lo, what = key1 & 0xFF, key1 >> 8
        k = list(G['clue_key'])
        k[2] = chr(ord(k[2]) + (key2 >> 8 & 0xF))
        m = what
        while m > 1:
            k[3] = chr(ord(k[3]) + 1)
            m >>= 1
        fill = list(G['fillings'])
        fill[0] = activity_text(key2) or '' if key2 != 0xFFFF else ''
        skip = 1
        if what == 2:
            fill[1] = self._name(lo, G['name_space'], True) or ''
        elif what == 4:
            fill[2] = self._org_name(lo)
        elif what == 8:
            fill[3] = self._city_name(lo)
        elif what == 0x10:
            skip = 2
            if P < self.plot_size():
                crime = self.b('crime')
                k = list(G['role_key'])
                k[5] = chr(ord(k[5]) + lo)
                k[3] = chr(ord(k[3]) + crime - 10 * _cdiv(crime, 10))
                k[2] = chr(ord(k[2]) + _cdiv(crime, 10))
            else:
                site = self.get('participant', P, 'site')
                ident = self.get('site', site, 'identity') if 0 <= site < self.count('site') else 0
                k = list(G['decoy_key'])
                k[5] = chr(ord(k[5]) + ident % 6)
                k[3] = chr(ord(k[3]) + (ident >> 3) % 4)
        key = ''.join(k)
        text = read_text(files.clues, key, list(zip(G['placeholders'], fill)))
        text = G['clearance'] + key if text is None else text
        return (ord(text[0]) & 0xF if text else 0), text[skip:]

    def clue_rows(self, files):
        """Every clue the CIA has, as GAME shows a new one (10F7:5035): (clue, about whom, what it gives,
        source, text, method, record to open). A clue an organisation other than the CIA's people found
        (Max's photo or wiretap in its building) has the method that action had, which the save does not
        keep."""
        out = []
        whats = {1: 'face', 2: 'name', 4: 'organisation', 8: 'city', 0x10: 'role'}
        methods = files.game['methods']
        for i in range(self.count('clue')):
            got = self.clue_text(i, files)
            if got is None:
                continue
            method, text = got
            P = self.get('clue', i, 'participant')
            so, sc = self.get('clue', i, 'source_org'), self.get('clue', i, 'source_city')
            how = methods[method] if method < len(methods) else '?'
            if so > 1:
                how = '%s or %s' % (methods[0], methods[1])
            out.append((i, '%d %s' % (P, self.label('participant', P)),
                        whats.get(self.get('clue', i, 'subject') >> 8, 'nothing'),
                        self._org_name(so) + '/' + self._city_name(sc), text.rstrip(), how, 'clue[%d]' % i))
        return out

    def nationality(self, key, i):
        """The nationality that names the person of an identity field (site i, or the MasterMind)."""
        org = self.get('site', i, 'org') if key == 'site' else self.get('career', 0, 'mm_org')
        return self.get('org', org, 'nationality') if 0 <= org < self.count('org') else None

    def name_choices(self, key, i, part, v):
        """{k: name} for a 'name' part of identity v."""
        nat = self.nationality(key, i)
        if nat is None or not 0 <= nat <= 24:
            return {}
        if part.name == 'first name':
            return {k: FIRST_NAMES[(64 if v & 1 else 0) + 2 * nat + k] for k in range(16)}
        return {k: SURNAMES[2 * nat + k] for k in range(16)}

    def section_base(self, key):
        at = 0
        for s in SECTIONS:
            if s.key == key:
                return at
            at += s.rec.size * self.count(s.key)

    def file_offset(self, key, i, f):
        return self.section_base(key) + i * SECTION[key].rec.size + f.off

    # ---- labels and meanings
    def label(self, key, i):
        try:
            return self._label(key, i)
        except (IndexError, KeyError, struct.error):
            return '%s %d' % (key, i)

    def _label(self, key, i):
        if not 0 <= i < self.count(key):
            return '(none)'
        g = lambda name: self.get(key, i, name)
        if key == 'city':
            return g('name') or 'city %d' % i
        if key == 'org':
            return g('name') or 'organisation %d' % i
        if key == 'site':
            if g('identity') == 0:
                return 'free'
            return '%s, %s, %s%s' % (person_name(g('identity'), self.nationality('site', i)) or '?',
                                     self.label('org', g('org')), self.label('city', g('city')),
                                     ' (MasterMind)' if i == 0 else '')
        if key in ('participant', 'intel'):
            return g('role') if key == 'participant' else self.label('participant', i)
        if key == 'event':
            p = g('participant')
            if p == -1:
                return 'end marker'
            k = g('kind')
            other = ' ' + self.label('participant', k & 0xFF) if k & 0xA00 else ''
            return '%s: %s%s' % (self.label('participant', p), g('text'), other)
        if key == 'building':
            if i >= self.b('nbuildings'):
                return 'spare'
            fl = g('flags')
            return '%s in %s%s' % (self.label('org', g('org')), self.label('city', g('city')),
                                   ' (forgotten: not on the map)' if fl == 0 else
                                   '' if fl & 4 else ' (to Max: unknown building)')
        if key == 'clue':
            p = g('participant')
            return 'free' if p == -1 else 'about %d %s' % (p, self.label('participant', p))
        if key == 'log':
            if i >= self.b('nlog'):
                return 'spare'
            return '%s, %s' % (clock_text(g('time')), LOG_TYPES.get(g('type'), 'type %d' % g('type')))
        if key == 'item':
            return g('name') or 'item %d' % i
        return SECTION[key].title

    def show(self, f, v):
        """The value column."""
        if f.kind == 'text':
            return v
        if f.kind in ('raw', 'career'):
            return 'all zero (%d bytes)' % f.size if not any(v) else ' '.join('%02x' % x for x in v[:12]) + \
                (' ...' if len(v) > 12 else '')
        if f.show == 'hex' or f.flaglike:
            return '0x%0*X' % (2 * f.size, v & ((1 << 8 * f.size) - 1))
        return str(v)

    def meaning(self, f, v, key=None, i=0):
        """The meaning column: names, flags, times. key and i: the record (for a person's name)."""
        if f.show == 'identity':
            if key == 'site' and v == 0:
                return 'a free slot'
            name = person_name(v, self.nationality(key, i)) if key in ('site', 'career') else None
            return '%s: %s' % (name or '(no name: see the organisation)', face_text(v))
        if f.kind == 'career':
            try:
                cases, end = career_decode(v)
            except FormatError as e:
                return str(e)
            return '%d case%s, end mark at byte %d' % (len(cases), '' if len(cases) == 1 else 's', end)
        if f.kind != 'int':
            return ''
        if f.show == 'activity':
            t = activity_text(v)
            return 'none' if v == 0xFFFF else '%s (%s)' % (t, ACTIVITY_KINDS[v >> 8 & 0xF]) if t else \
                'kind %d: the game has no words for it' % (v >> 8 & 0xF)
        if v in f.enum:
            return f.enum[v]
        lab = getattr(f, 'label_of', None)
        if lab:
            return self.label(*lab)
        if f.ref:
            return self.label(f.ref, v)
        if f.show == 'time':
            return clock_text(v)
        if f.show == 'date':
            return '%s %d' % (MONTHS[v % 12], 1990 + v // 12) if v >= 0 else ''
        if f.show == 'char':
            return repr(chr(v & 0xFF)) if 0x20 <= v < 0x7F else ''
        if f.flaglike:
            out = []
            for p in self.parts(f):
                x = p.get(v)
                if p.kind == 'bool':
                    if x:
                        out.append(p.name)
                elif p.kind == 'ref':
                    if not p.when or v & p.when:
                        out.append('%s %d (%s)' % (p.name, x, self.label(p.ref, x)))
                elif p.kind == 'enum':
                    out.append('%s: %s' % (p.name, p.choices.get(x, x)))
                elif x or not p.name.startswith('bit'):
                    out.append('%s %d' % (p.name, x))
            return ', '.join(out) if out else 'none'
        return ''

    # ---- variable lists
    def add_participant(self):
        n = self.count('participant')
        if n >= MAX_PARTICIPANTS:
            raise ValueError('the game has room for %d participants' % MAX_PARTICIPANTS)
        p, intel = bytearray(PARTICIPANT.size), bytearray(INTEL.size)
        PARTICIPANT.by_name['role'].write(p, 'New participant')
        INTEL.by_name['first_phase'].write(intel, -1)
        self.recs['participant'].append(p)
        self.recs['intel'].append(intel)
        BLOCK.by_name['nparticipants'].write(self.recs['block'][0], n + 1)

    def remove_participant(self):
        n = self.count('participant')
        if n == 0:
            raise ValueError('there are no participants')
        refs = self.references('participant', n - 1)
        if refs:
            raise ValueError('participant %d is still referred to by %s' % (n - 1, ', '.join(refs[:8]) +
                                                                             (' ...' if len(refs) > 8 else '')))
        del self.recs['participant'][-1]
        del self.recs['intel'][-1]
        BLOCK.by_name['nparticipants'].write(self.recs['block'][0], n - 1)

    def add_event(self):
        """A new event before the end marker."""
        e = self.count('event')
        if e >= MAX_EVENTS:
            raise ValueError('the game has room for %d events' % MAX_EVENTS)
        ev = bytearray(EVENT.size)
        EVENT.by_name['phase'].write(ev, 999)
        steps = [self.get('event', i, 'step') for i in range(e) if self.get('event', i, 'participant') != -1]
        EVENT.by_name['step'].write(ev, max(steps) + 1 if steps else 1)
        at = e - 1 if e and self.get('event', e - 1, 'participant') == -1 else e
        self.recs['event'].insert(at, ev)
        BLOCK.by_name['nevents'].write(self.recs['block'][0], e + 1)
        return at

    def remove_event(self):
        """The last event before the end marker."""
        e = self.count('event')
        at = e - 2 if e and self.get('event', e - 1, 'participant') == -1 else e - 1
        if at < 0:
            raise ValueError('there are no events to remove')
        refs = self.references('event', at)
        if refs:
            raise ValueError('event %d is still referred to by %s' % (at, ', '.join(refs[:8])))
        del self.recs['event'][at]
        BLOCK.by_name['nevents'].write(self.recs['block'][0], e - 1)

    def references(self, key, i):
        """Where record i of `key` is referred to (paths)."""
        out = []
        for s in SECTIONS:
            for r in range(self.count(s.key)):
                if s.key == 'building' and r >= self.b('nbuildings') or s.key == 'log' and r >= self.b('nlog'):
                    continue
                for f in s.rec.fields:
                    if f.kind != 'int':
                        continue
                    v = f.read(self.recs[s.key][r])
                    if f.ref == key and v == i and v not in f.enum:
                        if not (s.key == 'clue' and self.get('clue', r, 'participant') == -1):
                            out.append(self.path(s.key, r, f.name))
                    for p in f.parts:
                        if p.ref == key and p.get(v) == i and (not p.when or v & p.when):
                            out.append(self.path(s.key, r, f.name, p.name))
                    for g in f.bits:
                        if g.ref == key and 0 <= i < g.count and v >> (g.shift + i) & 1:
                            out.append(self.path(s.key, r, f.name))
        if key == 'event':
            for r in range(min(self.b('nlog'), self.count('log'))):
                if self.get('log', r, 'type') == 0 and self.get('log', r, 'arg') == i:
                    out.append(self.path('log', r, 'arg'))
        if key in ('site', 'org', 'city'):
            kinds = {'site': (1, 2), 'org': (4,), 'city': (8,)}[key]
            for r in range(self.count('clue')):
                sub = self.get('clue', r, 'subject')
                if self.get('clue', r, 'participant') != -1 and sub >> 8 in kinds and sub & 0xFF == i:
                    out.append(self.path('clue', r, 'subject'))
        return out

    # ---- consistency
    def check(self):
        out = []
        add = lambda level, path, text_: out.append(Problem(level, path, text_))
        n, e = self.count('participant'), self.count('event')
        if e == 0 or self.get('event', e - 1, 'participant') != -1:
            add('error', 'event', 'the last event must be the end marker (participant -1)')
        for i in range(e - 1):
            if self.get('event', i, 'participant') == -1:
                add('error', self.path('event', i, 'participant'), 'only the last event may be the end marker')
        lims = {'nsites': 64, 'nbuildings': 256, 'nlog': 128}
        for name, hi in lims.items():
            if not 0 <= self.b(name) <= hi:
                add('error', 'block.' + name, 'must be 0 to %d' % hi)
        if self.b('difficulty') != self.b('game_difficulty') and not self.b('options') & 0x40:
            add('warning', 'block.game_difficulty', 'GAME carries on with this difficulty (%s), not block.'
                'difficulty (%s)' % (DIFFICULTY.get(self.b('game_difficulty'), self.b('game_difficulty')),
                                     DIFFICULTY.get(self.b('difficulty'), self.b('difficulty'))))
        for name in ('difficulty', 'game_difficulty'):
            if self.b(name) not in DIFFICULTY:
                add('error', 'block.' + name, 'must be 0 to 3')
        for s in SECTIONS:
            for r in range(self.count(s.key)):
                if s.key == 'building' and r >= self.b('nbuildings') or s.key == 'log' and r >= self.b('nlog'):
                    continue
                if s.key == 'clue' and self.get('clue', r, 'participant') == -1:
                    continue
                if s.key == 'site' and self.get('site', r, 'identity') == 0:
                    continue
                if s.key == 'event' and self.get('event', r, 'participant') == -1:
                    continue
                for f in s.rec.fields:
                    v = f.read(self.recs[s.key][r])
                    path = self.path(s.key, r, f.name)
                    if f.kind == 'text' and 0 not in self.recs[s.key][r][f.off:f.off + f.size]:
                        add('error', path, 'has no end (NUL): the game would read past it')
                    elif f.kind == 'career':
                        try:
                            cases, end = career_decode(v)
                            for k, c in enumerate(cases):
                                why = case_problem(c)
                                if why:
                                    add('error', path, 'case %d: %s' % (k + 1, why))
                            if end >= CAREER_RECORD_END:
                                add('warning', path, 'ends at byte %d: the game adds no more cases' % end)
                            elif end == CAREER_RECORD_END - 1:
                                add('warning', path, 'ends at byte %d: if the next case catches its MasterMind, '
                                    'the game writes the end mark into mm_caught (MasterMinds 0-7 then count as '
                                    'caught), as the original does' % end)
                        except FormatError as x:
                            add('error', path, str(x))
                    elif f.kind == 'int' and f.ref and v not in f.enum:
                        if s.key == 'log' and v == -1:
                            continue
                        if not 0 <= v < self.count(f.ref):
                            add('error', path, '%d is not a %s (0 to %d)' % (v, f.ref, self.count(f.ref) - 1))
                        elif f.ref == 'site' and self.get('site', v, 'identity') == 0:
                            add('warning', path, 'site %d is a free slot' % v)
        for i in range(e):
            k, p = self.get('event', i, 'kind'), self.get('event', i, 'participant')
            if p != -1 and k & 0xA00 and not 0 <= (k & 0xFF) < n:
                add('error', self.path('event', i, 'kind', 'other participant'), '%d is not a participant' % (k & 0xFF))
        for p in range(n):                          # a participant's bit (red herrings: bit 15) is on their site
            s = self.get('participant', p, 'site')
            if 0 <= s < 64 and not self.get('site', s, 'members') & (0x8000 | (1 << p if p < 15 else 0)):
                add('warning', self.path('site', s, 'members'), 'has neither bit %d nor the red herring bit, but '
                    'participant %d (%s) lives there' % (p, p, self.label('participant', p)))
        # (a participant's bit left on other sites is normal: the game leaves such bits behind itself)
        for name in ('mission_set', 'plot', 'world', 'mm_number'):
            hi = {'mission_set': 15, 'plot': 2, 'world': 2, 'mm_number': 25}[name]
            if not 0 <= self.get('career', 0, name) <= hi:
                add('error', 'career.' + name, 'must be 0 to %d' % hi)
        if self.get('career', 0, 'mission_set') == 0 and self.get('career', 0, 'plot') != 0:
            add('error', 'career.plot', 'mission set 0, the first case, has plot 0 only')
        for o in range(self.count('org')):
            if not 0 <= self.get('org', o, 'nationality') <= 24:
                add('error', self.path('org', o, 'nationality'), 'must be 0 to 24: its people\'s names are '
                    'entries 2n to 2n + 15 of the 64 in the name tables')
        if e and not any(self.get('event', k, 'weight') >= 5 for k in range(e)):
            fix = 'event[18].weight' if self.b('crime') == 12 and e > 19 and self.get('event', 18, 'participant') == 4 \
                else 'event'
            add('warning', fix, 'no event has a weight of 5 or more, so FINAL counts the crime as prevented '
                'whatever happens (CRIME12.DTA as shipped; the GOG forum\'s fix gives 6 to the meeting where the '
                'Manufacturer hands the Product to the Mastermind). A new CRIME12.DTA changes new cases only: '
                'this one keeps its copy of the events')
        if e and not self.b('options') & 0x40:
            ready, why, gone, after, counted = self.next_turn()
            if counted and not ready:
                add('warning', 'event', 'GAME hangs at a half-day: it counts an event as ready (one that goes ahead '
                    'without the other side, who hides), and then finds none that can happen (see The plan)')
        return out

    # ---- comparing
    def diff(self, other):
        """[(path, this, other)] for every field that differs; records only one side has, too."""
        out = []
        for s in SECTIONS:
            a, b = self.count(s.key), other.count(s.key)
            for r in range(max(a, b)):
                if r >= a or r >= b:
                    where = '%s[%d]' % (s.key, r)
                    out.append((where, '(none)' if r >= a else self.label(s.key, r),
                                '(none)' if r >= b else other.label(s.key, r)))
                    continue
                for f in s.rec.fields:
                    x, y = f.read(self.recs[s.key][r]), f.read(other.recs[s.key][r])
                    if x != y:
                        out.append((self.path(s.key, r, f.name), self.show(f, x), other.show(f, y)))
        return out

    # ---- JSON
    def to_json(self):
        def rec(key, i):
            d = {}
            for f in SECTION[key].rec.fields:
                v = f.read(self.recs[key][i])
                if f.kind == 'raw':
                    v = v.hex()
                elif f.kind == 'career':
                    try:
                        cases, end = career_decode(v)
                        v = {'cases': [c.as_dict() for c in cases], 'after_end': v[end + 1:].hex()}
                    except FormatError:                 # the game could not read it either: the bytes as they are
                        v = {'raw': v.hex()}
                d[f.name] = v
            return d
        out = {'format': 'Covert Action saved game, release 447.01 (tools/cvsave.py)'}
        for s in SECTIONS:
            out[s.key] = rec(s.key, 0) if s.key in SINGLE else [rec(s.key, i) for i in range(self.count(s.key))]
        return out

    def apply_json(self, obj):
        """Sets every field the JSON names; lists of participants, intel and events may change length."""
        obj = dict(obj)
        obj.pop('format', None)
        unknown = set(obj) - set(SECTION)
        if unknown:
            raise ValueError('no such section: ' + ', '.join(sorted(unknown)))
        lens = {}
        for key in ('participant', 'intel', 'event'):
            if key in obj:
                lens[key] = len(obj[key])
        if 'participant' in lens and 'intel' in lens and lens['participant'] != lens['intel']:
            raise ValueError('participant and intel must have the same number of records')
        want_n = lens.get('participant', lens.get('intel', self.count('participant')))
        want_e = lens.get('event', self.count('event'))
        if not 0 <= want_n <= MAX_PARTICIPANTS or not 1 <= want_e <= MAX_EVENTS:
            raise ValueError('at most %d participants and %d events' % (MAX_PARTICIPANTS, MAX_EVENTS))
        while self.count('participant') < want_n:
            self.add_participant()
        while self.count('participant') > want_n:
            del self.recs['participant'][-1], self.recs['intel'][-1]
        while self.count('event') < want_e:
            self.recs['event'].append(bytearray(EVENT.size))
        while self.count('event') > want_e:
            del self.recs['event'][-1]
        blk = self.recs['block'][0]
        BLOCK.by_name['nparticipants'].write(blk, want_n)
        BLOCK.by_name['nevents'].write(blk, want_e)
        for key, val in obj.items():
            recs = [val] if key in SINGLE else val
            if key in SINGLE and not isinstance(val, dict) or key not in SINGLE and not isinstance(val, list):
                raise ValueError('%s must be %s' % (key, 'an object' if key in SINGLE else 'a list'))
            if len(recs) != self.count(key):
                raise ValueError('%s has %d records, not %d' % (key, self.count(key), len(recs)))
            for i, d in enumerate(recs):
                for name, v in d.items():
                    f = SECTION[key].rec.by_name.get(name)
                    if f is None:
                        raise ValueError('%s has no field %s' % (key, name))
                    if f.readonly:
                        if v != f.read(self.recs[key][i]):
                            raise ValueError('%s.%s is %s' % (key, name, f.readonly))
                        continue
                    if f.kind == 'raw':
                        v = hex_bytes(v)
                    elif f.kind == 'career' and 'raw' in v:
                        v = hex_bytes(v['raw'])
                    elif f.kind == 'career':
                        old = f.read(self.recs[key][i])
                        cases = [CareerCase.from_dict(c) for c in v.get('cases', [])]
                        body = career_encode(cases, old)
                        if 'after_end' in v:
                            tail = hex_bytes(v['after_end'])
                            end = len(b''.join(c.encode() for c in cases))
                            body = body[:end + 1] + (tail + bytes(f.size))[:f.size - end - 1]
                        v = body
                    try:
                        self.set(key, i, name, v)
                    except ValueError as x:
                        raise ValueError('%s: %s' % (self.path(key, i, name), x))


def clock_text(m):
    if m < 0:
        return 'before the start'
    return 'day %d, %02d:%02d' % (m // 1440 + 1, m % 1440 // 60, m % 60)


def _int(t):
    """'12', '-3', '0x1F'; leading zeros are decimal ('007')."""
    neg = t.startswith('-')
    body = t[1:] if neg else t
    v = int(body[2:], 16) if body.startswith('0x') else int(body, 10)
    return -v if neg else v


def parse_number(text_, f=None, part=None):
    """A number as typed: decimal, 0x hex, or one of the field's names."""
    t = text_.strip()
    names = {}
    if part is not None:
        names = {v.lower(): k for k, v in part.choices.items()}
    elif f is not None:
        names = {v.lower(): k for k, v in f.enum.items()}
    m = re.match(r'^(-?\d+|-?0x[0-9a-fA-F]+)\b', t)
    if m:
        return _int(m.group(1))
    if t.lower() in names:
        return names[t.lower()]
    raise ValueError('"%s" is not a number' % t)


def field_table_markdown():
    """Every field, for docs/SAVE_FORMAT.md."""
    out = ['# Covert Action saved games (CV0.SVE .. CV3.SVE)', '',
           'Generated by `python3 tools/cvsave.py --fields`. A save is the shared block from its byte 0x10, '
           'then twelve regions of FINAL.EXE\'s data segment in this order; participants, intel and events '
           'are as long as the block\'s counts say. Offsets are within a record; "file" is where the region '
           'starts in a save with n participants and e events. DS addresses are FINAL.EXE\'s.', '']
    at = '0'
    for s in SECTIONS:
        count = {'nparticipants': 'n', 'nevents': 'e'}.get(s.count, s.count)
        out.append('## %s: `%s`, %s x 0x%X bytes, file +%s%s' % (s.title, s.key, count, s.rec.size, at,
                                                                ', DS:%04X' % s.ds if s.ds else ''))
        out.append('')
        out.append('| Offset | Field | Type | Meaning |')
        out.append('|---|---|---|---|')
        for f in s.rec.fields:
            off = f.off + (BLOCK_IN_FILE if s.key == 'block' else 0)
            typ = {'text': 'char[%d]' % f.size, 'raw': 'byte[%d]' % f.size, 'career': 'byte[%d]' % f.size}.get(
                f.kind, ('s' if f.signed else 'u') + str(8 * f.size))
            extra = []
            if f.ds:
                extra.append('DS:%04X' % f.ds)
            if f.ref:
                extra.append('-> %s' % f.ref)
            if f.enum:
                extra.append(', '.join('%d %s' % kv for kv in sorted(f.enum.items())))
            if f.parts:
                extra.append('; '.join(('%s bit %d' % (p.name, p.shift)) if p.width == 1 else
                                       '%s bits %d-%d' % (p.name, p.shift, p.shift + p.width - 1) for p in f.parts))
            for g in f.bits:
                extra.append('bit %d + k: %s%s k' % (g.shift, g.prefix, g.ref.replace(' {}', '')))
            doc = f.doc + (' (%s)' % '; '.join(extra) if extra else '')
            out.append('| %s0x%03X | `%s` | %s | %s |' % ('block +' if s.key == 'block' else '+', off, f.name,
                                                         typ, doc.replace('|', '\\|')))
        out.append('')
        size = '0x%X' % (s.rec.size * s.count) if isinstance(s.count, int) else '%s x 0x%X' % (count, s.rec.size)
        at = size if at == '0' else at + ' + ' + size
    out.append('A save with 11 participants and 18 events has 11152 bytes; in general '
               '0x3F0 + 0x28E + 0x36 n + 0x2C e + 0x1FA8.')
    return '\n'.join(out) + '\n'


def schema():
    """Everything the web editor (web/) takes from here: the fields, the names, the texts."""
    def part(p):
        return {'name': p.name, 'shift': p.shift, 'width': p.width, 'kind': p.kind, 'ref': p.ref,
                'choices': {str(k): v for k, v in sorted(p.choices.items())}, 'doc': p.doc, 'when': p.when,
                'alias': p.alias}

    def field(f):
        d = {'name': f.name, 'off': f.off, 'kind': f.kind, 'size': f.size, 'signed': f.signed, 'doc': f.doc,
             'ds': f.ds, 'ref': f.ref, 'enum': {str(k): v for k, v in sorted(f.enum.items())},
             'parts': [part(p) for p in f.parts],
             'bits': [{'ref': g.ref, 'count': g.count, 'shift': g.shift, 'prefix': g.prefix,
                       'names': {str(k): v for k, v in sorted(g.names.items())}} for g in f.bits],
             'show': f.show, 'readonly': f.readonly}
        if getattr(f, 'label_of', None):
            d['label_of'] = list(f.label_of)
        return d
    return {
        'source': 'tools/cvsave.py --schema', 'release': '447.01',
        'BLOCK_IN_FILE': BLOCK_IN_FILE, 'MAX_PARTICIPANTS': MAX_PARTICIPANTS, 'MAX_EVENTS': MAX_EVENTS,
        'CAREER_RECORD_END': CAREER_RECORD_END,
        'sections': [{'key': x.key, 'title': x.title, 'ds': x.ds, 'count': x.count, 'size': x.rec.size,
                      'fields': [field(f) for f in x.rec.fields]} for x in SECTIONS],
        'single': sorted(SINGLE),
        'DIFFICULTY': {str(k): v for k, v in DIFFICULTY.items()}, 'MONTHS': MONTHS,
        'LOG_TYPES': {str(k): v for k, v in LOG_TYPES.items()}, 'COLOURING': {str(k): v for k, v in COLOURING.items()},
        'FIRST_NAMES': FIRST_NAMES, 'SURNAMES': SURNAMES, 'MASTERMINDS': [list(m) for m in MASTERMINDS],
        'ACTIVITY_WORDS': ACTIVITY_WORDS, 'ACTIVITY_KINDS': {str(k): v for k, v in ACTIVITY_KINDS.items()},
        'PRESENCE': {str(k): v for k, v in PRESENCE.items()},
        'OVERVIEW': [list(o) for o in OVERVIEW], 'SUMMARY': SUMMARY, 'NODE_HELP': NODE_HELP,
    }


def schema_js():
    """web/format.js: the schema as a script both a page and Node can load."""
    return ('// Generated by `python3 tools/cvsave.py --schema > web/format.js`: the fields of a saved game and\n'
            '// the names the game uses. Change tools/cvsave.py and generate it again, not this file.\n'
            'var CVFORMAT = ' + json.dumps(schema(), indent=1, sort_keys=False) + ';\n'
            "if (typeof module === 'object') module.exports = CVFORMAT;\n")


# ------------------------------------------------------------------ command line (no window)

def main_cli(argv):
    if argv[0] == '--fields':
        sys.stdout.write(field_table_markdown())
        return 0
    if argv[0] == '--schema':
        sys.stdout.write(schema_js())
        return 0
    if argv[0] == '--check' and len(argv) == 2:
        probs = Save.load(argv[1]).check()
        for p in probs:
            print(p)
        print('%d problem%s' % (len(probs), '' if len(probs) == 1 else 's'))
        return 1 if any(p.level == 'error' for p in probs) else 0
    if argv[0] == '--json' and len(argv) == 2:
        json.dump(Save.load(argv[1]).to_json(), sys.stdout, indent=1)
        print()
        return 0
    if argv[0] == '--diff' and len(argv) == 3:
        for path, a, b in Save.load(argv[1]).diff(Save.load(argv[2])):
            print('%-36s %-24s %s' % (path, a, b))
        return 0
    sys.stderr.write(__doc__)
    return 2


def main(argv):
    if argv and argv[0].startswith('--'):
        try:
            return main_cli(argv)
        except BrokenPipeError:
            return 0
        except (OSError, FormatError, ValueError) as e:
            sys.stderr.write('cvsave: %s\n' % e)
            return 1
    try:
        import tkinter  # noqa: F401
    except ImportError:
        sys.stderr.write('cvsave: the editor window needs Tk (Debian/Ubuntu: sudo apt install python3-tk)\n')
        return 1
    return run_window(argv[0] if argv else None)


# ------------------------------------------------------------------ the window

OVERVIEW = [
    ('Code name', 'career.code_name'),
    ('Playing as Maxine', 'block.options.woman'),
    ('Rank (00...)', 'career.rank'),
    ('Career points', 'career.points'),
    ('Cases played', 'career.cases'),
    ('Difficulty', '*difficulty'),
    ('Combat', 'block.skills.combat'),
    ('Driving', 'block.skills.driving'),
    ('Cryptography', 'block.skills.cryptography'),
    ('Electronics', 'block.skills.electronics'),
    ('Where Max is', 'block.city'),
    ('Case clock', 'block.clock'),
    ("Enemy plan's phase", 'block.phase'),
    ('Mission set', 'career.mission_set'),
    ("The set's plot", 'career.plot'),
    ('Heat', 'block.heat'),
    ('MasterMinds caught', 'career.mm_caught'),
    ('Saved between cases', 'block.options.saved between cases'),
]

SUMMARY = {
    'participant': ['role', 'site', 'known', 'rank'],
    'event': ['participant', 'text', 'kind', 'phase'],
    'city': ['name', 'country', 'orgs'],
    'org': ['short_name', 'name', 'flags'],
    'site': ['org', 'city', 'identity', 'known', 'alert'],
    'building': ['org', 'city', 'flags', 'bugs'],
    'clue': ['participant', 'source_org', 'source_city', 'subject', 'activity'],
    'log': ['time', 'type', 'arg', 'site'],
    'item': ['name', 'holder'],
}

NODE_HELP = {
    'overview': 'The values most often changed. Each row edits the field shown below it when selected; '
                'Difficulty sets both difficulty fields.',
    'block': "COVERT.EXE's shared block from its byte 0x10: the case's state words, the counts, and the last "
             "intercepted message.",
    'career': "The agent's career and the mission set being played (FINAL's DS:7DF2, 0x28E bytes).",
    'career_record': 'The Career of Max, one row per case. Add, edit or remove cases with the buttons below; the '
                     'dates follow from the order (case n is month n mod 12 of 1990 + n / 12).',
    'participant': 'The people of the plot, red herrings last. Each participant shows its intel too (DS:AD6C). '
                   'Add or Remove participant (Edit menu) works at the end of the list.',
    'event': 'The plan: what each participant does, in order. The last event is the end marker. Add or Remove '
             'event (Edit menu) works just before the end marker.',
    'city': 'The 16 cities of the world (WORLDn.DTA), with what the case set up in them.',
    'org': 'The 16 organisations (WORLDn.DTA): 0 local contact, 1 CIA, 2 MI6, 3 Mossad, then the others.',
    'site': 'The people the CIA can watch: one per organisation and city in use. Site 0 is the MasterMind\'s.',
    'building': 'The buildings Max can visit or knows of; block.nbuildings of them are in use. Owner known: the '
                'city menu names it, otherwise it shows "unknown building". The city map view lists what each '
                'city menu offers.',
    'timeline': "The case as FINAL's debrief tells it (its chronology, 1100:1DA2), if the case ended now: "
                'every entry of the activity log in FINAL\'s words, the messages from TEXT.DTA between quotes. '
                'The debrief reveals everyone but the MasterMind first, and follows the items from nobody; its '
                'screen also cuts lines too wide for it. "Seen": the CIA saw it during the case (read: decoded). '
                'The words come from the player\'s FINAL.EXE and TEXT.DTA (File > Game folder...). Enter or a '
                'double click opens the log entry.',
    'clues_read': 'Every clue the CIA has, as GAME shows a new one (10F7:5035, 10F7:570D): who found it, the '
                  'text from CLUES.TXT, and the method, from the first character of its entry (a clue found in '
                  "another organisation's building has the method of Max's photo or wiretap there, which the save "
                  'does not keep). The words come from the player\'s GAME.EXE and CLUES.TXT (File > Game '
                  'folder...). Enter or a double click opens the clue.',
    'plan': 'The plan, participant by participant, as GAME runs it (10F7:8755, 10F7:92B9). Twice a day GAME '
            "checks every event that has not happened: one can happen only after the same participant's earlier "
            "events, and a message or meeting only together with the other side's event of the same step, never "
            'while either side is in jail. A message or meeting that comes due also brings its people out of '
            'hiding; nothing else does, so someone who hides before a solo event stays hidden for good. Then the '
            'enemy may act (chance (difficulty + 4) in 10; always while the activity log has under 6 entries or '
            'nothing can happen): first a free participant of the plot chosen at random may go into hiding, if '
            'they have nothing left to do, or anyone free if nothing can happen (from 9 log entries; never a red '
            'herring); then one event that can happen does, and the items move with it. When nothing can happen '
            'and nobody in the plot is free, the case ends. Hidden people are not seen watching a building and '
            'not found in a break-in. "If arrested now": the events that could then never happen (jailbreaks '
            'aside). Enter or a double click opens the record.',
    'places': 'What the "Do you go to ..." menu of each city offers Max besides the airport and his hotel: the '
              'buildings on his map, named when he knows whose they are and otherwise "unknown building", then '
              'the addresses clues gave him (a street and a number: he does not know whose building it is). '
              'Beside each, whose it really is, its building record and how Max knows of it. Enter or a double '
              'click opens the building or the clue.',
    'clue': 'Clues the sources found; a clue about participant -1 is a free slot.',
    'log': 'The activity log the Data Section shows; block.nlog entries are in use.',
    'item': 'The things the plot needs, and who has them.',
    'activity': 'How much activity was reported per city and per organisation.',
}


def run_window(path):
    import tkinter as tk
    root = tk.Tk()
    Editor(root, path)
    root.mainloop()
    return 0


def _leading_number(t):
    m = re.match(r'^\s*(-?0x[0-9a-fA-F]+|-?\d+)', t)
    return _int(m.group(1)) if m else None


class Editor:
    """The window: sections and records on the left, the selected record's fields on the right."""

    def __init__(self, root, path=None):
        import tkinter as tk
        from tkinter import ttk, filedialog, messagebox
        self.tk, self.ttk, self.filedialog, self.messagebox = tk, ttk, filedialog, messagebox
        self.root = root
        self.save = self.path = self.disk = self.saved = None
        self.undos, self.redos = [], []
        self.node, self.mode, self.message = 'overview', None, ''
        self._building = False
        self.game_dir, self.files = None, GameFiles()
        self._build()
        if path:
            self.open_file(path)
        else:
            self.refresh()

    # ---- layout
    def _build(self):
        tk, ttk, r = self.tk, self.ttk, self.root
        r.title('Covert Action save editor')
        r.geometry('1180x760')
        r.minsize(760, 480)
        r.option_add('*tearOff', False)
        st = ttk.Style(r)
        if 'clam' in st.theme_names():
            st.theme_use('clam')
        st.configure('Treeview', rowheight=22)
        bar = tk.Menu(r)
        r.config(menu=bar)

        def menu(label, items):
            m = tk.Menu(bar)
            bar.add_cascade(label=label, menu=m, underline=0)
            for it in items:
                if it is None:
                    m.add_separator()
                else:
                    m.add_command(label=it[0], command=it[1], accelerator=it[2] if len(it) > 2 else '')
        menu('File', [('Open...', self.cmd_open, 'Ctrl+O'), ('Save', self.cmd_save, 'Ctrl+S'),
                      ('Save As...', self.cmd_save_as, 'Ctrl+Shift+S'), ('Revert to the file', self.cmd_revert),
                      None, ('Export JSON...', self.cmd_export), ('Import JSON...', self.cmd_import), None,
                      ('Game folder...', self.cmd_game_folder), None, ('Quit', self.cmd_quit, 'Ctrl+Q')])
        menu('Edit', [('Undo', self.cmd_undo, 'Ctrl+Z'), ('Redo', self.cmd_redo, 'Ctrl+Y'), None,
                      ('Edit field...', self.cmd_edit, 'Enter'),
                      ('Go to the record it names', self.cmd_goto, 'Ctrl+G'),
                      ('What refers to this record...', self.cmd_refs), None,
                      ('Add participant', lambda: self.structural('add_participant', 'added a participant')),
                      ('Remove last participant',
                       lambda: self.structural('remove_participant', 'removed the last participant')),
                      ('Add event', lambda: self.structural('add_event', 'added an event')),
                      ('Remove last event', lambda: self.structural('remove_event', 'removed the last event'))])
        menu('Tools', [('Check', self.cmd_check, 'F5'), ('Compare with another save...', self.cmd_compare, 'Ctrl+D')])
        menu('Help', [('About', self.cmd_about)])

        self.status = ttk.Label(r, anchor='w', padding=(8, 3))
        self.status.pack(side='bottom', fill='x')
        outer = ttk.Panedwindow(r, orient='horizontal')
        outer.pack(fill='both', expand=True)
        left = ttk.Frame(outer)
        self.tree = ttk.Treeview(left, show='tree', selectmode='browse')
        sb = ttk.Scrollbar(left, orient='vertical', command=self.tree.yview)
        self.tree.configure(yscrollcommand=sb.set)
        sb.pack(side='right', fill='y')
        self.tree.pack(side='left', fill='both', expand=True)
        outer.add(left, weight=1)
        right = ttk.Panedwindow(outer, orient='vertical')
        outer.add(right, weight=3)
        top = ttk.Frame(right)
        self.buttons = ttk.Frame(top, padding=(0, 4))
        self.buttons.pack(side='bottom', fill='x')
        ys = ttk.Scrollbar(top, orient='vertical')
        ys.pack(side='right', fill='y')
        self.table = ttk.Treeview(top, show='headings', selectmode='extended', yscrollcommand=ys.set)
        ys.configure(command=self.table.yview)
        self.table.pack(side='left', fill='both', expand=True)
        self.table.tag_configure('dim', foreground='#888888')
        self.table.tag_configure('partial', foreground='#1f5fa8')
        self.table.tag_configure('head', background='#ecece6')
        self.table.tag_configure('soft', foreground='#666666')
        self.table.tag_configure('never', foreground='#a33a2a')
        right.add(top, weight=4)
        self.help = tk.Text(right, height=7, wrap='word', relief='flat', padx=10, pady=8,
                            background=st.lookup('TFrame', 'background') or '#eeeeee')
        right.add(self.help, weight=1)

        self.tree.bind('<<TreeviewSelect>>', lambda e: self.on_node())
        self.table.bind('<<TreeviewSelect>>', lambda e: self.on_row())
        self.table.bind('<Double-1>', self.on_double)
        self.table.bind('<Return>', lambda e: self.cmd_edit())
        self.table.bind('<Button-3>', self.on_context)
        for seq, fn in (('<Control-o>', self.cmd_open), ('<Control-s>', self.cmd_save),
                        ('<Control-S>', self.cmd_save_as), ('<Control-z>', self.cmd_undo),
                        ('<Control-y>', self.cmd_redo), ('<Control-Z>', self.cmd_redo),
                        ('<F5>', self.cmd_check), ('<Control-d>', self.cmd_compare),
                        ('<Control-g>', self.cmd_goto), ('<Control-q>', self.cmd_quit)):
            r.bind(seq, lambda e, fn=fn: fn())
        r.protocol('WM_DELETE_WINDOW', self.cmd_quit)

    # ---- state
    def dirty(self):
        return self.save is not None and self.save.to_bytes() != self.saved

    def refresh(self, row=None):
        self.build_tree()
        self.show_node(row)
        self.refresh_status()

    def refresh_status(self):
        if not self.save:
            self.status.configure(text='No saved game open: File > Open... (Ctrl+O)')
            self.root.title('Covert Action save editor')
            return
        s = self.save
        self.status.configure(text='%s    %d bytes    %d participants, %d events%s%s' % (
            self.path or 'untitled', len(s.to_bytes()), s.count('participant'), s.count('event'),
            '    modified' if self.dirty() else '', '    ' + self.message if self.message else ''))
        self.root.title('%s%s - Covert Action save editor' % (os.path.basename(self.path or 'untitled'),
                                                               ' *' if self.dirty() else ''))

    def change(self, fn, what, row=None):
        """Applies fn to a copy, so a refused change leaves nothing half done."""
        if not self.save:
            return False
        new = self.save.copy()
        try:
            fn(new)
        except (ValueError, FormatError) as e:
            self.messagebox.showerror('Not changed', str(e), parent=self.root)
            return False
        if new.to_bytes() == self.save.to_bytes():
            self.message = 'nothing changed'
            self.refresh_status()
            return False
        self.undos.append(self.save.to_bytes())
        del self.undos[:-200]
        self.redos = []
        self.save, self.message = new, what
        self.refresh(row if row is not None else self.current_row())
        return True

    def structural(self, method, what):
        if self.save:
            self.change(lambda s: getattr(s, method)(), what)

    # ---- the tree
    def build_tree(self):
        t, s = self.tree, self.save
        self._building = True
        opened = set()
        for top_ in t.get_children():
            if t.item(top_, 'open'):
                opened.add(top_)
        t.delete(*t.get_children())
        if s:
            t.insert('', 'end', 'overview', text='Overview')
            t.insert('', 'end', 'places', text='City menus: the places Max knows')
            t.insert('', 'end', 'plan', text='The plan: who depends on whom')
            t.insert('', 'end', 'timeline', text="Timeline: the debrief's chronology")
            t.insert('', 'end', 'clues_read', text='Clues as the CIA reads them')
            t.insert('', 'end', 'rec:block:0', text='Case state')
            t.insert('', 'end', 'rec:career:0', text='Career', open=True)
            cases = self.cases()
            t.insert('rec:career:0', 'end', 'career_record',
                     text='Career record (%s)' % ('unreadable' if cases is None else
                                                   '%d case%s' % (len(cases), '' if len(cases) == 1 else 's')))
            used = {'building': s.b('nbuildings'), 'log': s.b('nlog'),
                    'clue': sum(s.get('clue', i, 'participant') != -1 for i in range(s.count('clue'))),
                    'site': sum(s.get('site', i, 'identity') != 0 for i in range(s.count('site')))}
            for key in ('participant', 'event', 'city', 'org', 'site', 'building', 'clue', 'log', 'item'):
                n = s.count(key)
                label = '%s (%d)' % (SECTION[key].title, n) if key not in used else \
                    '%s (%d of %d in use)' % (SECTION[key].title, used[key], n)
                node = 'sec:' + key
                t.insert('', 'end', node, text=label, open=node in opened)
                for i in range(n):
                    t.insert(node, 'end', 'rec:%s:%d' % (key, i), text='%d  %s' % (i, s.label(key, i)))
            t.insert('', 'end', 'rec:activity:0', text='Activity reports')
            if not t.exists(self.node or ''):
                self.node = 'overview'
            parent = t.parent(self.node)
            if parent:
                t.item(parent, open=True)
            t.selection_set(self.node)
            t.see(self.node)
        self._building = False

    def on_node(self):
        if self._building:
            return
        sel = self.tree.selection()
        if sel and sel[0] != self.node:
            self.node = sel[0]
            self.show_node()

    def cases(self):
        try:
            return career_decode(self.save.get('career', 0, 'record'))[0]
        except FormatError:
            return None

    # ---- the table
    def set_columns(self, cols):
        t = self.table
        t.delete(*t.get_children())
        ids = [c[0] for c in cols]
        t.configure(columns=ids, displaycolumns=ids)
        for cid, head, width, stretch in cols:
            t.heading(cid, text=head, anchor='w')
            t.column(cid, width=width, minwidth=40, stretch=stretch, anchor='w')

    def show_node(self, row=None):
        for w in self.buttons.winfo_children():
            w.destroy()
        if not self.save:
            self.mode = None
            self.set_columns([('info', '', 600, True)])
            self.table.insert('', 'end', values=('Open a saved game (CV0.SVE .. CV3.SVE) with File > Open...',))
            self.set_help('')
            return
        n = self.node
        if n == 'overview':
            self.show_overview()
        elif n == 'places':
            self.show_places()
        elif n == 'plan':
            self.show_plan()
        elif n == 'timeline':
            self.show_words('timeline')
        elif n == 'clues_read':
            self.show_words('clues')
        elif n == 'career_record':
            self.show_career()
        elif n.startswith('sec:'):
            self.show_list(n[4:])
        else:
            _, key, i = n.split(':')
            self.show_record(key, int(i))
        if row and self.table.exists(row):
            self.table.selection_set(row)
            self.table.focus(row)
            self.table.see(row)
        else:
            kids = self.table.get_children()
            if kids:
                self.table.focus(kids[0])
        self.on_row()

    def show_overview(self):
        self.mode = 'fields'
        s = self.save
        self.set_columns([('field', 'Field', 190, False), ('value', 'Value', 230, False), ('meaning', 'Meaning', 420, True)])
        for k, (label, path) in enumerate(OVERVIEW):
            if path == '*difficulty':
                d, g = s.b('difficulty'), s.b('game_difficulty')
                val = str(d) if d == g else '%d / %d' % (d, g)
                mean = DIFFICULTY.get(d, '?') if d == g else 'FINAL: %s, GAME: %s' % (
                    DIFFICULTY.get(d, d), DIFFICULTY.get(g, g))
            else:
                key, i, f, part = s.parse_path(path)
                v = s.get_path(path)
                if part:
                    p = s.find_part(f, part)
                    val, mean = (('yes' if v else 'no'), '') if p.kind == 'bool' else (str(v), '')
                else:
                    val, mean = s.show(f, v), s.meaning(f, v, key, i)
            self.table.insert('', 'end', iid='ov:%d' % k, values=(label, val, mean))

    def show_places(self):
        self.mode = 'places'
        self.set_columns([('city', 'City', 110, False), ('shows', 'The menu shows', 190, False),
                          ('whose', 'Whose building it is', 160, False), ('record', 'Building record', 210, False),
                          ('how', 'How Max knows of it', 300, True)])
        self.place_targets = {}
        for k, row in enumerate(self.save.place_rows()):
            self.place_targets['place:%d' % k] = row[5]
            partial = row[1] == 'unknown building' or row[5].startswith('clue')
            self.table.insert('', 'end', iid='place:%d' % k, values=row[:5], tags=('partial',) if partial else ())

    def show_plan(self):
        self.mode = 'plan'
        self.set_columns([('who', 'Who', 130, False), ('what', 'What', 250, False), ('items', 'Items', 170, False),
                          ('state', 'State', 110, False), ('outlook', 'Outlook', 360, True)])
        self.plan_targets, self.plan_view = {}, {}
        who = ''
        for k, row in enumerate(self.save.plan_rows()):
            self.plan_targets['plan:%d' % k] = row[6]
            who = row[1] if row[0] == 'participant' else who if row[0] in ('event', 'ifarrested') else ''
            self.plan_view['plan:%d' % k] = (row[0], who) + tuple(row[2:])
            tags = ('head',) if row[0] in ('turn', 'crime', 'participant', 'items', 'item', 'herrings') else \
                ('soft',) if row[0] == 'ifarrested' else ('never',) if row[5].startswith('never') else ()
            self.table.insert('', 'end', iid='plan:%d' % k, values=row[1:6], tags=tags)

    def show_words(self, which):
        """The timeline or the clues, in the game's words from the player's files."""
        self.mode, self.word_targets = 'words', {}
        if which == 'timeline':
            self.set_columns([('n', '#', 50, False), ('date', 'Date', 70, False),
                              ('text', 'What the debrief says', 760, True), ('seen', 'Seen', 60, False)])
            lack = self.files.missing('FINAL.EXE', 'TEXT.DTA')
            rows = [] if lack else [(('' if r[0] is None else r[0]),) + tuple(r[1:4]) + (r[4],)
                                   for r in self.save.timeline(self.files)]
        else:
            self.set_columns([('n', 'Clue', 50, False), ('who', 'About', 150, False), ('what', 'Gives', 90, False),
                              ('src', 'Source', 140, False), ('text', 'Text', 520, True),
                              ('how', 'Method', 150, False)])
            lack = self.files.missing('GAME.EXE', 'CLUES.TXT')
            rows = [] if lack else [tuple(r[:6]) + (r[6],) for r in self.save.clue_rows(self.files)]
        if lack:
            self.table.insert('', 'end', iid='words:none', values=('', '', 'This view %s from the game folder (File > '
                                                                  'Game folder...; the save\'s folder at first).' % lack))
            return
        self.word_view = {}
        heads = [c[1] for c in (('', '#'), ('', 'Date'), ('', 'Text'), ('', 'Seen'))] if which == 'timeline' else \
            ['Clue', 'About', 'Gives', 'Source', 'Text', 'Method']
        for k, row in enumerate(rows):
            self.word_targets['words:%d' % k] = row[-1]
            self.word_view['words:%d' % k] = '\n'.join('%s: %s' % (h, v) for h, v in zip(heads, row[:-1]) if v != '')
            self.table.insert('', 'end', iid='words:%d' % k, values=row[:-1],
                              tags=('head',) if which == 'timeline' and row[0] != '' else ())

    def show_record(self, key, i):
        self.mode = 'fields'
        s = self.save
        self.set_columns([('field', 'Field', 190, False), ('value', 'Value', 230, False),
                          ('meaning', 'Meaning', 420, True)])
        if key == 'org':
            self.ttk.Button(self.buttons, text='Cities where it is known',
                            command=lambda: self.org_cities(i)).pack(side='left', padx=(0, 6))
        for k, idx in [(key, i)] + ([('intel', i)] if key == 'participant' else []):
            for f in SECTION[k].rec.fields:
                v = f.read(s.recs[k][idx])
                tags = ('dim',) if f.name.startswith('unused') or f.readonly else ()
                self.table.insert('', 'end', iid=s.path(k, idx, f.name), tags=tags,
                                  values=(f.name if k == key else 'intel.' + f.name, s.show(f, v),
                                          s.meaning(f, v, k, idx)))

    def show_list(self, key):
        self.mode = 'list'
        s = self.save
        names = SUMMARY[key]
        self.set_columns([('#', '#', 50, False)] + [(nm, nm, 200, nm == names[-1]) for nm in names])
        rec = SECTION[key].rec
        for i in range(s.count(key)):
            vals = [i]
            for nm in names:
                f = rec.by_name[nm]
                v = f.read(s.recs[key][i])
                m = s.meaning(f, v, key, i)
                vals.append('%s  %s' % (s.show(f, v), m) if m and f.kind == 'int' else s.show(f, v))
            spare = s.label(key, i) in ('spare', 'free', 'end marker')
            self.table.insert('', 'end', iid='rec:%s:%d' % (key, i), values=vals, tags=('dim',) if spare else ())

    def show_career(self):
        self.mode = 'career'
        ttk = self.ttk
        self.set_columns([('n', '#', 40, False), ('date', 'Date', 130, False), ('set', 'Mission set', 90, False),
                          ('plot', 'Plot', 50, False), ('arrests', 'Arrests', 70, False),
                          ('crime', 'The crime', 110, False), ('mm', 'MasterMind', 110, False),
                          ('ep', 'EP', 80, True)])
        cases = self.cases()
        if cases is None:
            self.table.insert('', 'end', values=('', 'unreadable: edit career.record as bytes (Career)', '', '', '',
                                                 '', '', ''))
            return
        for k, c in enumerate(cases):
            self.table.insert('', 'end', iid='case:%d' % k, values=(
                k + 1, '%s %d' % (MONTHS[k % 12], 1990 + k // 12), c.mission_set, c.plot, c.arrests,
                'happened' if c.crime_happened else 'prevented', c.mastermind if c.caught else '', c.ep))
        for label, fn in (('Add case', self.add_case), ('Edit case...', self.edit_case),
                          ('Remove case', self.remove_case), ('Move up', lambda: self.move_case(-1)),
                          ('Move down', lambda: self.move_case(1))):
            ttk.Button(self.buttons, text=label, command=fn).pack(side='left', padx=(0, 6))

    def current_row(self):
        f = self.table.focus()
        if f and self.table.exists(f):
            return f
        sel = self.table.selection()
        return sel[0] if sel else None

    def row_path(self, row=None):
        """The field path of a table row (overview rows map to their field)."""
        row = row or self.current_row()
        if not row or self.mode != 'fields':
            return None
        if row.startswith('ov:'):
            return OVERVIEW[int(row[3:])][1]
        return row

    def set_help(self, s):
        self.help.configure(state='normal')
        self.help.delete('1.0', 'end')
        self.help.insert('end', s)
        self.help.configure(state='disabled')

    def on_row(self):
        if not self.save:
            return
        path = self.row_path()
        node = self.node
        key = node.split(':')[1] if node.startswith(('rec:', 'sec:')) else node
        if not path and self.mode == 'words' and self.current_row() in getattr(self, 'word_view', {}):
            self.set_help(self.word_view[self.current_row()] + '\n\n' + NODE_HELP[node])
            return
        if not path and self.mode == 'plan' and self.current_row() in self.plan_view:
            row = self.plan_view[self.current_row()]
            self.set_help('\n'.join('%s: %s' % (h, v) for h, v in zip(('Who', 'What', 'Items', 'State', 'Outlook'),
                                                                       row[1:6]) if v) + '\n\n' + NODE_HELP['plan'])
            return
        if not path:
            self.set_help(NODE_HELP.get(key, ''))
            return
        if path == '*difficulty':
            self.set_help('Difficulty: block.difficulty (what FINAL, the Load list and the debrief use) and '
                          'block.game_difficulty (what GAME carries on with). Editing it sets both.')
            return
        s = self.save
        key, i, f, part = s.parse_path(path)
        typ = {'text': 'text, %d bytes with its end' % f.size, 'raw': '%d bytes' % f.size,
               'career': '%d bytes' % f.size}.get(f.kind, ('s' if f.signed else 'u') + str(8 * f.size))
        where = 'file +0x%04X' % s.file_offset(key, i, f)
        ds = f.ds if f.ds else (SECTION[key].ds + i * SECTION[key].rec.size + f.off if SECTION[key].ds else None)
        lines = ['%s    (%s, %s%s)' % (path, typ, where, ', FINAL DS:%04X' % ds if ds else ''), '']
        if part:
            p = s.find_part(f, part)
            lines.append('Part of %s: %s%s' % (f.name, p.name, ' - ' + p.doc if p.doc else ''))
        lines.append(f.doc)
        if f.ref:
            lines.append('Names a record of %s: Ctrl+G or right-click goes there.' % SECTION[f.ref].title)
        if f.readonly:
            lines.append('Read only: %s.' % f.readonly)
        elif f.kind == 'career':
            lines.append('Open "Career record" in the tree to edit it case by case.')
        else:
            lines.append('Enter or a double-click edits it.')
        self.set_help('\n'.join(lines))

    def on_double(self, e):
        row = self.table.identify_row(e.y)
        if row:
            self.table.focus(row)
            self.cmd_edit()

    def on_context(self, e):
        row = self.table.identify_row(e.y)
        if not row:
            return
        self.table.selection_set(row)
        self.table.focus(row)
        m = self.tk.Menu(self.root)
        m.add_command(label='Edit...', command=self.cmd_edit)
        if self.mode == 'fields':
            m.add_command(label='Go to the record it names', command=self.cmd_goto)
            m.add_command(label='Copy the field path', command=lambda: self.copy(self.row_path(row)))
        m.tk_popup(e.x_root, e.y_root)

    def copy(self, s):
        self.root.clipboard_clear()
        self.root.clipboard_append(s or '')

    def navigate(self, path):
        m = re.match(r'^([a-z]+)(?:\[(\d+)\])?', path)
        if not m or not self.save:
            return
        key, i = m.group(1), int(m.group(2) or 0)
        node = 'rec:%s:%d' % ('participant' if key == 'intel' else key, i)
        if key in SINGLE:
            node = 'rec:%s:0' % key
        elif m.group(2) is None:
            node = 'sec:' + key
        if not self.tree.exists(node):
            return
        self.node = node
        self.refresh(re.sub(r'(\.[^.\[\]]+(?:\[\d+\])?)\..*$', r'\1', path))

    # ---- editing
    def cmd_edit(self):
        if not self.save:
            return
        row = self.current_row()
        if not row:
            return
        if self.mode == 'list':
            self.node = row
            self.refresh()
            return
        if self.mode == 'places':
            self.navigate(self.place_targets[row])
            return
        if self.mode == 'plan':
            self.navigate(self.plan_targets[row])
            return
        if self.mode == 'words':
            if row in self.word_targets:
                self.navigate(self.word_targets[row])
            return
        if self.mode == 'career':
            self.edit_case()
            return
        path = self.row_path(row)
        if path == '*difficulty':
            d = ChoiceDialog(self, 'Difficulty', 'Sets block.difficulty and block.game_difficulty.',
                             ['%d  %s' % kv for kv in sorted(DIFFICULTY.items())], self.save.b('difficulty'))
            if d.result is not None:
                self.change(lambda s: (s.set_path('block.difficulty', d.result),
                                       s.set_path('block.game_difficulty', d.result)),
                            'difficulty = %s' % DIFFICULTY[d.result], row)
            return
        key, i, f, part = self.save.parse_path(path)
        if f.kind == 'career':
            self.node = 'career_record'
            self.refresh()
            return
        if f.readonly:
            self.messagebox.showinfo('Read only', '%s is %s.' % (f.name, f.readonly), parent=self.root)
            return
        d = FieldDialog(self, path)
        if d.result is not None:
            self.change(lambda s: s.set_path(path, d.result), '%s = %s' % (path, d.shown), row)

    def cmd_goto(self):
        path = self.row_path()
        if not path or path.startswith('*') or not self.save:
            return
        key, i, f, part = self.save.parse_path(path)
        v = self.save.get_path(path)
        ref = f.ref
        if f.kind == 'int' and not part and not ref:
            for p in f.parts:
                if p.ref:
                    ref, v = p.ref, p.get(v)
        if part:
            p = self.save.find_part(f, part)
            ref = p.ref
        if not ref or not 0 <= v < self.save.count(ref):
            self.message = 'that value names no record'
            self.refresh_status()
            return
        self.navigate('%s[%d]' % (ref, v))

    def org_cities(self, o):
        rows = self.save.place_rows(o)
        ResultWindow(self, 'Where Max knows of %s: %d place%s' % (self.save.label('org', o), len(rows),
                                                                 '' if len(rows) == 1 else 's'),
                     [('city', 'City', 120), ('shows', 'The menu shows', 200), ('record', 'Building record', 180),
                      ('how', 'How Max knows of it', 300)], [(r[0], r[1], r[3], r[4], r[5]) for r in rows],
                     lambda row: self.navigate(row[4]),
                     empty='Max knows of no building of %s.' % self.save.label('org', o))

    def cmd_refs(self):
        if not self.save or not self.node.startswith('rec:'):
            return
        _, key, i = self.node.split(':')
        refs = self.save.references(key, int(i))
        ResultWindow(self, 'What refers to %s %s' % (key, i), [('path', 'Field', 320)],
                     [(p,) for p in refs], lambda row: self.navigate(row[0]),
                     empty='Nothing refers to it.')

    # ---- career cases
    def selected_case(self):
        row = self.current_row()
        return int(row[5:]) if row and row.startswith('case:') else None

    def set_cases(self, cases, what, row=None):
        self.change(lambda s: s.set('career', 0, 'record', cases), what, row)

    def add_case(self):
        cases = self.cases()
        last = cases[-1] if cases else CareerCase()
        d = CaseDialog(self, CareerCase(last.mission_set, last.plot, 0, 0, 0), len(cases))
        if d.result:
            self.set_cases(cases + [d.result], 'added case %d' % (len(cases) + 1), 'case:%d' % len(cases))

    def edit_case(self):
        k = self.selected_case()
        cases = self.cases()
        if k is None or cases is None:
            return
        d = CaseDialog(self, cases[k], k)
        if d.result:
            cases[k] = d.result
            self.set_cases(cases, 'changed case %d' % (k + 1), 'case:%d' % k)

    def remove_case(self):
        k = self.selected_case()
        cases = self.cases()
        if k is None or cases is None:
            return
        del cases[k]
        self.set_cases(cases, 'removed case %d' % (k + 1), 'case:%d' % max(0, k - 1))

    def move_case(self, d):
        k = self.selected_case()
        cases = self.cases()
        if k is None or cases is None or not 0 <= k + d < len(cases):
            return
        cases[k], cases[k + d] = cases[k + d], cases[k]
        self.set_cases(cases, 'moved case %d' % (k + 1), 'case:%d' % (k + d))

    # ---- files
    def ask_unsaved(self):
        """True if it is fine to drop the current state."""
        if not self.dirty():
            return True
        r = self.messagebox.askyesnocancel('Unsaved changes', 'Save the changes to %s first?' %
                                           os.path.basename(self.path or 'the file'), parent=self.root)
        if r is None:
            return False
        return self.cmd_save() if r else True

    def open_file(self, path):
        try:
            with open(path, 'rb') as fh:
                data = fh.read()
            s = Save(data)
        except (OSError, FormatError) as e:
            self.messagebox.showerror('Cannot open', '%s:\n%s' % (path, e), parent=self.root)
            return False
        self.save, self.path, self.disk, self.saved = s, path, data, data
        self.undos, self.redos = [], []
        if not self.game_dir:
            self.files = GameFiles.from_folder(os.path.dirname(os.path.abspath(path)))
        self.node, self.message = 'overview', 'opened'
        self.refresh()
        return True

    def cmd_game_folder(self):
        """Where the game's own words come from (FINAL.EXE, GAME.EXE, TEXT.DTA, CLUES.TXT): the save's folder
        unless chosen here."""
        p = self.filedialog.askdirectory(parent=self.root, title='The game folder (FINAL.EXE, TEXT.DTA, ...)',
                                         initialdir=self.game_dir or (os.path.dirname(self.path) if self.path else None))
        if p:
            self.game_dir, self.files = p, GameFiles.from_folder(p)
            lack = self.files.missing(*GameFiles.NAMES)
            self.message = 'game folder %s%s' % (p, ': ' + lack if lack else '')
            self.refresh()

    def cmd_open(self):
        if not self.ask_unsaved():
            return
        p = self.filedialog.askopenfilename(parent=self.root, title='Open a saved game',
                                            filetypes=[('Covert Action saves', '*.SVE *.sve'), ('All files', '*')])
        if p:
            self.open_file(p)

    def write_file(self, path):
        data = self.save.to_bytes()
        errors = [p for p in self.save.check() if p.level == 'error']
        if errors and not self.messagebox.askyesno(
                'Problems', 'Check finds %d error%s, for example\n\n%s\n\nThe game may not survive them. Save '
                'anyway?' % (len(errors), '' if len(errors) == 1 else 's', errors[0]), parent=self.root):
            return False
        note = ''
        try:
            if os.path.exists(path):
                with open(path, 'rb') as fh:
                    cur = fh.read()
                if path == self.path and cur not in (self.disk, data) and not self.messagebox.askyesno(
                        'The file changed', '%s changed since it was opened (did the game save over it?). '
                        'Overwrite it?' % os.path.basename(path), parent=self.root):
                    return False
                bak = path + '.bak'
                if cur != data and not os.path.exists(bak):
                    with open(bak, 'wb') as fh:
                        fh.write(cur)
                    note = '; the old file is in ' + os.path.basename(bak)
            with open(path, 'wb') as fh:
                fh.write(data)
        except OSError as e:
            self.messagebox.showerror('Not saved', str(e), parent=self.root)
            return False
        self.path, self.disk, self.saved = path, data, data
        self.message = 'saved' + note
        self.refresh_status()
        return True

    def cmd_save(self):
        if not self.save:
            return False
        return self.write_file(self.path) if self.path else self.cmd_save_as()

    def cmd_save_as(self):
        if not self.save:
            return False
        p = self.filedialog.asksaveasfilename(parent=self.root, title='Save as', defaultextension='.SVE',
                                              initialfile=os.path.basename(self.path or 'CV0.SVE'),
                                              filetypes=[('Covert Action saves', '*.SVE *.sve'), ('All files', '*')])
        return self.write_file(p) if p else False

    def cmd_revert(self):
        if self.save and self.path and self.dirty() and self.messagebox.askyesno(
                'Revert', 'Drop every change since the file was opened or saved?', parent=self.root):
            self.undos.append(self.save.to_bytes())
            self.save, self.message = Save(self.saved), 'reverted'
            self.refresh()

    def cmd_export(self):
        if not self.save:
            return
        p = self.filedialog.asksaveasfilename(parent=self.root, title='Export JSON', defaultextension='.json',
                                              initialfile=os.path.splitext(os.path.basename(self.path or 'save'))[0]
                                              + '.json', filetypes=[('JSON', '*.json')])
        if p:
            with open(p, 'w') as fh:
                json.dump(self.save.to_json(), fh, indent=1)
            self.message = 'exported ' + os.path.basename(p)
            self.refresh_status()

    def cmd_import(self):
        if not self.save:
            return
        p = self.filedialog.askopenfilename(parent=self.root, title='Import JSON',
                                            filetypes=[('JSON', '*.json'), ('All files', '*')])
        if not p:
            return
        try:
            with open(p) as fh:
                obj = json.load(fh)
        except (OSError, ValueError) as e:
            self.messagebox.showerror('Not imported', str(e), parent=self.root)
            return
        self.change(lambda s: s.apply_json(obj), 'imported ' + os.path.basename(p))

    def cmd_quit(self):
        if self.ask_unsaved():
            self.root.destroy()

    def cmd_undo(self):
        if self.undos:
            self.redos.append(self.save.to_bytes())
            self.save, self.message = Save(self.undos.pop()), 'undone'
            self.refresh(self.current_row())

    def cmd_redo(self):
        if self.redos:
            self.undos.append(self.save.to_bytes())
            self.save, self.message = Save(self.redos.pop()), 'redone'
            self.refresh(self.current_row())

    # ---- tools
    def cmd_check(self):
        if not self.save:
            return
        probs = self.save.check()
        ResultWindow(self, 'Check: %d problem%s' % (len(probs), '' if len(probs) == 1 else 's'),
                     [('level', 'Level', 70), ('path', 'Where', 230), ('text', 'Problem', 520)],
                     [(p.level, p.path, p.text) for p in probs], lambda row: self.navigate(row[1]),
                     empty='No problems found.')

    def cmd_compare(self):
        if not self.save:
            return
        p = self.filedialog.askopenfilename(parent=self.root, title='Compare with',
                                            filetypes=[('Covert Action saves', '*.SVE *.sve'), ('All files', '*')])
        if not p:
            return
        try:
            other = Save.load(p)
        except (OSError, FormatError) as e:
            self.messagebox.showerror('Cannot open', str(e), parent=self.root)
            return
        diffs = self.save.diff(other)

        def take(rows):
            fields = [r[0] for r in rows if '.' in r[0]]

            def apply(s):
                for path in fields:
                    key, i, f, part = s.parse_path(path)
                    if not f.readonly:
                        s.set(key, i, f.name, f.read(other.recs[key][i]))
            self.change(apply, 'took %d value%s from %s' % (len(fields), '' if len(fields) == 1 else 's',
                                                            os.path.basename(p)))
        ResultWindow(self, 'Compared with %s: %d difference%s' % (os.path.basename(p), len(diffs),
                                                                  '' if len(diffs) == 1 else 's'),
                     [('path', 'Field', 240), ('a', 'This save', 260), ('b', os.path.basename(p), 260)],
                     diffs, lambda row: self.navigate(row[0]), empty='The two saves are the same.',
                     action=('Take the other value', take))

    def cmd_about(self):
        self.messagebox.showinfo('About', 'Covert Action save editor (tools/cvsave.py)\n\nEdits every field of '
                                 'CV0.SVE .. CV3.SVE (release 447.01). It writes back only the bytes of the fields '
                                 'you change, and keeps the file as it was before the first save as NAME.bak.\n\n'
                                 'The layout: docs/SAVE_FORMAT.md.', parent=self.root)


class _Dialog:
    """A modal window with OK and Cancel; subclasses fill self.body and set self.result in accept()."""

    def __init__(self, app, title, text=''):
        tk, ttk = app.tk, app.ttk
        self.app, self.tk, self.ttk = app, tk, ttk
        self.result = None
        top = self.top = tk.Toplevel(app.root)
        top.title(title)
        top.transient(app.root)
        frm = ttk.Frame(top, padding=14)
        frm.pack(fill='both', expand=True)
        ttk.Label(frm, text=title, font='TkHeadingFont').pack(anchor='w')
        if text:
            ttk.Label(frm, text=text, wraplength=520, justify='left').pack(anchor='w', pady=(4, 10))
        self.body = ttk.Frame(frm)
        self.body.pack(fill='both', expand=True)
        self.error = ttk.Label(frm, foreground='#b00020', wraplength=520, justify='left')
        self.error.pack(anchor='w', pady=(6, 0))
        btns = ttk.Frame(frm)
        btns.pack(fill='x', pady=(10, 0))
        ttk.Button(btns, text='Cancel', command=self.cancel).pack(side='right')
        ttk.Button(btns, text='OK', command=self.ok).pack(side='right', padx=8)
        top.bind('<Escape>', lambda e: self.cancel())
        top.protocol('WM_DELETE_WINDOW', self.cancel)

    def run(self, focus=None):
        self.top.bind('<Return>', lambda e: self.ok())
        place_over(self.top, self.app.root)
        self.top.wait_visibility()
        self.top.grab_set()
        (focus or self.top).focus_set()
        self.app.root.wait_window(self.top)

    def ok(self):
        try:
            self.accept()
        except ValueError as e:
            self.error.configure(text=str(e))
            return
        self.top.destroy()

    def cancel(self):
        self.result = None
        self.top.destroy()


class ChoiceDialog(_Dialog):
    def __init__(self, app, title, text, choices, value):
        _Dialog.__init__(self, app, title, text)
        self.var = app.tk.StringVar(self.top)
        box = self.ttk.Combobox(self.body, textvariable=self.var, values=choices, width=40)
        box.pack(anchor='w')
        self.var.set(next((c for c in choices if _leading_number(c) == value), str(value)))
        self.run(box)

    def accept(self):
        v = _leading_number(self.var.get())
        if v not in DIFFICULTY:
            raise ValueError('pick one of the four')
        self.result = v


class CaseDialog(_Dialog):
    def __init__(self, app, case, k):
        _Dialog.__init__(self, app, 'Case #%d, %s %d' % (k + 1, MONTHS[k % 12], 1990 + k // 12),
                         'One case of the Career of Max.')
        tk, ttk = self.tk, self.ttk
        self.vars = {}
        rows = [('mission_set', 'Mission set (0-15)', case.mission_set),
                ('plot', 'Plot (0-2; set 0: 0)', case.plot),
                ('arrests', 'Arrests (0-15)', case.arrests), ('ep', 'EP', case.ep),
                ('mastermind', 'MasterMind (0-25, if caught)', case.mastermind),
                ('rest', 'Other flag bits (0x30)', case.flags & 0x30)]
        for r, (name, label, v) in enumerate(rows):
            ttk.Label(self.body, text=label).grid(row=r, column=0, sticky='w', pady=2)
            var = tk.StringVar(self.top, value=str(v))
            if name == 'mastermind':
                names = ['%d  %s' % (k, mastermind_label(k)) for k in range(26)]
                var.set(names[v] if 0 <= v < 26 else str(v))
                ttk.Combobox(self.body, textvariable=var, values=names, width=34).grid(row=r, column=1, sticky='w',
                                                                                     padx=8)
            else:
                ttk.Entry(self.body, textvariable=var, width=12).grid(row=r, column=1, sticky='w', padx=8)
            self.vars[name] = var
        self.crime = tk.BooleanVar(self.top, value=case.crime_happened)
        self.caught = tk.BooleanVar(self.top, value=case.caught)
        ttk.Checkbutton(self.body, text='The crime happened', variable=self.crime).grid(row=6, column=0, sticky='w')
        ttk.Checkbutton(self.body, text='MasterMind caught', variable=self.caught).grid(row=7, column=0, sticky='w')
        self.run()

    def accept(self):
        v = {}
        for name, var in self.vars.items():
            n = _leading_number(var.get())
            if n is None:
                raise ValueError('%s takes a number' % name)
            v[name] = n
        for name, hi in (('mission_set', 15), ('plot', 15), ('arrests', 15), ('mastermind', 255)):
            if not 0 <= v[name] <= hi:
                raise ValueError('%s takes 0 to %d' % (name, hi))
        if v['rest'] & ~0x30:
            raise ValueError('the other flag bits are 0x10 and 0x20')
        flags = v['arrests'] | v['rest'] | (0x40 if self.crime.get() else 0) | (0x80 if self.caught.get() else 0)
        c = CareerCase(v['mission_set'], v['plot'], flags, v['ep'], v['mastermind'])
        c.encode()
        why = case_problem(c)
        if why:
            raise ValueError(why)
        self.result = c


class FieldDialog(_Dialog):
    """Edits one field, or one part of a number field, with widgets that fit its kind."""

    def __init__(self, app, path):
        s = app.save
        self.save, self.path = s, path
        self.key, self.i, self.f, partname = s.parse_path(path)
        self.part = s.find_part(self.f, partname) if partname else None
        self.value = s.get_path(path)
        doc = self.f.doc if not self.part else '%s of %s. %s' % (self.part.name, self.f.name,
                                                                  self.part.doc or self.f.doc)
        _Dialog.__init__(self, app, path, doc)
        self.shown = ''
        self._sync = False
        f, p = self.f, self.part
        if p:
            focus = self.part_widget(self.body, p, self.value, 0, f.read(s.recs[self.key][self.i]))
        elif f.kind == 'text':
            focus = self.build_text()
        elif f.kind == 'raw':
            focus = self.build_raw()
        elif f.flaglike:
            focus = self.build_parts()
        else:
            focus = self.build_number()
        self.run(focus)

    # widgets
    def choices(self, ref, enum):
        out = ['%d  %s' % kv for kv in sorted(enum.items())]
        if ref:
            out += ['%d  %s' % (k, self.save.label(ref, k)) for k in range(self.save.count(ref))]
        return out

    def parse_choice(self, t, choices):
        n = _leading_number(t)
        if n is not None:
            return n
        hits = [c for c in choices if c.split('  ', 1)[-1].lower().startswith(t.strip().lower())]
        if len(hits) == 1:
            return _leading_number(hits[0])
        raise ValueError('"%s" is not a number%s' % (t, ' or a name in the list' if choices else ''))

    def part_choices(self, p, whole):
        """The list a part offers; whole: the field's value (a first name depends on the man bit)."""
        if p.kind == 'name':
            return ['%d  %s' % kv for kv in sorted(self.save.name_choices(self.key, self.i, p, whole).items())]
        return self.choices(p.ref, p.choices) if p.kind in ('ref', 'enum') else []

    def part_widget(self, parent, p, v, row, whole):
        tk, ttk = self.tk, self.ttk
        if p.kind == 'bool':
            var = tk.BooleanVar(self.top, value=bool(v))
            w = ttk.Checkbutton(parent, text=p.name, variable=var)
            w.grid(row=row, column=0, columnspan=2, sticky='w')
            getter = lambda: int(var.get())
        else:
            ttk.Label(parent, text=p.name).grid(row=row, column=0, sticky='w', padx=(0, 10))
            choices = self.part_choices(p, whole)
            var = tk.StringVar(self.top)
            if choices or p.kind == 'name':
                w = ttk.Combobox(parent, textvariable=var, values=choices, width=36)
            else:
                w = ttk.Spinbox(parent, from_=0, to=p.max, textvariable=var, width=8)
            w.grid(row=row, column=1, sticky='w', pady=1)

            def getter(var=var, w=w, p=p):
                n = self.parse_choice(var.get(), list(w.cget('values')) if isinstance(w, ttk.Combobox) else [])
                if not 0 <= n <= p.max:
                    raise ValueError('%s takes 0 to %d' % (p.name, p.max))
                return n
        self.getters = getattr(self, 'getters', []) + [(p, getter, var, w)]
        self.show_part(p, var, w, v)
        return w

    def show_part(self, p, var, w, x):
        if p.kind == 'bool':
            var.set(bool(x))
        elif isinstance(w, self.ttk.Combobox):
            choices = list(w.cget('values'))
            var.set(next((c for c in choices if _leading_number(c) == x), str(x)))
        else:
            var.set(str(x))

    def build_parts(self):
        tk, ttk = self.tk, self.ttk
        parts = self.save.parts(self.f)
        top = ttk.Frame(self.body)
        top.pack(fill='x', pady=(0, 8))
        ttk.Label(top, text='Value').pack(side='left')
        self.raw = tk.StringVar(self.top, value='0x%0*X' % (2 * self.f.size, self.value))
        e = ttk.Entry(top, textvariable=self.raw, width=14, font='TkFixedFont')
        e.pack(side='left', padx=8)
        ttk.Label(top, text='(change it here, or tick and pick below)').pack(side='left')
        holder = self.body
        if len(parts) > 14:
            holder = scrollable(self.body, tk, ttk, 360)
        grid = ttk.Frame(holder)
        grid.pack(fill='both', expand=True)
        self.getters = []
        self.current = self.value
        for r, p in enumerate(parts):
            self.part_widget(grid, p, p.get(self.value), r, self.value)
        for p, getter, var, w in self.getters:
            var.trace_add('write', lambda *a, p=p, g=getter: self.part_changed(p, g))
        self.raw.trace_add('write', lambda *a: self.raw_changed())
        return e

    def part_changed(self, p, getter):
        """One part changed: it wins; the value and the other parts (they may share its bits) follow."""
        if self._sync:
            return
        try:
            self.current = p.put(self.current, getter())
        except ValueError:
            return
        self.sync(skip=p)

    def raw_changed(self):
        if self._sync:
            return
        v = _leading_number(self.raw.get())
        if v is None or not self.f.lo <= v <= self.f.hi:
            return
        self.current = v
        self.sync(raw=False)

    def sync(self, skip=None, raw=True):
        self._sync = True
        if raw:
            self.raw.set('0x%0*X' % (2 * self.f.size, self.current))
        for p, getter, var, w in self.getters:
            if p.kind == 'name':
                w.configure(values=self.part_choices(p, self.current))
            if p is not skip:
                self.show_part(p, var, w, p.get(self.current))
        self._sync = False

    def build_text(self):
        tk, ttk = self.tk, self.ttk
        self.var = tk.StringVar(self.top, value=self.value)
        if self.f.size > 64:
            self.textbox = tk.Text(self.body, width=64, height=8, wrap='char', font='TkFixedFont')
            self.textbox.insert('1.0', self.value)
            self.textbox.pack(fill='both', expand=True)
            self.textbox.bind('<Return>', lambda e: (self.ok(), 'break')[1])
            w = self.textbox
        else:
            self.textbox = None
            w = ttk.Entry(self.body, textvariable=self.var, width=max(24, self.f.size + 4))
            w.pack(anchor='w')
        self.count = ttk.Label(self.body)
        self.count.pack(anchor='w', pady=(4, 0))
        self.hint = 'At most %d letters. Plain ASCII; \\n is a new line, \\xNN any other byte.' % (self.f.size - 1)
        self.count.configure(text=self.hint)
        return w

    def build_raw(self):
        tk = self.tk
        self.textbox = tk.Text(self.body, width=72, height=min(12, self.f.size // 24 + 2), wrap='word',
                               font='TkFixedFont')
        self.textbox.insert('1.0', ' '.join('%02x' % x for x in self.value))
        self.textbox.pack(fill='both', expand=True)
        self.textbox.bind('<Return>', lambda e: (self.ok(), 'break')[1])
        self.ttk.Label(self.body, text='%d bytes as hex pairs.' % self.f.size).pack(anchor='w', pady=(4, 0))
        return self.textbox

    def build_number(self):
        tk, ttk = self.tk, self.ttk
        f = self.f
        self.var = tk.StringVar(self.top)
        self.list = self.choices(f.ref, f.enum) if (f.ref or f.enum) else []
        if self.list:
            w = ttk.Combobox(self.body, textvariable=self.var, values=self.list, width=40)
            self.var.set(next((c for c in self.list if _leading_number(c) == self.value), str(self.value)))
        else:
            w = ttk.Entry(self.body, textvariable=self.var, width=16)
            self.var.set(str(self.value) if f.show != 'hex' else '0x%0*X' % (2 * f.size, self.value))
        w.pack(anchor='w')
        self.hint = ttk.Label(self.body)
        self.hint.pack(anchor='w', pady=(4, 0))
        self.var.trace_add('write', lambda *a: self.number_hint())
        self.number_hint()
        return w

    def number_hint(self):
        f = self.f
        base = '%d to %d%s' % (f.lo, f.hi, '; decimal or 0x hex' if not self.list else '; a number or a name')
        n = _leading_number(self.var.get())
        extra = ''
        if n is not None and f.show in ('time', 'date', 'char'):
            extra = '  =  ' + self.save.meaning(f, n, self.key, self.i)
        self.hint.configure(text=base + extra)

    # the value
    def accept(self):
        f, p = self.f, self.part
        if p:
            v = [g for q, g, var, w in self.getters if q is p][0]()
            self.shown = str(v)
        elif f.kind == 'text':
            v = self.textbox.get('1.0', 'end-1c') if self.textbox else self.var.get()
            text_encode(v)
            self.shown = '"%s"' % v
        elif f.kind == 'raw':
            v = hex_bytes(self.textbox.get('1.0', 'end-1c'))
            self.shown = '%d bytes' % len(v)
        elif f.flaglike:
            v = _leading_number(self.raw.get())
            if v is None:
                raise ValueError('the value is not a number')
            for q, getter, var, w in self.getters:
                if getter() != q.get(v):                # (a getter complains about a part it cannot read)
                    raise ValueError('the value and %s below disagree: the value is out of range' % q.name)
            self.shown = '0x%0*X' % (2 * f.size, v)
        else:
            v = self.parse_choice(self.var.get(), self.list)
            self.shown = str(v)
        trial = self.save.copy()
        trial.set_path(self.path, v)                    # raises with the reason if the game cannot take it
        self.result = v


class ResultWindow:
    """A list (problems, differences, references); double-click goes to the field."""

    def __init__(self, app, title, cols, rows, on_open, empty='', action=None):
        tk, ttk = app.tk, app.ttk
        top = self.top = tk.Toplevel(app.root)
        top.title(title)
        top.transient(app.root)
        top.geometry('900x420')
        place_over(top, app.root)
        frm = ttk.Frame(top, padding=8)
        frm.pack(fill='both', expand=True)
        ttk.Label(frm, text=title if rows else empty or title, font='TkHeadingFont').pack(anchor='w', pady=(0, 6))
        btns = ttk.Frame(frm)
        btns.pack(side='bottom', fill='x', pady=(6, 0))
        ttk.Button(btns, text='Close', command=top.destroy).pack(side='right')
        ys = ttk.Scrollbar(frm, orient='vertical')
        ys.pack(side='right', fill='y')
        t = self.table = ttk.Treeview(frm, show='headings', columns=[c[0] for c in cols], yscrollcommand=ys.set)
        ys.configure(command=t.yview)
        for cid, head, width in cols:
            t.heading(cid, text=head, anchor='w')
            t.column(cid, width=width, anchor='w', stretch=cid == cols[-1][0])
        t.pack(fill='both', expand=True)
        self.rows = list(rows)
        for k, r in enumerate(self.rows):
            t.insert('', 'end', iid=str(k), values=r)
        t.bind('<Double-1>', lambda e: t.identify_row(e.y) and on_open(self.rows[int(t.identify_row(e.y))]))
        t.bind('<Return>', lambda e: t.focus() and on_open(self.rows[int(t.focus())]))
        if action:
            label, fn = action

            def run():
                sel = [self.rows[int(i)] for i in t.selection()]
                if sel:
                    fn(sel)
            ttk.Button(btns, text=label, command=run).pack(side='left')
            ttk.Label(btns, text='(select rows first; Shift and Ctrl select several)').pack(side='left', padx=8)


def place_over(win, parent):
    """Centres a window over the main one (window managers do not always)."""
    win.update_idletasks()
    w, h = win.winfo_reqwidth(), win.winfo_reqheight()
    if win.winfo_width() > 1:
        w, h = max(w, win.winfo_width()), max(h, win.winfo_height())
    x = parent.winfo_rootx() + (parent.winfo_width() - w) // 2
    y = parent.winfo_rooty() + (parent.winfo_height() - h) // 3
    win.geometry('+%d+%d' % (max(0, x), max(0, y)))


def scrollable(parent, tk, ttk, height):
    """A frame that scrolls (for long lists of flag bits)."""
    outer = ttk.Frame(parent)
    outer.pack(fill='both', expand=True)
    canvas = tk.Canvas(outer, height=height, highlightthickness=0, width=440)
    sb = ttk.Scrollbar(outer, orient='vertical', command=canvas.yview)
    inner = ttk.Frame(canvas)
    inner.bind('<Configure>', lambda e: canvas.configure(scrollregion=canvas.bbox('all')))
    canvas.create_window((0, 0), window=inner, anchor='nw')
    canvas.configure(yscrollcommand=sb.set)
    canvas.pack(side='left', fill='both', expand=True)
    sb.pack(side='right', fill='y')
    for w in (canvas, inner):
        w.bind('<Button-4>', lambda e: canvas.yview_scroll(-2, 'units'))
        w.bind('<Button-5>', lambda e: canvas.yview_scroll(2, 'units'))
        w.bind('<MouseWheel>', lambda e: canvas.yview_scroll(-1 if e.delta > 0 else 1, 'units'))
    return inner


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
