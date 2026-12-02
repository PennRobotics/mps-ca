#!/usr/bin/env python3
"""Writes fame_test.dta: a made-up FAME.DTA (6 entries of 0x2C bytes) whose
scores reach all four time-off places, for hall_of_fame_scenes.cap. Entry:
+0 score (-1 = empty), +2 name, +22 flags (0x80 female), +24 plot, +26 phase,
+28 EP, +2A months since Jan 1990. No game data in it."""
import os, struct

ENTRIES = [
    (3150, b'ALPHA',   0x00, 1, 2, 120, 25),   # score / 150 = 21 -> row 20: casino
    (2000, b'BRAVO',   0x80, 1, 1,  80, 14),   # row 13: beach, female
    ( 900, b'CHARLIE', 0x00, 1, 0,  40,  7),   # row 6: office
    ( 150, b'DELTA',   0x80, 0, 0,  10,  2),   # row 1: laundromat, female
    (   0, b'ECHO',    0x00, 0, 0,   0,  0),   # row 0: laundromat
    (  -1, b'',        0x00, 0, 0,   0,  0),
]

out = b''
for score, name, flags, plot, phase, ep, months in ENTRIES:
    e = bytearray(0x2c)
    struct.pack_into('<h', e, 0, score)
    e[2:2 + len(name)] = name
    e[0x22] = flags
    struct.pack_into('<hhhh', e, 0x24, plot, phase, ep, months)
    out += bytes(e)
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fame_test.dta'), 'wb').write(out)
