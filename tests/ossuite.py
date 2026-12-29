#!/usr/bin/env python3
"""tests/ossuite.py --- TempleOS's own test suite, ::/Misc/OSTestSuite.HC.

    tests/ossuite.py [-j PARTS] [-n TIMES] [-a ARGS] [-l] [STEP ...]

The suite plays some 170 programs with keys and the mouse as a user
would: each step starts one in a window of its own, sends it messages
and ends it.  Here its steps are dealt out to PARTS TempleOSes (default
8) side by side, each with fresh drives of its own.  A step is reported
as BAD if its window had a compiler error or an exception in it, or if
it doesn't come to its end.  STEPs (names as in the suite, like Talons)
pick some of them; "Reports" is the group at the suite's end that works
in one window.  -n repeats everything, -a gives TOSRUN more options, like
-a '--cpus 1', and -l lists the names.
"""
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor

from scratch import Drives, ROOT, TOSRUN

sys.path.insert(0, os.path.join(ROOT, 'tools'))
from tosrunz import read_file  # noqa: E402

STUCK = 60      # seconds for one step; the longest takes about ten
KNOWN = {'MorseCode': 'Except::'}       # "throw; //exit program" is how it ends

# DeathWait() waits for the program's end and types "Exit;"; in between,
# this one looks at what the window has in it.
LOOK = rb'''
U0 OsLook(CTask *task)
{
  CDoc *doc;
  U8 *st,*st2,*st3;
  if (TaskValidate(task) && (doc=DocPut(task))) {
    st=DocSave(doc);
    st2=st;
    while (st3=StrFirstOcc(st2,"\n")) {
      *st3=0;
      if (StrFind("Except:",st2)||StrFind("ERROR:",st2))
        "@bad %s\n",st2;
      st2=st3+1;
    }
    Free(st);
  }
}
Bool OsDeathWait(CTask **_task,Bool send_exit=FALSE)
{
  if (send_exit && TaskValidate(*_task)) {
    TaskWait(*_task,TRUE);
    OsLook(*_task);
  }
  return DeathWait(_task,send_exit);
}
#define DeathWait OsDeathWait
'''


def suite(a_drive):
    """What comes before the steps, and the steps: [(name, code)]."""
    src = read_file(os.path.join(a_drive, 'Misc', 'OSTestSuite.HC.Z'))
    head, tail = src.split(b'U0 OSTestSuite()', 1)
    # The progress bars would cover what a step draws; its name goes to us.
    head = LOOK + re.sub(rb'(?s)U0 TS\(U8 \*desc\).*?\n}\n',
                         b'U0 TS(U8 *desc)\n{\n  "@step %s\\\\n",desc;\n}\n', head)
    body = tail[tail.index(b'ts_i=0;') + 7:tail.index(b'  ProgressBarsRst')]
    single, group = body.split(b'  task=User;\n')
    steps = [(re.search(rb'TS\("([^"]*)"', s).group(1).decode(), s)
             for s in re.split(rb'(?=  TS\()', single) if s.strip()]
    return head, steps + [('Reports', b'  task=User;\n' + group)]


def part(root, head, steps, more):
    """Run these steps in one TempleOS: [(step, what is wrong)]."""
    prog = os.path.join(root, 'Part.HC')
    with open(prog, 'wb') as f:
        f.write(head + b'U0 OSTestSuite()\n{\n  CTask *task=NULL;\n' +
                b''.join(code for _, code in steps) + b'  "@end %X\\n",task;\n}\nOSTestSuite;\n')
    p = subprocess.Popen([TOSRUN, '--headless', '--root', root] + more + [prog],
                         stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    lines = queue.Queue()

    def reader():
        for l in p.stdout:
            lines.put(l.decode('utf-8', 'replace').strip())
        lines.put(None)
    threading.Thread(target=reader, daemon=True).start()
    bad, step, ended = [], steps[0][0], False
    while True:
        try:
            l = lines.get(timeout=STUCK)
        except queue.Empty:
            bad.append((step, 'does not come to its end'))
            p.kill()
            break
        if l is None:
            break
        if l.startswith('@step '):
            step = l[6:]
        elif l.startswith('@end'):
            ended = True
        elif re.search(r'^@bad |Except:|ERROR:|Panic|tosrun: (?!C:)', l):
            if KNOWN.get(step, '\n') not in l:
                bad.append((step, re.sub(r'^@bad ', '', l)[:150]))
    p.wait()
    if not bad and (p.returncode or not ended):
        bad.append((step, 'TOSRUN ended there, rc=%s' % p.returncode))
    return bad


def main():
    args = sys.argv[1:]
    parts, times, more, only_list = 8, 1, [], False
    while args and args[0].startswith('-'):
        a = args.pop(0)
        if a == '-j':
            parts = int(args.pop(0))
        elif a == '-n':
            times = int(args.pop(0))
        elif a == '-a':
            more += args.pop(0).split()
        elif a == '-l':
            only_list = True
        else:
            sys.exit(__doc__)
    trouble = 0
    with Drives() as drives, tempfile.TemporaryDirectory(prefix='tosrun-ossuite-') as top:
        head, steps = suite(drives.dir)
        if only_list:
            print(' '.join(name for name, _ in steps))
            return
        if args:
            names = [name for name, _ in steps]
            for a in args:
                if a not in names:
                    sys.exit('ossuite: no step %s; -l lists them' % a)
            steps = [s for s in steps if s[0] in args]
        parts = min(parts, len(steps))
        for n in range(times):
            roots = []
            for k in range(parts):
                roots.append(os.path.join(top, str(k)))
                shutil.rmtree(roots[-1], ignore_errors=True)
                shutil.copytree(os.path.dirname(drives.dir), roots[-1], symlinks=True)
            with ThreadPoolExecutor(parts) as ex:
                for bad in ex.map(lambda k: part(roots[k], head, steps[k::parts], more), range(parts)):
                    for step, what in bad:
                        trouble += 1
                        print('BAD   %-20s %s' % (step, what), flush=True)
    print('%d steps%s: %d with trouble' %
          (len(steps), ', %d times' % times if times > 1 else '', trouble))
    sys.exit(1 if trouble else 0)


if __name__ == '__main__':
    main()
