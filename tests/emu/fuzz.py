#!/usr/bin/env python3
"""Random key sequences and clock times through FINAL.EXE: the original under
tests/emu/dosrun.py and the port must show the same screen at every key and
hand over the same state. With --code, through CODE.EXE instead: practice
messages at the four difficulties, random keys and typing speeds (--kbhit).
With --bug, through BUG.EXE: practice boards at the four difficulties and
the wiretap and car tracer from GAME, random keys and speeds (--polls).
With --chase, through CHASE.EXE: driving practice at the four difficulties
and GAME's car to follow (also handed over as states 5 and 6). With --tac,
through TAC.EXE: combat practice at the four difficulties and GAME's
break-in, also as states 7, 8 and 10. Each program also gets copies of a
block at every difficulty and every level of its skill.
With --game, whole cases: play through GAME from a new game (at every
difficulty), mostly by gamebot.py (a plan at the city's menu: a break-in, a
tap, watching a building, the Crypto Branch, the hotel, a flight), else
random keys and then time passing or a building; a break-in mostly by
tacbot.py (the furniture, then out through a door); each program the
state calls for run on the original's result of the step before, to
FINAL's debrief.
With --tac-case, TAC.EXE in GAME's break-in with the camera and the safecracking tools:
photographs, safes and searches in a real case; with --tac-walk the same played by
tacbot.py, which walks Max to every piece of furniture (the floor safes first).
usage: fuzz.py GAMEDIR [runs] [first_run] [--code|--bug|--chase|--tac|--tac-case|--tac-walk|--game]"""
import os, sys, random, shutil, struct, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
STARTS = [
    # new character, then random choices through the briefings
    ['space', 'enter'],
    # practice
    ['space', 'down', 'down', 'enter'],
    # hall of fame, load, back
    ['space', 'down', 'down', 'down', 'enter'],
    ['space', 'down', 'enter'],
]
POOL = (['enter'] * 8 + ['down'] * 3 + ['up'] * 2 +
        ['esc', 'space', 'left', 'right', 'a', 'B', 'x', 'backspace', 'ins', 'del', '1', '3', '5', 'c', 'C'])
# saved games for the Load menu: made from the state a new game hands to
# GAME.EXE (the original's, under the emulator), one in a case and one between cases
NEW_GAME = 'space,enter,down,enter,A,n,n,enter,down,enter' + ',enter' * 40
FAME = os.path.join(os.path.dirname(HERE), 'frontend', 'data', 'fame_test.dta')

# the four skills in the skills word (block +0x4E, FINAL DS:A7B2), two bits
# each: combat (TAC), driving (CHASE), cryptography (CODE), electronics (BUG)
SKILL_SHIFT = {'tac': 0, 'chase': 2, 'code': 4, 'bug': 6}

def level_variants(path, prog, tag, states=(None,)):
    """copies of a block at every difficulty (block +0x3A, FINAL DS:7DE6) and
    every level of the program's skill (and, given, in other states)"""
    src = open(path, 'rb').read()
    out = []
    for st in states:
        for d in range(4):
            for k in range(4):
                b = bytearray(src)
                struct.pack_into('<H', b, 0x3a, d)
                w = struct.unpack_from('<H', b, 0x4e)[0] & ~(3 << SKILL_SHIFT[prog])
                struct.pack_into('<H', b, 0x4e, w | k << SKILL_SHIFT[prog])
                if st is not None: b[0] = st
                p = '/tmp/cae_fuzz/%s_%sd%dk%d.bin' % (tag, '' if st is None else 's%d' % st, d, k)
                open(p, 'wb').write(b)
                out.append(p)
    return out

def make_saves(game, d):
    os.makedirs(d, exist_ok=True)
    subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, NEW_GAME, os.path.join(d, 'ng')],
                   check=True, capture_output=True)
    sve = os.path.join(d, 'case.sve')
    subprocess.run([sys.executable, os.path.join(HERE, 'mksave.py'), os.path.join(d, 'ng', 'block.bin'), sve], check=True)
    data = bytearray(open(sve, 'rb').read())
    data[0x24 - 0x10] |= 0x40                     # DS:8090 bit 6: between two cases
    open(os.path.join(d, 'between.sve'), 'wb').write(data)
    return sve, os.path.join(d, 'between.sve')

