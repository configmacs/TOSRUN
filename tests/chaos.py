#!/usr/bin/env python3
"""tests/chaos.py --- call the functions of the kernel and of Adam at random,
with nonsense for arguments.

    tests/chaos.py SEED [SEEDS [CALLS]] [show] [long] [fails] [cpu=N] [from=N]

SEEDS runs (default 60), six side by side, of CALLS calls (default 100)
each.  Every call has a task of its own (tests/chaos/Chaos.HC).  It may
end in any exception, but TOSRUN must go on: after each call its modes, a
fresh task and Adam's heaps are looked at.  Reported are those that leave
trouble behind, can't be ended, end TOSRUN, or make it stand still; what
such a run printed goes to build/chaos/bad_SEED.txt.

show   print each call; from=N with CALLS 1 repeats call N alone
long   only functions that take a text, and long ones for them
fails  one of the first 40 allocations of each call fails (the TOSRUN that
       tests/nomem.py makes for itself is used)
cpu=N  all on that CPU

A call like DelTree("../../..") must not reach your files, so each run is
inside a sandbox (bwrap, "bubblewrap") in which only its own folder in
build/chaos can be written.  Without bwrap this does nothing.
"""
import concurrent.futures as cf
import os
import queue
import re
import shutil
import signal
import subprocess
import sys
import time

from scratch import ROOT, TOSRUN

WORK = os.path.join(ROOT, 'build', 'chaos')
FRESH = os.path.join(WORK, 'fresh')
CHAOS = os.path.join(ROOT, 'tests', 'chaos', 'Chaos.HC')
STILL = float(os.environ.get('STILL', 13))      # seconds without a new call
LIMIT = os.environ.get('LIMIT', '1500000')      # KB of memory for a run
PARTS = 6
folders = queue.Queue()


def look(top):
    """All files below top: size and time of each."""
    res = {}
    for d, ds, fs in os.walk(top):
        for f in fs + [x + '/' for x in ds]:
            st = os.lstat(d + '/' + f.rstrip('/'))
            res[d[len(top):] + '/' + f] = None if f.endswith('/') else (st.st_size, st.st_mtime_ns)
    return res


def restore(top, fresh):
    """The folder as it was: what one run left there must not matter to the next."""
    now, src, dst = look(top + '/C'), FRESH + '/C', top + '/C'
    for f in sorted(now, reverse=True):
        if f not in fresh or now[f] != fresh[f]:
            if f.endswith('/') and f not in fresh:
                shutil.rmtree(dst + f, ignore_errors=True)
            elif not f.endswith('/') and os.path.lexists(dst + f):
                os.unlink(dst + f)
    for f in sorted(fresh):
        if f.endswith('/'):
            os.makedirs(dst + f, exist_ok=True)
    for f in fresh:
        if not f.endswith('/') and now.get(f) != fresh[f]:
            shutil.copy2(src + f, dst + f)
    shutil.rmtree(top + '/tmp', ignore_errors=True)
    os.makedirs(top + '/tmp')


def children(pid):
    out = []
    try:
        for t in os.listdir('/proc/%d/task' % pid):
            for c in open('/proc/%d/task/%s/children' % (pid, t)).read().split():
                out.append(int(c))
                out += children(int(c))
    except OSError:
        pass
    return out


