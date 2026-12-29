#!/usr/bin/env python3
"""tests/qemu.py --- run a HolyC program in TempleOS itself, in QEMU.

    tests/qemu.py [-i IMAGE] [-t SECONDS] [-f DIR] FILE.HC ...

TOSRUN is to do what TempleOS does, and this asks TempleOS.  What the
program prints is printed here.  A test that says "as in TempleOS" can be
run like this, too: it finds out if that is so.

IMAGE is a disk image that starts TempleOS from C:, a FAT32 partition, like
TempleOS.IMG and TempleOSLite.IMG by TempleOS's author; without -i it is the
one that the variable TEMPLEOS_IMG names.  It stays as it is: a copy in
build/qemu gets a ~/Once.HC, which takes the program from QEMU, runs it,
and sends back the text of its window.  That copy is made once.  A CD, too,
can be IMAGE, if it has that ~/Once.HC: tests/aot.py makes one.

In a program, Say(fmt,...) sends text at once, and SendFile(name) sends a
file, which goes to DIR (-f).  -t limits the time (60), -m is the memory
in MB (2048), and -c the number of CPUs (2).

Needs qemu-system-x86_64, qemu-img, mcopy (mtools), and is slow without KVM.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(ROOT, 'build', 'qemu')

ONCE = r'''//tests/qemu.py: runs the program that QEMU was given as opt/tosrun/prog
U8 *FwFile(U8 *name,I64 *_size)
{//A file of QEMU's firmware configuration, or NULL.
  I64 i,n=0,size,sel;
  U8 st[56],*b;
  OutU16(0x510,0);
  for (i=0;i<4;i++) n=n<<8+InU8(0x511);
  if (n!='UMEQ') return NULL; //not in QEMU
  n=0;
  OutU16(0x510,0x19);
  for (i=0;i<4;i++) n=n<<8+InU8(0x511);
  while (n-->0) {
    size=0; sel=0;
    for (i=0;i<4;i++) size=size<<8+InU8(0x511);
    for (i=0;i<2;i++) sel=sel<<8+InU8(0x511);
    for (i=0;i<2;i++) InU8(0x511);
    for (i=0;i<56;i++) st[i]=InU8(0x511);
    if (!StrCmp(st,name)) {
      OutU16(0x510,sel);
      b=MAlloc(size+1);
      for (i=0;i<size;i++) b[i]=InU8(0x511);
      b[size]=0;
      *_size=size;
      return b;
    }
  }
  return NULL;
}
U0 Send(U8 *b,I64 n) {while (n-->0) OutU8(0xE9,*b++);}
U0 Say(U8 *fmt,...)
{
  U8 *st=StrPrintJoin(NULL,fmt,argc,argv);
  Send(st,StrLen(st));
  Free(st);
}
U0 SendFile(U8 *name)
{
  I64 size=0;
  U8 *b=FileRead(name,&size);
  if (!b) size=-1;
  Say("\n@FILE %s %d\n",name,size);
  if (b) Send(b,size);
  Free(b);
}
U0 QemuRun()
{
  I64 size;
  U8 *b=FwFile("opt/tosrun/prog",&size);
  if (!b) return;
  while (!Bt(&sys_run_level,RLf_ADAM_SERVER)) //until then an error stops TempleOS
    Sleep(10);
  "\n@BEGIN@\n";
  try
    ExePutS2(b,"T:/Prog.HC");
  catch {
    "\nException: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  "\n@END@\n";
  Free(b);
  if (b=DocSave(DocPut,&size)) {
    Say("\n@TEXT %d\n",size);
    Send(b,size);
  }
  Say("\n@DONE@\n");
  OutU32(0xF4,0); //QEMU ends
}
QemuRun;
'''


def first_part(f):
    """Where the first FAT32 partition starts, in bytes."""
    f.seek(0)
    mbr = f.read(512)
    for i in range(4):
        e = mbr[446 + 16 * i:462 + 16 * i]
        if e[4] in (0x0B, 0x0C):
            return struct.unpack('<I', e[8:12])[0] * 512
    sys.exit('qemu: there is no FAT32 partition on that disk')


def is_cd(image):
    with open(image, 'rb') as f:
        f.seek(0x8000)
        return f.read(6)[1:] == b'CD001'


def disk(image):
    """The copy with ~/Once.HC in it."""
    if is_cd(image):
        return image
    st = os.stat(image)
    key = '%s %d %d %s' % (os.path.abspath(image), st.st_size, st.st_mtime_ns, ONCE)
    raw = os.path.join(WORK, hashlib.sha256(key.encode()).hexdigest()[:16] + '.raw')
    if os.path.exists(raw):
        return raw
    os.makedirs(WORK, exist_ok=True)
    new = raw + '.new%d' % os.getpid()
    once = new + '.HC'
    try:
        subprocess.run(['qemu-img', 'convert', '-O', 'raw', image, new], check=True)
        with open(new, 'rb') as f:
            at = first_part(f)
        with open(once, 'w') as f:
            f.write(ONCE)
        subprocess.run(['mcopy', '-o', '-i', '%s@@%d' % (new, at), once, '::/Home/Once.HC'], check=True,
                       env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
        os.replace(new, raw)
    finally:
        for f in (new, once):
            if os.path.exists(f):
                os.remove(f)
    return raw


class Qmp:
    """QEMU's monitor."""

    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.settimeout(5)
        self.s.connect(path)
        self.f = self.s.makefile('r')
        self.f.readline()
        self.do('qmp_capabilities')

    def do(self, name, **args):
        self.s.sendall(json.dumps({'execute': name, 'arguments': args}).encode() + b'\n')
        while True:
            r = json.loads(self.f.readline())
            if 'error' in r:
                raise OSError(r['error'])
            if 'return' in r:
                return r['return']