CODE_POOL = (list('abcdefghijklmnopqrstuvwxyz') * 3 + ['A', 'Q', '1', ' ', 'enter', 'f1', 'f10', 'alt-s'] +
             ['alt-p,space', 'alt-q,enter', 'alt-q,esc'])
PRACTICE = 'space,down,down,enter,%s,down,down,enter'       # difficulty keys, crypto

def fuzz_code(game, runs, first):
    blocks = []
    for d, dk in enumerate(['enter', 'down,enter', 'down,down,enter', 'down,down,down,enter']):
        out = '/tmp/cae_fuzz/practice%d' % d
        subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, PRACTICE % dk, out],
                       check=True, capture_output=True)
        blocks.append(os.path.join(out, 'block.bin'))
    blocks += level_variants(blocks[1], 'code', 'code_practice')    # every difficulty x crypto skill
    bad = 0
    for r in range(first, first + runs):
        rnd = random.Random(r)
        keys = [rnd.choice(CODE_POOL) for _ in range(rnd.randint(5, 60))] + [rnd.choice(['esc', 'alt-q,down,enter'])]
        t = '%02d:%02d:%02d' % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
        d, n = rnd.randrange(len(blocks)), rnd.randint(1, 6)
        out = '/tmp/cae_fuzz/code%03d' % r
        res = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'), game, ','.join(keys), out,
                              '--time', t, '--quiet', '--quiet-ds', '--env', blocks[d], '--kbhit', str(n)],
                             capture_output=True, text=True)
        last = res.stdout.strip().splitlines()[-1] if res.stdout.strip() else res.stderr.strip()[-200:]
        print('run %3d (%s, block %s, kbhit %d, %d keys): %s' % (r, t, os.path.basename(os.path.dirname(blocks[d])) if d < 4 else os.path.basename(blocks[d]), n, len(keys), last))
        if res.returncode != 0:
            bad += 1
            print(res.stdout[-2000:])
    print('%d of %d runs identical' % (runs - bad, runs))
    return 1 if bad else 0

BUG_POOL = (['left', 'right', 'up', 'down'] * 4 + ['home', 'pgup', 'end', 'pgdn'] + ['enter'] * 6 +
            ['space', 'x', 'alt-s', 'alt-p,space', 'alt-q,enter'])
ELECTRONICS = 'space,down,down,enter,%s,down,down,down,enter'

def fuzz_bug(game, runs, first):
    sys.path.insert(0, HERE)
    import record
    blocks = []
    for d, dk in enumerate(['enter', 'down,enter', 'down,down,enter', 'down,down,down,enter']):
        out = '/tmp/cae_fuzz/electronics%d' % d
        subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, ELECTRONICS % dk, out],
                       check=True, capture_output=True)
        blocks.append(os.path.join(out, 'block.bin'))
    caps = os.path.join(HERE, '..', 'frontend')
    for name in ('game_wiretap', 'game_watch_trace'):              # states 4 and 12 from GAME
        out = '/tmp/cae_fuzz/' + name
        record.emulate(game, record.read_cap(os.path.join(caps, name + '.cap')), caps, out)
        blocks.append(os.path.join(out, 'block.bin'))
        blocks += level_variants(blocks[-1], 'bug', name)          # every difficulty x electronics skill
    bad = 0
    for r in range(first, first + runs):
        rnd = random.Random(r)
        keys = [rnd.choice(BUG_POOL) for _ in range(rnd.randint(5, 50))] + ['esc', 'enter']
        t = '%02d:%02d:%02d' % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
        b, n = rnd.randrange(len(blocks)), rnd.choice([2, 2, 3, 5, 10, 40])
        out = '/tmp/cae_fuzz/bug%03d' % r
        res = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'), game, ','.join(keys), out,
                              '--time', t, '--quiet', '--quiet-ds', '--env', blocks[b], '--polls', str(n)],
                             capture_output=True, text=True)
        last = res.stdout.strip().splitlines()[-1] if res.stdout.strip() else res.stderr.strip()[-200:]
        print('run %3d (%s, block %d, polls %d, %d keys): %s' % (r, t, b, n, len(keys), last))
        if res.returncode != 0:
            bad += 1
            print(res.stdout[-2000:])
    print('%d of %d runs identical' % (runs - bad, runs))
    return 1 if bad else 0

