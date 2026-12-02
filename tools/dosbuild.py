#!/usr/bin/env python3
"""Build the DOS programs in dos/ with Microsoft C 5.1, in DOSBox.

  python3 tools/dosbuild.py install ARCHIVE      once: C 5.1 from its disk images into dos/MSC51
  python3 tools/dosbuild.py make [ARGS]          build dos/ in build/dos; ARGS go to MAKE (/n, OPT=/Od)
  python3 tools/dosbuild.py check                build every program from throwaway placeholders

The compiler lives in dos/MSC51 (git ignores it); MSC=DIR anywhere on the line points elsewhere, for
all three. "make dos/MSC51", "make dos MSC=dos/MSC51" and the like work too.

ARCHIVE is the WinWorld archive of the C 5.1 disks (.7z: needs "pip install py7zr") or a folder holding
their .img files. install takes what a build needs from the disks and fetches MASM 5.10 from Microsoft's
MS-DOS repository (MIT licence), checking it against the SHA-256 below; --no-masm skips that.
make needs DOSBox (0.74; "dosbox" on PATH, or DOSBOX=/path/to/it) and runs it without a window. It
prints MAKE's output (also in build/dos/MAKE.LOG) and exits with 1 if the compiler, MASM or LINK
reported an error. check writes a placeholder for each source MAKEFILE names into a temporary folder,
builds there and checks each program as the originals are: MPSLIB first (COVERT and INTRO: after
_TEXT), FINAL's and GAME's 0x1240-byte FAR_BSS, a 2 KB stack, EXEPACK but for COVERT and INTRO."""
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOS = os.path.join(ROOT, 'dos')
DEFAULT_MSC = os.path.join(DOS, 'MSC51')
MASM_URL = ('https://raw.githubusercontent.com/microsoft/MS-DOS/2d04cacc5322951f187bb17e017c12920ac8ebe2/'
            'v4.0/src/TOOLS/MASM.EXE')
MASM_SHA256 = '1c6286c69b616160b8475ad17453ee872702a2c98075c2159ec792a1c745275f'

# what a DOS build needs: (folder in DEST, file on the disks). C 5.1 has the compiler and LINK twice:
# the disks for OS/2 (with CVP.EXE or API.LIB) are skipped, and LINK 5.01 (on the disk with MAKE.EXE)
# is taken over LINK 3.65, which builds the same programs.
BIN = ['CL.EXE', 'CL.ERR', 'CL.HLP', 'C1.EXE', 'C1.ERR', 'C1L.EXE', 'C2.EXE', 'C3.EXE', 'C23.ERR', 'LINK.EXE',
       'LIB.EXE', 'MAKE.EXE', 'EXEPACK.EXE', 'EXEMOD.EXE', 'EXEHDR.EXE']
LIBS = ['SLIBCR.LIB', 'MLIBCR.LIB', 'CLIBCR.LIB', 'LLIBCR.LIB', 'LIBH.LIB', 'EM.LIB', '87.LIB', 'SLIBFP.LIB',
        'MLIBFP.LIB', 'CLIBFP.LIB', 'LLIBFP.LIB', 'SLIBFA.LIB', 'MLIBFA.LIB', 'CLIBFA.LIB', 'LLIBFA.LIB']


