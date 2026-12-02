#!/usr/bin/env python3
"""Record a check (tests/frontend/NAME.cap) from the original program
running under tests/emu/dosrun.py; the port replays it with
`covert GAMEDIR --test NAME.cap` (make check).

usage: record.py GAMEDIR OUT.cap --title TEXT --keys K,K,... [--seed N | --time HH:MM:SS]
                 [--state N] [--env OTHER.cap] [--file NAME=SRC]... [--save NAME=OTHER.cap[:between]]...

--env starts from the shared block OTHER.cap's run leaves ("OTHER.cap +3a=0002
+4e=0529": with those words changed, hex: difficulty, skills); --file puts a
copy of SRC in the save folder; --save puts a saved game there, made from
the block OTHER.cap's run leaves (tests/emu/mksave.py; "between": between
two cases). Paths are relative to OUT.cap's folder. The checks these build
on are run again under the emulator, with their own keys and seeds."""
import struct, argparse, atexit, os, shutil, subprocess, sys, tempfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
# FINAL seeds rand() with time(NULL) & 0x7FFF. The emulated DOS date is fixed
# (1990-06-01), so the seed is this at 00:00:00 plus the seconds since.
SEED_AT_MIDNIGHT = 4720

def time_for_seed(seed):
    s = (seed - SEED_AT_MIDNIGHT) % 0x8000
    return '%02d:%02d:%02d' % (s // 3600, s // 60 % 60, s % 60)

def read_cap(path):
    c = {'keys': None, 'seed': None, 'state': 11, 'env': None, 'files': [], 'sound': 'N', 'kbhit': 0, 'polls': 2,
         'joy': False}
    for line in open(path):
        line = line.rstrip('\n')
        if line.startswith('# keys: '): c['keys'] = line[8:]
        elif line.startswith('# seed: '): c['seed'] = int(line[8:])
        elif line.startswith('# state: '): c['state'] = int(line[9:])
        elif line.startswith('# env: '): c['env'] = line[7:]
        elif line.startswith('# kbhit: '): c['kbhit'] = int(line[9:])
        elif line.startswith('# polls: '): c['polls'] = int(line[9:])
        elif line.startswith('# sound: '): c['sound'] = line[9:].strip()
        elif line.startswith('# joy: '): c['joy'] = line[7:].strip() != '0'
        elif line.startswith('# file: ') or line.startswith('# save: '):
            f = line[8:].split()
            c['files'].append((f[0], f[1], line[2] == 's', len(f) > 2 and f[2] == 'between'))
    return c

def tempdir():
    d = tempfile.mkdtemp(prefix='cae_record_')
    atexit.register(shutil.rmtree, d, True)
    return d

def written_crc(name, data):
    """CRC of a file the program wrote; in a saved game the overlay segments
    (block +0x60, file +0x50) are the machine's own"""
    data = bytearray(data)
    if name.upper().endswith('.SVE') and len(data) >= 0x56: data[0x50:0x56] = bytes(6)
    return zlib.crc32(bytes(data)) & 0xffffffff

def emulate(game, c, base, out):
    """run the original for check c (paths relative to base) into out"""
    work = tempdir()
    args = []
    if c['env']:                                   # OTHER.cap [+OFF=WORD]... (hex)
        name, *patches = c['env'].split()
        blk = os.path.join(emulate(game, read_cap(os.path.join(base, name)), base, os.path.join(work, 'env')), 'block.bin')
        if patches:
            data = bytearray(open(blk, 'rb').read())
            for p in patches:
                off, val = (int(x, 16) for x in p.lstrip('+').split('='))
                struct.pack_into('<H', data, off, val)
            blk = os.path.join(work, 'env_patched.bin')
            open(blk, 'wb').write(data)
        args += ['--env', blk]
    for i, (name, src, save, between) in enumerate(c['files']):
        if save:
            d = emulate(game, read_cap(os.path.join(base, src)), base, os.path.join(work, 'save%d' % i))
            sve = os.path.join(work, 'save%d.sve' % i)
            subprocess.run([sys.executable, os.path.join(HERE, 'mksave.py'), os.path.join(d, 'block.bin'), sve], check=True)
            if between:
                data = bytearray(open(sve, 'rb').read())
                data[0x24 - 0x10] |= 0x40              # DS:8090 bit 6
                open(sve, 'wb').write(data)
            args += ['--file', sve + '=' + name]
        else:
            args += ['--file', os.path.join(base, src) + '=' + name]
    r = subprocess.run([sys.executable, os.path.join(HERE, 'dosrun.py'), game, c['keys'], out,
                        '--time', c['time'] if c.get('time') else time_for_seed(c['seed']),
                        '--state', str(c['state']), '--sound', c.get('sound', 'N'), '--kbhit', str(c.get('kbhit', 0)), '--polls', str(c.get('polls', 2))]
                       + (['--joy'] if c.get('joy') else []) + args,
                       capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit('dosrun failed:\n' + r.stdout + r.stderr)
    caps = open(os.path.join(out, 'captures.txt')).read().splitlines()
    if caps and 'instruction limit' in caps[-1]:
        sys.exit('the original ran out of instructions (%s): raise DOSRUN_MAX' % caps[-1].split(' ', 2)[-1])
    seed = int(open(os.path.join(out, 'seed.txt')).read())
    if c['seed'] is not None and seed != c['seed']:
        sys.exit('seed %d instead of %d: SEED_AT_MIDNIGHT is off' % (seed, c['seed']))
    c['seed'] = seed
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('game'); ap.add_argument('out')
    ap.add_argument('--title', required=True); ap.add_argument('--keys', required=True)
    ap.add_argument('--seed', type=int); ap.add_argument('--time')
    ap.add_argument('--state', type=int, default=11)
    ap.add_argument('--sound', default='N', help='sound card letter: N, or A to check the sound requests')
    ap.add_argument('--env')
    ap.add_argument('--kbhit', type=int, default=0, help='kbhit() lets the next key come after N empty calls')
    ap.add_argument('--polls', type=int, default=2, help='a key comes after N empty polls in a row')
    ap.add_argument('--joy', action='store_true', help='"Joystick and Keyboard": the keys can move the joystick '
                                                      '(jc jn jne je jse js jsw jw jnw, jb1 jb2 jb1u jb2u)')
    ap.add_argument('--file', action='append', default=[], metavar='NAME=SRC')
    ap.add_argument('--save', action='append', default=[], metavar='NAME=OTHER.cap[:between]')
    a = ap.parse_args()
    c = {'keys': a.keys, 'seed': a.seed, 'time': a.time if a.seed is None else None, 'state': a.state,
         'env': a.env, 'files': [], 'sound': a.sound.upper(), 'kbhit': a.kbhit, 'polls': a.polls, 'joy': a.joy}
    if a.seed is None and a.time is None: c['time'] = '12:00:00'
    for f in a.file:
        name, src = f.split('=', 1)
        c['files'].append((name.upper(), src, False, False))
    for f in a.save:
        name, src = f.split('=', 1)
        src, _, opt = src.partition(':')
        c['files'].append((name.upper(), src, True, opt == 'between'))
    base = os.path.dirname(os.path.abspath(a.out))
    out = tempdir()
    emulate(a.game, c, base, out)
    sys.path.insert(0, HERE)
    import dosrun
    prog = dosrun.program_for_state(a.game, a.state)
    blk = bytearray(open(os.path.join(out, 'block.bin'), 'rb').read())
    blk[0x60:0x66] = bytes(6)                          # overlay segments
    with open(a.out, 'w') as f:
        f.write('# %s\n' % a.title)
        f.write('# Recorded from the original %s running under tests/emu/dosrun.py\n' % prog.upper())
        f.write('# (validated against DOSBox). Replay: covert GAMEDIR --test THIS_FILE\n')
        f.write('# keys: %s\n# seed: %d\n' % (a.keys, c['seed']))
        if a.state != 11: f.write('# state: %d\n' % a.state)
        if c['sound'] != 'N': f.write('# sound: %s\n' % c['sound'])
        if a.joy: f.write('# joy: 1\n')
        if a.env: f.write('# env: %s\n' % a.env)
        if a.kbhit: f.write('# kbhit: %d\n' % a.kbhit)
        if a.polls != 2: f.write('# polls: %d\n' % a.polls)
        for name, src, save, between in c['files']:
            f.write('# %s: %s %s%s\n' % ('save' if save else 'file', name, src, ' between' if between else ''))
        f.write(open(os.path.join(out, 'captures.txt')).read())
        f.write('block %08x\n' % (zlib.crc32(bytes(blk)) & 0xffffffff))
        fdir = os.path.join(out, 'files')              # the files the program wrote
        for name in sorted(os.listdir(fdir)) if os.path.isdir(fdir) else []:
            f.write('written %s %08x\n' % (name.upper(), written_crc(name, open(os.path.join(fdir, name), 'rb').read())))
        if c['sound'] != 'N':
            f.write('sound %08x\n' % (zlib.crc32(open(os.path.join(out, 'sound.txt'), 'rb').read()) & 0xffffffff))
    n = sum(1 for _ in open(os.path.join(out, 'captures.txt')))
    print('%s: %d captures, seed %d' % (a.out, n, c['seed']))

if __name__ == '__main__':
    main()
