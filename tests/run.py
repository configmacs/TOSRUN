#!/usr/bin/env python3
"""tests/run.py --- TOSRUN's tests.

    tests/run.py [-j N] [-v] [TEST.HC ...]

Each test is a HolyC file in tests/ that TOSRUN runs (tosrun --headless
TEST.HC), with a header of // lines that say what to expect:

    //test: what it tests
    //args: --cpus 4              more tosrun options
    //folder: D                   an empty Linux folder of its own, as drive D:, where it starts
    //type: S;{ENTER}             keys to type (--type) once the program runs
    //expect: TEXT                a line of output that contains TEXT ...
    //expect-re: REGEX            ... or matches REGEX; in this order
    //rc: 1                       the exit status (default 0)
    //secs: 30                    the time limit (default 40)
    //mem: 1000                   so many MB for TOSRUN's data (ulimit -d), not all that there is
    //needs: 3000                 so many MB must be available on this computer: else the test
                                  waits for them a little, and is skipped; with //mem: about
                                  that many less what TOSRUN itself never really uses of them

Output is the program's text plus the debugger's.  With no tests named,
all of tests/*.HC run, a few at a time, on a fresh TempleOS.  They share
its C:, and each start reads the text files there: a test that writes some
and deletes them does that on B:, or in a //folder.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

from scratch import Drives, TOSRUN

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
# For a //folder.  Some tests make thousands of files and folders there: on many disks that takes minutes.
FAST = '/dev/shm' if os.access('/dev/shm', os.W_OK) else None


def header(path):
    t = {'test': '', 'args': [], 'type': None, 'expect': [], 'rc': 0, 'folder': None, 'secs': 40, 'mem': 0, 'needs': 0}
    with open(path, encoding='latin-1') as f:
        for line in f:
            m = re.match(r'//(test|args|type|expect|expect-re|folder|rc|secs|mem|needs):\s?(.*?)\s*$', line)
            if not m:
                break
            k, v = m.groups()
            if k == 'args':
                t['args'] += v.split()
            elif k == 'expect':
                t['expect'].append((False, v))
            elif k == 'expect-re':
                t['expect'].append((True, v))
            elif k in ('rc', 'secs', 'mem', 'needs'):
                t[k] = int(v)
            else:
                t[k] = v
    if not t['needs']:
        t['needs'] = t['mem'] - 300
    return t


def available():
    """The computer's memory that programs can have, in MB."""
    with open('/proc/meminfo') as f:
        return int(re.search(r'^MemAvailable:\s*(\d+)', f.read(), re.M).group(1)) // 1024


def run(path, drives):
    t = header(path)
    t0 = time.time()
    while t['needs'] > available():
        if time.time() > t0 + 10:
            return path, t, time.time() - t0, None, ''
        time.sleep(0.2)
    cmd = [TOSRUN, '--headless', '--quit', str(t['secs'])] + drives.args(t['args']) + t['args']
    folder = tempfile.mkdtemp(prefix='tosrun-test-', dir=FAST) if t['folder'] else None
    if folder:
        cmd += ['--mount', t['folder'] + ':' + folder]
    if t['type']:
        cmd += ['--wait', '0.3', '--type', t['type']]
    cmd.append(path)
    if t['mem']:
        cmd = ['sh', '-c', 'ulimit -d %d; exec "$@"' % (t['mem'] * 1000), 'sh'] + cmd
    t0 = time.time()
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           timeout=t['secs'] + 20, cwd=ROOT)
        out, rc = p.stdout.decode('utf-8', 'replace'), p.returncode
    except subprocess.TimeoutExpired as e:
        out, rc = (e.stdout or b'').decode('utf-8', 'replace'), 'timeout'
    secs = time.time() - t0
    if folder:
        shutil.rmtree(folder, ignore_errors=True)
    lines = out.splitlines()
    problems = []
    i = 0
    for is_re, want in t['expect']:
        while i < len(lines):
            hit = re.search(want, lines[i]) if is_re else want in lines[i]
            i += 1
            if hit:
                break
        else:
            problems.append('missing %s%r' % ('regex ' if is_re else '', want))
            i = 0
            break
    if rc != t['rc']:
        problems.append('exit status %s, not %s' % (rc, t['rc']))
    return path, t, secs, problems, out


def main():
    args = sys.argv[1:]
    jobs, verbose = 4, False
    while args and args[0].startswith('-'):
        a = args.pop(0)
        if a == '-j':
            jobs = int(args.pop(0))
        elif a == '-v':
            verbose = True
        else:
            sys.exit(__doc__)
    if not os.path.exists(TOSRUN):
        sys.exit('no %s: run ./build.sh' % TOSRUN)
    tests = [os.path.abspath(a) for a in args] or sorted(
        os.path.join(HERE, f) for f in os.listdir(HERE) if f.endswith('.HC'))
    failed = skipped = 0
    with Drives() as drives, ThreadPoolExecutor(jobs) as ex:
        for path, t, secs, problems, out in ex.map(lambda p: run(p, drives), tests):
            name = os.path.basename(path)
            if problems is None:
                skipped += 1
                print('skip %-14s %5.1fs  it needs %d MB of memory, and %d are available' % (
                    name, secs, t['needs'], available()))
            elif problems:
                failed += 1
                print('FAIL %-14s %5.1fs  %s' % (name, secs, t['test']))
                for p in problems:
                    print('       ' + p)
                print('       --- output (last 25 lines):')
                for line in out.splitlines()[-25:]:
                    print('       | ' + line)
            else:
                print('ok   %-14s %5.1fs  %s' % (name, secs, t['test']))
                if verbose:
                    for line in out.splitlines():
                        print('       | ' + line)
    left = ', %d skipped' % skipped if skipped else ''
    print(('%d of %d failed' % (failed, len(tests)) if failed else 'all %d passed' % (len(tests) - skipped)) + left)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
