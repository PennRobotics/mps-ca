"""How close a rebuilt executable is to the original: the load image (EXEPACK undone), the
relocations, the start-up registers and memory sizes, and the file itself."""
from . import mz


def compare(orig_bytes, new_bytes):
    a, b = mz.Exe(orig_bytes), mz.Exe(new_bytes)
    r = {}
    n = min(len(a.image), len(b.image))
    diffs = [i for i in range(n) if a.image[i] != b.image[i]]
    if len(a.image) != len(b.image):
        diffs.append(n)
    r['image'] = not diffs
    r['first_diff'] = diffs[0] if diffs else None
    r['image_diffs'] = len(diffs)
    r['relocs'] = a.relocs == b.relocs
    r['reloc_order'] = a.reloc_order == b.reloc_order
    r['missing_relocs'] = sorted(set(a.relocs) - set(b.relocs))
    r['extra_relocs'] = sorted(set(b.relocs) - set(a.relocs))
    r['registers'] = (a.cs, a.ip, a.ss, a.sp) == (b.cs, b.ip, b.ss, b.sp)
    r['memory'] = (a.minalloc, a.maxalloc) == (b.minalloc, b.maxalloc)
    r['packed'] = a.packed == b.packed
    r['file'] = orig_bytes == new_bytes
    r['same_program'] = r['image'] and r['relocs'] and r['registers'] and r['memory'] and r['packed']
    return r


def describe(r, name):
    if r['file']:
        return '%s: identical to the original, byte for byte' % name
    if r['same_program']:
        if not r['reloc_order']:
            return ('%s: the same program (load image, relocations, registers, memory); the file differs only '
                    'in the order of the relocation table (Microsoft C writes a code block\'s fixups last to '
                    'first, MASM first to last: compiling a module from C gives the original order back)' % name)
        return '%s: the same program; the file differs in the header' % name
    out = ['%s: differs' % name]
    if not r['image']:
        out.append('load image: %d bytes differ, the first at image offset %05X' % (r['image_diffs'], r['first_diff']))
    if not r['relocs']:
        out.append('relocations: %d missing (%s), %d extra (%s)' % (
            len(r['missing_relocs']), ' '.join('%05X' % x for x in r['missing_relocs'][:8]),
            len(r['extra_relocs']), ' '.join('%05X' % x for x in r['extra_relocs'][:8])))
    if not r['registers']:
        out.append('CS:IP or SS:SP differ')
    if not r['memory']:
        out.append('the memory it asks for differs')
    return '\n  '.join(out)
