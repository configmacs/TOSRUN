#!/usr/bin/env python3
"""tests/aot.py --- TempleOS's own compiler builds TempleOS, in TOSRUN: is each
byte as in TempleOS?

    tests/aot.py [-i IMAGE] [PART ...]

Cmp() runs TempleOS's compiler from its source, which is in disk/lite as
TempleOS's author left it.  These PARTs build the compiler and the kernel,
.BIN and .MAP files, side by side, each with fresh drives:

source   with Cmp(), and the compiler a second time in the same task
binary   with the compiler that is in TempleOS, Compiler.BIN.Z, by Load();
         and with the one that this has just built
tasks    the compiler, in eight tasks at the same time; and then in twelve
         that are killed at their work, one after the other
patched  the compiler, in a TempleOS that has TOSRUN's patches
distro   a CD, with ::/Misc/DoDistro.HC: each file on it is as on the drive

What comes out must be what TempleOS 5.03 itself makes of the same source.
SHA256 has that, from TempleOS in QEMU.  The only thing that may differ is
the time in the kernel, and it is taken out here.

-i IMAGE asks TempleOS again (tests/qemu.py says what IMAGE is, and what it
needs), and compares with its files themselves.  Then it starts the CD, too,
and TempleOS's compiler has to build itself there.
"""
import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import qemu
from scratch import ROOT, TOSRUN

sys.path.insert(0, os.path.join(ROOT, 'tools'))
from tosrunz import read_file  # noqa: E402

SHA256 = {
    'Compiler.BIN': '4d8791a7f2077dc94bb4fecf03b7913fcfc2e9191abfedc80be90d66c4bec16d',
    'Compiler.MAP': '52b075cd54c710e6c98cc401023127ad8c16b26a86c778a33e753ffccd7d195e',
    'Kernel.BIN': '28c53845a324e080da4be6747b477cefa043f71ad4c70114f0d2ebca31d8e1c3',
    'Kernel.MAP': '153a7718a79a8c671bcde4f79afcda94df5213f2d464fbbac2f0db24c9619ce3',
    'CDKernel.BIN': '54c6ecb71550b069abdd02020bd23eb9e5ca5fd48663b98be8b12c2ca2fe2d45',
}
TIME = slice(0x34, 0x3C)            # sys_compile_time, in the kernel

