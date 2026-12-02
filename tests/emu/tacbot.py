"""tacbot.py: a player for TAC.EXE under dosrun.py (--bot tests/emu/tacbot.py).

It takes the camera and the safecracking tools, then walks Max to each piece of
furniture that can be opened, searched or photographed - floor safes first,
then the nearest - opening the doors on the way, and there presses Enter (open,
search) and F2 (photograph). It reads the building and Max from TAC's data
segment at every key the program asks for and answers with one key, so the
walk follows the original's own state; compare.py then plays the keys it chose
(keys.txt) to the original and the port.

The map (TAC's data segment): TILE (DS:91EE) per cell, x * 0x20 + y, 0xFF floor,
0-7 walls (a room's outer cells: he walks in their inner half), 8+d doors (bit 7
open; a door's two halves are the only way from room to room), 0x0C.. furniture
(flags at DS:019A + t * 0x14 + 4: 1 in the way, 2 opens, 8 photograph); RID
(DS:B40A) the room, 0 outside. Max: DS:BB72/BB7C in sixteenths of a cell, his
cell DS:B3FC/B408; DS:A8EC counts the turns.

--bot-args: comma-separated: 'keys=N' (stop after N keys, default 4000),
'agent' (go to the local agent and the MacGuffin last; Enter there arrests),
'first=T+T..' (the furniture types, hex, to visit first; default 1c, the floor
safes; 1d wall safes), 'out=N' (after N keys, or with nothing left to visit,
walk out of the building: the visit ends and TAC hands back to GAME)."""
import struct
from collections import deque

TILE, RID = 0x91ee, 0xb40a
NX, NY = 0x28, 0x20
STEP = {0: (0, -1, '8'), 1: (1, 0, '6'), 2: (0, 1, '2'), 3: (-1, 0, '4')}
JUMP = {0: 'up', 1: 'right', 2: 'down', 3: 'left'}      # the arrows jump (over furniture)
KIT = ['down', 'enter', 'down', 'down', 'right', 'enter', 'esc']   # the camera, the safecracking tools
FLOOR_SAFE, MACGUFFIN, AGENT = 0x1c, 0x3c, 0x3d


def word(ds, off):
    return struct.unpack_from('<h', ds, off)[0]