CHASE_POOL = (['left', 'right', 'up', 'down'] * 6 + ['=', '=', '=', '-', 'space', 'space', 'f10', 'f10'] +
              ['a', 'e', 'f1', 'f2', 'd', 'f', 's', 'alt-p', 'alt-s', 'enter'])
DRIVING = 'space,down,down,enter,%s,down,enter'

def fuzz_chase(game, runs, first):
    sys.path.insert(0, HERE)
    import record
    blocks = []
    for d, dk in enumerate(['enter', 'down,enter', 'down,down,enter', 'down,down,down,enter']):
        out = '/tmp/cae_fuzz/driving%d' % d
        subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, DRIVING % dk, out],
                       check=True, capture_output=True)
        blocks.append(os.path.join(out, 'block.bin'))
    caps = os.path.join(HERE, '..', 'frontend')
    out = '/tmp/cae_fuzz/game_follow_car'                            # state 3 from GAME
    record.emulate(game, record.read_cap(os.path.join(caps, 'game_follow_car.cap')), caps, out)
    blocks.append(os.path.join(out, 'block.bin'))
    base = blocks[-1]
    for st in (5, 6):                                                # the same block in states 5 and 6
        b = bytearray(open(base, 'rb').read())
        b[0] = st
        path = '/tmp/cae_fuzz/game_follow_car_state%d.bin' % st
        open(path, 'wb').write(b)
        blocks.append(path)
    blocks += level_variants(base, 'chase', 'game_follow_car', (3, 5, 6))   # every difficulty x driving skill
    bad = 0
    for r in range(first, first + runs):
        rnd = random.Random(r)
        keys = [rnd.choice(CHASE_POOL) for _ in range(rnd.randint(5, 60))] + ['esc', 'enter']
        t = '%02d:%02d:%02d' % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
        b, n = rnd.randrange(len(blocks)), rnd.choice([2, 3, 5, 10, 20, 50, 100])
        out = '/tmp/cae_fuzz/chase%03d' % r
        res = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'), game, ','.join(keys), out,
                              '--time', t, '--quiet', '--quiet-ds', '--env', blocks[b], '--polls', str(n),
                              '--sound', 'A'], capture_output=True, text=True,
                             env=dict(os.environ, DOSRUN_MAX='2000000000'))   # long drives
        last = res.stdout.strip().splitlines()[-1] if res.stdout.strip() else res.stderr.strip()[-200:]
        print('run %3d (%s, block %d, polls %d, %d keys): %s' % (r, t, b, n, len(keys), last))
        if res.returncode != 0:
            bad += 1
            print(res.stdout[-2000:])
    print('%d of %d runs identical' % (runs - bad, runs))
    return 1 if bad else 0

TAC_POOL = (list('12346789') * 4 + ['up', 'down', 'left', 'right', 'home', 'end', 'pgup', 'pgdn'] * 2 +
            ['5', 'enter', 'enter', 'f1', 'f2', 'f2', 'f3', 'space', 'space', 'space', 'space', 'f5', 'f6', 'f7',
             'f4', 'f8', 'f9', 'f10', 's', 'd', 'f', 'alt-p', 'esc'])
COMBAT = 'space,down,down,enter,%s,enter'

