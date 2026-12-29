#!/usr/bin/env python3
"""tests/nomem.py --- what TOSRUN does when it runs out of memory.

    tests/nomem.py [-j PARTS] [-s STEP] [-c] [-l] [OPERATION ...]

Real memory never runs out at the same place twice, so this makes a TOSRUN
of its own in build/nomem, from the present sources, in which a task can
say: my N-th allocation from here fails.  tests/nomem/Fail.HC has a
number of operations (compile a file, copy a folder, ...) and does each
with its 1st, 2nd, 3rd ... allocation failing, until it gets through.
Each time the exception 'OutMem' must come out, or the operation goes on;
no fault, no broken heap, nothing left locked: afterwards the operation
must work as before, and no memory of Adam's may be gone.

-s STEP takes every STEP-th allocation (1: all of them; without -s some
1500 of an operation), -j says how many TOSRUNs run side by side (8), -l
lists the operations, and -c shows at the end which C functions that
allocate memory failed nowhere.

The operations Start and Made are others: TOSRUN starts and runs a line, and
TOSRUN makes a program (-o), with one allocation of the whole process failing,
which one is in TOSRUN_FAIL_AT.  It must end by itself: with a message and an
exit status, or having done all it was told to.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from scratch import Drives, ROOT

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(ROOT, 'build', 'nomem')
TOSRUN = os.path.join(WORK, 'tosrun')
PROG = os.path.join(HERE, 'nomem', 'Fail.HC')
SECS = 300

# A task's user_data says it: this in the upper half, the number of
# allocations that still are left in the lower one.
HOOK = '''
#ifndef TOSRUN_RT
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
/* tests/nomem.py: does this allocation fail?  It notes the way that led here. */
static long fail_at = -1, fail_count;
int fail_now(void) {
  if (fail_at < 0) fail_at = getenv("TOSRUN_FAIL_AT") ? atol(getenv("TOSRUN_FAIL_AT")) : 0;
  if (fail_at) {
    const long n = __atomic_add_fetch(&fail_count, 1, __ATOMIC_RELAXED);
    if (n != fail_at) return 0;
    extern char __executable_start[], etext[];
    dprintf(2, "nomem: number %ld fails:", n);
    void **f = __builtin_frame_address(0);
    for (int i = 0; i < 8 && f && (char *)f[1] > __executable_start && (char *)f[1] < etext; i++, f = f[0]) dprintf(2, " %p", f[1]);
    dprintf(2, "\\n");
    return 1;
  }
  if (!Fs || Fs == adam_task || !Fs->stk) return 0;
  if ((U64)Fs->user_data >> 32 != 0xFA11FA11 || !(U32)Fs->user_data) return 0;
  Fs->user_data--;
  if ((U32)Fs->user_data) return 0;
  static int fd = -2;
  if (fd == -2) fd = getenv("TOSRUN_FAILED") ? open(getenv("TOSRUN_FAILED"), O_WRONLY | O_CREAT | O_APPEND, 0600) : -1;
  extern char __executable_start[], etext[];
  void **f = __builtin_frame_address(0), *way[12] = {0};
  for (int i = 0; i < 12 && f && (char *)f[1] > __executable_start && (char *)f[1] < etext; i++, f = f[0]) way[i] = f[1];
  if (fd >= 0 && write(fd, way, sizeof way) < 0) fd = -1;
  return 1;
}
void *__real_malloc(size_t n), *__real_calloc(size_t n, size_t size), *__real_realloc(void *p, size_t n);
char *__real_strdup(const char *s);
void *__wrap_malloc(size_t n) { return fail_now() ? NULL : __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t size) { return fail_now() ? NULL : __real_calloc(n, size); }
void *__wrap_realloc(void *p, size_t n) { return fail_now() ? NULL : __real_realloc(p, n); }
char *__wrap_strdup(const char *s) { return fail_now() ? NULL : __real_strdup(s); }
#endif
'''
def put(path, where, what, after=True):
    """Put a text into the copy of a source, behind (before) another one."""
    path = os.path.join(WORK, 'source', path)
    with open(path, encoding='utf-8') as f:
        s = f.read()
    if s.count(where) != 1:
        sys.exit('nomem: %s has changed: where is "%s"?' % (path, where.strip()))
    with open(path, 'w', encoding='utf-8') as f:
        f.write(s.replace(where, where + what if after else what + where))


def build():
    """The present sources with that in them; only what changed is compiled."""
    new = os.path.join(WORK, 'new')
    shutil.rmtree(new, ignore_errors=True)
    os.makedirs(new)
    old = os.path.join(WORK, 'source')
    was = os.path.join(WORK, 'was')         # the sources as they came from here
    same = os.path.isdir(was) and not subprocess.run(
        ['diff', '-rq', os.path.join(ROOT, 'source'), was], stdout=subprocess.DEVNULL).returncode
    if same and os.path.exists(TOSRUN) and os.path.getmtime(TOSRUN) > os.path.getmtime(__file__):
        shutil.rmtree(new)
        return
    shutil.rmtree(old, ignore_errors=True)
    shutil.rmtree(was, ignore_errors=True)
    shutil.rmtree(new)
    for d in ('source', 'patches', 'lisp', 'tools'):
        shutil.rmtree(os.path.join(WORK, d), ignore_errors=True)
        shutil.copytree(os.path.join(ROOT, d), os.path.join(WORK, d))
    shutil.copy2(os.path.join(ROOT, 'build.sh'), WORK)
    put('kernel/mem.c', '__attribute__((noreturn)) static void out_of_memory(U64 size) {', HOOK, after=False)
    put('kernel/mem.c', 'static CMemUsed *block_new(CHeapCtrl *hc, I64 size, int how) {\n',
        '#ifndef TOSRUN_RT\n  if (fail_now()) out_of_memory(size);\n#endif\n')
    put('kernel/mem.c', 'U8 *disk_mem_new(I64 size) {\n', '#ifndef TOSRUN_RT\n  if (fail_now()) out_of_memory(size);\n#endif\n')
    put('hc/prs_exp.c', 'void *palloc(Prs *p, I64 size) {\n', '#ifndef TOSRUN_RT\n  int fail_now(void);\n'
        '  if (fail_now()) throw_(CH8("OutMem"));\n#endif\n')
    put('kernel/mend.c', '  Entry **p = place(t), *e = spare;\n  if (*p) return TRUE;\n', '  e = NULL;       /* a new one each time: it can fail */\n')
    put('../build.sh', 'LIBS="', '-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=strdup ')
    r = subprocess.run([os.path.join(WORK, 'build.sh')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if 'built ./tosrun' not in r.stdout:
        sys.exit('nomem: ' + '\n'.join(l for l in r.stdout.splitlines() if not l.startswith('cc ')))
    shutil.copytree(os.path.join(ROOT, 'source'), was)


def operations():
    with open(PROG, encoding='latin-1') as f:
        return re.findall(r'^Bool Op(\w+)\(', f.read(), re.M)


def run(root, c_drive, op, step, failed):
    """One operation in a TOSRUN of its own: (its line, what is wrong)."""
    shutil.copytree(os.path.dirname(c_drive), root, symlinks=True)
    work = os.path.join(root, 'D')
    os.mkdir(work)
    shutil.copy2(PROG, os.path.join(work, 'Fail.HC'))
    with open(os.path.join(work, 'One.HC'), 'w') as f:
        f.write('#include "Fail"\nMain("%s",&Op%s,%d);\n' % (op, op, step))
    env = dict(os.environ)
    if failed:
        env['TOSRUN_FAILED'] = failed
    try:
        out = subprocess.run([TOSRUN, '--headless', '--root', root, '--mount', work, 'D:/One.HC'],
                             env=env, cwd=work, timeout=SECS, stdin=subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT).stdout.decode('utf-8', 'replace')
    except subprocess.TimeoutExpired as e:
        out = (e.stdout or b'').decode('utf-8', 'replace') + '\n@bad does not come to its end\n'
    line, bad = '', []
    lines = out.splitlines()
    for i, l in enumerate(lines):
        if '@end ' in l:            # RawPrint() text can be in front of it
            line = l.split('@end ')[1]
        elif '@bad ' in l:
            bad.append(l.split('@bad ')[1])
        elif re.match(r'Fault:0x|!!! ', l):
            bad.append(' '.join(x.strip() for x in lines[i:i + 14] if x.strip())[:900])
    if not line and not bad:
        bad.append('TOSRUN ended there: ' + out[-300:])
    shutil.rmtree(root, ignore_errors=True)
    return op, line, bad


MADE = 'I64 Sum(I64 n) {I64 i,s=0; for (i=0;i<n;i++) s+=i; return s;}\n"made %d\\n",Sum(100);\n'


def whole(kind, drives, top, runs, parts):
    """Start or Made: what went wrong, and a line about it."""
    def one(n):
        d = os.path.join(top, '%s%d' % (kind, n))
        os.mkdir(d)
        with open(os.path.join(d, 'P.HC'), 'w') as f:
            f.write(MADE)
        prog = os.path.join(d, 'p')
        what = ['-e', '"it runs\\n";'] if kind == 'Start' else ['--mount', d, '-o', prog, os.path.join(d, 'P.HC')]
        env = dict(os.environ, TOSRUN_FAIL_AT=str(n), XDG_RUNTIME_DIR=d)
        try:
            p = subprocess.run([TOSRUN, '--headless', '--cpus', '2'] + drives.args() + what, env=env, cwd=d, timeout=10,
                               stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            out, err = p.stdout.decode('latin-1'), p.stderr.decode('latin-1')
            failed = 'nomem: number' in err
            if p.returncode < 0 or 'Fault' in out + err:
                return n, failed, 'signal %d or a fault' % -p.returncode, out + err
            if p.returncode:
                more = [l for l in (out + err).splitlines() if l.strip() and not l.startswith('nomem:')]
                return n, failed, '' if more else 'status %d, and it says nothing' % p.returncode, out + err
            if kind == 'Start':
                return n, failed, '' if 'it runs' in out else 'status 0, but it did not run', out + err
            r = subprocess.run([prog], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=5) if os.path.exists(prog) else None
            return n, failed, '' if r and r.stdout == b'made 4950\n' else 'status 0, but a wrong program', out + err
        except subprocess.TimeoutExpired as e:
            return n, True, 'no end', ((e.stdout or b'') + (e.stderr or b'')).decode('latin-1')
        finally:
            shutil.rmtree(d, ignore_errors=True)
    lo, hi = 1, 1 << 24                        # how many are there?
    while lo < hi:
        mid = (lo + hi + 1) // 2
        lo, hi = (mid, hi) if one(mid)[1] else (lo, mid - 1)
    nums = sorted(set(range(1, runs // 2)) | {1 + i * lo // runs for i in range(runs)})      # the first ones, and some of all
    with ThreadPoolExecutor(parts) as ex:
        res = list(ex.map(one, nums))
    return '%d allocations, %d of them failed' % (lo, len(nums)), ['at %d: %s: %s' % (n, w, ' | '.join(t.split('\n'))[-300:]) for n, _, w, t in res if w]


WHOLE = ('Start', 'Made')


def coverage(folder):
    """The C functions with an allocation that never failed."""
    allocs = (r'\b(M|C|AM|AC)Alloc(Ident|Aligned)?\(|\bA?StrNew\(|\bMStrPrint\(|\bStrPrintJoin\(|\bneed_mem\(|\bgrown\(|\bpalloc\(|'
              r'\b(m|c|re)alloc\(|\bstrdup\(')
    ways = set()
    for name in os.listdir(folder):
        with open(os.path.join(folder, name), 'rb') as f:
            data = f.read()
        for i in range(0, len(data) - 95, 96):
            ways.add(data[i:i + 96])
    addrs = sorted({int.from_bytes(w[i:i + 8], 'little') - 1 for w in ways for i in range(0, 96, 8)} - {-1})
    r = subprocess.run(['addr2line', '-f', '-i', '-e', TOSRUN], input='\n'.join(hex(a) for a in addrs), stdout=subprocess.PIPE, text=True)
    seen = set(r.stdout.splitlines()[0::2])
    missing = []
    for d in ('kernel', 'hc'):
        folder = os.path.join(ROOT, 'source', d)
        for name in sorted(os.listdir(folder)):
            if not name.endswith('.c') or name == 'obj.c':
                continue
            fun = None
            with open(os.path.join(folder, name), encoding='utf-8') as f:
                for n, l in enumerate(f, 1):
                    m = re.match(r'(?!static_|#|//|/\*| )[\w *]*?\b(\w+)\([^;]*(\{|,)\s*(/\*.*)?$', l)
                    if m:
                        fun = m.group(1)
                    if l[0] in ' \t' and re.search(allocs, l) and fun and fun not in seen:
                        if (name, fun) not in missing:
                            missing.append((name, fun))
    return len(ways), missing


def main():
    args, parts, step, cover = sys.argv[1:], 8, 0, False
    while args and args[0].startswith('-'):
        a = args.pop(0)
        if a == '-j':
            parts = int(args.pop(0))
        elif a == '-s':
            step = int(args.pop(0))
        elif a == '-c':
            cover = True
        elif a == '-l':
            print(' '.join(WHOLE + tuple(operations())))
            return
        else:
            sys.exit(__doc__)
    ops = list(WHOLE) + operations()
    first = ('Errors', 'Reports', 'Find')       # these take longest
    ops = [op for op in ops if op in first] + [op for op in ops if op not in first]
    for a in args:
        if a not in ops:
            sys.exit('nomem: no operation %s; -l lists them' % a)
    build()
    trouble = 0
    with Drives() as drives, tempfile.TemporaryDirectory(prefix='tosrun-nomem-') as top:
        failed = os.path.join(top, 'failed')
        os.mkdir(failed)
        for op in args or ops:                  # each of these runs is a TOSRUN of its own: not beside the others
            if op in WHOLE:
                line, bad = whole(op, drives, top, 250, parts)
                print('%-5s %-10s %s' % ('BAD' if bad else 'ok', op, line), flush=True)
                for b in bad[:10]:
                    print('      ' + b, flush=True)
                trouble += bool(bad)
        with ThreadPoolExecutor(parts) as ex:
            jobs = [ex.submit(run, os.path.join(top, op), drives.dir, op, step, os.path.join(failed, op) if cover else None)
                    for op in args or ops if op not in WHOLE]
            for j in jobs:
                op, line, bad = j.result()
                print('%-5s %-10s %s' % ('BAD' if bad else 'ok', op, line), flush=True)
                for b in bad[:10]:
                    print('      ' + b, flush=True)
                trouble += bool(bad)
        if cover:
            n, missing = coverage(failed)
            print('%d ways to an allocation failed.  Never failed in:' % n)
            for name in sorted({m[0] for m in missing}):
                print('  %-12s %s' % (name, ' '.join(f for m, f in missing if m == name)))
    print('%d operations: %d with trouble' % (len(args or ops), trouble))
    sys.exit(1 if trouble else 0)


if __name__ == '__main__':
    main()
