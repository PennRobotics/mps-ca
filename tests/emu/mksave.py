#!/usr/bin/env python3
"""Make a saved game (CVn.SVE) from the shared block a run left (block.bin):
the file FINAL.EXE's FUN_A2F6 would write at that point. The block from
+0x10 to +0x400 comes first, then the data-segment regions, which the
in-memory hand-off keeps right after the block; the file version also
copies the name of the city at DS:AE36 into DS:7E0C (the save list shows it).

usage: mksave.py block.bin OUT.SVE"""
import struct, sys

def main():
    blk = open(sys.argv[1], 'rb').read()
    w = lambda o: struct.unpack_from('<h', blk, o)[0]
    parts, people, events = 0x400, w(0x3e), w(0x40)
    sizes = [0x28e, people * 0x30, people * 6, events * 0x2c, 0x220, 0x240, 0x400, 0xc00, 0x3c0, 0x700, 0x48, 0x40]
    regions = bytearray(blk[parts:parts + sum(sizes)])
    cities = sum(sizes[:4])                        # DS:8294, 0x22 bytes a city
    name = regions[cities + 0x22 * w(0x20):][:0x22].split(b'\0')[0]
    regions[0x1a:0x1a + len(name) + 1] = name + b'\0'   # sprintf(DS:7E0C, "%s", name)
    open(sys.argv[2], 'wb').write(blk[0x10:0x400] + bytes(regions))

if __name__ == '__main__':
    main()