def fuzz_tac(game, runs, first):
    """TAC.EXE from combat practice at the four difficulties and GAME's break-in"""
    sys.path.insert(0, HERE)
    import record
    blocks = []
    for d, dk in enumerate(['enter', 'down,enter', 'down,down,enter', 'down,down,down,enter']):
        out = '/tmp/cae_fuzz/combat%d' % d
        subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, COMBAT % dk, out],
                       check=True, capture_output=True)
        blocks.append((os.path.join(out, 'block.bin'), None))
    caps = os.path.join(HERE, '..', 'frontend')
    out = '/tmp/cae_fuzz/game_break_in'                              # state 1 from GAME
    record.emulate(game, record.read_cap(os.path.join(caps, 'game_break_in.cap')), caps, out)
    blocks.append((os.path.join(out, 'block.bin'), 1))
    for st in (1, 7, 8, 10):                                         # break-in, 7 (MODE 1), 8 (2), 10 (3)
        blocks += [(p, st) for p in level_variants(blocks[4][0], 'tac', 'game_break_in', (st,))]
    blocks += [(p, None) for p in level_variants(blocks[1][0], 'tac', 'combat_practice')]
    bad = 0
    for r in range(first, first + runs):
        rnd = random.Random(r)
        kit = [rnd.choice(['down', 'right', 'up', 'left', 'enter', 'enter']) for _ in range(rnd.randint(0, 14))]
        keys = kit + ['esc', 'enter'] + [rnd.choice(TAC_POOL) for _ in range(rnd.randint(10, 120))]
        t = '%02d:%02d:%02d' % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
        b, n = rnd.randrange(len(blocks)), rnd.choice([2, 3, 5, 10, 20])
        out = '/tmp/cae_fuzz/tac%03d' % r
        cmd = [sys.executable, os.path.join(HERE, 'compare.py'), game, ','.join(keys), out, '--time', t, '--quiet',
               '--quiet-ds', '--env', blocks[b][0], '--polls', str(n), '--sound', 'A']
        if blocks[b][1] is not None: cmd += ['--state', str(blocks[b][1])]
        res = subprocess.run(cmd, capture_output=True, text=True, env=dict(os.environ, DOSRUN_MAX='2000000000'))
        last = res.stdout.strip().splitlines()[-1] if res.stdout.strip() else res.stderr.strip()[-200:]
        print('run %3d (%s, %s, polls %d, %d keys): %s' % (r, t, os.path.basename(blocks[b][0]) if b > 4 else 'block %d' % b, n, len(keys), last))
        if res.returncode != 0:
            bad += 1
            print(res.stdout[-2000:])
    print('%d of %d runs identical' % (runs - bad, runs))
    return 1 if bad else 0

# a case's building with the camera and the safecracking tools: walking, opening and
# searching (Enter), photographs (F2): the clues, rumours and floor safes of a real case
PHOTO_KIT = ['down', 'enter', 'down', 'down', 'right', 'enter']   # 1 -> 2 camera, 3, 8, 4 safecracking

def photo_keys(rnd, n=600):
    """walk one way for a while (he takes several steps to a cell), then open or search
    (Enter) and photograph (F2) what is ahead, half the time facing each way in turn;
    north first, away from the way out"""
    keys = PHOTO_KIT + ['esc']          # (no Enter: he may stand in the doorway, and it would shut him in)
    first = True
    while len(keys) < n:
        keys += ['8' if first else rnd.choice('12346789')] * rnd.randint(8, 50)
        if rnd.random() < .5:
            for look in rnd.sample('8624', 4): keys += [look, 'enter', 'f2']
        else:
            keys += ['enter', 'f2']
        if rnd.random() < .1: keys.append(rnd.choice(['f1', 'space', '5', 'f3', 'f4']))
        first = False
    return keys

def exhausted(path, out):
    """a copy of a block whose case has nothing left to find: every participant's facts
    (+0x28), the sites' flags (+6) and the activity reports' flags known, so that a
    photograph's clue (GAME's 3FA6 in TAC) comes to a rumour"""
    b = bytearray(open(path, 'rb').read())
    n, m = struct.unpack_from('<HH', b, 0x3e)                      # participants, events
    at = 0x400 + 0x28e                                             # the regions after the block (FUN_A2F6)
    for j in range(n): b[at + 0x30 * j + 0x28] |= 0x1f
    sites = at + n * 0x30 + n * 6 + m * 0x2c + 0x220 + 0x240       # FINAL DS:0188, 16 bytes each
    for k in range(0x40):
        if struct.unpack_from('<H', b, sites + 16 * k + 2)[0]:
            struct.pack_into('<H', b, sites + 16 * k + 6, struct.unpack_from('<H', b, sites + 16 * k + 6)[0] | 0x71f)
    reports = sites + 0x400 + 0xc00 + 0x3c0                        # FINAL DS:84B8, 14 bytes each
    for r in range(struct.unpack_from('<H', b, 0x46)[0]): b[reports + 14 * r + 6] |= 0xf   # (DS:96CA of them)
    open(out, 'wb').write(b)
    return out

