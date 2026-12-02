#!/usr/bin/env python3
"""record_port.py GAMEDIR OUT.cap --title TEXT --keys K,.. [--env OTHER.cap [+OFF=WORD]..]
                  [--state N] [--seed N] [--pad smart] [--fixes] [--kbhit N] [--polls N] [--sound A]

A check of something the port does and the original does not (a game
controller's buttons, a fix of the original's bugs with --fixes; tests/port): the port's own screens at each key release
and the block it leaves, so that it keeps doing it. Like tests/emu/record.py,
which records the original under the emulator, but the screens come from the
port (build/covert --test-keys) and the starting block from the port's run of
the check named by --env (a path relative to OUT's folder). Look at the
screens before keeping a recording: here the port is its own reference.
make check plays these files like the others (covert GAMEDIR --test FILE)."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
COVERT = os.path.join(ROOT, 'build', 'covert')
ENV = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('game')
    ap.add_argument('out')
    ap.add_argument('--title', required=True)
    ap.add_argument('--keys', required=True)
    ap.add_argument('--env', default='')
    ap.add_argument('--state', type=int, default=11)
    ap.add_argument('--seed', type=int, default=15152)
    ap.add_argument('--pad', default='')
    ap.add_argument('--fixes', action='store_true', help="the port's fixes of the original's bugs")
    ap.add_argument('--kbhit', type=int, default=0)
    ap.add_argument('--polls', type=int, default=2)
    ap.add_argument('--sound', default='N')
    a = ap.parse_args()
    work = tempfile.mkdtemp(prefix='cae_port_')
    try:
        args = [COVERT, a.game, '--test-keys', a.keys, '--seed', str(a.seed), '--state', str(a.state), '--sound', a.sound,
                '--capture', os.path.join(work, 'cap'), '--save-dir', os.path.join(work, 'files')]
        os.makedirs(os.path.join(work, 'cap'))
        os.makedirs(os.path.join(work, 'files'))
        if a.env:                                           # the block the check it starts from leaves
            name, *patches = a.env.split()
            os.makedirs(os.path.join(work, 'env'))
            os.makedirs(os.path.join(work, 'envfiles'))
            r = subprocess.run([COVERT, a.game, '--test', os.path.join(os.path.dirname(os.path.abspath(a.out)), name),
                                '--capture', os.path.join(work, 'env'), '--save-dir', os.path.join(work, 'envfiles')],
                               env=ENV, capture_output=True, text=True)
            if r.returncode != 0:
                sys.exit('%s: %s' % (name, r.stderr.strip()))
            blk = bytearray(open(os.path.join(work, 'env', 'block.bin'), 'rb').read())
            for p in patches:
                off, val = p[1:].split('=')
                blk[int(off, 16):int(off, 16) + 2] = int(val, 16).to_bytes(2, 'little')
            open(os.path.join(work, 'block.bin'), 'wb').write(blk)
            args += ['--env', os.path.join(work, 'block.bin')]
        if a.pad: args += ['--pad', a.pad]
        if a.fixes: args += ['--fixes', 'on']
        if a.kbhit: args += ['--kbhit', str(a.kbhit)]
        if a.polls != 2: args += ['--polls', str(a.polls)]
        subprocess.run(args, env=ENV, capture_output=True)
        blk = bytearray(open(os.path.join(work, 'cap', 'block.bin'), 'rb').read())
        blk[0x60:0x66] = bytes(6)                           # overlay segments, as record.py
        with open(a.out, 'w') as f:
            f.write('# %s\n' % a.title)
            f.write('# Recorded from the port (the original has no such thing): tests/port/record_port.py.\n')
            f.write('# Replay: covert GAMEDIR --test THIS_FILE\n')
            f.write('# keys: %s\n# seed: %d\n' % (a.keys, a.seed))
            if a.state != 11: f.write('# state: %d\n' % a.state)
            if a.sound != 'N': f.write('# sound: %s\n' % a.sound)
            if a.env: f.write('# env: %s\n' % a.env)
            if a.pad: f.write('# pad: %s\n' % a.pad)
            if a.fixes: f.write('# fixes: on\n')
            if a.kbhit: f.write('# kbhit: %d\n' % a.kbhit)
            if a.polls != 2: f.write('# polls: %d\n' % a.polls)
            f.write(open(os.path.join(work, 'cap', 'captures.txt')).read())
            f.write('block %08x\n' % (zlib.crc32(bytes(blk)) & 0xffffffff))
        n = sum(1 for _ in open(os.path.join(work, 'cap', 'captures.txt')))
        print('%s: %d captures from the port, seed %d' % (a.out, n, a.seed))
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    main()
