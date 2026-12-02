; CODE.INC - the segments of CODE.EXE, as Microsoft C 5.1 and the MicroProse library declare them.
; Included by every .ASM of the program.

_TEXT   segment byte public 'CODE'
_TEXT   ends
_DATA   segment word public 'DATA'
_DATA   ends
CONST   segment word public 'CONST'
CONST   ends
_BSS    segment word public 'BSS'
_BSS    ends
DGROUP  group   CONST, _BSS, _DATA
        assume  cs:_TEXT, ds:DGROUP, ss:DGROUP