def fuzz_tac_case(game, runs, first):
    """TAC.EXE in GAME's break-in (a real case) at the four difficulties and skill levels,
    the camera and the safecracking tools taken: photographs, safes, searches"""
    sys.path.insert(0, HERE)
    import record
    caps = os.path.join(HERE, '..', 'frontend')
    out = '/tmp/cae_fuzz/game_break_in'
    record.emulate(game, record.read_cap(os.path.join(caps, 'game_break_in.cap')), caps, out)
    blocks = level_variants(os.path.join(out, 'block.bin'), 'tac', 'game_break_in', (1,))
    blocks += level_variants(exhausted(os.path.join(out, 'block.bin'), '/tmp/cae_fuzz/exhausted.bin'),
                             'tac', 'exhausted', (1,))
    bad = 0
    for r in range(first, first + runs):
        rnd = random.Random(r)
        keys = photo_keys(rnd, rnd.randint(400, 900))
        t = '%02d:%02d:%02d' % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
        b, n = rnd.choice(blocks), 2       # (with polls of 3 and more between keys he stands still, as in the original)
        out = '/tmp/cae_fuzz/tcase%03d' % r
        res = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'), game, ','.join(keys), out, '--time', t,
                              '--quiet', '--quiet-ds', '--env', b, '--state', '1', '--polls', str(n), '--sound', 'A'],
                             capture_output=True, text=True, env=dict(os.environ, DOSRUN_MAX='3000000000'))
        last = res.stdout.strip().splitlines()[-1] if res.stdout.strip() else res.stderr.strip()[-200:]
        print('run %3d (%s, %s, polls %d, %d keys): %s' % (r, t, os.path.basename(b), n, len(keys), last))
        sys.stdout.flush()
        if res.returncode != 0:
            bad += 1
            print(res.stdout[-2000:])
    print('%d of %d runs identical' % (runs - bad, runs))
    return 1 if bad else 0

def fuzz_tac_walk(game, runs, first):
    """TAC.EXE in GAME's break-in, played by tacbot.py: the original under the emulator
    chooses the keys (Max walks to every piece of furniture, floor safes first, opens it
    and photographs it; with 'agent', the local agent last), then both play them"""
    sys.path.insert(0, HERE)
    import record
    caps = os.path.join(HERE, '..', 'frontend')
    out = '/tmp/cae_fuzz/game_break_in'
    record.emulate(game, record.read_cap(os.path.join(caps, 'game_break_in.cap')), caps, out)
    blocks = level_variants(os.path.join(out, 'block.bin'), 'tac', 'game_break_in', (1,))
    blocks += level_variants(exhausted(os.path.join(out, 'block.bin'), '/tmp/cae_fuzz/exhausted.bin'),
                             'tac', 'exhausted', (1,))
    bad = 0
    for r in range(first, first + runs):
        rnd = random.Random(r)
        t = '%02d:%02d:%02d' % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
        b = rnd.choice(blocks)
        args = 'keys=%d%s' % (rnd.randint(800, 2500), ',agent' if rnd.random() < .5 else '')
        out = '/tmp/cae_fuzz/twalk%03d' % r
        shutil.rmtree(out + '_bot', ignore_errors=True)
        env = dict(os.environ, DOSRUN_MAX='9000000000')
        subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, '', out + '_bot', '--time', t,
                        '--env', b, '--state', '1', '--sound', 'A', '--bot', os.path.join(HERE, 'tacbot.py'),
                        '--bot-args', args, '--no-files'], capture_output=True, text=True, env=env)
        keys = open(os.path.join(out + '_bot', 'keys.txt')).read().strip()
        floor = sum(1 for l in open(os.path.join(out + '_bot', 'bot.log')) if 'floor safe' in l) \
            if os.path.exists(os.path.join(out + '_bot', 'bot.log')) else 0
        res = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'), game, keys, out, '--time', t,
                              '--quiet', '--quiet-ds', '--env', b, '--state', '1', '--sound', 'A'],
                             capture_output=True, text=True, env=env)
        last = res.stdout.strip().splitlines()[-1] if res.stdout.strip() else res.stderr.strip()[-200:]
        print('run %3d (%s, %s, %s, %d keys, %d floor safes): %s' % (
            r, t, os.path.basename(b), args, keys.count(',') + 1, floor, last))
        sys.stdout.flush()
        if res.returncode != 0:
            bad += 1
            print(res.stdout[-2000:])
    print('%d of %d runs identical' % (runs - bad, runs))
    return 1 if bad else 0

