"""What fuzz.py and reduce.py share: drives with TempleOS's own compiler in
them, and both(): programs, compiled and run by TOSRUN's compiler and by it."""
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
WORK = os.path.join(ROOT, 'build', 'fuzz')
TOSRUN = os.environ.get('TOSRUN', os.path.join(ROOT, 'tosrun'))
PARTS = 6
sys.path.insert(0, os.path.join(ROOT, 'tools'))
from gen import PRE  # noqa: E402
from tosrunz import read_file  # noqa: E402

# What TempleOS's compiler needs so that it can run beside TOSRUN's, as a program.
CHANGES = {
    'AsmInit.HC': [(b'  adam_task->hash_table->next=cmp.asm_hash;\n', b'')],
    'CExts.HC': [(rb'(?m)^import .*\n', b''), (rb'\bCMP_TEMPLATES', b'OCMP_TEMPLATES'),
                 (rb'\Z', b'extern I64 ExeCmdLine(CCmpCtrl *cc);\n')],
    'CMisc.HC': [(rb'(?<!\w)_LAST_FUN\b', b'_OLAST_FUN')],
    'PrsVar.HC': [(rb'tmpad1=&dim;', b'tmpad1=dim;')],
    'Templates.HC': [(rb'\bCMP_TEMPLATES', b'OCMP_TEMPLATES')],
}


def ora(a):
    """TempleOS's compiler in the drive a, at ::/Ora: ora.HC includes it."""
    os.makedirs(a + '/Ora')
    for f in sorted(os.listdir(a + '/Compiler')):
        name = f[:-2] if f.endswith('.Z') else f
        if not name.endswith(('.HC', '.HH', '.DD')):
            continue
        t = read_file(a + '/Compiler/' + f).replace(b'\x1f', b' ')
        for old, new in CHANGES.get(name, []):
            t, n = re.subn(re.escape(old) if old.startswith(b'  ') else old, new, t)
            if not n:
                sys.exit('fuzz: %s is not the file that was expected' % name)
        open(a + '/Ora/' + name, 'wb').write(t)
    for f in os.listdir(HERE + '/ora'):
        shutil.copy(HERE + '/ora/' + f, a + '/Ora/' + f)


def drives(k):
    """The folder of TOSRUN number k: TempleOS without patches, and its compiler."""
    top = '%s/%d' % (WORK, k)
    if not (os.path.exists(top + '/ready') and os.path.isdir(top + '/C')):
        shutil.rmtree(top, ignore_errors=True)
        os.makedirs(top)
        r = subprocess.run([TOSRUN, '--install', top + '/C', '--no-patch'],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if r.returncode:
            sys.exit('fuzz: ' + r.stdout.decode('latin-1'))
        ora(top + '/C')
        open(top + '/ready', 'w').close()
    return top


def tosrun(k, prog, quit=100):
    p = subprocess.run([TOSRUN, '--headless', '--no-patch', '--quit', str(quit), '--root', drives(k), prog],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.stdout.decode('latin-1')


RUN = r'''Option(OPTf_WARN_UNUSED_VAR,OFF);
#include "::/Fz/%(fn)s/PRE"
I64 TPut(U8 *st) {return ExePutS(st);}
//TempleOS's code finds Fs at FS:[0], where TOSRUN has something else.
U0 TCaught() {Fs->catch_except=TRUE;}
I64 TExcept() {return Fs->except_ch;}
#include "::/Ora/ora"
#include "::/Ora/env"
U0 Both(I64 pass)
{
  I64 i; U8 buf[256]; CHashTable *old=Fs->hash_table;
  for (i=0;i<%(count)d;i++) {
    StrPrint(buf,"#include \"::/Fz/%(fn)s/T%%d\";",i);
    "\n@%%d@",i;
    try {
      if (pass) OPut(buf); else TPut(buf);
    } catch {
      Fs->hash_table=old;
      " exc=%%Q\n",&Fs->except_ch;
      Fs->catch_except=TRUE;
    }
    "\n@@\n";
  }
}
OFile("::/Ora/types.HC");
OPut("Option(OPTf_WARN_UNUSED_VAR,OFF);\n#include \"::/Fz/%(fn)s/PRE\";");
Both(0);
"\n=====\n";
Both(1);
'''


def both(srcs, fn, k, quit=100, rename=False):
    """The output of each program, [(by TOSRUN's compiler, by TempleOS's)], and all of it."""
    top = drives(k)
    d = '%s/C/Fz/%s' % (top, fn)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    for i, s in enumerate(srcs):
        open('%s/T%d.HC' % (d, i), 'w').write(re.sub(r'\bT\d+(?=[_"])', 'T%d' % i, s) if rename else s)
    open(d + '/PRE.HC', 'w').write(PRE)
    open(d + '/Run.HC', 'w').write(RUN % dict(fn=fn, count=len(srcs)))
    out = tosrun(k, d + '/Run.HC', quit)
    shutil.rmtree(d, ignore_errors=True)
    a, _, b = out.partition('\n=====\n')

    def norm(t):
        if 'Task "' in t:
            t = t[:t.index('Task "')] + ' FAULT' + t[t.index(' exc='):] if ' exc=' in t else t
        return re.sub(r'\bT\d+:', '', t)

    def parse(t):
        return {int(m.group(1)): norm(m.group(2)) for m in re.finditer(r'\n@(\d+)@(.*?)\n@@\n', t, re.S)}
    A, B = parse(a), parse(b)
    return [(A.get(i), B.get(i)) for i in range(len(srcs))], out


def same(a, b):
    """Equal, but for the last bits of F64s, or refused by both."""
    if a == b or ('ERROR' in a and 'ERROR' in b):
        return True
    x, y = a.split(), b.split()
    return len(x) == len(y) and all(
        i == j or (i.startswith('f=') and j.startswith('f=') and abs(int(i[2:], 16) - int(j[2:], 16)) < 64)
        for i, j in zip(x, y))