def boot(raw, prog, secs, mem, cpus):
    """What the program sent, and whether TempleOS came to the end of it."""
    d = tempfile.mkdtemp(prefix='run-', dir=WORK)
    out, mon, text = (os.path.join(d, x) for x in ('out', 'mon', 'text'))
    cmd = ['qemu-system-x86_64', '-m', str(mem), '-smp', str(cpus), '-display', 'none', '-nic', 'none',
           '-drive', 'file=%s,format=raw,%s' % (raw, 'media=cdrom' if is_cd(raw) else 'snapshot=on'),
           '-debugcon', 'file:' + out, '-global', 'isa-debugcon.iobase=0xe9',
           '-device', 'isa-debug-exit,iobase=0xf4,iosize=0x04',
           '-fw_cfg', 'name=opt/tosrun/prog,file=' + os.path.abspath(prog),
           '-qmp', 'unix:%s,server=on,wait=off' % mon, '-no-reboot']
    if os.access('/dev/kvm', os.W_OK):
        cmd.insert(1, '-enable-kvm')
    p = subprocess.Popen(cmd, env=dict(os.environ, TMPDIR=d), stderr=subprocess.PIPE)
    t0, q, picked = time.time(), None, False
    try:
        while time.time() - t0 < secs and p.poll() is None:
            time.sleep(.05)
            if picked or not os.path.exists(mon):
                continue
            try:                       # the boot loader asks for the drive
                q = q or Qmp(mon)
                q.do('pmemsave', val=0xB8000, size=4000, filename=text)
                if b'Selection:' in open(text, 'rb').read()[::2]:
                    q.do('send-key', keys=[{'type': 'qcode', 'data': '1'}])
                    picked = True
            except (OSError, ValueError):
                pass
    finally:
        if p.poll() is None:
            p.terminate()
        err = p.communicate()[1].decode(errors='replace').strip()
        data = open(out, 'rb').read() if os.path.exists(out) else b''
        shutil.rmtree(d)
    if err:
        print('qemu: ' + err, file=sys.stderr)
    return data, b'\n@DONE@\n' in data


def plain(t):
    """The text of a document: of its $ codes, only the text of links and such."""
    def code(m):
        if m[0] == b'$$':
            return b'$'
        text = re.match(rb'\$(?:TX|LK|MA|TR|BT)[^,"]*,"((?:[^"\\]|\\.)*)"', m[0])
        return text[1].replace(b'\\"', b'"') if text else b''

    t = re.sub(rb'\$\$|\$[A-Z]{2}(?:"(?:[^"\\]|\\.)*"|[^$"])*\$', code, t)
    return t.replace(b'\x1f', b' ').decode('latin-1')


def run(image, prog, secs=60, mem=2048, cpus=2):
    """Runs the file: its output, the files it sent {name: bytes}, and whether it came to its end."""
    data, done = boot(disk(image), prog, secs, mem, cpus)
    files, said, text, pos = {}, b'', '', 0
    for m in iter(lambda: re.compile(rb'\n@(FILE (\S+)|TEXT) (-?\d+)\n').search(data, pos), None):
        said += data[pos:m.start()]
        pos = m.end() + max(0, int(m[3]))
        if m[2]:
            if int(m[3]) >= 0:
                files[m[2].decode('latin-1')] = data[m.end():pos]
        else:
            text = plain(data[m.end():pos])
            i = text.rfind('@BEGIN@\n') + 8
            j = text.rfind('\n@END@')
            text = text[i:j if j >= i else None]
    said += data[pos:]
    said = said.replace(b'\n@DONE@\n', b'').decode('latin-1')
    return said + text, files, done


def main():
    a = argparse.ArgumentParser(usage=__doc__)
    a.add_argument('prog', nargs='+')
    a.add_argument('-i', default=os.environ.get('TEMPLEOS_IMG'))
    a.add_argument('-t', type=float, default=60)
    a.add_argument('-f')
    a.add_argument('-m', type=int, default=2048)
    a.add_argument('-c', type=int, default=2)
    a = a.parse_args()
    if not a.i:
        sys.exit('qemu: which disk image? -i IMAGE, or TEMPLEOS_IMG')
    bad = 0
    for prog in a.prog:
        if len(a.prog) > 1:
            print('== ' + prog, flush=True)
        text, files, done = run(a.i, prog, a.t, a.m, a.c)
        print(text.rstrip('\n'))
        for name, b in files.items():
            if a.f:
                os.makedirs(a.f, exist_ok=True)
                open(os.path.join(a.f, os.path.basename(name)), 'wb').write(b)
            print('%s: %d bytes' % (name, len(b)))
        if not done:
            bad = 1
            print('qemu: it did not come to its end in %g s' % a.t, file=sys.stderr)
    return bad


if __name__ == '__main__':
    sys.exit(main())