# ------------------------------------------------------------------------------------- floppy images
def fat12_files(img):
    """{path: bytes} of a FAT12 floppy image."""
    bps, spc, reserved, nfats, nroot, _, _, spf = struct.unpack_from('<HBHBHHBH', img, 11)
    fat = img[reserved * bps:(reserved + spf) * bps]
    root = (reserved + nfats * spf) * bps
    data = root + nroot * 32
    csize = spc * bps

    def chain(c):
        while 2 <= c < 0xFF8:
            yield c
            v = struct.unpack_from('<H', fat, c * 3 // 2)[0]
            c = v >> 4 if c & 1 else v & 0xFFF

    def read(c, size=None):
        out = b''.join(img[data + (k - 2) * csize:data + (k - 1) * csize] for k in chain(c))
        return out if size is None else out[:size]

    def walk(entries, prefix, out):
        for i in range(0, len(entries) - 31, 32):
            e = entries[i:i + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5 or e[11] & 0x08:
                continue
            name = e[:8].decode('latin-1').rstrip()
            ext = e[8:11].decode('latin-1').rstrip()
            full = prefix + name + ('.' + ext if ext else '')
            first, size = struct.unpack_from('<HI', e, 26)
            if e[11] & 0x10:
                if name not in ('.', '..'):
                    walk(read(first), full + '/', out)
            else:
                out[full] = read(first, size)
        return out
    return walk(img[root:data], '', {})


def disks(src):
    """[(name, {path: bytes})] of the disk images in src (.7z archive or folder)."""
    images = []
    if os.path.isdir(src):
        for dirpath, _, names in os.walk(src):
            for n in sorted(names):
                if n.lower().endswith(('.img', '.ima')):
                    images.append((n, open(os.path.join(dirpath, n), 'rb').read()))
    else:
        try:
            import py7zr
        except ImportError:
            sys.exit('reading a .7z needs py7zr: pip install py7zr (or unpack it and give the folder)')
        tmp = tempfile.mkdtemp()
        try:
            with py7zr.SevenZipFile(src) as z:
                z.extractall(tmp)
            return disks(tmp)
        finally:
            shutil.rmtree(tmp)
    out = []
    for name, data in images:
        try:
            out.append((name, fat12_files(data)))
        except (struct.error, IndexError):
            print('skipped %s: not a floppy image' % name)
    return out


def install(src, dest, masm=True):
    found = disks(src)
    if not found:
        sys.exit('%s: no disk images' % src)
    dos = [(n, f) for n, f in found if 'CVP.EXE' not in f and 'API.LIB' not in f]      # not the OS/2 disks

    def pick(name):
        hits = [(n, f) for n, f in dos if name in f]
        hits.sort(key=lambda h: 'MAKE.EXE' not in h[1])      # LINK.EXE: the one beside MAKE.EXE
        return hits[0][1][name] if hits else None
    missing = []
    for folder, names in (('BIN', BIN), ('LIB', LIBS)):
        os.makedirs(os.path.join(dest, folder), exist_ok=True)
        for name in names:
            data = pick(name)
            if data is None:
                missing.append(name)
                continue
            open(os.path.join(dest, folder, name), 'wb').write(data)
    for n, f in dos:
        for path, data in f.items():
            for part, folder in (('INCLUDE/', 'INCLUDE'), ('STARTUP/', 'STARTUP')):
                if path.startswith(part):
                    out = os.path.join(dest, folder, path[len(part):])
                    os.makedirs(os.path.dirname(out), exist_ok=True)
                    open(out, 'wb').write(data)
    if missing:
        print('not on these disks: ' + ' '.join(missing))
    if not os.path.exists(os.path.join(dest, 'INCLUDE', 'STDIO.H')):
        sys.exit('the include files are missing: is the "Include Files and Startup Source Code" disk there?')
    if masm:
        out = os.path.join(dest, 'BIN', 'MASM.EXE')
        try:
            data = urllib.request.urlopen(MASM_URL, timeout=60).read()
        except OSError as e:
            print('MASM 5.10 not fetched (%s): put MASM.EXE in %s yourself' % (e, os.path.dirname(out)))
        else:
            if hashlib.sha256(data).hexdigest() != MASM_SHA256:
                sys.exit('MASM.EXE from %s is not the expected file' % MASM_URL)
            open(out, 'wb').write(data)
    where = '' if os.path.abspath(dest) == DEFAULT_MSC else ' MSC=%s' % dest
    print('Microsoft C 5.1 is in %s; build with: python3 tools/dosbuild.py make%s' % (os.path.relpath(dest), where))


# ------------------------------------------------------------------------------------- building
CONF = """[sdl]
output=surface
[dosbox]
memsize=16
[cpu]
core=dynamic
cycles=max
[mixer]
nosound=true
[speaker]
pcspeaker=false
tandy=off
[sblaster]
sbtype=none
[gus]
gus=false
[dos]
xms=true
ems=true
umb=true
"""


def sync(src, dst):
    """Copy the files of src that differ into dst, keeping their times (MAKE compares them)."""
    os.makedirs(dst, exist_ok=True)
    for n in os.listdir(src):
        a, b = os.path.join(src, n), os.path.join(dst, n.upper())
        if os.path.isfile(a) and not n.endswith('.md'):
            if not os.path.exists(b) or os.path.getmtime(a) != os.path.getmtime(b) or \
                    os.path.getsize(a) != os.path.getsize(b):
                shutil.copy2(a, b)


def make(msc, args, src=None, out=None, quiet=False):
    src = src or DOS
    out = out or os.path.join(ROOT, 'build', 'dos')
    msc = os.path.abspath(msc)
    if not has_compiler(msc):
        sys.exit('%s: no BIN\\MAKE.EXE in it; set it up with: python3 tools/dosbuild.py install ARCHIVE' % msc)
    sync(src, out)
    log = os.path.join(out, 'MAKE.LOG')
    if os.path.exists(log):
        os.remove(log)
    with open(os.path.join(out, 'RUN.BAT'), 'w', newline='\r\n') as f:
        f.write('@echo off\nmake %s MAKEFILE > MAKE.LOG\nexit\n' % ' '.join(args))
    with tempfile.NamedTemporaryFile('w', suffix='.conf', delete=False) as f:
        f.write(CONF)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    cmd = [os.environ.get('DOSBOX', 'dosbox'), '-conf', f.name,
           '-c', 'mount c "%s"' % msc, '-c', 'mount d "%s"' % out, '-c', 'd:',
           '-c', 'set PATH=C:\\BIN;Z:\\', '-c', 'set INCLUDE=C:\\INCLUDE', '-c', 'set LIB=C:\\LIB',
           '-c', 'set TMP=D:\\', '-c', 'RUN.BAT']
    try:
        subprocess.run(cmd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       timeout=int(os.environ.get('DOS_TIMEOUT', '600')))
    except FileNotFoundError:
        sys.exit('no DOSBox: install it, or set DOSBOX=/path/to/dosbox')
    except subprocess.TimeoutExpired:
        print('DOSBox did not finish in time')
    finally:
        os.unlink(f.name)
    text = open(log, encoding='latin-1').read().replace('\r', '') if os.path.exists(log) else ''
    if not quiet:
        sys.stdout.write(''.join(ln + '\n' for ln in text.split('\n') if ln.strip()))
        built = sorted(f for f in os.listdir(out) if f.endswith('.EXE'))
        sources = [deps[0] for t, deps in blocks(os.path.join(src, 'MAKEFILE')) if t.endswith('.OBJ') and deps]
        there = sum(os.path.exists(os.path.join(src, n)) for n in sources)
        print('in %s: %s (%s has %d of the %d sources)' % (os.path.relpath(out), ', '.join(built) or 'no programs yet',
                                                            os.path.relpath(src), there, len(sources)))
    bad = [ln for ln in text.split('\n') if ' error ' in ln or 'fatal error' in ln or ln.startswith('LINK : error')]
    return 1 if bad or not text else 0


# ------------------------------------------------------------------------------------- checking
MAINS = ['COVERT', 'INTRO', 'FINAL', 'GAME', 'TAC', 'CHASE', 'CODE', 'BUG']
FAR_BSS = {'FINAL': 0x1240, 'GAME': 0x1240}


def blocks(makefile):
    """[(target, [dependents])] of a MAKE description file, in order."""
    text = open(makefile).read().replace('\\\n', ' ')
    return [(m.group(1), m.group(2).split()) for m in
            re.finditer(r'^([A-Z0-9_]+\.(?:OBJ|EXE)):[ \t]*([^\n]*)$', text, re.M)]


def placeholders(src, dst):
    """A copy of src with a placeholder for each source and header the MAKEFILE names: the main modules
    call into MPSLIB, read the shared block and use the runtime; FINAL and GAME own the far buffer."""
    shutil.copytree(src, dst)
    headers = set()
    for target, deps in blocks(os.path.join(dst, 'MAKEFILE')):
        if not target.endswith('.OBJ') or not deps:
            continue
        name, first = target[:-4], deps[0]
        headers |= {d for d in deps[1:] if d.endswith('.H')}
        with open(os.path.join(dst, first), 'w') as f:
            if first.endswith('.ASM'):
                f.write("MPS_TEXT segment byte public 'CODE'\n        assume cs:MPS_TEXT\n"
                        "        public _mps_slot, _mps_far\n_mps_slot:\n        db 0EAh\n"
                        "        dw offset _mps_far, seg _mps_far\n_mps_far proc far\n        mov ax, 1\n"
                        "        ret\n_mps_far endp\nMPS_TEXT ends\n        end\n")
            elif name in MAINS:
                f.write('#include "COVERT.H"\n%sint main(void)\n{\n'
                        '    unsigned char far *env = *(unsigned char far * far *)0x004000F0L;\n'
                        '    char buf[20];\n    strcpy(buf, "covert");\n    strcat(buf, "!");\n'
                        '    mps_slot();\n    return env[0] + strlen(buf);\n}\n'
                        % ('char far g_far[0x%X];\n' % FAR_BSS[name] if name in FAR_BSS else ''))
            else:
                f.write('#include "COVERT.H"\nint %s_placeholder(void)\n{\n    return mps_far();\n}\n'
                        % name.lower())
    for h in headers:
        with open(os.path.join(dst, h), 'w') as f:
            f.write('#include <string.h>\nextern int far mps_slot(void);\nextern int far mps_far(void);\n'
                    if h == 'COVERT.H' else '/* placeholder */\n')


def segments(mapfile):
    """[(name, start, length)] of a LINK map."""
    text = open(mapfile, encoding='latin-1').read()
    return [(m.group(3), int(m.group(1), 16), int(m.group(2), 16)) for m in
            re.finditer(r'^ ([0-9A-F]{5})H [0-9A-F]{5}H ([0-9A-F]{5})H (\S+)', text, re.M)]


def layout(exe, mapfile):
    """What check compares: the order of the code and far segments, the stack, EXEPACK."""
    data = open(exe, 'rb').read()
    hdr = struct.unpack_from('<H', data, 8)[0] * 16
    sp, _, ip, cs = struct.unpack_from('<4H', data, 16)
    packed = data[hdr + cs * 16 + (14 if ip == 16 else 16):][:2] == b'RB'
    if packed:
        sp = struct.unpack_from('<H', data, hdr + cs * 16 + 8)[0]
    segs = [(n, ln) for n, _, ln in segments(mapfile) if n in ('MPS_TEXT', '_TEXT', 'FAR_BSS')]
    return [n for n, _ in segs], dict(segs).get('FAR_BSS'), sp, packed


def check(msc):
    tmp = tempfile.mkdtemp()
    try:
        src, out = os.path.join(tmp, 'src'), os.path.join(tmp, 'build')
        placeholders(os.path.join(ROOT, 'dos'), src)
        if make(msc, [], src=src, out=out, quiet=True):
            print(open(os.path.join(out, 'MAKE.LOG'), encoding='latin-1').read())
            return 1
        bad = 0
        progs = [t[:-4] for t, _ in blocks(os.path.join(src, 'MAKEFILE')) if t.endswith('.EXE')]
        for p in progs:
            exe, mp = os.path.join(out, p + '.EXE'), os.path.join(out, p + '.MAP')
            if not os.path.exists(exe):
                print('%-6s not built' % p)
                bad += 1
                continue
            order, far, sp, packed = layout(exe, mp)
            want = (['_TEXT', 'MPS_TEXT'] if p in ('COVERT', 'INTRO') else ['MPS_TEXT', '_TEXT']) + \
                (['FAR_BSS'] if p in FAR_BSS else [])
            ok = order == want and sp == 0x800 and packed == (p not in ('COVERT', 'INTRO')) and \
                far == FAR_BSS.get(p)
            bad += not ok
            print('%-6s %-5s %-28s stack %04X  %s' % (p, 'ok' if ok else 'WRONG', ' '.join(order), sp,
                                                      'EXEPACK' if packed else 'not packed'))
        return 1 if bad else 0
    finally:
        shutil.rmtree(tmp)


def has_compiler(d):
    return bool(d) and os.path.exists(os.path.join(d, 'BIN', 'MAKE.EXE'))


def find_msc(value):
    """MSC=value: the folder as given, else in dos/ or the repository."""
    tried = [os.path.abspath(value), os.path.join(DOS, value), os.path.join(ROOT, value)]
    for d in tried:
        if has_compiler(d):
            return d
    sys.exit('MSC=%s: no compiler there (looked for BIN/MAKE.EXE in %s)' % (value, ', '.join(dict.fromkeys(tried))))


def parse(args):
    """(compiler folder, the rest) from a command line where MSC=DIR, a compiler folder, "dos", the dos
    folder or its MAKEFILE may be anywhere; what is left goes to MAKE."""
    msc, rest = None, []
    for a in args:
        if a.upper().startswith('MSC='):
            msc = find_msc(a[4:])
        elif has_compiler(a) or has_compiler(os.path.join(DOS, a)):
            msc = os.path.abspath(a if has_compiler(a) else os.path.join(DOS, a))
        elif a.lower() in ('dos', 'makefile') or os.path.abspath(a) in (DOS, os.path.join(DOS, 'MAKEFILE')):
            continue                                       # dos/ is what gets built anyway
        elif os.path.isdir(a):
            sys.exit('%s: no compiler there (no BIN/MAKE.EXE)' % a)
        else:
            rest.append(a)
    if msc is None:
        if not has_compiler(DEFAULT_MSC):
            sys.exit('no compiler in %s: set it up with "python3 tools/dosbuild.py install ARCHIVE", or say where '
                     'it is with MSC=DIR' % os.path.relpath(DEFAULT_MSC))
        msc = DEFAULT_MSC
    return msc, rest


def main():
    a = sys.argv[1:]
    cmd = a[0] if a else ''
    if cmd == 'install' and len(a) >= 2:
        dest = [x[4:] for x in a[2:] if x.upper().startswith('MSC=')] + [x for x in a[2:] if not x.startswith(('-', 'MSC='))]
        install(a[1], dest[0] if dest else DEFAULT_MSC, masm='--no-masm' not in a)
    elif cmd == 'make':
        msc, rest = parse(a[1:])
        sys.exit(make(msc, rest))
    elif cmd == 'check':
        msc, rest = parse(a[1:])
        if rest:
            sys.exit('check takes no MAKE arguments: %s' % ' '.join(rest))
        sys.exit(check(msc))
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
