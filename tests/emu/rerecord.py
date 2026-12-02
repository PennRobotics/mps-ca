#!/usr/bin/env python3
"""Record checks again from the original under the emulator, with the
parameters (title, keys, seed, state, sound, env, files, polls) they were
recorded with; for when the emulator's model of the machine changes.

usage: rerecord.py GAMEDIR CHECK.cap [CHECK.cap ...]"""
import os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from record import read_cap

def main():
    if len(sys.argv) < 3: sys.exit(__doc__)
    game = sys.argv[1]
    for path in sys.argv[2:]:
        c = read_cap(path)
        title = open(path).readline()[2:].rstrip('\n')
        args = [sys.executable, os.path.join(HERE, 'record.py'), game, path, '--title', title,
                '--keys', c['keys'], '--seed', str(c['seed']), '--state', str(c['state']),
                '--sound', c['sound'], '--kbhit', str(c['kbhit']), '--polls', str(c['polls'])]
        if c['env']: args += ['--env', c['env']]
        for name, src, save, between in c['files']:
            args += ['--save' if save else '--file', '%s=%s%s' % (name, src, ':between' if between else '')]
        subprocess.run(args, check=True)

if __name__ == '__main__':
    main()
