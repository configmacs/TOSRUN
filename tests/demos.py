#!/usr/bin/env python3
"""tests/demos.py --- start every TempleOS demo, game and app; report trouble.

    tests/demos.py [-j N] [-s SECS] [-o DIR] [-a ARGS] [PATTERN ...]

Each program runs for SECS seconds (default 6) as tosrun -e '#include
"::/Demo/Games/Talons.HC"' would run it, headless; a program that
prints a compiler error or an exception, or takes TOSRUN down, is
reported with the first such line.  With -o, each program's text and a
picture of the screen at the end go to DIR.  -a gives TOSRUN more options,
like -a '--view=-200,-150,1040,780'.  PATTERNs (substrings of the
TempleOS path, like Games/ or Talons) pick programs.

Programs that are known to report trouble, and why, are in KNOWN: they
are listed as "known", not "BAD".  The programs run on a fresh TempleOS,
so what they write is gone afterwards.
"""
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

from scratch import Drives, TOSRUN

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# Files in these folders are programs; the rest of a folder may be
# helpers that a program includes, data, or documents.
DIRS = ['Demo', 'Demo/Games', 'Demo/Graphics', 'Demo/Asm', 'Demo/MultiCore',
        'Demo/Snd', 'Demo/Lectures', 'Demo/Dsk']
APPS = 'Apps'          # Apps/X/Run.HC.Z
KNOWN = {}
BAD = re.compile(r'ERROR|Except:|Segmentation|Panic|Undefined|Unhandled|tosrun:|Fault:')


def programs(a_drive):
    out = []
    for d in DIRS:
        for f in sorted(os.listdir(os.path.join(a_drive, d))):
            if f.endswith('.HC.Z') or f.endswith('.HC'):
                out.append('::/%s/%s' % (d, re.sub(r'\.Z$', '', f)))
    apps = os.path.join(a_drive, APPS)
    for a in sorted(os.listdir(apps)):
        for run in ('Run.HC.Z', 'Run.HC'):
            if os.path.exists(os.path.join(apps, a, run)):
                out.append('::/%s/%s/Run.HC' % (APPS, a))
                break
    return out


def run(prog, secs, outdir, more, drives):
    cmd = [TOSRUN, '--headless', '--cpus', '4', '--quit', str(secs)] + more + drives.args(more) + [
           '-e', 'Cd("%s");#include "%s";' % (os.path.dirname(prog), prog)]
    name = prog.replace('::/', '').replace('/', '_')
    if outdir:
        cmd[1:1] = ['--shot', os.path.abspath(os.path.join(outdir, name + '.png'))]
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           timeout=secs + 30, cwd=ROOT)
        out, rc = p.stdout.decode('utf-8', 'replace'), p.returncode
    except subprocess.TimeoutExpired as e:
        out, rc = (e.stdout or b'').decode('utf-8', 'replace'), 'hung'
    if outdir:
        with open(os.path.join(outdir, name + '.txt'), 'w') as f:
            f.write(out)
    bad = next((l.strip() for l in out.splitlines() if BAD.search(l)), '')
    return prog, rc, bad


def main():
    args = sys.argv[1:]
    jobs, secs, outdir, more = 6, 6, None, []
    while args and args[0].startswith('-'):
        a = args.pop(0)
        if a == '-j':
            jobs = int(args.pop(0))
        elif a == '-s':
            secs = float(args.pop(0))
        elif a == '-o':
            outdir = args.pop(0)
            os.makedirs(outdir, exist_ok=True)
        elif a == '-a':
            more += args.pop(0).split()
        else:
            sys.exit(__doc__)
    trouble = known = 0
    with Drives() as drives, ThreadPoolExecutor(jobs) as ex:
        progs = [p for p in programs(drives.dir) if not args or any(a in p for a in args)]
        for prog, rc, bad in ex.map(lambda p: run(p, secs, outdir, more, drives), progs):
            if rc == 0 and not bad:
                print('ok    %s' % prog)
            elif prog in KNOWN and rc == 0:
                known += 1
                print('known %-42s %s' % (prog, KNOWN[prog]))
            else:
                trouble += 1
                print('BAD   %-42s rc=%s %s' % (prog, rc, bad[:110]))
    print('%d programs: %d with trouble, %d known' % (len(progs), trouble, known))
    sys.exit(1 if trouble else 0)


if __name__ == '__main__':
    main()
