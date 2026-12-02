"""gamebot.py: a player for GAME.EXE under dosrun.py (--bot tests/emu/gamebot.py).

GAME's menus are dialogs: the library's FUN_8F74, at 10F7:C6AE in GAME (the
text, x, y; DS:967E the number of choices; up and down do not wrap), called
from three places, and the airport's own loop (10F7:33AA: from -1, Stay
here, to 16, Check Data). The bot hooks their entries and the places they
return to, so at every key the program asks for it knows which menu is up
and its text. At the city's menu it picks a plan: break into a building
(TAC), tap it (BUG), watch it and follow or trace the car (CHASE, BUG), the
CIA's Crypto Branch (CODE), the hotel's lounge or sleep (the case's end), or
a flight to another city; then it carries the plan out through the menus that
follow. Elsewhere (clues, reports, messages) it presses Enter, now and then
Esc or a random choice. compare.py then plays the keys it chose (keys.txt) to
the original and the port.

--bot-args: comma-separated: 'seed=N', 'keys=N' (stop after N keys, default
400), 'plans=breakin+tap+...' (picked from at random, repeats weigh more),
'debug' (each decision to stderr)."""
import random
import struct
import sys
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_CS, UC_X86_REG_SS, UC_X86_REG_SP

CODE = 0xF70                         # GAME's code segment (10F7) in the image
DIALOG, AIRPORT = 0xC6AE, 0x33AA
RETURNS = {0x3CAF: DIALOG, 0xB389: DIALOG, 0xCB11: DIALOG, 0x01CE: AIRPORT}   # the calls' next instructions
NCHOICES = 0x967E                    # FINAL's DS:9E7E
CITY_LAST, CITY_ORGS = 0x969A, 0xA9B0   # the city's menu: Check Data's place; the organisation per entry
PLANS = ['breakin'] * 5 + ['tap'] * 2 + ['watch'] * 3 + ['crypto'] * 2 + ['lounge', 'travel', 'travel', 'sleep']


def word(ds, off):
    return struct.unpack_from('<h', ds, off)[0]


def text_at(ds, p):
    return ds[p:ds.index(0, p)].decode('latin-1')


class Bot:
    def __init__(self, args=''):
        opts = dict((a.split('=') + [''])[:2] for a in args.split(',') if a)
        self.rnd = random.Random(int(opts.get('seed', 1)))
        self.budget = int(opts.get('keys', 400))
        self.plans = opts['plans'].split('+') if opts.get('plans') else PLANS
        self.debug = 'debug' in opts
        self.sent = 0
        self.menus = []              # (id, kind, text, sp at the call): innermost last
        self.ids = 0
        self.queue, self.queue_for = [], None
        self.plan = None
        self.coded = False           # "Coded Messages" chosen: the list of messages is next

    def attach(self, m, name, load):
        if name.lower() != 'game.exe':
            return
        base = load * 16 + CODE
        for off, kind in ((DIALOG, 'dialog'), (AIRPORT, 'airport')):
            m.uc.hook_add(UC_HOOK_CODE, self.called, kind, base + off, base + off)
        for off in RETURNS:
            m.uc.hook_add(UC_HOOK_CODE, self.returned, None, base + off, base + off)

    def called(self, uc, addr, size, kind):
        sp = uc.reg_read(UC_X86_REG_SP)
        text = struct.unpack('<H', uc.mem_read(uc.reg_read(UC_X86_REG_SS) * 16 + sp + 2, 2))[0]
        while self.menus and self.menus[-1][3] <= sp:   # (left without returning: not in GAME)
            self.menus.pop()
        self.ids += 1
        self.menus.append((self.ids, kind, text if kind == 'dialog' else None, sp))

    def returned(self, uc, addr, size, user):
        sp = uc.reg_read(UC_X86_REG_SP)
        while self.menus and self.menus[-1][3] + 2 <= sp:
            self.menus.pop()

    # ------------------------------------------------------------------ keys
    def next(self, m, ds):
        if self.sent >= self.budget:
            return []
        top = self.menus[-1] if self.menus else None
        if not self.queue or self.queue_for != (top[0] if top else None):
            self.queue, self.queue_for = self.decide(ds, top), (top[0] if top else None)
        self.sent += 1
        return [self.queue.pop(0)]

    def choose(self, n, i):
        """choice i of n in a dialog, whatever is lit (none: -1, then Down lights 0)"""
        return ['down'] + ['up'] * n + ['down'] * i + ['enter']

    def say(self, what):
        if self.debug:
            sys.stderr.write('gamebot %d: %s\n' % (self.sent, what))

    def decide(self, ds, top):
        r = self.rnd
        if top is None:                                  # a page, a picture, the news: on
            return [r.choice(['enter'] * 10 + ['esc', 'space'])]
        if top[1] == 'airport':                          # from -1 (Stay here); 0-15 the cities
            if self.plan == 'travel':
                self.plan = None
                k = r.randrange(16)
                self.say('fly to city %d' % k)
                return ['down'] * (k + 1) + ['enter']
            return ['enter']
        text, n = text_at(ds, top[2]), word(ds, NCHOICES)
        if n <= 0:                                       # a message
            return ['enter']
        names = [l.strip() for l in text.split('\n') if l.startswith(' ')][:n]
        flat = ' '.join(text.split())                    # (the texts break lines anywhere)
        if 'Do you go to' in flat:                       # the city's menu
            self.plan = r.choice(self.plans)
            last = word(ds, CITY_LAST)
            orgs = [word(ds, CITY_ORGS + 2 * i) for i in range(last)]
            places = [i for i in range(2, last) if orgs[i] > 1]
            cia = [i for i in range(2, last) if orgs[i] == 1]
            if self.plan in ('breakin', 'tap', 'watch') and places:
                i = r.choice(places)
            elif self.plan == 'crypto' and cia:
                i = cia[0]
            elif self.plan in ('lounge', 'sleep'):
                i = 1
            else:
                self.plan, i = 'travel', 0
            self.say('%s: city menu choice %d of %d' % (self.plan, i, n))
            return self.choose(n, i)
        if flat.startswith('You are at the') and 'Break into building' in flat:
            i = {'tap': 0, 'breakin': 1, 'watch': 2}.get(self.plan, n - 1)
            self.say('%s: building choice %d' % (self.plan, i))
            return self.choose(n, i)
        if 'leaving the building' in flat:               # watching: wait, follow, trace
            return self.choose(n, r.choice([1, 1, 1, 2, 2, 0]))
        if 'Which floor' in flat:                        # the CIA
            i = 2 if self.plan == 'crypto' else r.choice([0, 1, n - 1, n - 1])
            return self.choose(n, i)
        if flat.startswith('Crypto Branch'):
            if self.plan == 'crypto':
                self.plan, self.coded = None, True
                return self.choose(n, 0)                 # Coded Messages
            return ['esc']
        if self.coded:                                   # the messages: one to decode
            self.coded = False
            return self.choose(n, r.randrange(n))
        if flat.startswith('You are at your hotel'):     # leave, the lounge, sleep through the case
            i = 2 if self.plan == 'sleep' else 1 if self.plan == 'lounge' else 0
            self.plan = None
            return self.choose(n, i)
        safe = [i for i, name in enumerate(names) if name not in ('Quit', 'Save Game', 'Load Game')]
        if safe and r.random() < 0.3:                    # anything else: look around a little (not
            return self.choose(n, r.choice(safe))        # quitting, saving or loading)
        return ['esc']
