#!/usr/bin/env python3
"""Run the original program (under tests/emu/dosrun.py) and the port
(build/covert --test-keys) with the same keys, and compare the screens
captured at every key release, and the files written.

usage: compare.py GAMEDIR KEYS OUTDIR [--time HH:MM:SS]
Exit status 0 when every capture and every written file is identical."""
import os, sys, subprocess, argparse, filecmp, shutil

HERE = os.path.dirname(os.path.abspath(__file__))

def same_written(name, a, b):
    """saved games keep the machine's overlay segments (block +0x60, file +0x50)"""
    x, y = bytearray(open(a, 'rb').read()), bytearray(open(b, 'rb').read())
    if name.upper().endswith('.SVE') and len(x) >= 0x56 and len(y) >= 0x56:
        x[0x50:0x56] = y[0x50:0x56] = bytes(6)
    return x == y
# data segment bytes that legitimately differ between the original and the
# port: the C runtime's own state, the original PAN interpreter's internal
# tables (the port runs its own engine), and sprite handles (segments)
IGNORE_FINAL = [
    (0x0070, 0x0080),     # C runtime: PSP / environment
    (0x5dfa, 0x5dfc),     # segment of COVERT.EXE's data (far pointer DS:5DF8)
    (0x8082, 0x8090),     # sprite handles (segments) of the time-off scene
    (0x5018, 0x5024),     # PAN interpreter
    (0x5340, 0x5670),     # PAN dirty-span tables
    (0x5670, 0x5890),     # C runtime: stdio (FILE structures, buffers), heap
    (0x5bb8, 0x5bba),     # PAN interpreter
    (0x5e24, 0x5e2d),     # PAN interpreter (program pointers)
    (0x5e44, 0x77b4),     # PAN interpreter: sprites, steps, image decoding (incl. 779A/779C)
    (0x7900, 0x79e0),     # LZW decoder state
    (0x96d8, 0x96da),     # PAN file
    (0x9e80, 0x9e82),     # PAN file segment
    (0x9e9c, 0x9f84),     # sprite handles (segments)
    (0xa5a8, 0xa7ae),     # PAN interpreter: sprite slots
    (0xa9fe, 0xaa80),     # PAN image segments
    (0xabf4, 0xabf6),     # PAN file name
]
IGNORE_GAME = [            # the same things as FINAL's, where GAME has them
    (0x0070, 0x0080),     # C runtime: PSP / environment
    (0x482e, 0x483a),     # PAN interpreter
    (0x4b56, 0x50a6),     # PAN dirty-span tables; C runtime: stdio, heap
    (0x53cc, 0x53ce),     # PAN interpreter
    (0x55b0, 0x55b2),     # segment of COVERT.EXE's data
    (0x55da, 0x55e3),     # PAN interpreter (program pointers)
    (0x55fa, 0x6fd0),     # PAN interpreter: sprites, steps, image decoding
    (0x711c, 0x71fc),     # LZW decoder state
    (0x8ed8, 0x8eda),     # PAN file
    (0x9680, 0x9682),     # PAN file segment
    (0x969c, 0x9784),     # sprite handles (segments)
    (0x9da6, 0x9fac),     # PAN interpreter: sprite slots
    (0xa1f4, 0xa276),     # PAN image segments
    (0xa3ea, 0xa3ec),     # PAN file name
]
IGNORE_CODE = [
    (0x0070, 0x0080),     # C runtime: PSP / environment
    (0x1726, 0x17fa),     # C runtime: stdio, heap
    (0x1b6e, 0x1b70),     # C runtime: tzset() done (time())
]
IGNORE_BUG = [
    (0x0070, 0x0080),     # C runtime: PSP / environment
    (0x33d0, 0x35f0),     # C runtime: stdio, heap (FINAL's 5670-5890)
    (0x3ad0, 0x3ad2),     # segment of COVERT.EXE's data (FINAL's 5DFA)
    (0x3af6, 0x5316),     # PAN interpreter, picture decoding (FINAL's 5E44-77B4)
    (0x5450, 0x5542),     # LZW decoder state (FINAL's 7900-79E0)
    (0x5c28, 0x5c2c),     # sprite handles (segments): camera.pic
    (0x726e, 0x7270),     # PAN file (FINAL's 96D8)
    (0x764c, 0x7734),     # sprite handles: faces (FINAL's 9E9C-9F84)
    (0x773c, 0x7794),     # sprite handles: bugs.pic
    (0x7db6, 0x7fba),     # PAN interpreter: sprite slots (FINAL's A5AA-A7AE)
]
IGNORE_CHASE = [
    (0x0070, 0x0080),     # C runtime: PSP / environment
    (0x178c, 0x178e),     # page 3's segment
    (0x1ed0, 0x1fa6),     # C runtime: stdio, heap (FINAL's 5670-5890)
    (0x23b4, 0x23b6),     # segment of COVERT.EXE's data (FINAL's 5DFA)
    (0x2456, 0x3c76),     # PAN interpreter, picture decoding (FINAL's 5F94-77B4)
]
IGNORE_TAC = [
    (0x0070, 0x0080),     # C runtime: PSP / environment
    (0x1c24, 0x1c26),     # page 3's segment
    (0x3c78, 0x3e98),     # C runtime: stdio, heap (FINAL's 5670-5890)
    (0x42a8, 0x42b8),     # int86(0x10)'s registers: the BIOS cursor
    (0x7366, 0x7368),     # segment of COVERT.EXE's data (FINAL's 5DFA)
    (0x738c, 0x8bac),     # PAN interpreter, picture decoding (FINAL's 5F94-77B4)
    (0x8cf8, 0x8dd0),     # LZW decoder state (FINAL's 7900-79E0)
    (0x9b6e, 0x9b72),     # sprite handles (segments): the camera
    (0xa03c, 0xa05a),     # sprite handles: the equipment
    (0xb914, 0xb916),     # PAN file (FINAL's 96D8)
    (0xbb8c, 0xbc74),     # sprite handles: faces (FINAL's 9E9C-9F84)
    (0xbc7c, 0xbddc),     # sprite handles: the guards, the player, objects
    (0xc3f4, 0xc5fc),     # PAN interpreter: sprite slots (FINAL's A5A8-A7AE)
]
# per program: what to leave out, where the stack starts (DS:B380 / DS:AA60 / DS:1DF0 / DS:8FE0 up)
PROGRAMS = {'final.exe': (IGNORE_FINAL, 0xB380), 'game.exe': (IGNORE_GAME, 0xAA60),
            'code.exe': (IGNORE_CODE, 0x1DF0), 'bug.exe': (IGNORE_BUG, 0x8FE0),
            'chase.exe': (IGNORE_CHASE, 0x69E0),
            'tac.exe': (IGNORE_TAC, 0xD48E)}