GAME_POOL = (['enter'] * 14 + ['down'] * 7 + ['up'] * 2 + ['esc'] * 2 +
             ['space', 'left', 'right', 'y', 'n', 'x', '1', '2'])
# back out to the city's menu (from as deep as the CIA's Data Section), Your
# Hotel, "Sleep through case", the news to the end (the menus stop at their
# ends: up x10 is the top); Esc in the city's menu itself lets two hours pass
SLEEP_THROUGH = ['esc'] * 8 + ['up'] * 10 + ['down', 'enter'] + ['up'] * 6 + ['down', 'down', 'enter'] + ['enter'] * 80
def building(rnd):
    """back to the city's menu, then a building it lists and what to do there:
    a wiretap (BUG), a break-in (TAC), watching it (CHASE when a car is
    followed); or, Washington's first building being the CIA's, its Crypto
    Branch (CODE when a message was intercepted); then the dialogs"""
    back = ['esc'] * 8 + ['up'] * 10
    if rnd.random() < 0.25:
        return back + ['down'] * 2 + ['enter', 'down', 'down', 'enter'] + ['enter'] * 12
    return back + ['down'] * (3 + rnd.randrange(3)) + ['enter'] + ['down'] * rnd.randrange(3) + ['enter'] * 13
ENDS = {'chase.exe': ['esc', 'enter'], 'bug.exe': ['esc', 'enter'], 'code.exe': ['esc', 'enter'],
        'tac.exe': ['x'] * 150}                                     # TAC: waits until he is caught