def run(tosrun, fresh, seed, start, calls, defs):
    top = folders.get()
    try:
        os.makedirs(top + '/C', exist_ok=True)
        restore(top, fresh)
        os.makedirs(top + '/C/Chaos/T')
        shutil.copy(CHAOS, top + '/C/Chaos/Chaos.HC')
        with open(top + '/C/Chaos/Go.HC', 'w') as f:
            f.write('#define SEED %d\n#define FROM %d\n#define CNT %d\n%s#include "::/Chaos/Chaos"\n' % (seed, start, calls, defs))
        log, out = top + '/C/Chaos/T/last.LOG', top + '/out.txt'
        cmd = ['bash', '-c', 'ulimit -d %s; ulimit -f 400000; ulimit -c 0; exec "$@"' % LIMIT, '-',
               'bwrap', '--ro-bind', '/', '/', '--dev', '/dev', '--proc', '/proc',
               '--bind', top, top, '--setenv', 'TMPDIR', top + '/tmp', '--unshare-pid', '--unshare-ipc', '--unshare-net',
               '--die-with-parent', '--chdir', top,
               tosrun, '--headless', '--quit', '100', '--cpus', '3', '--root', top, '::/Chaos/Go.HC']
        p = subprocess.Popen(cmd, stdout=open(out, 'wb'), stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        last, t0, still = None, time.time(), False
        while p.poll() is None:
            time.sleep(0.2)
            try:
                m = os.stat(log).st_mtime_ns
            except OSError:
                m = 0
            if m != last:
                last, t0 = m, time.time()
            elif time.time() - t0 > STILL:
                still = True
                for c in children(p.pid):       # where is it?
                    try:
                        if os.readlink('/proc/%d/exe' % c) == os.path.realpath(tosrun):
                            os.kill(c, signal.SIGQUIT)
                    except OSError:
                        pass
                time.sleep(1)
                p.kill()
                p.wait()
        text = open(out, 'rb').read().decode('latin-1')
        try:
            call = open(log, 'rb').read().decode('latin-1')
        except OSError:
            call = '(none)'
        bad = still or re.search(r'^TROUBLE', text, re.M) or not re.search(r'END \d+ calls', text) or p.returncode
        return seed, bad, still, p.returncode, call, text
    finally:
        folders.put(top)


def main():
    words = [a for a in sys.argv[1:] if not a.isdigit()]
    n = [int(a) for a in sys.argv[1:] if a.isdigit()]
    opts = dict(w.split('=') for w in words if '=' in w)
    if not 1 <= len(n) <= 3 or set(opts) - {'cpu', 'from'} or set(words) - {'show', 'long', 'fails'} - set(k + '=' + v for k, v in opts.items()):
        sys.exit(__doc__)
    if not shutil.which('bwrap'):
        sys.exit('chaos: this needs bwrap (bubblewrap): the calls may delete files')
    first, seeds, calls = (n + [60, 100][len(n) - 1:])[:3]
    defs = ''.join('#define %s\n' % d for d, on in (('SHOW', 'show' in words), ('LONG_TEXT', 'long' in words),
                                                    ('FAILS 40', 'fails' in words)) if on)
    if 'cpu' in opts:
        defs += '#define CPU %d\n' % int(opts['cpu'])
    tosrun = TOSRUN
    if 'fails' in words:
        import nomem
        nomem.build()
        tosrun = nomem.TOSRUN
    shutil.rmtree(FRESH, ignore_errors=True)
    os.makedirs(FRESH)
    if subprocess.run([TOSRUN, '--headless', '--quit', '30', '--root', FRESH, '-e', '1;'],
                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
        sys.exit('chaos: could not install TempleOS in ' + FRESH)
    fresh = look(FRESH + '/C')
    for i in range(PARTS):
        folders.put('%s/%d' % (WORK, i + 1))
    trouble = 0
    with cf.ThreadPoolExecutor(PARTS) as ex:
        for f in cf.as_completed([ex.submit(run, tosrun, fresh, s, int(opts.get('from', 0)), calls, defs)
                                  for s in range(first, first + seeds)]):
            seed, bad, still, rc, call, text = f.result()
            if 'show' in words:
                print(text[-6000:])
            if not bad:
                continue
            trouble += 1
            with open('%s/bad_%d.txt' % (WORK, seed), 'w') as o:
                o.write(text)
            what = 'stands still' if still else 'trouble' if re.search(r'^TROUBLE', text, re.M) else 'died'
            print('seed %d: %s, status %s, at %s' % (seed, what, rc, call[:300]))
            for l in [l for l in text.split('\n') if 'TROUBLE' in l or l.startswith('tosrun: ') and 'canvas' not in l][:4]:
                print('    ' + l[:300])
            sys.stdout.flush()
    print('%d runs: %d with trouble' % (seeds, trouble))
    sys.exit(1 if trouble else 0)


if __name__ == '__main__':
    main()