class Bot:
    def __init__(self, args=''):
        opts = dict((a.split('=') + [''])[:2] for a in args.split(',') if a)
        self.budget = int(opts.get('keys', 4000))
        self.agent = 'agent' in opts
        self.first = {int(x, 16) for x in opts['first'].split('+')} if opts.get('first') else {FLOOR_SAFE}
        self.debug = 'debug' in opts
        self.out = int(opts['out']) if opts.get('out') else None
        self.leaving = False
        self.sent = 0
        self.started = False
        self.queue = []
        self.done, self.failed = set(), set()
        self.target = None          # (cell, goal cells, how)
        self.last_pos, self.still = None, 0
        self.last_frame, self.same = None, 0   # DS:A8EC counts TAC's turns: still, a page or a box waits
        self.log = []

    # --------------------------------------------------------------- the map
    def flags(self, ds, t):
        return struct.unpack_from('<H', ds, 0x19a + t * 0x14 + 4)[0]

    def tile(self, ds, c):
        return ds[TILE + c]

    def passable(self, ds, c):
        t = self.tile(ds, c)
        return t == 0xff or not (self.flags(ds, t & 0x3f) & 1)

    def neighbours(self, ds, c):
        x, y = divmod(c, 0x20)
        for d, (dx, dy, _) in STEP.items():
            nx, ny = x + dx, y + dy
            if not (0 <= nx < NX and 0 <= ny < NY): continue
            n = nx * 0x20 + ny
            if ds[RID + n] == 0: continue                   # outside (the way out ends the visit)
            if ds[RID + n] != ds[RID + c]:
                # between rooms only from a door to its other half
                if not (8 <= (self.tile(ds, c) & 0x3f) <= 0xb and 8 <= (self.tile(ds, n) & 0x3f) <= 0xb): continue
            yield d, n

    def jumps(self, ds, c):
        """over one piece of furniture in the way (not one that hides: flag 0x20) to the
        free cell beyond, in the same room"""
        x, y = divmod(c, 0x20)
        for d, (dx, dy, _) in STEP.items():
            bx, by, nx, ny = x + dx, y + dy, x + 2 * dx, y + 2 * dy
            if not (0 <= nx < NX and 0 <= ny < NY): continue
            b, n = bx * 0x20 + by, nx * 0x20 + ny
            if not (ds[RID + b] == ds[RID + n] == ds[RID + c]): continue
            t = self.tile(ds, b)
            if t == 0xff or (self.flags(ds, t & 0x3f) & 0x21) != 1: continue
            if self.tile(ds, n) != 0xff: continue
            yield d, n

    def bfs(self, ds, start):
        prev = {start: None}           # cell -> (cell before, direction, jump)
        q = deque([start])
        while q:
            c = q.popleft()
            for d, n in self.neighbours(ds, c):
                if n in prev or not self.passable(ds, n): continue
                prev[n] = (c, d, False)
                q.append(n)
            for d, n in self.jumps(ds, c):
                if n in prev: continue
                prev[n] = (c, d, True)
                q.append(n)
        return prev

    def targets(self, ds):
        res = []
        for c in range(NX * 0x20):
            t = self.tile(ds, c)
            if t == 0xff: continue
            t &= 0x3f
            if t < 0xc or c in self.done or c in self.failed: continue
            if t in (MACGUFFIN, AGENT):
                if self.agent: res.append((2, c, t))
                continue
            if self.flags(ds, t) & (2 | 8): res.append((0 if t in self.first else 1, c, t))
        return res

    def choose(self, ds, here):
        prev = self.bfs(ds, here)
        best = None
        for rank, c, t in self.targets(ds):
            if self.flags(ds, t) & 1:          # in the way: from a side, facing it
                goals = [n for d, n in self.neighbours(ds, c) if n in prev and ds[RID + n] == ds[RID + c]]
            else:                              # stand on it
                goals = [c] if c in prev else []
            for g in goals:
                n, k = g, 0
                while prev[n] is not None: n, k = prev[n][0], k + (3 if prev[n][2] else 1)
                key = (rank, k)
                if best is None or key < best[0]: best = (key, c, g)
        if best is None: return None
        _, c, g = best
        path, n = [], g                 # [(cell, the key from the cell before)]
        while prev[n] is not None:
            p, d, jump = prev[n]
            path.append((n, JUMP[d] if jump else STEP[d][2]))
            n = p
        path.append((n, None))
        return c, g, path[::-1]

    def way_out(self, ds, here):
        """the nearest door to the outside: from its inner half (a cell he can
        reach) to its outer half (RID 0; stepping there ends the visit)"""
        prev = self.bfs(ds, here)
        best = None
        for c in prev:
            if not 8 <= (self.tile(ds, c) & 0x3f) <= 0xb: continue
            x, y = divmod(c, 0x20)
            for d, (dx, dy, k) in STEP.items():
                nx, ny = x + dx, y + dy
                if not (0 <= nx < NX and 0 <= ny < NY): continue
                n = nx * 0x20 + ny
                if ds[RID + n] != 0 or not 8 <= (self.tile(ds, n) & 0x3f) <= 0xb: continue
                p, steps = c, 0
                while prev[p] is not None: p, steps = prev[p][0], steps + 1
                if best is None or steps < best[0]: best = (steps, c, n, k)
        if best is None: return None
        _, c, n, k = best
        path, p = [(n, k)], c
        while prev[p] is not None:
            q, d, jump = prev[p]
            path.append((p, JUMP[d] if jump else STEP[d][2]))
            p = q
        path.append((p, None))
        return n, n, path[::-1]

    # ----------------------------------------------------------- the player
    def note(self, m, text):
        with open(m.out + '/bot.log', 'a') as f: f.write('%d %s\n' % (len(m.captures), text))

    def next(self, m, ds):
        while self.log: self.note(m, self.log.pop(0))
        if self.sent >= self.budget: return []
        if self.queue:
            self.sent += 1
            return [self.queue.pop(0)]
        if not self.started:
            self.started = True
            self.sent += len(KIT)
            return list(KIT)
        k = self.decide(ds)
        self.sent += 1
        if self.debug:
            self.note(m, 'pos %d,%d cell %d,%d (%d,%d) face %d walk %d room %d key %s' % (
                word(ds, 0xbb72), word(ds, 0xbb7c), word(ds, 0xb3fc), word(ds, 0xb408),
                word(ds, 0xbb72) // 16, word(ds, 0xbb7c) // 16, word(ds, 0x1c42), word(ds, 0xb90e),
                word(ds, 0xbdde), k))
        return [k]

    def decide(self, ds):
        frame = word(ds, 0xa8ec)
        self.same = self.same + 1 if frame == self.last_frame else 0
        self.last_frame = frame
        if self.same >= 3:                                  # not playing: a dossier page, a message
            self.same, self.still = 0, 0
            return 'enter'
        x, y = word(ds, 0xbb72), word(ds, 0xbb7c)
        here = word(ds, 0xb3fc) * 0x20 + word(ds, 0xb408)
        if not (0 <= here < NX * 0x20): return 'enter'
        pos = (x, y)
        self.still = self.still + 1 if pos == self.last_pos else 0
        self.last_pos = pos
        if self.target and self.still > 24:                 # stuck: give it up
            self.failed.add(self.target[0])
            self.log.append('gave up %03x' % self.target[0])
            self.target, self.still = None, 0
            return 'enter'                                  # (or a message waiting for a key)
        if self.out is not None and not self.leaving and (self.sent >= self.out or self.choose(ds, here) is None):
            self.leaving, self.target = True, None          # time to go
            self.log.append('leaving')
        if self.target is None:
            ch = self.way_out(ds, here) if self.leaving else self.choose(ds, here)
            if ch is None: return 'tab'                     # (nothing to do: no key TAC knows)
            self.target = ch
            self.log.append('to %03x (tile %02x) via %d cells' % (ch[0], self.tile(ds, ch[0]) & 0x3f, len(ch[2])))
        c, goal, path = self.target
        if here == goal and self.leaving:                   # outside and still here: a question?
            self.target = None
            return 'enter'
        if here == goal:
            t = self.tile(ds, c) & 0x3f
            self.done.add(c)
            self.target = None
            if c != goal:                                   # face it: a step its way (it stops him)
                d = [d for d, n in self.neighbours(ds, goal) if n == c][0]
                k = STEP[d][2]
                acts = [k, k, k, 'enter', 'f2', 'enter', 'enter']
            else:
                acts = ['enter', 'f2', 'enter', 'enter']
            if t == FLOOR_SAFE: self.log.append('floor safe %03x' % c)
            self.queue = acts[1:]
            return acts[0]
        cells = [p[0] for p in path]
        if word(ds, 0x91ec) != 0: return 'tab'              # in the air
        if here not in cells:                               # off the path: plan again
            ch = self.way_out(ds, here) if self.leaving else self.choose(ds, here)
            if ch is None or ch[0] != c:
                self.target = None
                return 'tab'
            self.target = ch
            c, goal, path = ch
            cells = [p[0] for p in path]
        nxt, key = path[cells.index(here) + 1]
        t = self.tile(ds, here)
        if ds[RID + nxt] != ds[RID + here] and t != 0xff and not (t & 0x80):
            return 'enter'                                  # on a shut door: open it
        return key