def fuzz_game(game, runs, first, steps=16):
    """whole cases: from a new game, random play through GAME; each program the
    state calls for (the action programs, FINAL at the end) runs on the
    original's result of the step before, original and port compared every
    step - the clock, the plan's progress and the clues as they come in"""
    sys.path.insert(0, HERE)
    import record, dosrun
    caps = os.path.join(HERE, '..', 'frontend')
    out = '/tmp/cae_fuzz/new_game_maxine'
    record.emulate(game, record.read_cap(os.path.join(caps, 'new_game_maxine.cap')), caps, out)
    starts = [os.path.join(out, 'block.bin')]
    src = open(starts[0], 'rb').read()
    for d in range(4):                                             # every difficulty, skills at random
        for k in range(3):
            b = bytearray(src)
            struct.pack_into('<H', b, 0x3a, d)
            w = struct.unpack_from('<H', b, 0x4e)[0] & 0xff00
            struct.pack_into('<H', b, 0x4e, w | random.Random(d * 3 + k).randrange(256))
            path = '/tmp/cae_fuzz/new_game_d%dv%d.bin' % (d, k)
            open(path, 'wb').write(b)
            starts.append(path)
    pools = {'game.exe': GAME_POOL, 'tac.exe': TAC_POOL, 'chase.exe': CHASE_POOL, 'bug.exe': BUG_POOL,
             'code.exe': CODE_POOL}
    bad = expected = 0
    for r in range(first, first + runs):
        rnd = random.Random(r)
        block, path, status = rnd.choice(starts), [], 'identical'
        for step in range(steps):
            st = open(block, 'rb').read()[0]
            if st == 0xff:                                         # quit (the bot does not; random keys may)
                break
            prog = dosrun.program_for_state(game, st).lower()
            t = '%02d:%02d:%02d' % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
            n = rnd.choice([2, 3, 5, 10])
            out = '/tmp/cae_fuzz/case%03d_%02d' % (r, step)
            if prog == 'final.exe':
                keys = ['enter'] * 80                                  # the debrief
            elif prog == 'game.exe' and rnd.random() < 0.7:          # gamebot.py plays: a plan at the
                shutil.rmtree(out + '_bot', ignore_errors=True)       # city's menu, carried out
                subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, '', out + '_bot',
                                '--time', t, '--env', block, '--state', str(st), '--polls', str(n), '--sound', 'A',
                                '--no-files', '--bot', os.path.join(HERE, 'gamebot.py'),
                                '--bot-args', 'seed=%d,keys=%d' % (rnd.randrange(1 << 30), rnd.randint(100, 400))],
                               capture_output=True, text=True, env=dict(os.environ, DOSRUN_MAX='4000000000'))
                keys = open(os.path.join(out + '_bot', 'keys.txt')).read().strip().split(',')
            elif prog == 'tac.exe' and st == 1 and rnd.random() < 0.7:   # a break-in: tacbot.py visits the
                shutil.rmtree(out + '_bot', ignore_errors=True)             # furniture, then walks out
                o = rnd.randint(30, 600)
                subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, '', out + '_bot',
                                '--time', t, '--env', block, '--state', str(st), '--polls', str(n), '--sound', 'A',
                                '--no-files', '--bot', os.path.join(HERE, 'tacbot.py'),
                                '--bot-args', 'keys=%d,out=%d%s' % (o + 600, o, ',agent' if rnd.random() < .3 else '')],
                               capture_output=True, text=True, env=dict(os.environ, DOSRUN_MAX='9000000000'))
                keys = open(os.path.join(out + '_bot', 'keys.txt')).read().strip().split(',')
            elif prog == 'game.exe':
                keys = [rnd.choice(GAME_POOL) for _ in range(rnd.randint(0, 150))]
                x = rnd.random()                                      # then time passes:
                if x < 0.3: keys += SLEEP_THROUGH + ['esc', 'enter'] * 30       # the hotel, to the case's end
                elif x < 0.5: keys += ['esc', 'enter'] * rnd.randint(20, 100)   # Esc at the city: 2 hours
                elif x < 0.9: keys += building(rnd)                             # or a building
            else:
                keys = ([rnd.choice(['down', 'right', 'enter']) for _ in range(rnd.randint(0, 8))] + ['esc', 'enter']
                        if prog == 'tac.exe' else [])
                keys += [rnd.choice(pools[prog]) for _ in range(rnd.randint(5, 60))] + ENDS[prog]
            res = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'), game, ','.join(keys), out,
                                  '--time', t, '--quiet', '--quiet-ds', '--env', block, '--state', str(st),
                                  '--polls', str(n), '--sound', 'A'] +
                                 (['--kbhit', str(n)] if prog == 'code.exe' else []),   # CODE waits on kbhit()
                                 capture_output=True, text=True, env=dict(os.environ, DOSRUN_MAX='9000000000'))
            last = res.stdout.strip().splitlines()[-1] if res.stdout.strip() else res.stderr.strip()[-200:]
            caps_txt = open(os.path.join(out, 'original', 'captures.txt')).read().strip().splitlines()
            end = caps_txt[-1].split(' ', 2)[-1] if caps_txt else '?'
            path.append('%d:%s' % (st, prog[:-4]))
            print('run %3d step %2d (state %2d %-5s %3d keys): %s [%s]' % (r, step, st, prog[:-4], len(keys), last, end))
            sys.stdout.flush()
            if res.returncode == 3:                                # the original did what the port does not
                status = 'expected'                                # by design (compare.py says what); the
                if 'shared block and state identical' not in res.stdout:   # case goes on if only the
                    break                                          # screens differed
            elif res.returncode != 0:
                status = 'bad'
                print(res.stdout[-2000:])
                break
            if not end.startswith('end: exit') or prog == 'final.exe':
                break                                              # still running, or the case is over
            block = os.path.join(out, 'original', 'block.bin')
        bad += status == 'bad'
        expected += status == 'expected'
        print('run %3d: %s' % (r, ' '.join(path)))
    print('%d of %d runs identical%s' % (runs - bad - expected, runs,
          ', %d identical but for what the original does with animation memory it ran out of or freed'
          % expected if expected else ''))
    return 1 if bad else 0