ROOT = os.path.dirname(os.path.dirname(HERE))

def captures(d):
    out = []
    for line in open(os.path.join(d, 'captures.txt')):
        n, crc, why = line.rstrip('\n').split(' ', 2)
        out.append((int(n), crc, why))
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('game'); ap.add_argument('keys'); ap.add_argument('out')
    ap.add_argument('--time', default='12:00:00')
    ap.add_argument('--state', type=int, help='launcher state to start in (default: the --env block\'s, or 11)')
    ap.add_argument('--sound', default='N', help='sound card the game is told about: N or A')
    ap.add_argument('--env', help='shared block and state to start with (block.bin)')
    ap.add_argument('--file', action='append', default=[], metavar='SRC=NAME',
                    help='file both sides find in the save folder (FAME.DTA, CV0.SVE)')
    ap.add_argument('--kbhit', type=int, default=0, help='kbhit() lets the next key come after N empty calls')
    ap.add_argument('--polls', type=int, default=2, help='a key comes after N empty polls in a row')
    ap.add_argument('--quiet', action='store_true')
    ap.add_argument('--quiet-ds', action='store_true', help='do not report data segment differences')
    a = ap.parse_args()
    sys.path.insert(0, HERE)
    import dosrun
    state = a.state if a.state is not None else (open(a.env, 'rb').read(1)[0] if a.env else 11)
    ignore, stack = PROGRAMS.get(dosrun.program_for_state(a.game, state).lower(), (IGNORE_FINAL, 0xB380))
    orig, port = os.path.join(a.out, 'original'), os.path.join(a.out, 'port')
    for d in (orig, port, os.path.join(orig, 'files'), os.path.join(port, 'files')):
        os.makedirs(d, exist_ok=True)
        for f in os.listdir(d):
            p = os.path.join(d, f)
            if os.path.isfile(p): os.remove(p)
    extra = (['--state', str(a.state)] if a.state is not None else []) + ['--sound', a.sound] + (['--env', a.env] if a.env else []) \
        + (['--kbhit', str(a.kbhit)] if a.kbhit else []) + (['--polls', str(a.polls)] if a.polls != 2 else [])
    for spec in a.file:
        src, _, name = spec.partition('=')
        shutil.copy(src, os.path.join(port, 'files', (name or os.path.basename(src)).upper()))
    r = subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), a.game, a.keys, orig, '--time', a.time]
                       + extra + sum((['--file', f] for f in a.file), []),
                       capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout, r.stderr); return 2
    seed = open(os.path.join(orig, 'seed.txt')).read().strip()
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    os.makedirs(os.path.join(port, 'files'), exist_ok=True)
    try:                                             # a program waiting for good (kbhit() never true, say)
        r2 = subprocess.run([os.path.join(ROOT, 'build', 'covert'), a.game, '--test-keys', a.keys, '--capture', port,
                             '--seed', seed, '--save-dir', os.path.join(port, 'files')] + extra,
                            capture_output=True, text=True, env=env, timeout=int(os.environ.get('COMPARE_TIMEOUT', '900')))
    except subprocess.TimeoutExpired:
        print('the port still runs after %s s (the original: %s)' % (os.environ.get('COMPARE_TIMEOUT', '900'),
              captures(orig)[-1][2] if captures(orig) else '?'))
        return 1
    co, cp = captures(orig), captures(port)
    bad = 0
    def ds_diff(i):
        """data segment differences at capture i, as ranges (stack and C runtime state left out)"""
        po, pp = os.path.join(orig, '%03d.ds' % i), os.path.join(port, '%03d.ds' % i)
        if not (os.path.exists(po) and os.path.exists(pp)): return None
        a, b = open(po, 'rb').read(), open(pp, 'rb').read()
        ranges, start = [], None
        for k in range(stack):                       # the stack is left out
            if any(lo <= k < hi for lo, hi in ignore): d = False
            else: d = a[k] != b[k]
            if d and start is None: start = k
            if not d and start is not None: ranges.append((start, k)); start = None
        return ranges
    first = None
    for i in range(max(len(co), len(cp))):
        o = co[i] if i < len(co) else None
        p = cp[i] if i < len(cp) else None
        same = o and p and o[1] == p[1]
        if not same and first is None: first = i
        dd = ds_diff(i) if (o and p) else None
        if dd and not a.quiet_ds and bad == 0:
            print('capture %d: data differs at %s' % (i, ', '.join('%04X-%04X' % (x, y - 1) for x, y in dd[:12])))
        if not same:
            bad += 1
            if bad == 1:
                print('first difference at capture %d: original %s, port %s' % (i, o, p))
        elif not a.quiet:
            print('%03d %s  %s' % (i, o[1], o[2]))
    bo, bp_ = os.path.join(orig, 'block.bin'), os.path.join(port, 'block.bin')
    if os.path.exists(bo) and os.path.exists(bp_):
        x, y = bytearray(open(bo, 'rb').read()), bytearray(open(bp_, 'rb').read())
        for k in range(0x60, 0x66): x[k] = y[k] = 0          # overlay segments
        diffs = [k for k in range(min(len(x), len(y))) if x[k] != y[k]]
        if diffs:
            bad += 1
            print('shared block / state differs at %d bytes, first %s' % (len(diffs), ', '.join(hex(k) for k in diffs[:16])))
        else:
            print('shared block and state identical (%d bytes)' % len(x))
    so, sp = (open(os.path.join(d, 'sound.txt')).read() if os.path.exists(os.path.join(d, 'sound.txt')) else ''
              for d in (orig, port))
    if so != sp:
        bad += 1
        lo, lp = so.splitlines(), sp.splitlines()
        k = next((i for i in range(min(len(lo), len(lp))) if lo[i] != lp[i]), min(len(lo), len(lp)))
        print('sound requests differ at %d: original %s, port %s' % (k, lo[k:k + 3], lp[k:k + 3]))
    elif so:
        print('sound requests identical (%d)' % len(so.splitlines()))
    files_o = sorted(os.listdir(os.path.join(orig, 'files'))) if os.path.isdir(os.path.join(orig, 'files')) else []
    files_p = sorted(os.listdir(os.path.join(port, 'files')))
    for f in sorted(set(files_o) | set(files_p)):
        po, pp = os.path.join(orig, 'files', f), os.path.join(port, 'files', f)
        if not (os.path.exists(po) and os.path.exists(pp)):
            print('file %s: only in %s' % (f, 'original' if os.path.exists(po) else 'port')); bad += 1
        elif not filecmp.cmp(po, pp, shallow=False) and not same_written(f, po, pp):
            do, dp = open(po, 'rb').read(), open(pp, 'rb').read()
            diffs = [i for i in range(min(len(do), len(dp))) if do[i] != dp[i]]
            print('file %s differs: sizes %d/%d, %d bytes differ, first at %s' %
                  (f, len(do), len(dp), len(diffs), hex(diffs[0]) if diffs else '-')); bad += 1
        else:
            print('file %s identical (%d bytes)' % (f, os.path.getsize(po)))
    print('%d captures, %d differences (seed %s)' % (len(co), bad, seed))
    if r2.returncode != 0 and r2.stderr.strip():
        print('port stderr:', r2.stderr.strip()[-500:])
    # what the emulator noted (notes.txt: "NNN text"): a difference from such a
    # capture on is one the port does not reproduce by design
    notes = os.path.join(orig, 'notes.txt')
    if bad and first is not None and os.path.exists(notes):     # the last one noted before the difference
        why = [line.partition(' ') for line in open(notes).read().splitlines()]
        why = [(n, text) for n, _, text in why if first >= int(n)]
        if why:
            print('expected: from capture %s %s' % why[-1])
            return 3
    return 0 if bad == 0 else 1

if __name__ == '__main__':
    sys.exit(main())
