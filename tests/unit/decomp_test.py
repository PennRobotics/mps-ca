#!/usr/bin/env python3
"""tools/decomp without the game files: MASM text that gives the original bytes back (or none,
where only db does), object modules as Microsoft C 5.1 writes them, functions found by recursive
descent with MSC's module pad, and the verdict on a rebuilt executable."""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
from decomp import compare, masm, mz, omf, x86  # noqa: E402

tests = []


def test(fn):
    tests.append(fn)
    return fn


class Names(masm.Context):
    def code_label(self, a):
        return 'L%04X' % a

    def data_ref(self, ds, kind):
        return {0x1D78: '_g_options', 0x1D80: '_g_regs'}.get(ds)


def text(hexbytes, at=0x100):
    code = bytes(16) * 16
    b = bytes.fromhex(hexbytes)
    img = code[:at] + b + code[at + len(b):]
    return masm.render(x86.insn(img, at), Names(), 0)


@test
def masm_text():
    for h, want in [('8946f2', 'mov     word ptr [bp-0Eh], ax'), ('f606781d04', 'test    byte ptr _g_options, 4'),
                    ('8b87801d', 'mov     ax, word ptr _g_regs[bx]'), ('e90010', 'jmp     L1103')]:
        assert text(h) == want, (h, text(h))
    assert masm.num(9) == '9' and masm.num(10) == '0Ah' and masm.num(0x1D80) == '1D80h' and masm.num(0xFFFF) == '0FFFFh'
    assert text('8946f2') == 'mov     word ptr [bp-0Eh], ax'           # F2 is a displacement, not REPNE
    assert text('c746f00000') == 'mov     word ptr [bp-10h], 0'
    assert text('f606781d04') == 'test    byte ptr _g_options, 4'
    assert text('c706801d0000') == 'mov     word ptr _g_regs, 0'
    assert text('8b87801d') == 'mov     ax, word ptr _g_regs[bx]'
    assert text('2e8f06db00') == 'pop     word ptr cs:[0DBh]'
    assert text('26c41f') == 'les     bx, dword ptr es:[bx]'
    assert text('f3a4') == 'rep movsb'
    assert text('98') == 'cbw' and text('99') == 'cwd'
    assert text('87d9') == 'xchg    bx, cx'                          # MASM's order for 87 D9
    assert text('eb10') == 'jmp     short L0112'
    assert text('e90010') == 'jmp     L1103'
    assert text('e91000') is None                                    # MASM would make it short
    assert text('8b5f00') is None                                    # [bx+0]: MASM writes [bx]
    assert text('8b870400') is None                                  # disp16 that fits 8 bits
    assert text('368b4604') is None                                  # an ss: MASM leaves out


# M.OBJ: "void f(void); int main(void) { f(); return 0; }" from cl /c /AS /Gs /Zl
M_OBJ = bytes.fromhex(
    '800500034d2e43ba880600009d30734fe388060000a101435637962e0000064447524f5550055f5445585404434f4445055f'
    '44415441044441544105434f4e5354045f425353034253533f9807004806000304010b9807004800000506010d98070048'
    '00000707010a980700480000080901079a080002ff03ff04ff02569c0d00000301020201030440014501c08c18000a5f5f61'
    '6372747573656400025f6600055f6d61696e0069900c000001055f6d61696e0000005a88040000a201d1a00a00010000e8'
    '00002bc0c3bf9c050084015602828a02000074')


@test
def object_module():
    m = omf.Module(M_OBJ)
    s = m.segment('_TEXT')
    assert (s.cls, s.align, s.length) == ('CODE', 2, 6)
    assert bytes(s.data) == bytes.fromhex('e800002bc0c3')
    f = s.fixups[1]
    assert (f.kind, f.rel, f.target) == ('off', True, ('ext', '_f'))
    assert m.publics == {'_main': ('_TEXT', 0)}
    assert m.groups['DGROUP'] == ['CONST', '_BSS', '_DATA']
    assert omf.index(b'\x85\x01', 0) == (0x501, 2) and omf.index(b'\x05', 0) == (5, 1)
    assert omf.lidata(b'\x03\x00\x00\x00\x02ab', 0)[0] == b'ababab'


@test
def functions():
    # 0010 push bp/mov bp,sp/call 001E/ret and the 90h MSC pads a module of odd size with;
    # 0018 nothing calls it (found from the gap): xor ax,ax/jmp short 001C/ret, a pad;
    # 001E mov ax,1/ret
    img = bytearray(0x30)
    img[0x10:0x18] = bytes.fromhex('558bece80800c390')
    img[0x18:0x1E] = bytes.fromhex('33c0eb00c390')
    img[0x1E:0x22] = bytes.fromhex('b80100c3')
    funcs, pads = x86.functions(bytes(img), 0, 0x10, 0x22, [0x10])
    assert sorted(funcs) == [0x10, 0x18, 0x1E], [hex(x) for x in funcs]
    assert funcs[0x10].calls == {0x1E} and funcs[0x10].end == 0x17
    assert sorted(pads) == [0x17, 0x1D]


def exe(image, relocs, packed=False):
    """A plain MZ file around an image."""
    hdr = 0x20 + 4 * len(relocs)
    hdr = (hdr + 15) // 16 * 16
    size = hdr + len(image)
    h = bytearray(hdr)
    struct.pack_into('<2s13H', h, 0, b'MZ', size % 512, (size + 511) // 512, len(relocs), hdr // 16, 0x10, 0xFFFF,
                     0, 0x100, 0, 0, 0, 0x1C, 0)
    for k, (seg, off) in enumerate(relocs):
        struct.pack_into('<HH', h, 0x1C + 4 * k, off, seg)
    return bytes(h) + image


@test
def verdicts():
    img = bytearray(0x100)
    img[0x10:0x12] = b'\x34\x12'
    a = exe(bytes(img), [(0, 0x10)])
    r = compare.compare(a, a)
    assert r['file'] and 'byte for byte' in compare.describe(r, 'X.EXE')
    b = exe(bytes(img), [(0, 0x10), (0, 0x10)][:1])
    assert compare.compare(a, b)['same_program']
    img[0x20] = 1
    c = exe(bytes(img), [(0, 0x10)])
    r = compare.compare(a, c)
    assert not r['same_program'] and r['first_diff'] == 0x20
    assert mz.Exe(a).relocs == [0x10]


def main():
    failed = 0
    for t in tests:
        try:
            t()
            print('ok   %s' % t.__name__)
        except AssertionError as e:
            failed += 1
            print('FAIL %s %s' % (t.__name__, e))
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