# The heap starts with zeros, for the bytes that a .BIN file has between its
# parts are what was in memory.  The kernel's source asks how it is to be
# configured (Kernel/KStart16.HC): RAM for drive B, and no more questions.
# It also takes over from which CD drive TempleOS was installed.
START = r'''sys_heap_init_val=0; sys_heap_init_flag=TRUE;
U0 Kernel(U8 *map,U8 *bin)
{
  In("CB\nScale2Mem(2048,0x40000)\nT \n\n\n\n");
  "\nKernel: %d errors\n",Cmp("/Kernel/Kernel",map,bin);
}
U0 Compiler(U8 *map,U8 *bin)
{
  "\nCompiler: %d errors\n",Cmp("/Compiler/Compiler",map,bin);
}
'''
TOSRUN_START = 'Cd("C:/Home"); blkdev.ins_base0=0x170;\n' + START
SOURCE = r'''Compiler("C:/Tmp/Compiler.MAP.Z","C:/Tmp/Compiler.BIN.Z");
Compiler("C:/Tmp/Compiler2.MAP.Z","C:/Tmp/Compiler2.BIN.Z");
Kernel("C:/Tmp/Kernel.MAP.Z","C:/Tmp/Kernel.BIN.Z");
'''
# What a module exports goes to the task's symbols: from then on its Cmp() is the one.
LOADED = r'''Cd("C:/Compiler");
"loaded: %%d\n",Load("%(name)s")!=NULL;
#include "/Compiler/CompilerB.HH"
extern Bool Option(I64 num,Bool val);
"%%d\n",Cmp("/Compiler/Compiler","C:/Tmp/%(to)s.MAP.Z","C:/Tmp/%(to)s.BIN.Z");
In("CB\nScale2Mem(2048,0x40000)\nT \n\n\n\n");
"\n%%d\n",Cmp("/Kernel/Kernel","C:/Tmp/K%(to)s.MAP.Z","C:/Tmp/K%(to)s.BIN.Z");
'''
BINARY = LOADED % dict(name='Compiler', to='Compiler') + LOADED % dict(name='C:/Tmp/Compiler', to='Compiler2')
TASKS = r'''I64 done=0,bad=0,i,mem=0;
CTask *t;
U0 Job(I64 n)
{
  U8 *st=MStrPrint("C:/Tmp/Compiler%d.BIN.Z",n);
  I64 i;
  for (i=0;i<2;i++)
    if (Cmp("/Compiler/Compiler",,st)) lock bad++;
  Free(st);
  lock done++;
}
U0 Endless(I64 n)
{
  U8 *st=MStrPrint("C:/Tmp/E%d.BIN.Z",n);
  while (TRUE) Cmp("/Compiler/Compiler",,st);
}
DocMax;
for (i=0;i<8;i++) Spawn(&Job,i,"Job",i%mp_cnt);
while (done<8) Sleep(1);
"errors: %d\n",bad;
for (i=0;i<12;i++) {
  t=Spawn(&Endless,i,"Endless",i%mp_cnt);
  Sleep(20+i*7);
  Kill(t);
  if (i==2) mem=sys_data_bp->used_u8s+sys_code_bp->used_u8s;
}
"killed: %d\n",i;
if (sys_data_bp->used_u8s+sys_code_bp->used_u8s-mem<16*1024*1024) "their memory is back\n";
Compiler("C:/Tmp/Compiler.MAP.Z","C:/Tmp/Compiler.BIN.Z");
'''
COMPILER = 'Compiler("C:/Tmp/Compiler.MAP.Z","C:/Tmp/Compiler.BIN.Z");\n'
DISTRO = r'''Cd("C:/");
ExeFile("C:/Misc/DoDistro");
"\nChk: %d\n",DskChk(MountFile("C:/Tmp/MyDistro.ISO.C"));
Copy("C:/0000Boot/0000Kernel.BIN.C","C:/Tmp/CDKernel.BIN.Z");
Copy("C:/Compiler/Compiler.BIN.Z","C:/Tmp");
'''
# What the same gives in TempleOS
CD_KERNEL = r'''Cd("C:/");
In("TB\nScale2Mem(2048,0x40000)\nT \n\n\n\n");
BootDVDIns;
Copy("C:/0000Boot/0000Kernel.BIN.C","C:/Tmp/CDKernel.BIN.Z");
'''
ON_CD = r'''Copy("/Compiler","B:/");
"\nOn the CD: %d errors\n",Cmp("/Compiler/Compiler","B:/C.MAP.Z","B:/C.BIN.Z");
SendFile("B:/C.BIN.Z");
'''
C, K = ('Compiler.BIN', 'Compiler.MAP'), ('Kernel.BIN', 'Kernel.MAP')
PARTS = {   # the program, what it prints, and its files: which of TempleOS's they must be
    'source': (SOURCE, 'Compiler: 0 errors', dict(zip(C, C), **dict(zip(K, K)), **{'Compiler2.BIN': C[0], 'Compiler2.MAP': C[1]})),
    'binary': (BINARY, 'loaded: 1', dict(zip(C, C), **{'KCompiler.BIN': K[0], 'KCompiler.MAP': K[1], 'Compiler2.BIN': C[0],
                                                      'Compiler2.MAP': C[1], 'KCompiler2.BIN': K[0], 'KCompiler2.MAP': K[1]})),
    'tasks': (TASKS, 'their memory is back', dict(zip(C, C), **{'Compiler%d.BIN' % i: C[0] for i in range(8)})),
    'patched': (COMPILER, 'Compiler: 0 errors', dict(zip(C, C))),
    'distro': (DISTRO, 'Chk: 0', {C[0]: C[0], 'CDKernel.BIN': 'CDKernel.BIN'}),
}


def timeless(name, b):
    if 'Kernel.BIN' in name and len(b) > TIME.stop:
        b = bytearray(b)
        b[TIME] = bytes(TIME.stop - TIME.start)
    return bytes(b)


def in_qemu(image, prog, cnt):
    """The files that a program sends from TempleOS."""
    with tempfile.NamedTemporaryFile('w', suffix='.HC') as f:
        f.write(prog)
        f.flush()
        out, files, done = qemu.run(image, f.name, 120)
    if not done or len(files) != cnt:
        sys.exit('aot: TempleOS did not come to its end:\n' + out[-3000:])
    return {os.path.basename(n)[:-2]: b for n, b in files.items()}


def templeos(image):
    """What TempleOS makes."""
    names = C + K + ('CDKernel.BIN',)
    return in_qemu(image, START + SOURCE + CD_KERNEL + ''.join('SendFile("C:/Tmp/%s.Z");\n' % n for n in names), len(names))