def main():
    if '--game' in sys.argv:
        args = [a for a in sys.argv[1:] if a != '--game']
        return fuzz_game(args[0], int(args[1]) if len(args) > 1 else 10, int(args[2]) if len(args) > 2 else 0)
    if '--tac-walk' in sys.argv:
        args = [a for a in sys.argv[1:] if a != '--tac-walk']
        return fuzz_tac_walk(args[0], int(args[1]) if len(args) > 1 else 4, int(args[2]) if len(args) > 2 else 0)
    if '--tac-case' in sys.argv:
        args = [a for a in sys.argv[1:] if a != '--tac-case']
        return fuzz_tac_case(args[0], int(args[1]) if len(args) > 1 else 10, int(args[2]) if len(args) > 2 else 0)
    if '--tac' in sys.argv:
        args = [a for a in sys.argv[1:] if a != '--tac']
        return fuzz_tac(args[0], int(args[1]) if len(args) > 1 else 10, int(args[2]) if len(args) > 2 else 0)
    if '--chase' in sys.argv:
        args = [a for a in sys.argv[1:] if a != '--chase']
        return fuzz_chase(args[0], int(args[1]) if len(args) > 1 else 10, int(args[2]) if len(args) > 2 else 0)
    if '--bug' in sys.argv:
        args = [a for a in sys.argv[1:] if a != '--bug']
        return fuzz_bug(args[0], int(args[1]) if len(args) > 1 else 10, int(args[2]) if len(args) > 2 else 0)
    args = [a for a in sys.argv[1:] if a != '--code']
    game = args[0]
    runs = int(args[1]) if len(args) > 1 else 10
    first = int(args[2]) if len(args) > 2 else 0
    if '--code' in sys.argv: return fuzz_code(game, runs, first)
    bad = 0
    case_sve, between_sve = make_saves(game, '/tmp/cae_fuzz/saves')
    for r in range(first, first + runs):
        rnd = random.Random(r)
        keys = list(rnd.choice(STARTS)) + [rnd.choice(POOL) for _ in range(rnd.randint(10, 40))] + ['enter'] * 40
        t = '%02d:%02d:%02d' % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))
        files = []
        if rnd.random() < 0.5: files.append(FAME + '=FAME.DTA')
        if rnd.random() < 0.5: files += [case_sve + '=CV%d.SVE' % rnd.randint(0, 3), between_sve + '=CV%d.SVE' % rnd.randint(0, 3)]
        snd = 'A' if rnd.random() < 0.5 else 'N'
        out = '/tmp/cae_fuzz/%03d' % r
        res = subprocess.run([sys.executable, os.path.join(HERE, 'compare.py'), game, ','.join(keys), out,
                              '--time', t, '--quiet', '--quiet-ds', '--sound', snd] + sum((['--file', f] for f in files), []),
                             capture_output=True, text=True)
        last = res.stdout.strip().splitlines()[-1] if res.stdout.strip() else res.stderr.strip()[-200:]
        tag = ''.join(n for f, n in ((FAME, 'F'), ('.sve', 'S')) if any(f in x for x in files)) + ('A' if snd == 'A' else '')
        print('run %3d (%s, %d keys%s): %s' % (r, t, len(keys), ', ' + tag if tag else '', last))
        if res.returncode != 0:
            bad += 1
            print(res.stdout[-2000:])
    print('%d of %d runs identical' % (runs - bad, runs))
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
