#!/usr/bin/env python3
"""tests/fuzz/fuzz.py --- random HolyC programs, compiled by TOSRUN's compiler
and by TempleOS's own, which runs inside TOSRUN: where do they differ?

    fuzz.py [-g 1] SEED [SEEDS [COUNT]]   COUNT (300) programs for each of
                                          SEEDS (6) seeds from SEED on
    fuzz.py [-g 1] -r SEED INDEX          a short program, made from that one,
                                          on which they still differ
    fuzz.py [-g 1] -p SEED INDEX          print that one
    fuzz.py -f FILE.HC [FUN]              a file of your own: its output from
                                          both, and the code of its function FUN
    fuzz.py -k [NAME ...]                 functions of the kernel, TOSRUN's in C
                                          against TempleOS's own, with random
                                          arguments (kernel/NAME.HC)

The programs are gen2.py's (functions, classes, pointers, goto, switch,
...), with -g 1 those of gen.py (long expressions), with -g 3 those of
gen3.py (exceptions, lock, typecasts of arrays, side effects), with -g 4
those of gen4.py (branches, loops, goto, switch, what nothing gets to),
and with -g 5 those of gen5.py (F64s in variables).  Six TOSRUNs run side
by side, each with drives of its own in build/fuzz, and with --no-patch,
as TempleOS's compiler has no patches.  Its sources are those in disk/lite
(common.py says what is changed).  README.md says which differences are
known and stay.
"""
import multiprocessing
import os
import queue
import shutil
import sys
from concurrent.futures import ThreadPoolExecutor

from common import HERE, PARTS, both, drives, same, tosrun


def make(gen, seed, i):
    if gen == 1:
        from gen import Gen
        return Gen(seed * 100000 + i, name='T%d' % i, side=seed % 2 > 0, reg=seed % 4 > 1).make()
    if gen == 3:
        from gen3 import Gen
    elif gen == 4:
        from gen4 import Gen
    elif gen == 5:
        from gen5 import Gen
    else:
        from gen2 import Gen
    return Gen(seed * 100000 + i, name='T%d' % i).make()


def first(a, b):
    """The first values that differ."""
    x, y = (a or 'nothing').split(), (b or 'nothing').split()
    for i in range(min(len(x), len(y))):
        if not same(x[i], y[i]):
            return 'TOSRUN %s, TempleOS %s (value %d of %d)' % (x[i], y[i], i + 1, len(x))
    return '%d values from TOSRUN, %d from TempleOS' % (len(x), len(y))


def part(k, gen, seeds, count, lock, total):
    for seed in seeds:
        res, out = both([make(gen, seed, i) for i in range(count)], 'f%d' % seed, k)
        bad = [i for i, (a, b) in enumerate(res) if a is None or b is None or not same(a, b)]
        with lock:
            total[0] += count
            total[1] += len(bad)
            total[2] += sum(1 for a, b in res if a and 'ERROR' in a)
            for i in bad[:20]:
                print('seed %d program %d: %s' % (seed, i, first(*res[i])), flush=True)
            if not any(b for a, b in res):
                print('seed %d: %s' % (seed, out[-1500:]))


def kernel(names):
    free = queue.Queue()
    for k in range(PARTS):
        free.put(k + 1)

    def one(name):
        k = free.get()
        try:
            d = drives(k) + '/C/Dif'
            shutil.rmtree(d, ignore_errors=True)
            shutil.copytree(HERE + '/kernel', d)
            t = tosrun(k, d + '/%s.HC' % name, 100)
            shutil.rmtree(d, ignore_errors=True)
            return [l for l in t.split('\n') if l.strip() and l != 'compiled' and not l.startswith(('tosrun: ', '-- '))]
        finally:
            free.put(k)
    names = names or sorted(f[:-3] for f in os.listdir(HERE + '/kernel') if not f.endswith('Part.HC') and f not in ('Common.HC', 'Orc.HC'))
    with ThreadPoolExecutor(PARTS) as ex:
        for name, out in zip(names, ex.map(one, names)):
            print('%-8s %s' % (name, out[-1] if out else 'printed nothing'))
            print(''.join('    %s\n' % l[:200] for l in out[:-1][:30]), end='', flush=True)


def main():
    a = sys.argv[1:]
    gen = 2
    if a[:1] == ['-g']:
        gen, a = int(a[1]), a[2:]
    if a[:1] == ['-f'] and len(a) > 1:
        top, fun = drives(1), a[2:]
        open(top + '/C/Own.HC', 'wb').write(open(a[1], 'rb').read())
        open(top + '/C/OwnRun.HC', 'w').write(
            'Option(OPTf_WARN_UNUSED_VAR,OFF);\n#include "::/Own"\n' + ('Uf("%s");\n' % fun[0] if fun else '') +
            '#include "::/Ora/ora"\n#include "::/Ora/env"\nOFile("::/Ora/types.HC");\n"\\n===== TempleOS\\n";\n'
            'OPut("Option(OPTf_WARN_UNUSED_VAR,OFF);\\n#include \\"::/Own\\";");\n' +
            ('CHashFun *zf=HashFind("%s",o_hash,HTT_FUN); Un(zf->exe_addr,MSize(zf->exe_addr));\n' % fun[0] if fun else ''))
        t = tosrun(1, top + '/C/OwnRun.HC', 60)
        print('===== TOSRUN\n' + ''.join(l + '\n' for l in t.split('\n') if l != 'compiled' and not l.startswith('tosrun: ')))
    elif a[:1] == ['-k']:
        kernel(a[1:])
    elif a[:1] in (['-r'], ['-p']) and len(a) == 3:
        src = make(gen, int(a[1]), int(a[2]))
        if a[0] == '-p':
            print(src)
        else:
            import reduce
            print(reduce.reduce(src, 'r%s_%s' % (a[1], a[2]), 60))
    elif 1 <= len(a) <= 3 and all(x.isdigit() for x in a):
        seed, seeds, count = int(a[0]), int((a + [6, 6])[1]), int(a[2]) if len(a) > 2 else 300
        lock, total = multiprocessing.Lock(), multiprocessing.Array('l', 3)
        jobs = [multiprocessing.Process(target=part, args=(k + 1, gen, range(seed + k, seed + seeds, PARTS), count, lock, total))
                for k in range(min(PARTS, seeds))]
        for j in jobs:
            j.start()
        for j in jobs:
            j.join()
        print('%d programs: %d differ, %d refused' % tuple(total))
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