def redsea(image):
    """The files of an ISO.C file, {path: bytes}, read as TempleOS's Kernel/BlkDev/FileSysRedSea.HC says."""
    b = open(image, 'rb').read()
    at = 88 * 512                       # behind what each CD starts with, and the boot loader
    assert b[at + 3] == 0x88 and b[at + 510:at + 512] == b'\x55\xAA'
    start, blks, root = struct.unpack_from('<3q', b, at + 8)
    assert (start, len(b)) == (88, (start + blks) * 512)
    files = {}

    def folder(at, path):
        size = struct.unpack_from('<q', b, at + 48)[0]
        for i in range(at + 128, at + size, 64):        # behind "." and ".."
            attr, name, clus, size = struct.unpack_from('<H38s2q', b, i)
            name = path + name.split(b'\0')[0].decode('latin-1')
            if not attr:
                break
            if attr & 0x10:
                folder(clus * 512, name + '/')
            elif not attr & 0x100:                      # not deleted
                files[name] = b[clus * 512:clus * 512 + size]

    folder(root * 512, '')
    return files


def cd(c, right, boot):
    """What is wrong with the CD that DoDistro made of drive c?"""
    iso, distro, bad = c + '/Tmp/MyDistro.ISO.C', c + '/Distro/', []
    if not os.path.exists(iso):
        return ['there is no CD']
    files, there = redsea(iso), {}
    for d, _, names in os.walk(distro):
        for n in names:
            there[os.path.join(d, n)[len(distro):]] = open(os.path.join(d, n), 'rb').read()
    for n in sorted(set(files) | set(there)):
        if files.get(n) != there.get(n):
            bad.append('CD: %s is not as on the drive' % n)
    if len(files) < 200 or '0000Boot/0000Kernel.BIN.C' not in files:
        bad.append('CD: only %d files' % len(files))
    if boot and not bad:
        b = in_qemu(iso, 'sys_heap_init_val=0; sys_heap_init_flag=TRUE;\n' + ON_CD, 1)['C.BIN']
        if b != right['Compiler.BIN']:
            bad.append('CD: the compiler that it builds is not that of TempleOS')
    return bad


def part(name, right):
    """The differences, and what it printed."""
    prog, says, files = PARTS[name]
    top = tempfile.mkdtemp(prefix='tosrun-aot-')
    c, patch = os.path.join(top, 'C'), [] if name == 'patched' else ['--no-patch']
    try:
        root = ['--root', top]
        subprocess.run([TOSRUN, '--install', c, '--light'] + root + patch, check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        open(top + '/Prog.HC', 'w').write(TOSRUN_START + prog)
        if name == 'distro':                # the CD does what tests/qemu.py asks for
            open(c + '/Home/Once.HC', 'w').write(qemu.ONCE)
        p = subprocess.run([TOSRUN, '--headless', '--quit', '60'] + root + patch + [top + '/Prog.HC'],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = p.stdout.decode('latin-1')
        bad = []
        if p.returncode or says not in out:
            bad.append('status %d, and "%s" is %sthere' % (p.returncode, says, '' if says in out else 'not '))
        for f, want in files.items():
            path = '%s/Tmp/%s.Z' % (c, f)
            if not os.path.exists(path):
                bad.append(f + ' is not there')
                continue
            b = timeless(want, read_file(path))
            if isinstance(right[want], str):
                if hashlib.sha256(b).hexdigest() != right[want]:
                    bad.append('%s is not that of TempleOS (%d bytes)' % (f, len(b)))
            elif b != right[want]:
                n = sum(x != y for x, y in zip(b, right[want]))
                bad.append('%s: %d bytes, %d in TempleOS, %d differ' % (f, len(b), len(right[want]), n))
        if name == 'distro':
            bad += cd(c, right, not isinstance(right[C[0]], str))
        return bad, out, len(files)
    finally:
        shutil.rmtree(top, ignore_errors=True)


def main():
    a = argparse.ArgumentParser(usage=__doc__)
    a.add_argument('-i')
    a.add_argument('part', nargs='*')
    a = a.parse_args()
    right = SHA256
    if a.i:
        right = {n: timeless(n, b) for n, b in templeos(a.i).items()}
        for n, b in sorted(right.items()):
            h = hashlib.sha256(b).hexdigest()
            print("    '%s': '%s'," % (n, h) + ('' if SHA256.get(n) == h else '   # not the one in here'))
    names = a.part or list(PARTS)
    failed = 0
    with ThreadPoolExecutor(5) as ex:
        for name, (bad, out, n) in zip(names, ex.map(lambda x: part(x, right), names)):
            print('%s %-8s %d files' % ('FAIL' if bad else 'ok  ', name, n))
            if bad:
                failed += 1
                print('     ' + '\n     '.join(bad) + '\n' + out[-2000:])
    if a.i and 'distro' in names and not failed:
        print('the CD starts in QEMU, and its compiler builds itself there')
    print('%d of %d failed' % (failed, len(names)) if failed else 'all %d passed' % len(names))
    return failed > 0


if __name__ == '__main__':
    sys.exit(main())
