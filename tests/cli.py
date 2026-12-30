#!/usr/bin/env python3
"""tests/cli.py --- tests of the tos command: its options, drives, patches,
steps and instances; and of the Emacs libraries, by tests/tos-*-tests.el.

    tests/cli.py [-j N] [-v] [NAME ...]

Each test_NAME() below runs in a folder of its own, which is its home folder,
too: there goes the C: of a TOS without --root, not to yours.  The sockets of
the TOS instances it starts have a folder of their own as well, so that it
does not see the ones you use.
"""
import ctypes
import inspect
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import traceback
import zlib
from concurrent.futures import ThreadPoolExecutor

from scratch import Drives, ROOT, TOS

DRIVES = None
COMMANDS = 'run build start send list stop lint extract install reset patches help'.split()


class Box:
    """A test's folder, and tos commands run in it."""

    def __init__(self, name):
        self.dir = tempfile.mkdtemp(prefix='tos-cli-')
        # Not in $TMPDIR: where a folder can't be private (NTFS) or its path is long, TOS
        # would take the folder of the instances you use, and end() would kill those.
        self.sockets = tempfile.mkdtemp(prefix='tos-run-', dir='/tmp')
        os.symlink(self.sockets, os.path.join(self.dir, 'run'))
        self.env = {k: v for k, v in os.environ.items()
                    if k not in ('DISPLAY', 'WAYLAND_DISPLAY', 'SDL_VIDEODRIVER', 'TOS_ROOT', 'XDG_DATA_HOME')}
        self.env['XDG_RUNTIME_DIR'] = self.sockets
        self.env['HOME'] = self.dir
        self.args = DRIVES.args()

    def path(self, *names):
        return os.path.join(self.dir, *names)

    def write(self, name, text):
        os.makedirs(os.path.dirname(self.path(name)), exist_ok=True)
        with open(self.path(name), 'w') as f:
            f.write(text)
        return name

    def line(self, args, root=True, prog=TOS):
        """The command line tos ARGS; what starts a TOS gets --root, unless ARGS are to say where C: is."""
        cmd = [a for a in args[:1] if a in COMMANDS]
        if cmd and cmd[0] not in ('run', 'build', 'start'):
            root = False
        return [prog] + cmd + (self.args if root else []) + list(args[len(cmd):])

    def popen(self, *args, root=True, env=None, prog=TOS, **kw):
        return subprocess.Popen(self.line(args, root, prog), cwd=self.dir, env=dict(self.env, **(env or {})),
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kw)

    def tos(self, *args, input='', rc=0, secs=30, root=True, env=None, prog=TOS):
        """Its (stdout, stderr); rc is the exit status it must have."""
        p = self.popen(*args, root=root, env=env, prog=prog)
        try:
            out, err = p.communicate(input.encode(), timeout=secs)
        except subprocess.TimeoutExpired:
            p.kill()
            out, err = p.communicate()
            raise AssertionError('tos %s: no end after %d s\n%s%s' % (' '.join(args), secs, out.decode(), err.decode()))
        self.raw, out, err = out, out.decode('utf-8', 'replace'), err.decode('utf-8', 'replace')
        if rc is not None and p.returncode != rc:
            raise AssertionError('tos %s: status %s, not %s\n%s%s' % (' '.join(args), p.returncode, rc, out, err))
        return out, err

    def to(self, id, *args, **kw):
        """The same for a command that goes to an instance: its stdout."""
        return self.tos('send', id, *args, **kw)[0]

    def reads(self, id, want):
        """Until the instance's text has want in it: the text."""
        text, t0 = '', time.time()
        while want not in text and time.time() - t0 < 10:
            text += self.to(id, '--wait', '0.05', '--read')
        has(text, want)
        return text

    def running(self):
        """{ID: PID}, as tos list has it."""
        lines = self.tos('list')[0].splitlines()[1:]
        return {l.split()[0]: int(l.split()[1]) for l in lines}

    def only(self):
        """The ID of the one instance there is, once it is there."""
        t0 = time.time()
        while time.time() - t0 < 10:
            ids = list(self.running())
            if ids:
                assert len(ids) == 1, ids
                return ids[0]
            time.sleep(0.05)
        raise AssertionError('no instance')

    def end(self):
        try:
            for pid in self.running().values():
                os.kill(pid, signal.SIGKILL)
        except (AssertionError, OSError):
            pass
        shutil.rmtree(self.dir, ignore_errors=True)
        shutil.rmtree(self.sockets, ignore_errors=True)


def has(text, want):
    assert want in text, 'no %r in:\n%s' % (want, text)


def png_size(data):
    assert data[:8] == b'\x89PNG\r\n\x1a\n', 'not a PNG: %r' % data[:20]
    return struct.unpack('>II', data[16:24])


def shot_size(b, name):
    with open(b.path(name), 'rb') as f:
        return png_size(f.read())


def png_pixels(name):
    """The rows of a PNG with 4 bits per pixel: bytes, a color each."""
    with open(name, 'rb') as f:
        d = f.read()
    w, h = png_size(d)
    at, z, rows, last = 8, b'', [], bytes((w + 1) // 2)
    while at < len(d):
        n, kind = struct.unpack('>I4s', d[at:at + 8])
        if kind == b'IDAT':
            z += d[at + 8:at + 8 + n]
        at += 12 + n
    z = zlib.decompress(z)
    for y in range(h):
        line = bytearray(z[y * (len(last) + 1):(y + 1) * (len(last) + 1)])
        kind = line.pop(0)
        for x in range(len(line)) if kind else ():
            a, b, c = line[x - 1] if x else 0, last[x], last[x - 1] if x else 0
            p = a + b - c
            line[x] = line[x] + (a, b, (a + b) // 2, min((abs(p - v), i, v) for i, v in enumerate((a, b, c)))[2])[kind - 1] & 255
        last = line
        rows.append(bytes(v for x in line for v in (x >> 4, x & 15))[:w])
    return rows


# ------------------------------------------------------------ programs


def test_status(b):
    """exit status, and where text and messages go"""
    out, err = b.tos('-e', 'Print("hi\\n");')
    assert out == 'hi\n', out
    has(b.tos('-e', "throw('Oops');", rc=1)[0], 'Except:Oops')
    has(b.tos('-e', 'I64 x=;', rc=1)[0], 'ERROR')
    has(b.tos('nofile.HC', rc=1)[1], 'no file nofile.HC')
    has(b.tos('.', rc=1)[1], '--mount')
    assert b.tos('-e', 'Print("a");', '-e', 'Print("b");')[0] == 'ab'
    out, _ = b.tos('-e', 'throw(1);', rc=1)
    has(out, 'Except:1:')


def test_unattended(b):
    """a fault with nobody there ends the program, not in the debugger"""
    t = time.time()
    out, _ = b.tos('-e', 'I64 *p=0x10;Print("a\\n");*p=1;Print("b\\n");', rc=1)
    has(out, 'Page Fault')
    has(out, 'Except:Fault')
    assert out.count('Fault Addr') == 1, out
    assert '\nb\n' not in out, out
    has(b.tos('-e', 'U0 T(I64){I64 *p=0x10;*p=1;}Spawn(&T);Sleep(200);Print("on\\n");')[0], '\non\n')
    assert time.time() - t < 8


def test_stdin(b):
    """- is HolyC from stdin"""
    assert b.tos('-', input='Print("%d\\n",\n6*7);\n')[0] == '42\n'
    assert b.tos('-e', '-', input='Print("x");')[0] == 'x'


def test_stdout(b):
    """a reader of stdout that is slow, stopped, or gone"""
    b.write('Much.HC', 'I64 i;\nfor (i=0;i<60000;i++) "line %d of a text that goes on and on\\n",i;\n')
    p = b.popen('Much.HC')
    time.sleep(1.5)
    assert p.poll() is None, 'its text can not all be written yet'
    has(b.to(b.only(), '-e', 'Print("%d\n",6*7);', secs=5), '42')         # TempleOS goes on
    out = p.communicate(timeout=20)[0].decode().splitlines()
    assert p.returncode == 0 and len(out) == 60000 and out[-1].startswith('line 59999 '), (p.returncode, len(out))
    p = b.popen('Much.HC')
    time.sleep(1.5)
    p.send_signal(signal.SIGINT)
    assert p.wait(5) == -signal.SIGINT
    p = b.popen('Much.HC')
    assert p.stdout.readline().startswith(b'line 0 ')
    p.stdout.close()
    assert p.wait(5) in (-signal.SIGPIPE, 128 + signal.SIGPIPE), p.returncode
    with open('/dev/full', 'w') as f:
        r = subprocess.run([TOS] + b.args + ['-e', '"x\\n";'], stdout=f, stderr=subprocess.PIPE, env=b.env, timeout=20)
    assert r.returncode == 1 and b'No space' in r.stderr, r


def slow_pipe(b, *cmd, input=b''):
    """What cmd prints to a pipe that doesn't block, and is full most of the
    time; its stdin is such a pipe as well."""
    r, w = os.pipe()
    ir, iw = os.pipe()
    os.set_blocking(w, False)
    os.set_blocking(ir, False)
    p = subprocess.Popen(cmd, cwd=b.dir, env=b.env, stdin=ir, stdout=w, stderr=subprocess.DEVNULL)
    os.close(w)
    os.close(ir)
    out, k = [], 0
    time.sleep(0.7)
    os.write(iw, input)
    os.close(iw)
    while True:
        t = os.read(r, 40000)
        if not t:
            break
        out.append(t)
        k += 1
        if k < 100:
            time.sleep(0.002)
    os.close(r)
    return p.wait(20), b''.join(out).decode()


def test_nonblocking(b):
    """a stdin and a stdout that don't block, as whoever shares them can make them"""
    b.write('Much.HC', 'I64 i;\nfor (i=0;i<40000;i++) "line %d of a text that goes on and on\\n",i;\n')
    want = ''.join('line %d of a text that goes on and on\n' % i for i in range(40000))
    b.tos('build', '-o', 'much', 'Much.HC')
    for cmd in [TOS] + b.args + ['Much.HC'], [b.path('much')]:
        rc, out = slow_pipe(b, *cmd)
        assert rc == 0 and out == want, (cmd[0], rc, len(out), len(want))
    b.write('Ask.HC', 'U8 *s=GetStr;\n"<%s>\\n",s;\n')
    b.tos('build', '-o', 'ask', 'Ask.HC')
    rc, out = slow_pipe(b, b.path('ask'), input=b'late\n')
    assert rc == 0 and '<late>' in out, (rc, out)


def test_cpus(b):
    """as many CPUs as TOS may use"""
    some = sorted(os.sched_getaffinity(0))[:3]
    b.write('N.HC', '"%d CPUs\\n",mp_cnt;\n')
    b.tos('build', '-o', 'n', 'N.HC')
    for cmd in [TOS] + b.args + ['N.HC'], [b.path('n')]:
        p = subprocess.run(cmd, cwd=b.dir, env=b.env, capture_output=True, timeout=20,
                           preexec_fn=lambda: os.sched_setaffinity(0, some))
        assert p.stdout == b'%d CPUs\n' % len(some), p


# ------------------------------------------------------------ the command line


def help_options(b, cmd):
    """{OPTION: what its value is called, or None}, as the command's help has them."""
    text, res = b.tos('help', cmd)[0], {}
    for left in re.findall(r'^ {2,6}(-.*?)(?: {2,}|$)', text, re.M):
        names, val = re.fullmatch(r'((?:--?[\w-]+(?:, )?)+)(?: (\S+))?', left).groups()
        for n in names.split(', '):
            res[n] = val
    if cmd == 'extract':
        has(text, '\n  expand --many ')
        res['--many'] = None
    if cmd == 'start':
        has(text, 'Also takes the options of run, but for ')
        less = re.findall(r'--\w+', text[text.index('but for'):text.index('ask\n')])
        res.update({n: v for n, v in help_options(b, 'run').items() if n not in less})
    if cmd != 'run':                    # -m goes with --mount where only that is named
        for short, long, val in re.findall(r'^  (-\w), (--\w+)(?: (\S+))?', b.tos('help', 'run')[0], re.M):
            if long in res:
                res[short] = val or None
    return res


def test_help(b):
    """each command's help: the options in it are those that the command takes, and others belong elsewhere"""
    names = re.findall(r'^  (\w+) {2,}', b.tos('help')[0], re.M)
    assert sorted(names) == sorted(COMMANDS), names
    for args in ['--help'], ['-h'], ['help', 'help'], ['help', '--help'], ['--headless', '--help'], ['X.HC', '--help']:
        b.write('X.HC', '')
        assert b.tos(*args, root=False) == (b.tos('help')[0], ''), args
    takes, vals = {}, {}
    for c in COMMANDS:
        text = b.tos('help', c)[0]
        assert re.match(r'usage: tos (%s|\[run\]|\[COMMAND\])' % c, text), text
        if c != 'help':
            assert b.tos(c, '--help')[0] == b.tos(c, '-h')[0] == text
            takes[c] = help_options(b, c)
            vals.update({n: v for n, v in takes[c].items() if v})
    some = {'CODE': '1;', 'DIR': '.', 'L': 'D', 'SIZE': '1M', 'A,B': 'titanium', 'X,Y,W,H': '0,0,640,480', 'N': '2', 'SECS': '1',
            'COLOR': 'RED', 'C': '3', 'CS': '5', 'T': '0.5', 'Z,Y,X': '1,2,3', '--format': 'gif', '--dither': 'none', '--max-size': '9', 'TLnnn': 'TL101'}
    where = {n: [c for c in COMMANDS if n in takes.get(c, ())] for c in takes for n in takes[c]}
    assert len(where) > 50, where
    for c in COMMANDS:
        rc = 2 if c in ('lint', 'extract') else 1
        for n, cmds in where.items():
            args = [c, n] + ([some.get(n) or some.get(vals[n], 'x')] if n in vals else [])
            if c in cmds:                   # it is read, and then nothing is done
                assert b.tos(*args, '--help')[0] == b.tos('help', c)[0], args
                if n in vals and n[1] == '-':
                    b.tos(c, n + '=' + args[2], '--help')
                    has(b.tos(c, n, rc=rc)[1], '%s needs a value: ' % n)
                elif n not in vals and n[1] == '-':
                    has(b.tos(c, n + '=1', rc=rc)[1], '%s takes no value' % n)
            else:
                assert b.tos(*args, rc=rc)[1] == 'tos: %s belongs to tos %s\n' % (n, ' and '.join(', '.join(cmds).rsplit(', ', 1))), args
    has(b.tos('help', 'nonsense', rc=1)[1], 'no command nonsense')
    assert re.fullmatch(r'tos \d\S* \(TempleOS 5\.03\)\n', b.tos('--version', root=False)[0])


def test_command(b):
    """without a command it is run; the first word is a command, or a file that is there"""
    root = dict(root=False, env={'TOS_ROOT': b.args[1]})
    b.write('X.HC', '"x\\n";\n')
    b.write('list', '"the file\\n";\n')
    b.write('-v.HC', '"a dash\\n";\n')
    b.write('sub/n', '')
    for args in ['X.HC'], ['-e', '"x\\n";'], ['--headless', 'X.HC'], ['--', 'X.HC'], ['--cpus=2', 'X.HC'], ['X.HC', '--cpus', '2']:
        assert b.tos(*args, **root)[0] == b.tos('run', *args)[0] == 'x\n', args
    for args in ['./list'], ['--', 'list'], ['run', 'list'], ['--headless', 'list']:
        assert b.tos(*args, **root)[0] == 'the file\n', args
    assert b.tos('list') == ('', '')
    assert b.tos('--', '-v.HC', **root)[0] == b.tos('./-v.HC', **root)[0] == 'a dash\n'
    for word in 'lst', 'Run', 'runs', 'nofile.HC', 'sub/list', 'C:/Demo/Print.HC', '':
        assert b.tos(word, rc=1, **root) == ('', 'tos: no command or file %s\n' % word)
    has(b.tos('--headless', 'stop', rc=1, **root)[1], 'no file stop; a command goes first: tos stop')
    has(b.tos('sub', rc=1, **root)[1], '--mount sub makes it a drive')
    # TempleOS's own files, by their name there.
    has(b.tos('run', 'Demo/Print.HC')[0], 'Floating Point:')
    # What there was once, under another name.
    for o in '--to', '--background', '--list', '--close', '--install', '--factory-reset', '--full', '--list-patches':
        has(b.tos(o, rc=1)[1], 'no option %s; tos help run shows them' % o)
    has(b.tos('-o', 'x', '-e', '1;', rc=1)[1], '-o belongs to tos build')
    assert not os.path.exists(b.path('.local'))


def test_options(b):
    """what is wrong with a command line"""
    for args, want in ((['--nonsense'], 'no option --nonsense; tos help run shows them'),
                       (['build', '--nonsense=1'], 'no option --nonsense; tos help build shows them'),
                       (['help', '--nonsense'], 'no option --nonsense; tos help shows them'),
                       (['-z'], 'no option -z'),
                       (['-vv'], 'no option -vv'),
                       (['--view'], 'needs a value'),
                       (['--view', '1,2,3'], 'X,Y,WIDTH,HEIGHT'),
                       (['--view', '0,0,4,4'], 'the size is from'),
                       (['--view', '40000,0,640,480'], 'X and Y go from'),
                       (['--view', '9223372036854775807,0,640,480'], 'X and Y go from'),
                       (['--quit', 'soon'], 'not a number'),
                       (['--cpus', '1.5'], 'not a whole number from 1 to 128'),
                       (['--cpus', '129'], 'not a whole number from 1 to 128'),
                       (['--scale', '0'], 'not a whole number from 1 to 16'),
                       (['--headless=1'], 'takes no value'),
                       (['--mount', 'nowhere'], 'No such file'),
                       (['--mount', 'C:.'], 'the letters are D to L'),
                       (['--mount', 'D:.', '--mount', 'D:run'], 'D: is'),
                       (['--mount', 'M:.'], 'the letters are D to L'),
                       (['--boot', 'D'], 'nothing is mounted as D:'),
                       (['--boot', 'B'], 'B: is in memory'),
                       (['--boot', 'M'], 'the letters are C to L'),
                       (['--boot', '7'], 'not a drive letter'),
                       (['--b-size', '63K'], 'such as 512M'),
                       (['--b-size', '99999G'], 'such as 512M'),
                       (['--b-size', '-1'], 'such as 512M'),
                       (['--b-size', '1Q'], 'such as 512M'),
                       (['--b-size'], 'needs a value'),
                       (['--patch', 'nonsense'], 'no patch nonsense; tos patches shows them'),
                       (['start', '--id', 'a b'], 'letters'),
                       (['start', '--id', 'all'], 'letters'),
                       (['build', '-e', '1;'], '-o PROG is missing; usage: tos build '),
                       (['build', '-o', 'x'], 'there is no program to make it of; usage: tos build '),
                       (['build', '-o', 'tos', '-e', '1;'], 'choose another name'),
                       (['build', '-o', b.path('p/tos'), '-e', '1;'], 'choose another name'),
                       (['send'], 'which one?'),
                       (['send', 'a b', '-e', '1;'], 'that is no ID'),
                       (['send', 'nobody', '-e', '1;'], 'no TOS with the ID nobody'),
                       (['send', 'nobody'], 'no TOS with the ID nobody'),
                       (['stop'], 'which one?'),
                       (['stop', 'nobody'], 'no TOS with the ID nobody'),
                       (['list', 'x'], 'one argument too many: x; usage: tos list'),
                       (['patches', 'x'], 'one argument too many: x'),
                       (['reset', 'x'], 'one argument too many: x'),
                       (['install', 'x', 'y'], 'one argument too many: y'),
                       (['install', 'x', '--root', '.'], '--root is for C:'),
                       (['help', 'run', 'build'], 'one argument too many: build')):
        out, err = b.tos(*args, rc=1)
        has(err, want)
        assert out == '' and err.startswith('tos: ') and err.count('\n') == 1, (args, out, err)
    assert not os.path.exists(b.path('.local')) and not os.path.exists(b.path('x'))


# ------------------------------------------------------------ drives


def test_mount(b):
    """--mount: folders from D: on, includes from them, writing to them"""
    b.write('p/Main.HC', '#include "Lib"\n#include "sub/More"\nHello(__DIR__);More;\n')
    b.write('p/Lib.HC', 'U0 Hello(U8 *d){Print("in %s at %s\\n",d,DirCur);}\n')
    b.write('p/sub/More.HC', 'U0 More(){Print("more\\n");}\n')
    os.mkdir(b.path('empty'))
    assert b.tos('--mount', 'p', 'p/Main.HC')[0] == 'in D:/ at D:/\nmore\n'
    assert b.tos('--mount', 'p', 'Main.HC')[0] == 'in D:/ at D:/\nmore\n'
    assert b.tos('--mount', 'L:p', '-m', 'empty', 'p/Main.HC')[0] == 'in L:/ at L:/\nmore\n'
    out, _ = b.tos('--mount', 'empty', '-e', 'Dir("*");FileWrite("New.TXT","text",4);DirMk("D");Dir("*");')
    has(out, 'New.TXT')
    assert out.index('New.TXT') > out.index('Directory of D:/'), out
    with open(b.path('empty/New.TXT')) as f:
        assert f.read() == 'text'
    assert os.path.isdir(b.path('empty/D'))
    has(b.tos('--mount', 'p', '--mount', 'empty', '-e', 'Dir("E:/*");')[0], 'New.TXT')
    # A program whose own name TempleOS can't have runs there too.
    for name in ('p/A_name_of_more_than_thirty-seven_characters.HC', 'p/A+b=c.HC'):
        b.write(name, '#include "Lib"\nHello("no folder");\n')
        assert b.tos('--mount', 'p', name)[0] == 'in no folder at D:/\n'
        b.tos('build', '--mount', 'p', '-o', 'odd', name)
        assert run(b, 'odd')[0] == 'in no folder at D:/\n'
    out = b.tos('--mount', 'p', '-e', 'Dir("D:/*");')[0]
    assert 'Lib.HC' in out and 'A_name' not in out and 'A+b' not in out, out


def test_host_files(b):
    """a mounted folder with links, pipes and a full disk"""
    b.write('p/sub/In.TXT', 'needle in\n')
    b.write('p/Top.TXT', 'needle top\n')
    b.write('out/deep/Keep.TXT', 'needle out\n')
    os.mkfifo(b.path('p/Pipe.TXT'))
    os.symlink('/dev/zero', b.path('p/Zero.TXT'))
    os.symlink('Nowhere', b.path('p/Broken.TXT'))
    os.symlink('..', b.path('p/sub/up'))
    os.symlink('.', b.path('p/sub/self'))
    os.symlink('../out', b.path('p/link'))
    out, _ = b.tos('--mount', 'p', '-e', 'Dir("D:/*");"read %d\\n",FileRead("D:/Pipe.TXT")!=NULL;'
                   'F("needle","D:/*");"files %d\\n",LinkedLstCnt(FilesFind("D:/*",FUF_RECURSE|FUF_FLATTEN_TREE));')
    has(out, 'read 0')
    has(out, 'Top.TXT')
    has(out, 'In.TXT')
    has(out, 'files ')
    for name in ('Pipe', 'Zero', 'Broken'):
        assert name not in out.split('&FileRead')[0], out
    assert out.count('up/sub') == 0, out
    # what a link leads to stays
    b.tos('--mount', 'p', '-e', 'DelTree("D:/sub");')
    assert sorted(os.listdir(b.path('p'))) == ['Broken.TXT', 'Pipe.TXT', 'Top.TXT', 'Zero.TXT', 'link']
    b.tos('--mount', 'p', '-e', 'DirMk("D:/d");')
    os.symlink('../../out', b.path('p/d/link'))
    b.tos('--mount', 'p', '-e', 'DelTree("D:/d");DelTree("D:/link");')
    assert sorted(os.listdir(b.path('p'))) == ['Broken.TXT', 'Pipe.TXT', 'Top.TXT', 'Zero.TXT']
    with open(b.path('out/deep/Keep.TXT')) as f:
        assert f.read() == 'needle out\n'
    # no room for the new: the old stays
    big = 'U8 *a=CAlloc(100000);FileWrite("D:/Top.TXT",a,100000);FileWrite("D:/New.TXT",a,100000);"on\\n";'
    p = subprocess.run(['bash', '-c', 'ulimit -f 20; exec "$@"', '-', TOS] + b.args + ['--mount', 'p', '-e', big],
                       cwd=b.dir, env=b.env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       timeout=30)
    out = p.stdout.decode()
    has(out, 'Write failed: "Top.TXT"')
    has(out, 'Write failed: "New.TXT"')
    has(out, 'on\n')
    with open(b.path('p/Top.TXT')) as f:
        assert f.read() == 'needle top\n'
    assert not os.path.exists(b.path('p/New.TXT'))


def test_single(b):
    """one file, without a mount"""
    b.write('p/One.HC', 'Print("one, %s\\n",DirCur);\n')
    b.write('p/Two.HC', '#include "Other"\n')
    assert b.tos('p/One.HC')[0] == 'one, C:/Home\n'
    has(b.tos('p/Two.HC', rc=1)[1], '--mount the folder')
    # TempleOS's own files: compressed, with pictures after the text.
    b.write('p/Out.HC', 'Copy("::/Demo/Graphics/SpritePlot.HC.Z","D:/Plot.HC.Z");Copy("D:/Plot.HC.Z","D:/Plot.HC");')
    b.tos('--mount', 'p', 'p/Out.HC')
    for f in 'p/Plot.HC', 'p/Plot.HC.Z':
        has(b.tos(f, '--type', ' ')[0], 'Image size:167')
    # A $ that starts no DolDoc command is a dollar.
    b.write('p/Dol.HC', r'''//$BK,1$x$BK,0$ ^.*$
$TX,"\"text\n\";"$
"%d %d\n",'$$','$';
U8 *a="$5, $LK 6$",*b="$LK,\"T\",A=\"FI:x\"$"; //$FG
"%d %d\n",StrLen(a),StrLen(b);
''')
    assert b.tos('p/Dol.HC')[0] == b.tos('--mount', 'p', 'p/Dol.HC')[0] == 'text\n36 36\n10 17\n'
    # What a wrong line holds is shown, and does nothing (^D: File Manager).
    b.write('p/Bin.HC', 'I64 x\4\1\2=;\n')
    has(b.tos('p/Bin.HC', rc=1, secs=10)[0], 'I64 x...=;')


# ------------------------------------------------------------ tos build


def run(b, name, *args, input='', rc=0, secs=20, env=None):
    """The program NAME that tos build made: its (stdout, stderr)."""
    p = subprocess.run([b.path(name)] + list(args), cwd=b.dir, env=dict(b.env, HOME=b.dir, **(env or {})),
                       input=input.encode(), capture_output=True, timeout=secs)
    out, err = p.stdout.decode('utf-8', 'replace'), p.stderr.decode('utf-8', 'replace')
    if rc is not None and p.returncode != rc:
        raise AssertionError('%s: status %s, not %s\n%s%s' % (name, p.returncode, rc, out, err))
    return out, err


def test_program(b):
    """tos build: a small program that needs nothing"""
    b.write('p/Hi.HC', '#include "Lib"\nU0 Main() {I64 i; for (i=0;i<3;i++) Hello(i);}\nMain;\n')
    b.write('p/Lib.HC', 'U0 Hello(I64 i) {"hi %d\\n",i;}\n')
    b.tos('build', '--mount', 'p', '-o', 'hi', 'p/Hi.HC')
    assert run(b, 'hi') == ('hi 0\nhi 1\nhi 2\n', '')
    assert os.path.getsize(b.path('hi')) < 200000, os.path.getsize(b.path('hi'))
    with open(b.path('hi'), 'rb') as f:
        data = f.read()
    assert data[:4] == b'\x7fELF' and b'ld-linux' not in data, 'it needs shared libraries'
    # It is the same file each time, and one that runs can be replaced.
    b.tos('build', '--mount', 'p', '-o', 'hi', 'p/Hi.HC')
    with open(b.path('hi'), 'rb') as f:
        assert f.read() == data
    # No program after an error, and what stands there stays.
    b.write('p/Bad.HC', '"x\\n";\nI64 a=;\n')
    has(b.tos('build', '-o', 'hi', 'p/Bad.HC', rc=1)[0], 'ERROR')
    assert run(b, 'hi')[0].startswith('hi 0')
    has(b.tos('build', '-o', 'x', rc=1)[1], 'there is no program')
    b.write('p/Throw.HC', '"a\\n";\nthrow(\'Oops\');\n"b\\n";\n')
    b.tos('build', '-o', 'thr', 'p/Throw.HC')
    out, _ = run(b, 'thr', rc=1)
    has(out, 'Except:Oops')
    assert '\nb\n' not in out, out
    b.write('p/Throw2.HC', "U0 A() {throw('A');}\nU0 B() {A;}\nU0 C() {Free(MAlloc(1<<50));}\n"
            "try B; catch PutExcept;\ntry C; catch PutExcept;\n")
    b.tos('build', '-o', 'thr2', 'p/Throw2.HC')
    out, _ = run(b, 'thr2')
    has(out, 'Except:A:&A+')
    has(out, ':&B+')
    has(out, 'Except:OutMem:&C+')
    b.write('p/Fault.HC', 'U0 F() {I64 *p=0x10; *p=1;}\n"a\\n";\nF;\n"b\\n";\n')
    b.tos('build', '-o', 'fault', 'p/Fault.HC')
    out, _ = run(b, 'fault', rc=1)
    has(out, 'Page Fault')
    assert '\nb\n' not in out, out


def test_program_input(b):
    """tos build: input from a pipe, and its end"""
    b.write('Ask.HC', 'U8 *s=GetStr("Name:");\n"<%s>\\n",s;\nI64 n=GetI64("N:",7);\n"%d %5.2f\\n",n,GetF64("F:",1.0);\n')
    b.tos('build', '-o', 'ask', 'Ask.HC')
    has(run(b, 'ask', input='Ann\n42\n2.25\n')[0], '<Ann>')
    has(run(b, 'ask', input='Ann\n42\n2.25\n')[0], '42  2.25')
    out, _ = run(b, 'ask', input='Ann\n')
    has(out, '<Ann>')
    assert os.path.getsize(b.path('ask')) < 400000, os.path.getsize(b.path('ask'))
    b.write('Keys.HC', 'I64 ch;\nwhile ((ch=GetChar(,FALSE))!=\'q\') "[%c]",ch;\n"\\nbye\\n";\n')
    b.tos('build', '-o', 'keys', 'Keys.HC')
    has(run(b, 'keys', input='abq')[0], '[a][b]')
    has(run(b, 'keys', input='abq')[0], 'bye')
    assert 'bye' not in run(b, 'keys', input='ab')[0]


def test_program_values(b):
    """tos build: what the compiler needs is settled then, the rest when it runs"""
    b.write('V.HC', '''I64 base=3,twice=base*2;
U0 Defs() {DefinePrint("ROWS","%d",twice+1);}
Defs;
I64 grid[ROWS],n;
n=5;
I64 arr[n+twice];
#exe {StreamPrint("I64 made=%d;\\n",twice*twice);}
I64 Sum(I64 *t=grid,I64 cnt=ROWS) {I64 i,r=0; for (i=0;i<cnt;i++) r+=t[i]; return r;}
grid[1]=40;grid[2]=2;
F64 then=tS;
U8 *text=MStrPrint("%d",n);
"%d %d %d %d %s %d\\n",sizeof(grid),sizeof(arr),made,Sum,text,then>=0;
"%s\\n",__DIR__;
''')
    b.tos('build', '-o', 'v', 'V.HC')
    out = b.tos('V.HC')[0]
    assert out.startswith('56 88 36 42 5 1\n'), out
    assert run(b, 'v')[0] == out
    # What a size is calculated by may compile a lot itself: the program doesn't do it again.
    b.write('Many.HC', """I64 Many() {I64 i,s=0; for (i=0;i<1000;i++) s+=ExePrint("{I64 v%d=%d; v%d;}\\n",i,i&7,i); return s;}
I64 a=Many;
U8 room[a];
"%d %d\\n",a,sizeof(room);
""")
    b.tos('build', '-o', 'many', 'Many.HC')
    assert run(b, 'many')[0] == '3500 3500\n', run(b, 'many')
    assert os.path.getsize(b.path('many')) < 200000, os.path.getsize(b.path('many'))
    b.write('Ask.HC', 'I64 n=GetI64("How many:",3);\nU8 a[n];\n')
    has(b.tos('build', '-o', 'x', 'Ask.HC', rc=1)[0], "can't ask the user for 'n'")
    assert not os.path.exists(b.path('x'))


def test_program_module(b):
    """tos build: FS: and GS: in the program's asm; and Cmp() and Load() in its #exe{}, and not in itself"""
    with open(os.path.join(ROOT, 'tests', 'AsmFsGs.HC')) as f:
        b.write('Asm.HC', f.read())
    b.tos('build', '-o', 'asm', 'Asm.HC')
    out = b.tos('Asm.HC')[0]
    has(out, 'without a register: 1')
    assert run(b, 'asm')[0] == out
    b.write('Mod.HC', '''#exe {
  U8 *src="#include \\"::/Kernel/KernelA.HH\\"\\n#include \\"::/Compiler/CompilerA.HH\\"\\n"
	"#exe {Option(OPTf_EXTERNS_TO_IMPORTS,ON);};\\n#include \\"::/Kernel/KernelB.HH\\"\\n"
	"#include \\"::/Kernel/KernelC.HH\\"\\n"
	"I64 Tri(I64 n) {I64 i,r=0; for (i=1;i<=n;i++) r+=i; return r;}\\n\\"in the module: %d\\\\n\\",Tri(10);\\n";
  DirMk("::/Tmp");
  FileWrite("::/Tmp/M.HC.Z",src,StrLen(src));
  I64 errs=Cmp("::/Tmp/M.HC.Z",,"::/Tmp/M");
  Bool loaded=Load("::/Tmp/M")!=NULL;
  extern I64 Tri(I64 n);
  StreamPrint("I64 errs=%d,loaded=%d,tri=%d;\\n",errs,loaded,Tri(4));
};
"%d %d %d\\n",errs,loaded,tri;
"%d\\n",Cmp("Mod.HC");
''')
    has(b.tos('build', '-o', 'mod', 'Mod.HC')[0], 'in the module: 55')
    out = run(b, 'mod')[0]
    assert out.startswith('0 1 10\n'), out
    has(out, "Cmp: this program can't write .BIN files")


def test_trace(b):
    """Trace() shows the code that the compiler makes, and Echo() the text that it reads"""
    b.write('T.HC', '''I64 g;
I64 F1(I64 x) {return x+0x5A51;}
"1\\n"; Trace;
I64 F2(I64 x) {return x+0x5A52;}
Trace(OFF); "2\\n";
I64 F3(I64 x) {return x+0x5A53;}
"3\\n"; Trace(ON);
g=g+0x5A54;
Trace(OFF); "4\\n"; Trace(ON);
asm {
_TRACE_TEST::
	MOV	EAX,0x5A55
	RET
}
U0 F4() {
asm {
	MOV	ECX,0x5A56
}
}
Trace(OFF); "5\\n";
I64 F5(I64 x) {return x+0x5A57;}
Echo(ON);
I64 K(I64 x)
{//A remark
  return x+3; /* another */
}
#define FIVE 5
g=K(FIVE);
Echo(OFF);
"\\n8 is %d\\n",g;
''')
    out = re.sub(r'(?m)^tos: .*\n', '', b.tos('T.HC')[0])
    parts = re.split(r'(?m)^[1-5]\n', out)
    assert len(parts) == 6, out
    for i, (part, there) in enumerate(zip(parts, ([], ['5A52', 'RET1'], [], ['5A54', 'RET'], ['5A55', '5A56', 'RET'], []))):
        for s in there:
            has(part, s)
        for s in ('5A51', '5A52', '5A53', '5A54', '5A55', '5A56', '5A57'):
            assert s in there or s not in part, 'part %d: %s\n%s' % (i, s, part)
    # FIVE and what it stands for: the lexer reads both.  So does TempleOS's.
    assert parts[5] == '''K(I64 x)
{//A remark
  return x+3; /* another */
}
#define FIVE 5
g=K(FIVE)5);
Echo(OFF)0);
"\\n8 is %d\\n",
8 is 8
''', parts[5]


def test_program_faults(b):
    """tos build: faults, caught and not"""
    b.write('F.HC', '''I64 Zero() {return 0;}
U0 Main(I64 *p) {
  try "%d\\n",7/Zero;
  catch {"caught\\n"; Fs->catch_except=TRUE;}
  "on\\n";
  *p=1;
}
Main(8);
"not here\\n";
''')
    b.tos('build', '-o', 'f', 'F.HC')
    out, _ = run(b, 'f', rc=1)
    has(out, 'Divide Error')
    has(out, 'caught\non\n')
    has(out, 'Page Fault')
    has(out, 'Except:Fault:&Main+')                  # the function that faulted, or threw, comes first
    assert 'not here' not in out, out
    b.tos('build', '-o', 'stk', os.path.join(ROOT, 'tests', 'BadStk.HC'))        # labels of asm in text, and bad stacks
    out, _ = run(b, 'stk')
    has(out, 'loop on a heap block: fine\n')
    has(out, 'CLI, RSP in the VGA: Fault\n2 interrupts\nstill here\n')
    b.tos('build', '-o', 'top', os.path.join(ROOT, 'tests', 'StkTop.HC'))        # past the top of a stack, over the frames of a try
    out, _ = run(b, 'top')
    assert out.count('the neighbours live: 8 of 8\n') == 6, out
    has(out, 'a new task: 42\nend\n')


def test_program_kill(b):
    """tos build: a kill waits for the end of a section that has interrupts off"""
    b.tos('build', '-o', 'cli', os.path.join(ROOT, 'tests', 'CliLock.HC'))
    out, _ = run(b, 'cli')
    has(out, 'left 0 times')
    has(out, 'below 0 times')
    has(out, 'ends too')


def test_program_files(b):
    """tos build: files in the program, its folders and its registry"""
    b.write('p/Data.TXT', 'from the file\n')
    b.write('p/Big.TXT', 'big\n')
    b.write('p/Read.HC', '''U0 Show(U8 *name) {
  U8 *s=FileRead(name);
  if (s) "%s:%s",name,s;
  Free(s);
}
Show("Data.TXT");
Show("Here.TXT");
FileWrite("~/Kept.TXT","kept",4);
Show("~/Kept.TXT");
"\\n";
U0 ShowNamed(I64 ch) {
  U8 *name=MStrPrint("Bi%c.TXT",ch);
  Show(name);
}
ShowNamed('g');
''')
    out = b.tos('build', '--mount', 'p', '-o', 'read', '--embed', 'p/Big.TXT', 'p/Read.HC')
    has(''.join(out), 'Data.TXT')
    has(''.join(out), 'Big.TXT')
    os.remove(b.path('p/Data.TXT'))
    b.write('Here.TXT', 'from the folder\n')
    out, _ = run(b, 'read')
    has(out, 'Data.TXT:from the file\n')
    has(out, 'Here.TXT:from the folder\n')
    has(out, 'Kept.TXT:kept\n')
    has(out, 'Big.TXT:big\n')           # no string names it: --embed did
    kept = [os.path.join(d, f) for d, _, fs in os.walk(b.path('.local')) for f in fs]
    assert any('Kept.TXT' in f for f in kept), kept
    b.write('p/Data.TXT', 'from the file\n')
    b.tos('build', '--mount', 'p', '-o', 'none', '--no-embed', 'p/Read.HC')
    os.remove(b.path('p/Data.TXT'))
    assert 'from the file' not in run(b, 'none')[0]
    b.write('Reg.HC', '''RegDft("Test/Count","I64 reg_count=0;\\n");
RegExe("Test/Count");
U0 Count() {reg_count++;}
Count;
"count %d\\n",reg_count;
RegWrite("Test/Count","I64 reg_count=%d;\\n",reg_count);
''')
    b.tos('build', '-o', 'reg', 'Reg.HC')
    assert [run(b, 'reg')[0] for _ in range(3)] == ['count 1\n', 'count 2\n', 'count 3\n']


def test_vga(b):
    '''text.vga_alias: what programs write there is on the screen, in the planes of the map mask'''
    b.write('Vga.HC', r'''AutoComplete;
#define SIZE (GR_WIDTH*GR_HEIGHT/8)
#define FROM (100*80)
#define TO (400*80)
extern Bool HostScrnShot(U8 *name);
U8 *v=text.vga_alias,*m=CAlloc(4*SIZE),*src=MAlloc(2*SIZE);
I64 mask,bad=0,x;
F64 flt;

U0 Mask(I64 k) {mask=k; OutU8(VGAP_IDX,VGAR_MAP_MASK); OutU8(VGAP_DATA,k);}

asm {
_PUT_AH::
	PUSH	RBP
	MOV	RBP,RSP
	MOV	RAX,U64 SF_ARG2[RBP]
	MOV	RBX,U64 SF_ARG1[RBP]
	MOV	RCX,5
	SUB	RBX,13
	MOV	U8 [RBX+RCX*2+3],AH
	MOV	U8 [RBX+RCX*2+4],0x81
	POP	RBP
	RET1	16
_BACK::
	PUSH	RBP
	MOV	RBP,RSP
	PUSH	RDI
	MOV	RDI,U64 SF_ARG1[RBP]
	MOV	RAX,U64 SF_ARG2[RBP]
	MOV	RCX,3
	STD
	REP_STOSW
	CLD
	POP	RDI
	POP	RBP
	RET1	16
_POP_IT::
	PUSH	RBP
	MOV	RBP,RSP
	MOV	RAX,U64 SF_ARG1[RBP]
	PUSH	U64 SF_ARG2[RBP]
	POP	U64 [RAX]
	POP	RBP
	RET1	16
}
_extern _PUT_AH U0 PutAH(U8 *p,I64 x);
_extern _BACK U0 Back(U8 *p,I64 x);
_extern _POP_IT U0 PopIt(U8 *p,I64 x);

I64 Do(I64 op,U8 *p,I64 n)
{//Returns how many bytes it writes.
  I64 i;
  switch (op) {
    case 0:  *p=x; return 1;
    case 1:  *p(U16 *)=x; return 2;
    case 2:  *p(U32 *)=x; return 4;
    case 3:  *p(I64 *)=x; return 8;
    case 4:  *p(F64 *)=flt; return 8;
    case 5:  *p=0x5A; return 1;
    case 6:  *p(U16 *)=0xF1E2; return 2;
    case 7:  *p(U32 *)=0x89ABCDEF; return 4;
    case 8:  *p(I64 *)=-2; return 8;
    case 9:  *p|=x; return 1;
    case 10: *p^=x; return 1;
    case 11: *p+=x|1; return 1;
    case 12: *p-=x|1; return 1;
    case 13: *p=*p+1; return 1;
    case 14: (*p)++; return 1;
    case 15: LBtc(p,x&7); return 8;	//They write the U64 that they read.
    case 16: Btc(p,x&63); return 8;
    case 17: LXchgU8(p,x); return 1;
    case 18: MemSet(p,x,n); return n;
    case 19: MemSetU16(p,x,n/2); return n/2*2;
    case 20: MemSetU32(p,x,n/4); return n/4*4;
    case 21: MemSetI64(p,x,n/8); return n/8*8;
    case 22: MemCpy(p,src+x&0x7FFF,n); return n;
    case 23: for (i=0;i<n;i++) p[i]=x+i; return n;
    case 24: for (i=n/8-1;i>=0;i--) p(I64 *)[i]=x*i; return n/8*8;
    case 25: return StrPrint(p,"%d %s",x,"ab")-p;
    case 26: PutAH(p,x); return 2;
    case 27: Back(p+4,x); return 6;
    case 28: PopIt(p,x); return 8;
    case 29: *p(I32 *)<<=x&31; return 4;
    case 30: *p(I64 *)+=x; return 8;
    case 31: *p(U16 *)&=x; return 2;
  }
}
#define OPS 32

U0 One(I64 op,I64 at,I64 n)
{
  U8 *t;
  I64 k,l;
  if (op==25) {n=StrLen(MStrPrint("%d %s",x,"ab"))+1;}
  t=MAlloc(n+64);
  MemCpy(t,m+at,n+64);		//what a read gets
  Do(op,t,n);
  l=Do(op,v+at,n);
  if (op==25) l=n;
  for (k=0;k<4;k++)
    if (Bt(&mask,k))
      MemCpy(m+k*SIZE+at,t,l);
  Free(t);
}

U0 Scroll(I64 to,I64 from,I64 n)
{//REP MOVSB: byte by byte.
  I64 i,k,ch;
  MemCpy(v+to,v+from,n);
  for (i=0;i<n;i++) {
    ch=m[from+i];
    for (k=0;k<4;k++)
      if (Bt(&mask,k))
	m[k*SIZE+to+i]=ch;
  }
}

U0 Reads(I64 at,I64 n)
{
  U8 *p=v+at,*q=m+at,*t=MAlloc(n);
  if (*p!=*q || *p(I16 *)!=*q(I16 *) || *p(U32 *)!=*q(U32 *) || *p(I64 *)!=*q(I64 *)) bad++;
  if (*p(F64 *)(I64)!=*q(F64 *)(I64)) bad++;
  if (MemCmp(p,q,n)) bad++;
  MemCpy(t,p,n);
  if (MemCmp(t,q,n)) bad++;
  Free(t);
}

U0 Main()
{
  I64 i,j,at,n;
  U8 *pix;
  F64 t0;
  Seed(4711);
  for (i=0;i<2*SIZE;i++) src[i]=RandU16;
  Mask(15);
  MemSet(v,0,SIZE);
  for (i=0;i<20000;i++) {
    if (!(i&7)) Mask(RandU16&15);
    x=RandI64;
    flt=x&0xFFFF;
    n=RandU16%200;
    if (!(RandU16&63)) n+=RandU16%6000;
    if (RandU16&7) at=FROM+RandU32%(TO-FROM-n-64);
    else at=4096*(3+RandU16%4)-RandU16%9;
    j=RandU16%(OPS+2);
    if (j<OPS) One(j,at,n);
    else if (j==OPS) Scroll(at,FROM+RandU32%(TO-FROM-n),n);
    else Reads(at,n+1);
  }
  Reads(FROM,TO-FROM);
  HostScrnShot("Got.PNG");
  t0=tS;
  for (i=0;i<1000;i++) MemSetI64(v,i,SIZE/8);
  if (tS-t0>1.0) "slow: %n s\n",tS-t0;
  VGAFlush;
  pix=CAlloc(GR_WIDTH*GR_HEIGHT);
  for (i=0;i<4*SIZE;i++)
    for (j=0;j<8;j++)
      if (Bt(m+i,7-j)) pix[(i%SIZE)*8+j]|=1<<(i/SIZE);
  FileWrite("Want.BIN",pix,GR_WIDTH*GR_HEIGHT);
  "%d reads were wrong\n",bad;
}

I64 done=0;
Bool Par(I64 k)
{//Each CPU has its bytes, but BTS writes the next ones, too.
  I64 i;
  for (i=k*640;i<(k+1)*640;i++) {
    LBts(v+FROM+i,k&7);
    v[FROM+i]|=1;
    v[FROM+i]^=0x40;
  }
  LBts(&done,k);
  return TRUE;
}
U0 AllCPUs()
{
  I64 i;
  Sleep(200);		//The window manager draws all of the screen again.
  Mask(1);
  MemSet(v+FROM,0,640*mp_cnt+8);
  for (i=1;i<mp_cnt;i++) JobQue(&Par,i,i);
  Par(0);
  while (done!=1<<mp_cnt-1) Yield;
  bad=0;
  for (i=0;i<640*mp_cnt;i++)
    if (v[FROM+i]!=(1<<(i/640&7)|1)^0x40) bad++;
  VGAFlush;
  "%d bytes were wrong\n",bad;
}
Main;
AllCPUs;
''')
    b.tos('build', '-o', 'vga', 'Vga.HC')
    for start in lambda: b.tos('--mount', '.', 'Vga.HC'), lambda: run(b, 'vga'):
        out, _ = start()
        has('\n' + out, '\n0 reads were wrong\n0 bytes were wrong\n')
        assert 'slow' not in out, out
        with open(b.path('Want.BIN'), 'rb') as f:
            want = f.read()
        got = png_pixels(b.path('Got.PNG'))
        for y in range(100, 400):
            assert got[y] == want[y * 640:(y + 1) * 640], 'row %d is not right' % y
        os.remove(b.path('Got.PNG'))
        os.remove(b.path('Want.BIN'))


def test_program_window(b):
    """tos build: a program that draws, without a display"""
    b.write('Draw.HC', '''AutoComplete;
U0 DrawIt(CTask *,CDC *dc) {dc->color=RED; GrRect(dc,10,20,300,100);}
Fs->draw_it=&DrawIt;
Refresh(4,TRUE);
extern Bool HostScrnShot(U8 *name);
HostScrnShot("Shot.PNG");
"done\\n";
''')
    b.tos('build', '-o', 'draw', 'Draw.HC')
    out, err = run(b, 'draw')
    has(out, 'done')
    has(err, 'no window')
    assert os.path.getsize(b.path('draw')) < 1200000, os.path.getsize(b.path('draw'))
    assert shot_size(b, 'Shot.PNG') == (640, 480)


class FakeX(threading.Thread):
    """An X server with one client: it keeps the last whole picture, 640x480
    as large as fits the window, 0xRRGGBB per pixel; without shm it says to
    a shared one that it is an error."""

    def __init__(self, shm):
        super().__init__(daemon=True)
        self.shm, self.at, self.now, self.puts, self.errors = shm, 0, (b'', 0, 0), [0, 0], 0
        self.sock = socket.socket(socket.AF_UNIX)
        for self.num in range(70 + os.getpid() % 900, 2000):
            try:
                self.sock.bind('\0/tmp/.X11-unix/X%d' % self.num)
                break
            except OSError:
                pass
        self.sock.listen()
        self.libc = ctypes.CDLL(None)
        self.libc.shmat.restype = ctypes.c_void_p
        self.start()

    def get(self, n):
        d = b''
        while len(d) < n:
            more = self.c.recv(n - len(d))
            if not more:
                raise EOFError
            d += more
        return d

    def event(self, code, detail=0, x=0, y=0, words=None):
        rest = struct.pack('<5I', *words) if words else struct.pack('<I3I4hHBB', 0, 1, 9, 0, 0, 0, x, y, 0, 1, 0)[:28]
        self.c.sendall((struct.pack('<BBH', code, detail, self.seq & 0xFFFF) + rest).ljust(32, b'\0'))

    def reply(self, data=b'', b=0, more=b''):
        self.c.sendall(struct.pack('<BBHI', 1, b, self.seq & 0xFFFF, len(more) // 4) + data.ljust(24, b'\0') + more)

    def run(self):
        try:
            self.c, _ = self.sock.accept()
            self.serve()
        except (EOFError, OSError):
            pass

    def serve(self):
        n, k = struct.unpack('<HH', self.get(12)[6:10])
        self.get((n + 3 & ~3) + (k + 3 & ~3))
        screen = struct.pack('<5I6H3I4B', 1, 2, 0xFFFFFF, 0, 0, 1920, 1080, 500, 300, 1, 1, 0x21, 0, 0, 0, 0, 24, 1)
        screen = screen[:32] + struct.pack('<IBBBB', 0x21, 0, 0, 24, 1)
        depth = struct.pack('<BBHI', 24, 0, 1, 0) + struct.pack('<IBBHIIII', 0x21, 4, 8, 256, 0xFF0000, 0xFF00, 0xFF, 0)
        s = struct.pack('<IIIIHHBBBBBBBBI', 1, 0x400000, 0x1FFFFF, 256, 4, 65535, 1, 1, 0, 0, 32, 32, 8, 255, 0)
        s += b'Fake' + struct.pack('<BBB5x', 24, 32, 32) + screen + depth
        self.c.sendall(struct.pack('<BBHHH', 1, 0, 11, 0, len(s) // 4) + s)
        self.seq = atoms = 0
        while True:
            op, sub, n = struct.unpack('<BBH', self.get(4))
            d = self.get(4 * n - 4)
            self.seq += 1
            if op == 98:                                   # QueryExtension
                self.reply(struct.pack('<4B', d[4:11] == b'MIT-SHM', 130, 65, 128))
            elif op == 1:                                  # CreateWindow
                self.win = struct.unpack('<HH', d[12:16])
            elif op == 16:                                 # InternAtom
                atoms += 1
                self.reply(struct.pack('<I', 100 + atoms))
            elif op == 101:                                # GetKeyboardMapping: the PC's keys as Linux numbers them
                keys = {9: 0xFF1B, 36: 0xFF0D, 111: 0xFF52}
                self.reply(b=1, more=b''.join(struct.pack('<I', keys.get(k, 0)) for k in range(d[0], d[0] + d[1])))
            elif op == 43:                                 # GetInputFocus
                self.reply()
            elif (op, sub) == (130, 1):                    # ShmAttach
                self.at = self.libc.shmat(struct.unpack('<I', d[4:8])[0], None, 0)
            elif (op, sub) == (130, 3) and self.shm:       # ShmPutImage
                w, h = struct.unpack('<HH', d[8:12])
                self.picture(ctypes.string_at(self.at, 4 * w * h), w, h, 0)
                self.event(65)
            elif op == 130 and sub == 3:
                self.errors += 1
                self.c.sendall(struct.pack('<BBHI', 0, 8, self.seq & 0xFFFF, 0).ljust(32, b'\0'))
            elif op == 72:                                 # PutImage, in one or more pieces
                w, h, x, y = struct.unpack('<HHhh', d[8:16])
                rows = d[20:20 + 4 * w * h]
                pieces = rows if y == 0 else pieces + rows
                self.picture(pieces, w, h + y, 1)

    def picture(self, pix, w, h, how):
        if h == min(self.win[1], self.win[0] * 480 // 640):
            self.now = pix, w, h
            self.puts[how] += 1

    def resize(self, w, h):
        self.win = w, h
        self.event(22, words=(1, 1, 0, 0, w | h << 16))

    def shows(self, color, x=0.5, y=0.75):
        """Is the pixel at that part of the picture of this color?"""
        pix, w, h = self.now
        return w and struct.unpack_from('<I', pix, 4 * (int(y * h) * w + int(x * w)))[0] & 0xFFFFFF == color

    def until(self, what, secs=10):
        t0 = time.time()
        while not what():
            assert time.time() - t0 < secs, 'the window does not show it: %s %s' % (self.now[1:], self.puts)
            time.sleep(0.01)


def test_program_x11(b):
    """tos build: a program's window: its picture, keys, the mouse, its size and its end, with a small X server"""
    b.write('Win.HC', """AutoComplete;
CTask *me=Fs;
I64 color=RED;
U0 DrawIt(CTask *,CDC *dc) {dc->color=color; GrRect(dc,0,0,640,480);}
Fs->draw_it=&DrawIt;
I64 c,a1,a2;
"ready\\n";
do {
  c=GetMsg(&a1,&a2,1<<MSG_KEY_DOWN|1<<MSG_MS_L_DOWN);
  if (c==MSG_MS_L_DOWN) {"mouse %d,%d\\n",ms.pos.x,ms.pos.y; color=GREEN;}
  else {"key %c\\n",a1; if (a1=='b') color=BLUE;}
} while (a1!='q');
Sleep(60000);
""")
    b.tos('build', '-o', 'win', 'Win.HC')
    for shm in True, False:
        x = FakeX(shm)
        p = subprocess.Popen([b.path('win')], cwd=b.dir, env=dict(b.env, HOME=b.dir, DISPLAY=':%d' % x.num),
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            x.until(lambda: x.shows(0xAA0000))
            assert x.now[1:] == (1280, 960), x.now[1:]     # the largest that fits a screen of 1920x1080
            x.event(2, 56)                                 # b, and it comes up
            x.event(3, 56)
            x.until(lambda: x.shows(0x0000AA))
            x.resize(800, 480)                             # 640x480 of it, in the middle
            x.until(lambda: x.now[1:] == (640, 480))
            for code in 6, 4, 5:                           # the mouse goes there, down, up
                x.event(code, 1, 80 + 300, 200)
                time.sleep(0.05)
            x.until(lambda: x.shows(0x00AA00))
            x.event(2, 24)                                 # q
            time.sleep(0.1)
            assert x.puts[0] if shm else x.errors == 1 and x.puts[1], (x.puts, x.errors)
            x.event(33, 32, words=(1, 101, 102, 0, 0))                # the window's button to close it
            out = p.communicate(timeout=10)[0].decode()
        finally:
            p.kill()
        assert out == 'ready\nkey b\nmouse 300,200\nkey q\n', out
        assert p.returncode == 0, p.returncode


def tree(top):
    """What is in a folder: {path: the data of a file, or None for a folder}."""
    res = {}
    for d, ds, fs in os.walk(top):
        for n in ds:
            res[os.path.relpath(os.path.join(d, n), top)] = None
        for n in fs:
            with open(os.path.join(d, n), 'rb') as f:
                res[os.path.relpath(os.path.join(d, n), top)] = f.read()
    return res


def state(top):
    """The same, but with what changes when somebody writes there."""
    res = {}
    for d, ds, fs in os.walk(top):
        for n in ds + fs:
            st = os.lstat(os.path.join(d, n))
            res[os.path.relpath(os.path.join(d, n), top)] = st.st_ino, n in fs and (st.st_size, st.st_mtime_ns)
    return res


def edition(light, disk=os.path.join(ROOT, 'disk')):
    """The tree() that TOS is to install: disk/lite, with disk/full laid over it if it isn't the light one.  Some folders
    are empty, and git doesn't keep those."""
    res = dict.fromkeys(('Downloads', 'Downloads/Songs', 'Tmp', 'Tmp/ScrnShots'))
    for d in ['lite'] if light else ['lite', 'full']:
        res.update((n, data) for n, data in tree(os.path.join(disk, d)).items() if n[0] != '.' and n[-1] != '~')
    return res


def is_edition(a, light, disk=os.path.join(ROOT, 'disk')):
    """Is that what the drive has, not patched and not started yet, and nothing else but TOS's own folder there?"""
    got, want = tree(a), edition(light, disk)
    assert got.pop('.tos', 0) is None, 'no .tos in ' + a
    odd = sorted(n for n in got.keys() | want.keys() if got.get(n, 0) != want.get(n, 0))
    assert not odd, '%s is not the %s edition: %s' % (a, 'light' if light else 'full', odd[:10])


def test_install(b):
    """tos install to a folder, and --boot from it: that makes no C:, but one that is there is mounted"""
    for args, name in (['--light', 'lite'], 'lite'), (['new/sys'], 'new/sys'):
        out, err = b.tos('install', *args, '--no-patch')
        has(err, 'TempleOS is in %s; to boot it: tos --mount %s --boot D' % (name, name))
        is_edition(b.path(name), name == 'lite')
    b.write('new/sys/Home/Mine.HC', 'Print("mine, %C:, C: is %d\\n",blkdev.boot_drv_let,Let2Drv(\'C\',FALSE)!=NULL);\n')
    mine = ['--boot', 'D', '-e', '#include "::/Home/Mine"', '--mount', 'new/sys']
    assert b.tos(*mine, root=False)[0] == 'mine, D:, C: is 0\n'
    assert b.tos('--mount', 'lite', '--boot', 'D', '-e', '"%d\\n",FileFind("D:/Demo/Print.HC.Z");', root=False)[0] == '0\n'
    assert not os.path.exists(b.path('.local'))
    assert b.tos(*mine)[0] == 'mine, D:, C: is 1\n'
    assert b.tos('--mount', 'E:new/sys', '--boot=e', '-e', 'Print("%C\\n",blkdev.boot_drv_let);')[0] == 'E\n'
    b.write('other/Kernel/KMain.HC.Z', 'mine')
    has(b.tos('install', 'other', rc=1)[1], 'already has other files')
    assert tree(b.path('other')) == {'Kernel': None, 'Kernel/KMain.HC.Z': b'mine'}
    has(b.tos('install', 'new/sys', '--light', '--no-patch', rc=1)[1], 'already has other files')    # those of the full one
    # C: is not made before all else is found to be right.
    has(b.tos('--mount', 'other', '--boot', 'D', '--light', rc=1, root=False)[1], 'no TempleOS on D:')
    has(b.tos('--boot', 'D', '--light', rc=1, root=False)[1], 'nothing is mounted as D:')
    has(b.tos('--mount', 'nowhere', '--light', rc=1, root=False)[1], 'No such file')
    assert not os.path.exists(b.path('.local'))
    # With --light it is, beside the drive that TOS boots from.
    assert b.tos(*mine, '--light', '--no-patch', root=False)[0] == 'mine, D:, C: is 1\n'
    is_edition(b.path('.local/share/tos/C'), True)


def test_reset(b):
    """tos reset installs C: again and keeps the old one"""
    os.mkdir(b.path('root'))
    args = ['--root', 'root']
    has(b.tos(*args, '-e', 'Print("up\\n");', root=False)[0], 'up')
    good = b.path('root/C/Demo/Print.HC.Z')
    with open(good, 'rb') as f:
        data = f.read()
    with open(good, 'wb') as f:
        f.write(b'broken')
    b.write('root/C/Home/Mine.TXT', 'mine')
    out, err = b.tos('reset', *args)
    has(err, 'the old C: is in')
    has(err, 'Home was not carried over')
    with open(good, 'rb') as f:
        assert f.read() == data
    old = [n for n in os.listdir(b.path('root')) if n.startswith('C.old-')]
    assert len(old) == 1, old
    assert os.path.exists(b.path('root', old[0], 'Home/Mine.TXT'))
    assert not os.path.exists(b.path('root/C/Home/Mine.TXT'))
    # Files that TempleOS needs to start are gone: it says so, and what helps.
    os.remove(b.path('root/C/StartOS.HC.Z'))
    has(b.tos(*args, '-e', '1;', rc=1, root=False)[1], 'tos reset installs it again')
    # A C: that is a link to a drive which is not there now: nothing takes its place, but a reset, which keeps the link.
    shutil.rmtree(b.path('root/C'))
    os.symlink('/away/C', b.path('root/C'))
    has(b.tos(*args, '-e', '1;', rc=1, root=False)[1], "can't open C:")
    has(b.tos('install', *args)[1], 'there is a C: already')
    b.tos('reset', *args, '--light')
    assert os.path.exists(b.path('root/C/StartOS.HC.Z')) and not os.path.islink(b.path('root/C'))
    assert '/away/C' in [os.readlink(b.path('root', n)) for n in os.listdir(b.path('root')) if os.path.islink(b.path('root', n))]


def test_editions(b):
    """the light and the full TempleOS: what is installed where there is no C:, and that one which is there stays"""
    home = b.path('.local/share/tos')
    look = 'Print("%d\\n",FileFind("C:/Demo/Print.HC.Z"));'
    for args, light in (['--light'], True), ([], False):
        out, err = b.tos(*args, '-e', look, root=False)
        assert out == '%d\n' % (not light), out
        has(err, 'installing the %s TempleOS as C: (%s/C)' % ('light' if light else 'full', home))
        out, err = b.tos('--light', '-e', look, root=False)          # the next start uses it
        assert out == '%d\n' % (not light) and 'installing' not in err, (out, err)
        before = state(home + '/C')
        for more in [], ['--light'], ['--root', home]:
            out, err = b.tos('install', *more)
            assert out == '' and 'installing' not in err, (out, err)
            has(err, 'there is a C: already (%s/C), and it stays as it is; tos reset ' % home)
        assert state(home + '/C') == before
        shutil.rmtree(home)
        out, err = b.tos('install', '--no-patch', *args)
        assert out == '', out
        has(err, 'installing the %s TempleOS as C: (%s/C)' % ('light' if light else 'full', home))
        is_edition(home + '/C', light)
        shutil.rmtree(home)
    # A reset installs it where there is none as well.
    for args, light, old in ([], False, None), (['--light'], True, False), (['--light'], True, True), ([], False, True):
        out, err = b.tos('reset', '--no-patch', *args)
        assert out == ''
        is_edition(home + '/C', light)
        kept = sorted(n for n in os.listdir(home) if n != 'C')
        if old is None:
            assert not kept and 'the old C:' not in err, (kept, err)
            continue
        assert re.fullmatch(r'C\.old-\d{8}-\d{6}', kept[-1]), kept
        has(err, 'the old C: is in %s/%s' % (home, kept[-1]))
        is_edition(home + '/' + kept[-1], old)
        time.sleep(1)                       # the next one has another name, and comes after this one
    # tos install DIR is about its folder: it leaves the C: there as it is, and asks for no other.
    before = state(home)
    b.tos('install', 'more', '--light')
    assert state(home) == before
    shutil.rmtree(home)
    b.tos('install', 'more2', '--light')
    assert not os.path.exists(home)


def test_first_start(b):
    """several that start at the same time where there is no C: one makes it, and all use it"""
    ps = [b.popen('-e', 'Print("%d\\n",FileFind("C:/Demo/Print.HC.Z"));', root=False) for _ in range(4)]
    res = [p.communicate(timeout=60) for p in ps]
    assert [out for out, _ in res] == [b'1\n'] * 4, res
    assert sum(err.count(b'installing') for _, err in res) == 1, res
    assert os.listdir(b.path('.local/share/tos')) == ['C']
    # What one left that was killed while it installed does no harm.
    os.rename(b.path('.local/share/tos/C'), b.path('.local/share/tos/C.new'))
    b.write('.local/share/tos/C.new/Half.TXT', 'half')
    b.tos('reset', '--light', '--no-patch')
    assert os.listdir(b.path('.local/share/tos')) == ['C']
    is_edition(b.path('.local/share/tos/C'), True)
    # One that can't write all of it, as on a full disk, leaves nothing of it, and the C: that is there stays.
    p = subprocess.run(['bash', '-c', 'ulimit -f 150; exec "$@"', '-', TOS, 'reset'], cwd=b.dir, env=b.env,
                       stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=30)
    assert p.returncode == 1 and "can't write" in p.stderr and 'File too large' in p.stderr, p
    assert os.listdir(b.path('.local/share/tos')) == ['C']
    is_edition(b.path('.local/share/tos/C'), True)


def small_tos(b):
    """A TOS as a system has it, bin/tos and share/tos in one folder; in /tmp, where files have modes.  Its
    TempleOS is only a few small files: it can be installed, but doesn't start."""
    top = os.path.join(b.sockets, 'usr')
    os.makedirs(top + '/bin')
    shutil.copy(TOS, top + '/bin/tos')
    for name, text in {'lite/StartOS.HC.Z': 'lite', 'lite/Both.TXT': 'lite', 'lite/Doc/Old.TXT': 'lite',
                       'full/Both.TXT': 'full', 'full/Doc/New.TXT': 'full', 'full/Demo/In/New.TXT': 'full'}.items():
        name = os.path.join(top, 'share/tos/disk', name)
        os.makedirs(os.path.dirname(name), exist_ok=True)
        with open(name, 'w') as f:
            f.write(text)
    shutil.copytree(os.path.join(ROOT, 'patches'), top + '/share/tos/patches')
    return top


def test_places(b):
    """where C: goes: --root, $TOS_ROOT, $XDG_DATA_HOME if it is a whole path, ~/.local/share; and the folders' modes"""
    prog = small_tos(b) + '/bin/tos'
    home = os.path.join(b.sockets, 'home')
    os.mkdir(home, 0o755)
    for args, env, want in (([], {}, '.local/share/tos'),
                            ([], {'XDG_DATA_HOME': ''}, '.local/share/tos'),
                            ([], {'XDG_DATA_HOME': 'rel'}, '.local/share/tos'),
                            ([], {'XDG_DATA_HOME': './rel'}, '.local/share/tos'),
                            ([], {'XDG_DATA_HOME': home + '/data/mine'}, 'data/mine/tos'),
                            ([], {'XDG_DATA_HOME': home + '/data', 'TOS_ROOT': home}, ''),
                            (['--root', b.dir], {'XDG_DATA_HOME': home + '/data', 'TOS_ROOT': home}, None)):
        err = b.tos('reset', *args, prog=prog, env=dict(env, HOME=home))[1]
        where = b.dir if want is None else os.path.normpath(os.path.join(home, want))
        has(err, 'as C: (%s/C)' % where)
        assert sorted(os.listdir(b.dir)) == (['C', 'run'] if want is None else ['run']), (args, env, os.listdir(b.dir))
        assert os.path.exists(where + '/C/StartOS.HC.Z'), (args, env)
        made = where[len(home) + 1:] if want else ''
        while made:                         # the folders that were missing are for the user alone
            assert os.stat(os.path.join(home, made)).st_mode & 0o7777 == 0o700, made
            made = os.path.dirname(made)
        shutil.rmtree(os.path.join(home, want.split('/')[0]) if want else where + '/C')
    # Those that are there stay as they are.
    os.makedirs(home + '/.local/share')
    os.chmod(home + '/.local', 0o755)
    os.chmod(home + '/.local/share', 0o750)
    b.tos('reset', prog=prog, env={'HOME': home})
    assert [os.stat(home + d).st_mode & 0o777 for d in ('', '/.local', '/.local/share', '/.local/share/tos')] == [0o755, 0o755, 0o750, 0o700]
    # With TOS itself in ~/.local, C: is beside its own files, and neither minds the other.
    share = os.path.dirname(os.path.dirname(prog)) + '/share'
    own = state(share)
    for _ in range(2):
        b.tos('reset', prog=prog, env={'XDG_DATA_HOME': share})
    is_edition(share + '/tos/C', False, share + '/tos/disk')
    assert {n: s for n, s in state(share).items() if not n.startswith('tos/C')} == own
    # A second reset in the same second, or on a day that comes twice: the old ones all stay.
    for i in range(60):
        os.mkdir(home + '/.local/share/tos/C.old-' + time.strftime('%Y%m%d-%H%M%S', time.localtime(time.time() + i)))
    err = b.tos('reset', prog=prog, env={'HOME': home})[1]
    assert re.search(r'the old C: is in \S*/C\.old-\d{8}-\d{6}-2;', err), err
    # No folder can be made there.
    b.write('file', '')
    for env in {'XDG_DATA_HOME': b.path('file')}, {'HOME': b.path('file')}:
        err = b.tos('reset', rc=1, prog=prog, env=env)[1]
        has(err, "can't make the folder " + b.path('file'))
        has(err, '--root DIR')


def test_no_home(b):
    """no $HOME: the home folder is that of the user's entry in /etc/passwd; without one, C: needs --root"""
    if not shutil.which('bwrap') or subprocess.run(['bwrap', '--ro-bind', '/', '/', 'true'], stderr=subprocess.DEVNULL).returncode:
        return
    prog = small_tos(b) + '/bin/tos'
    home, passwd = os.path.join(b.sockets, 'home'), os.path.join(b.sockets, 'passwd')
    os.mkdir(home)
    for entry, home_var, ok in (('me:x:%d:%d::%s:/bin/sh\n' % (os.getuid(), os.getgid(), home), None, True),
                                ('me:x:%d:%d::%s:/bin/sh\n' % (os.getuid(), os.getgid(), home), 'rel', True), ('', None, False)):
        with open(passwd, 'w') as f:
            f.write(entry)
        # Nothing else can be written in there: not your home folder, whatever TOS takes for it.
        cmd = ['bwrap', '--ro-bind', '/', '/', '--dev', '/dev', '--proc', '/proc', '--bind', b.sockets, b.sockets,
               '--ro-bind', passwd, '/etc/passwd', '--unsetenv', 'HOME'] + (['--setenv', 'HOME', home_var] if home_var else [])
        p = subprocess.run(cmd + [prog, 'reset'], cwd=b.dir, env=b.env, stdin=subprocess.DEVNULL, capture_output=True,
                           text=True, timeout=30)
        assert p.returncode == (0 if ok else 1), (entry, p)
        if ok:
            has(p.stderr, 'as C: (%s/.local/share/tos/C)' % home)
            shutil.rmtree(home + '/.local')
        else:
            has(p.stderr, 'no home folder')
            has(p.stderr, '--root DIR')
    assert os.listdir(home) == []


def test_originals(b):
    """TOS's own files, in ../share/tos and read-only: they stay as they are, and copies of them can be written to"""
    top = small_tos(b)
    share, prog = top + '/share/tos', dict(prog=top + '/bin/tos')
    lite, full = share + '/disk/lite', share + '/disk/full'
    for name in '.directory', '.tos', 'Both.TXT~':              # what others leave there is not TempleOS's
        with open(os.path.join(lite, name), 'w') as f:
            f.write('no')
    want = {light: edition(light, share + '/disk') for light in (True, False)}
    assert want[True]['Both.TXT'] == b'lite' and want[False]['Both.TXT'] == b'full' and len(want[False]) == 12, want
    with open('/proc/self/status') as f:
        umask = int(re.search(r'^Umask:\s*(\d+)', f.read(), re.M).group(1), 8)
    has(b.tos('patches', **prog)[0], 'flood-fill')
    a = os.path.join(b.sockets, 'C')
    try:
        subprocess.run(['chmod', '-R', 'a-w', top], check=True)
        before = state(top)
        for light in True, False:
            for args in ['reset', '--root', b.sockets], ['install', a], ['install', '--root', b.sockets]:
                b.tos(*args, *(['--light'] if light else []), **prog)
                is_edition(a, light, share + '/disk')
                for name, data in want[light].items():
                    mode = os.stat(os.path.join(a, name)).st_mode & 0o7777
                    assert mode == (0o777 if data is None else 0o666) & ~umask, (name, oct(mode))
                shutil.rmtree(a)
        assert state(top) == before
    finally:
        subprocess.run(['chmod', '-R', 'u+w', top], check=True)
    # No drive is made among them, where its files and patches would change them.
    before = state(top)
    os.symlink(lite, b.path('link'))
    for d in lite, full, full + '/Demo', lite + '/New/Drive', lite + '/../full', 'link', 'link/New':
        has(b.tos('install', d, rc=1, **prog)[1], 'the originals')
    has(b.tos('reset', '--root', lite, rc=1, **prog)[1], 'the originals')
    assert state(top) == before
    # Part of them is missing: nothing is made, and it says what is missing.
    os.rename(full, full + '-away')
    for i in range(2):
        for args in ['reset'], ['install', 'new'], ['install'], ['run']:
            has(b.tos(*args, rc=1, root=False, **prog)[1], 'no files in ' + full if i else 'disk/full')
        assert sorted(os.listdir(b.dir)) == ['link', 'run'], os.listdir(b.dir)
        os.makedirs(full, exist_ok=True)
    b.tos('install', 'new', '--light', **prog)                  # that needs only the other folder
    is_edition(b.path('new'), True, share + '/disk')
    # They can be one folder up, too, as in build/ of the sources.
    os.rename(share + '/disk', top + '/disk')
    b.tos('install', 'up', '--light', **prog)
    is_edition(b.path('up'), True, top + '/disk')


def test_patches(b):
    """tos patches, --no-patch, --patch, --skip-patch, and a patch that is gone"""
    out, _ = b.tos('patches')
    names = re.findall(r'^\S+', out, re.M)
    for n in ('titanium', 'budget-first-run', 'float-literals', 'except-code'):
        assert n in out, out
    os.mkdir(b.path('root'))
    args = ['--root', 'root']
    code = 'Print("%d ",1e2==100.0);Print("%d\\n",FileFind("C:/Apps/Budget/BgtFile.HC.Z"));'
    out, err = b.tos(*args, '--no-patch', '-e', code, root=False)
    assert out == '0 1\n', out
    with open(b.path('root/C/Apps/Budget/BgtFile.HC.Z'), 'rb') as f:
        plain = f.read()
    out, err = b.tos(*args, '-e', code, root=False)
    assert out.startswith('1 '), out
    has(err, 'budget-first-run')
    out, err = b.tos(*args, '--patch', 'titanium,except-code', '-e', code, root=False)
    assert out == '0 1\n', out
    with open(b.path('root/C/Apps/Budget/BgtFile.HC.Z'), 'rb') as f:
        assert f.read() == plain
    out, err = b.tos(*args, '--skip-patch', 'float-literals', '-e', code, root=False)
    assert out.startswith('0 '), out
    # A patch that TOS had once, and no longer has: the original comes back.
    done = b.path('root/C/.tos/patches')
    with open(done) as f:
        lines = f.read()
    has(lines, 'budget-first-run ')
    with open(done, 'w') as f:
        f.write(lines.replace('budget-first-run ', 'gone '))
    out, err = b.tos(*args, '--skip-patch', 'budget-first-run', '-e', code, root=False)
    has(err, 'without patch: gone')
    with open(b.path('root/C/Apps/Budget/BgtFile.HC.Z'), 'rb') as f:
        assert f.read() == plain


def test_pick3d(b):
    """patch pick3d: random numbers that were too high for a point (three of the four seeds) or a picture of ::/Demo/Graphics/Pick3D"""
    ps = [b.popen('--quit', '25', '--type', '{WAIT:500}{ESC}', '-e', 'Seed(%d);#include "::/Demo/Graphics/Pick3D"' % seed)
          for seed in (5258, 6060, 6924, 6905)]
    for p in ps:
        out, err = p.communicate(timeout=30)
        assert p.returncode == 0 and b'Move things' in out and b'Fault' not in out + err, (p.returncode, out + err)


# ------------------------------------------------------------ steps


def test_steps(b):
    """--type, --wait, --shot, --screen, --read, --view in their order"""
    code = 'I64 c;Print("ready\\n");while((c=GetChar(,FALSE))!=\'q\')Print("got %c\\n",c);'
    out, _ = b.tos('--type', 'ab', '--shot', 'a.png', '--view', '-10,-20,700,500', '--shot', 'b.png', '--screen',
                   '--type', '-', '-e', code, input='q')
    has(out, 'got a\ngot b\n')
    has(out, 'MENU')
    assert shot_size(b, 'a.png') == (640, 480)
    assert shot_size(b, 'b.png') == (700, 500)
    b.tos('--view', '0,0,100,100', '--shot', 'end.png', '-e', 'Sleep(300);')
    assert shot_size(b, 'end.png') == (100, 100)
    b.tos('--shot', '/nowhere/x.png', '-e', '1;')
    b.tos('--type', '{ESC}', '--shot', '/nowhere/x.png', '-e', 'Sleep(300);', rc=1)
    b.tos('--wait', '0.1', '--shot', '-', '-e', 'Sleep(500);')
    assert png_size(b.raw) == (640, 480)
    out, _ = b.tos('--type', '6*7;{ENTER}', '--wait', '0.2', '--read', '--quit', '3')
    has(out, 'ans=0x0000002A=42')
    # Time is up before the program can begin: that is no success.
    _, err = b.tos('--quit', '0.001', '-e', '1;', rc=1)
    has(err, 'time was up before the program began')
    b.tos('--quit', '3', '-e', 'Sleep(20000);')               # 3: with C: on a slow disk it takes 1 until the program begins


# ------------------------------------------------------------ instances


def test_background(b):
    """tos start, list, send and stop"""
    id = b.tos('start')[0].strip()
    assert re.fullmatch('[a-z][a-z2-9]{3}', id), id
    assert list(b.running()) == [id]
    assert b.to(id, '-e', 'I64 x=41;Print("a\\n");') == 'a\n'
    assert b.to(id, '-e', 'x++;', '-e', 'Print("%d\\n",x);') == '42\n'
    has(b.to(id, '--screen'), 'Print("%d\\n",x);')
    b.to(id, '--type', 'x*2;{ENTER}')
    b.reads(id, 'ans=0x00000054=84')
    assert 'ans=0x00000054' not in b.to(id, '--read')
    b.to(id, '--shot', 'x.png')
    assert shot_size(b, 'x.png') == (640, 480)
    b.to(id, '--view', '0,0,320,200', '--shot', 'y.png')
    assert shot_size(b, 'y.png') == (320, 200)
    # Errors come back, and it goes on.
    has(b.to(id, '-e', "throw('Oops');", rc=1), 'Except:Oops')
    has(b.to(id, '-e', 'I64 *p=0x10;*p=1;', rc=1), 'Page Fault')
    has(b.to(id, 'none.HC', rc=1), 'no file none.HC')
    b.tos('send', id, '-e', 'Print("on\\n");')
    b.tos('stop', id)
    assert not b.running()
    assert os.listdir(b.path('run/tos')) == [], os.listdir(b.path('run/tos'))


def test_background_program(b):
    """a program in the background, and jobs next to it"""
    b.write('Loop.HC', 'I64 n=0,c=0;Print("loop\\n");do{c=GetChar(,FALSE);n++;}while(c!=\'q\');Print("%d keys\\n",n);\n')
    assert b.tos('start', '--id', 'loop', 'Loop.HC')[0] == 'loop\n'
    has(b.tos('list')[0], 'Loop.HC')
    b.reads('loop', 'loop')
    assert b.to('loop', '-e', 'Print("beside it\\n");') == 'beside it\n'
    _, err = b.tos('send', 'loop', '-e', 'n++;', rc=1)
    has(err, 'the main terminal is busy')
    b.to('loop', '--type', 'abq')
    b.reads('loop', '3 keys')
    assert b.to('loop', '-e', 'Print("%d\\n",n);') == '3\n'       # its terminal goes on
    has(b.tos('start', '--id', 'loop', rc=1)[1], 'there is a TOS with the ID loop')


def test_session(b):
    """tos send ID with nothing else: HolyC from stdin, line by line"""
    b.tos('start', '--id', 's')
    code = '''I64 Sq(I64 a)
{ // more lines (
  return a*a;
}
#define SIX 6
"%d\\n",Sq(12);

#ifdef SIX
"six %d\\n",SIX;
#endif
throw('No');
"and on /* no comment \\"\\n";
'''
    out = b.to('s', input=code).splitlines()
    assert out[0] == '144' and out[1] == 'six 6' and out[2].startswith('Except:No:'), out
    assert out[3] == 'and on /* no comment "', out


def test_live_mount(b):
    """--mount in a TOS that runs, and programs from there"""
    b.write('p/Main.HC', '#include "Lib"\nHi;\n')
    b.write('p/Lib.HC', 'U0 Hi(){Print("hi from %s\\n",DirCur);}\n')
    os.mkdir(b.path('q'))
    b.tos('start', '--id', 'm')
    out = b.to('m', '--mount', 'p', 'p/Main.HC')
    has(out, 'D: ' + os.path.realpath(b.path('p')))
    has(out, 'hi from D:/')
    has(b.to('m', '--mount', 'q'), 'E: ')
    has(b.tos('send', 'm', '--mount', 'D:q', rc=1)[1], "can't mount")
    # They survive a reboot, and so does the ID.
    pid = b.running()['m']
    b.to('m', '-e', 'Reboot;', rc=None)
    time.sleep(0.7)
    assert b.running() == {'m': pid}
    has(b.to('m', '-e', 'Dir("D:/*");'), 'Lib.HC')


def test_reboot(b):
    """Reboot() under run and start: a program of the command line that calls it is over, and TOS stays what it was"""
    assert b.tos('-e', '"once\\n";Reboot;"not here\\n";')[0] == 'once\n'
    b.write('Boot.HC', 'FileWrite("B:/Again.TXT","x",1);"up\\n";Reboot;\n')
    b.tos('start', '--id', 'r', 'Boot.HC')
    time.sleep(1.5)
    assert b.to('r', '-e', '"%d\\n",FileFind("B:/Again.TXT");') == '0\n'       # B: is new, and nothing wrote there
    # At once, on a CPU that others keep busy: the command knows that it was up.
    one = {min(os.sched_getaffinity(0))}
    busy = [subprocess.Popen(['sh', '-c', 'while :; do :; done'], preexec_fn=lambda: os.sched_setaffinity(0, one)) for _ in range(2)]
    try:
        for i in range(6):
            p = subprocess.run([TOS, 'start'] + b.args + ['--id', 'q%d' % i, '-e', 'Reboot;'], cwd=b.dir, env=b.env,
                               stdin=subprocess.DEVNULL, capture_output=True, timeout=30, preexec_fn=lambda: os.sched_setaffinity(0, one))
            assert (p.returncode, p.stdout) == (0, b'q%d\n' % i), p
    finally:
        for p in busy:
            p.kill()
            p.wait()
    out, err = b.tos('start', '--id', 's', '--wait', '20', '-e', 'Reboot;', rc=1)     # nobody does the steps that are left
    assert out == 's\n'
    has(err, 'TempleOS rebooted before all steps were done')
    # --light has made C:, and is not to make it again.
    b.tos('start', '--id', 'l', '--light', root=False)
    pid = b.running()['l']
    b.to('l', '-e', 'In("a\\n0x1000\\n\\n");Mount;')
    b.to('l', '-e', 'FileWrite("A:/Again.TXT","x",1);FileWrite("B:/Again.TXT","x",1);FileWrite("C:/Again.TXT","x",1);Reboot;', rc=None)
    time.sleep(1.5)
    assert b.to('l', '-e', '"%d %d %d %d\\n",FileFind("B:/Again.TXT"),FileFind("C:/Demo/Print.HC.Z"),Let2Drv(\'A\',FALSE)!=NULL,'
                'FileFind("C:/Again.TXT");') == '0 0 0 1\n'
    assert b.running()['l'] == pid
    b.tos('stop', 'all')
    # The same for one that this command waits for: its ID, drives and options stay, and the steps don't come again.
    b.write('p/In.TXT', 'in p')
    b.write('q/In.TXT', 'in q')
    b.write('v/In.TXT', 'in v')
    for cmd in ['run'], []:
        p = b.popen(*cmd, '--headless', '--mount=p', '--cpus', '3', '--type', '1+1;{ENTER}', '-m', 'L:v', '--b-size=1M', '--skip-patch', 'float-literals')
        id = b.only()
        pid = b.running()[id]
        has(b.to(id, '--mount', 'q'), 'E: ')
        b.reads(id, 'ans=0x00000002=2')
        b.to(id, '-e', 'FileWrite("B:/Again.TXT","x",1);Reboot;', rc=None)
        time.sleep(1.5)
        assert b.running() == {id: pid} and p.poll() is None
        assert b.to(id, '-e', '"%d %d %X %d\\n",FileFind("B:/Again.TXT"),mp_cnt,Let2BlkDev(\'B\')->max_blk+1,1e2==100.0;'
                    '"%s,%s,%s\\n",FileRead("D:/In.TXT"),FileRead("E:/In.TXT"),FileRead("L:/In.TXT");') == '0 3 800 0\nin p,in q,in v\n'
        assert 'ans=0x00000002' not in b.to(id, '--read', '--screen')
        b.tos('stop', id)
        assert (p.wait(10), p.stderr.read()) == (0, b'')


def test_gone(b):
    """clients and instances that end without a word"""
    b.tos('start', '--id', 'g')
    p = b.popen('send', 'g', '-e', 'I64 i;for(i=0;i<12;i++){Print("%d\\n",i);Sleep(50);}')
    assert p.stdout.readline() == b'0\n'
    p.kill()
    p.communicate()
    b.reads('g', '11\n')          # it ran on, and its text went to the log
    # One that does not read its text stops only its own program.
    p = b.popen('send', 'g', '-e', 'I64 k;for(k=0;k<300000;k++)Print("line %d of a long text\\n",k);')
    time.sleep(1)
    assert b.to('g', '-e', 'Print("still here\\n");') == 'still here\n'
    out, _ = p.communicate(timeout=30)
    assert out.decode() == ''.join('line %d of a long text\n' % k for k in range(300000))
    # A client whose TOS is closed is told.
    p = b.popen('send', 'g', '-e', 'Sleep(60000);')
    time.sleep(0.3)
    b.tos('stop', 'g')
    _, err = p.communicate(timeout=10)
    assert p.returncode == 1
    has(err.decode(), 'g ended')
    # Killed: its socket is stale, and the ID free.
    b.tos('start', '--id', 'g')
    os.kill(b.running()['g'], signal.SIGKILL)
    time.sleep(0.2)
    has(b.tos('send', 'g', '-e', '1;', rc=1)[1], 'no TOS with the ID g')
    b.tos('start', '--id', 'g')
    assert b.to('g', '-e', 'Print("new\\n");') == 'new\n'
    os.kill(b.running()['g'], signal.SIGTERM)
    time.sleep(0.5)
    assert os.listdir(b.path('run/tos')) == []


def test_left(b):
    """what a TOS in the background takes of the host's memory, and leaves there"""
    def rss():
        with open('/proc/%d/status' % pid) as f:
            return int(re.search(r'^RssAnon:\s*(\d+)', f.read(), re.M).group(1)) >> 10
    # B: is memory, and takes only what is written there; it is no file, and nothing of it is left.
    os.mkdir(b.path('tmp'))
    b.tos('start', '--id', 'l', '--b-size', '1G', env={'TMPDIR': b.path('tmp')})
    pid, all_shm = b.running()['l'], set(os.listdir('/dev/shm'))
    was = rss()
    b.to('l', '-e', 'U8 *a=MAlloc(1<<20);MemSet(a,1,1<<20);I64 i;for (i=0;i<100;i++) FileWrite(MStrPrint("B:/%d.TXT",i),a,1<<20);')
    grown = rss() - was
    assert 100 <= grown < 115, (was, grown)
    b.to('l', '-e', 'Unmount(\'B\');')
    assert rss() < was + 15, (was, rss())
    b.to('l', '-e', 'In("b\\n0x20000\\n\\n");Mount;')
    has(b.to('l', '-e', '"%d\\n",FileWrite("B:/X.TXT","x",1)!=0;'), '1')
    links = [os.readlink('/proc/%d/fd/%s' % (pid, f)) for f in os.listdir('/proc/%d/fd' % pid)]
    assert not [l for l in links if '/dev/shm' in l or '/tmp/' in l and 'tos-run-' not in l], links
    os.kill(pid, signal.SIGKILL)
    assert not os.listdir(b.path('tmp')) and not [n for n in set(os.listdir('/dev/shm')) - all_shm if 'tos' in n]
    # Its messages go to a file, which doesn't fill the disk: when it is long, only its end stays.
    b.tos('start', '--id', 'm')
    log = b.path('run/tos/m.log')
    with open(log, 'a') as f:
        f.write(''.join('line %d\n' % i for i in range(150000)))
    assert os.path.getsize(log) > 1500000
    b.tos('send', 'm', '-e', 'try MAlloc(1<<42); catch Fs->catch_except=TRUE;')
    with open(log) as f:
        lines = f.read().splitlines()
    assert lines[-1].startswith('tos: out of memory (wanted') and lines[-2] == 'line 149999', lines[-3:]
    assert 1000 < len(lines) < 20000 and lines[0].startswith('line 1'), (len(lines), lines[:2])
    # A program that goes on and on without memory doesn't get a line for each time.
    b.tos('send', 'm', '-e', 'I64 i; for (i=0;i<60000;i++) try MAlloc(1<<42); catch Fs->catch_except=TRUE;'
          'Sleep(1100); try MAlloc(1<<42); catch Fs->catch_except=TRUE;', root=False)
    with open(log) as f:
        told = [l for l in f.read().splitlines() if l.startswith('tos: out of memory')]
    more = [int(m.group(1)) for m in (re.search(r'; (\d+) times more before', l) for l in told) if m]
    assert len(told) < 60 and more and sum(more) + len(told) == 60002, (len(told), more)


# ------------------------------------------------------------ RAM disks


def test_ram_disks(b):
    """B: is as large as --b-size says, A: isn't there until Mount, and each TOS has its own"""
    show = '"%X %d %d\\n",Let2BlkDev(\'B\')->max_blk+1,FileFind("B:/X.TXT"),Let2Drv(\'A\',FALSE)!=NULL;'
    assert b.tos('-e', show)[0] == '20000 0 0\n'
    assert b.tos('--b-size', '1M', '-e', show)[0] == '800 0 0\n'
    assert b.tos('--b-size', '64K', '-e', 'FileWrite("B:/X.TXT","x",1);' + show)[0] == '80 1 0\n'
    # Without memory for it there is no B:, and all else goes on.  Mount() can make one that there is memory for.
    out, err = b.tos('--b-size', '16384G', '-e', '"%d\\n",Let2Drv(\'B\',FALSE)!=NULL;In("b\\n0x100\\n\\n");Mount;' + show)
    has(err, 'there is no memory for B: (16777216 MB), so there is no B:')
    assert out.startswith('0\n') and out.endswith('\n100 0 0\n'), out
    for id in 'xy':
        b.tos('start', '--id', id)
    b.to('x', '-e', 'FileWrite("B:/X.TXT","x",1);In("a\\n0x1000\\n\\n");Mount;')
    b.to('x', '-e', 'FileWrite("A:/A.TXT","in A:",5);')
    assert b.to('x', '-e', show + '"%s\\n",FileRead("A:/A.TXT");') == '20000 1 1\nin A:\n'
    assert b.to('y', '-e', show) == '20000 0 0\n'


# Everything of TempleOS's that writes to a disk, other than to its files; %s is the drive's letter.
WRITERS = r"""Fmt('%s',,FALSE);
Fmt('%s',FALSE,FALSE,FSt_REDSEA);
Drv('%s');Fmt(0,,FALSE,FSt_FAT32);
BlkWrite(Let2Drv('%s'),bf,Let2Drv('%s')->drv_offset,2048);
BlkWriteZero(Let2Drv('%s'),0,100000);
ClusBlkWrite(Let2Drv('%s'),bf,1,100);
ClusWrite(Let2Drv('%s'),bf,1,100);
ClusAlloc(Let2Drv('%s'),0,1000);
RedSeaFreeClus(Let2Drv('%s'),1,1000);
DskChg('%s');
DskChk('%s',TRUE,FALSE);
DskPrt('%s',1.0);
BootMHDZero('%s');
Let2BlkDev('%s')->type=BDT_RAM;Fmt('%s',,FALSE);
Let2BlkDev('%s')->RAM_dsk=bf;Let2BlkDev('%s')->max_blk=2047;Fmt('%s',,FALSE);
BlkWrite(Let2Drv('%s'),bf,88,1000);
Let2BlkDev('%s')->type=BDT_ATA;
DrvMap('A',Let2Drv('%s'));Fmt('A',,FALSE);BlkWriteZero(Let2Drv('A'),88,5000);
DrvMap('%s',Let2Drv('A'));
CDrv *was=Let2Drv('%s');DrvMap('%s',Let2Drv('B'));Fmt('%s',,FALSE);Ram('%s');DrvMap('B',Let2Drv('%s'));DrvMap('%s',was);
Unmount('%s');
FileWrite("%s:/New.TXT","x",1);
Fmt('%s',,FALSE);
RamDisk('%s');Fmt('%s',,FALSE);Ram('%s');
Unmount('%s');
"""


def test_folders_kept(b):
    """what formats a disk, writes its blocks, maps or unmounts it changes nothing in a host folder"""
    for name in 'd/One.TXT', 'd/Sub/Deep/Two.TXT', 'e/Three.TXT', 'e/Three.HC':
        b.write(name, name * 1000)
    b.tos('--light', '-e', '1;', root=False)                   # it has a C: of its own
    top = b.path('.local/share/tos/C')
    os.remove(os.path.join(top, 'Home/Registry.HC.Z'))         # TempleOS writes that when it starts
    was = tree(top), tree(b.path('d')), tree(b.path('e'))
    b.write('Harm.HC', r"""U0 Try(U8 *st)
{
  "%s\n",st;
  try ExePutS(st);
  catch {
    "exception %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  Drv('B');		//Some go to the drive that they have.
}
U0 RamDisk(U8 let)
{//in the folder's place
  CBlkDev *bd=BlkDevNextFreeSlot('A',BDT_RAM);
  bd->first_drv_let=let;
  bd->max_blk=0x3FF;
  bd->drv_offset=88;
  BlkDevAdd(bd,,TRUE,TRUE);
}
U0 Ram(U8 let)
{//The letter is a RAM disk's.
  U8 *st=MStrPrint("%C:/Ram.TXT",let);
  FileWrite(st,"x",1);
  "%C: instead: %d\n",let,FileFind(st);
  Free(st);
  DelTree(st=MStrPrint("%C:/*",let));
  Free(st);
}
U8 *bf=MAlloc(2048*BLK_SIZE);
MemSet(bf,'x',2048*BLK_SIZE);
""" + ''.join('Try("%s");\n' % s.replace('%s', let).replace('\\', '\\\\').replace('"', '\\"')
                      for let in 'EDC' for s in WRITERS.splitlines()) + '"done\\n";\n')
    out = b.tos('--mount', 'd', '--mount', 'e', 'Harm.HC', root=False)[0]
    assert out.endswith('done\n'), out
    now = tree(top), tree(b.path('d')), tree(b.path('e'))
    now[0].pop('Home/Registry.HC.Z', None)
    assert now == was, [n for a, o in zip(now, was) for n in set(a) ^ set(o)]
    for let in 'CDE':
        assert out.count(let + ": is a host folder: it can't be formatted.") >= 5, (let, out)
        assert out.count(let + ': is a host folder: no block access.') >= 5, (let, out)
        assert out.count(let + ': instead: 1\n') == 2, (let, out)


def test_debug_disk(b):
    """MakeDbgDistro, as it is in ::/Demo/AcctExample/TOS: a disk at a fixed address, that disk in a file, and a CD made on B:"""
    # Three of the files that it copies, and two functions that it compiles with, are in Terry's own files, which nobody has.
    b.write('Dbg.HC', r"""DirMk("~/Sup1");
DirMk("~/Sup1/Sup1Distro");
FileWrite("~/Sup1/Sup1Distro/DbgStartOS.HC.Z","start",5);
FileWrite("~/Sup1/Sup1Distro/DbgMakeAdam.HC.Z","adam",4);
FileWrite("~/Sup1/Sup1Distro/DbgMount.HC.Z","mount",5);
U0 DskChkAll() {}
I64 F2(U8 *,U8 *) {return 0;}
#include "::/Adam/AutoComplete/MakeAC"
#include "::/Demo/AcctExample/TOS/TOSCfg"
#include "::/Demo/AcctExample/TOS/TOSDistro"
U8 *cfg=CFG_DBG_DISTRO;	//Kernel/KCfg.HC has another one of that name.
U0 Look()
{
  CBlkDev *bd=Let2BlkDev('A');
  I64 size;
  U8 *b=FileRead("C:/Tmp/DbgDistro.BIN.Z",&size);
  "
%s
at %X, %X blocks, Chk:%d
",cfg,bd->RAM_dsk,bd->max_blk+1,DskChk('A');
  "%d bytes, the disk's: %d
",size,!MemCmp(b,bd->RAM_dsk,size);
  "%s %s %s
",FileRead("A:/StartOS.HC.Z"),FileRead("A:/Adam/MakeAdam.HC.Z"),FileRead("A:/Adam/DbgMount.HC.Z");
}
U0 Same(U8 *mask,U8 *dir)
{
  I64 n1,n2,cnt=0,bad=0;
  U8 *a,*b,*st;
  CDirEntry *de=FilesFind(mask,FUF_JUST_FILES),*d;
  for (d=de;d;d=d->next) {
    a=FileRead(d->full_name,&n1);
    b=FileRead(st=MStrPrint("%s/%s",dir,d->name),&n2);
    if (!b || n1!=n2 || MemCmp(a,b,n1)) bad++;
    cnt++;
    Free(a); Free(b); Free(st);
  }
  DirTreeDel(de);
  "%s: %d files, %d are not the same
",mask,cnt,bad;
}
DbgDistroFilePrep;	//There is no A: yet,
Look;
Same("A:/Kernel/*","C:/Kernel");
Same("A:/Kernel/BlkDev/*","C:/Kernel/BlkDev");
Same("A:/Compiler/*","C:/Compiler");
MakeDbgDistro;		//and here it is.  This copies all of C: to B:, too, and makes a CD of that there.
Look;
I64 cd=MountFile("B:/TOS_Distro.ISO.C");
CDirEntry de;
FileFind(MStrPrint("%C:/0000Boot/0000Kernel.BIN.C",cd),&de);
"
CD Chk:%d, B: Chk:%d, the CD's kernel: %d bytes at block %d
",DskChk(cd),DskChk('B'),de.size,de.clus;
""")
    out = b.tos('Dbg.HC', root=False)[0]
    disks = re.findall(r'\na0x(\w+)\n0x(\w+)\n\nat (\w+), (\w+) blocks, Chk:0\n(\d+) bytes, the disk\'s: 1\nstart adam mount\n', out)
    assert len(disks) == 2 and disks[0] == disks[1], (disks, out[-3000:])
    at, blks, size = int(disks[0][0], 16), int(disks[0][1], 16), int(disks[0][4])
    assert disks[0][2:4] == disks[0][:2] and size == blks << 9 and blks >= 0x300, disks
    assert 0x10000 <= at and at + size <= 0x97000, disks
    for mask in 'A:/Kernel', 'A:/Kernel/BlkDev', 'A:/Compiler':
        n = re.search(re.escape(mask) + r'/\*: (\d+) files, 0 are not the same\n', out)
        assert n and int(n[1]) >= 3, out[-600:]
    has(out, "\nCD Chk:0, B: Chk:0, the CD's kernel: 583552 bytes at block 102\n")       # as in TempleOS


def test_program_disks(b):
    """tos build: a program has the drives that it has in TOS: its own B:, and A: with Mount"""
    b.write('p/Disks.HC', r"""U0 Caught(U8 *st)
{
  "%s: %c
",st,Fs->except_ch;
  Fs->catch_except=TRUE;
}
U0 Look(U8 *mask)
{
  CDirEntry *de=FilesFind(mask),*d;
  for (d=de;d;d=d->next) "%04X %X %6d %s
",d->attr,d->clus,d->size,d->full_name;
  DirTreeDel(de);
}
U0 At(I64 at)
{
  CBlkDev *bd=BlkDevNextFreeSlot('A',BDT_RAM);
  bd->RAM_dsk=at;
  bd->max_blk=0x2FF;
  bd->drv_offset=19<<2+(DVD_BLK_SIZE*2+DVD_BOOT_LOADER_SIZE)/BLK_SIZE;
  "disk at %X: %d
",at,BlkDevAdd(bd,I64_MIN,FALSE,TRUE);
}
CBlkDev *bd=Let2BlkDev('B');
I64 i;
U8 *b=CAlloc(100000);
"B: has %X blocks, %d of them free
",bd->max_blk+1,DrvUnused('B')/BLK_SIZE;
Look("B:/*");
try FileWrite("A:/X.TXT","x",1);
catch Caught("no A:");
In("a
0x100

");
Mount;
"
mounted
";
DirMk("A:/Dir");
for (i=0;i<9;i++) FileWrite(MStrPrint("A:/Dir/F%d.TXT",i),b,i*200);
Look("A:/*");
Look("A:/Dir/*");
try FileWrite("A:/Big.TXT",b,100000);
catch Caught("no room");
Copy("A:/Dir/F3.TXT","B:/");
Look("B:/*");
bd=Let2BlkDev('A');
"boot block %X, %d errors
",bd->RAM_dsk[88*BLK_SIZE+3],DskChk('A');
Fmt('A',,FALSE,FSt_REDSEA);
Look("A:/*");
Cd("B:/");
Unmount('A');
try Dir("A:/*");
catch Caught("no A: any more");
Fmt('C',,FALSE);
Fmt('D',,FALSE);
BlkWrite(Let2Drv('D'),b,0,100);
At(1);
At(0x31800);
FileWrite("A:/Low.TXT","low",3);
Look("A:/*");
At(0x90000);
"%s
",FileRead("A:/Low.TXT");
""")
    def lines(out):          # an error begins with where it was
        return [re.sub(r'.*ERROR: ', '', l) for l in out.splitlines() if 'Home Dir' not in l and not re.search('^ +0|REDSEA', l)]
    want = lines(b.tos('--mount', 'p', 'p/Disks.HC')[0])
    b.tos('build', '--mount', 'p', '-o', 'disks', 'p/Disks.HC')
    assert lines(run(b, 'disks')[0]) == want
    text = '\n'.join(want)
    for s in ('B: has 20000 blocks, 130950 of them free\n', 'no A:: Drv\n', 'mounted\n', 'A:/Dir/F8.TXT\n', 'no room: Drv\n',
              '    600 B:/F3.TXT\n', 'boot block 88, 0 errors\n', 'no A: any more: Drv\n', "C: is a host folder: it can't be formatted.\n",
              "D: is a host folder: it can't be formatted.\n", 'D: is a host folder: no block access.\n',
              'There is no memory for a disk of 0x300 blocks at 0x1.\n', 'disk at 31800: 1\n', 'A:/Low.TXT\n',
              'There is no memory for a disk of 0x300 blocks at 0x90000.\ndisk at 90000: 0\nlow'):
        has(text, s)
    b.write('p/Size.HC', '"%X %s %s\\n",Let2BlkDev(\'B\')->max_blk+1,DirCur,blkdev.home_dir;\n')
    b.tos('build', '--mount', 'p', '--b-size', '1M', '-o', 'size', 'p/Size.HC')
    assert run(b, 'size')[0] == '800 D:/ C:/\n'


def test_no_memory(b):
    """a limit of memory that is too low: TOS ends, and says why, in the background too; else the program runs"""
    def one(job):
        cmd, mb = job
        t0 = time.time()
        p = subprocess.run(['bash', '-c', 'ulimit -d %d; exec "$@"' % (mb * 1000), '-', TOS, cmd, '--cpus', '3'] + b.args +
                           ['-e', '"it runs\\n";'], capture_output=True, text=True, timeout=60, cwd=b.dir, env=b.env, stdin=subprocess.DEVNULL)
        return cmd, mb, p.returncode, p.stdout, p.stderr, time.time() - t0
    for cmd in 'run', 'start':
        with ThreadPoolExecutor(3) as ex:
            res = list(ex.map(one, [(cmd, mb) for mb in (150, 200, 250, 280, 310, 335, 350, 500)]))
        for _, mb, rc, out, err, secs in res:
            if rc:
                why = err.strip().splitlines()
                assert cmd == 'run' or why.pop() == 'tos: TempleOS ended before it was ready', (mb, err[-600:])
                assert re.search('no memory|enough memory|start a thread', why[-1]) and len(err) < 3000 and secs < 15, (cmd, mb, rc, secs, err[-600:])
            elif cmd == 'run':
                has(out, 'it runs')
            else:
                b.tos('stop', out.strip())
        assert res[0][2] and not res[-1][2], res
    assert os.listdir(b.path('run/tos')) == [], os.listdir(b.path('run/tos'))


def test_no_start(b):
    """StartOS.HC throws, or takes all memory: TOS ends and says why, also to tos start, and leaves nothing"""
    def left():
        return os.listdir(b.path('run/tos'))

    def start_os(text):
        b.write('D/StartOS.HC', ''.join('#include "/%s.HH"\n' % n for n in (
            'Kernel/KernelA', 'Compiler/CompilerA', 'Kernel/KernelB', 'Kernel/KernelC', 'Compiler/CompilerB')) + text)
    shutil.copytree(os.path.join(ROOT, 'disk/lite'), b.path('D'))
    os.remove(b.path('D/StartOS.HC.Z'))
    drive = ['--boot', 'D', '--mount', 'D:D', '--cpus', '2']
    start_os("throw('Mine');\n")
    for cmd in 'run', 'start':
        out, err = b.tos(cmd, *drive, rc=1)
        has(out + err, 'Except:Mine')
        has(err, 'TempleOS did not start: an exception')
        assert left() == [], left()
    b.tos('--emacs-socket', 'none', rc=1)       # nobody listens there
    assert left() == [], left()
    # tos start is broken off: the TOS it made ends once it is up.
    p = b.popen('start', '--wait', '0.7')
    b.only()
    p.kill()
    p.communicate()
    t0 = time.time()
    while left() and time.time() - t0 < 10:
        time.sleep(0.05)
    assert left() == [], left()
    # No memory: neither for the program, nor for a thread for each who asks.
    start_os("""I64 n=1<<24;
while (n>=64) {
  try while (TRUE) MAlloc(n);
  catch {
    Fs->catch_except=TRUE;
    n>>=1;
  }
}
""")
    b.write('limited', '#!/bin/bash\nulimit -d 600000\nexec "%s" "$@"\n' % TOS)
    os.chmod(b.path('limited'), 0o755)
    limited = {'prog': b.path('limited')}
    for cmd in 'run', 'start':
        has(b.tos(cmd, *drive, '-e', '1;', rc=1, **limited)[1], 'did not begin: there is not enough memory')
        assert left() == [], left()
    b.tos('start', '--id', 'full', *drive, **limited)
    others = [socket.socket(socket.AF_UNIX) for _ in range(3)]
    for s in others:
        s.connect(os.path.join(b.sockets, 'tos/full.sock'))
    b.tos('stop', 'full')
    for s in others:
        s.close()
    assert left() == [], left()


def test_kill_file(b):
    """a task that is killed while it reads or writes a large file closes it"""
    b.write('p/x', '')
    with open(b.path('p/Big.BIN'), 'wb') as f:
        f.truncate(300 << 20)                   # it takes no room on the disk
    b.write('p/K.HC', """U8 *big=MAlloc(64<<20);
MemSet(big,1,64<<20);
U0 Rd(I64) {while (TRUE) Free(FileRead("Big.BIN"));}
U0 Wr(I64) {while (TRUE) FileWrite("Out.BIN",big,64<<20);}
I64 i;
CTask *t;
for (i=0;i<16;i++) {
  if (i&1) t=Spawn(&Wr,NULL,"Kid",1);
  else t=Spawn(&Rd,NULL,"Kid",1);
  Sleep(30+3*i);
  Kill(t);
}
"killed\\n";
Sleep(60000);
""")
    p = b.popen('--cpus', '2', '--mount', 'p', 'p/K.HC')
    try:
        out = b''
        while b'killed' not in out:
            line = p.stdout.readline()
            assert line, out
            out += line
        assert b'failed' not in out, out
        fds, left = '/proc/%d/fd' % p.pid, []
        for fd in os.listdir(fds):
            try:
                left.append(os.readlink(os.path.join(fds, fd)))
            except OSError:
                pass
        left = [l for l in left if l.endswith('.BIN')]
        assert not left, left
    finally:
        p.kill()
        p.communicate()


def test_stripped(b):
    """a tos without its debug information makes the same programs; one without what tos build needs says so"""
    b.write('p/M.HC', 'I64 a[10];\nMemSet(a,1,80);\n"%X\\n",a[3];\n')
    for args, works in ((['-g', '--keep-file-symbols'], True), (['-g'], False), ([], False)):
        subprocess.run(['strip'] + args + ['-o', b.path('tos'), TOS], check=True)
        if not os.path.exists(b.path('patches')):          # without them it takes those off that the shared C: has
            os.symlink(os.path.join(ROOT, 'patches'), b.path('patches'))
        p = subprocess.run([b.path('tos'), 'build'] + b.args + ['--mount', 'p', '-o', 'm', 'p/M.HC'], cwd=b.dir, env=b.env,
                           stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=30)
        if works:
            assert run(b, 'm') == ('101010101010101\n', '')
            os.remove(b.path('m'))
        else:
            has(p.stderr, 'the tos binary has no')
            assert p.returncode and not os.path.exists(b.path('m'))


def test_program_hog(b):
    """tos build: Kill() ends a task that never yields, without a window too"""
    b.write('p/K.HC', """I64 n=0;
U0 Hog(I64) {while (TRUE) n++;}
U0 Main()
{
  I64 i;
  CTask *t;
  for (i=0;i<20;i++) {
    t=Spawn(&Hog,NULL,"Hog",1);
    Sleep(5);
    Kill(t);
    if (TaskValidate(t)) "it is there\\n";
  }
  "%d ended\\n",i;
}
Main;
""")
    b.tos('build', '--mount', 'p', '-o', 'k', 'p/K.HC')
    assert run(b, 'k') == ('20 ended\n', '')


def test_many(b):
    """twenty clients at once"""
    b.tos('start', '--id', 'x')
    b.tos('start', '--id', 'y')
    ps = [b.popen('send', 'xy'[i % 2], '-e', 'Sleep(20);Print("%d\\n",%d);' % (i, i)) for i in range(20)]
    for i, p in enumerate(ps):
        out, err = p.communicate(timeout=30)
        assert out.decode() == '%d\n' % i, (out, err)
    assert set(b.running()) == {'x', 'y'}
    b.tos('stop', 'all')
    assert not b.running()


def test_busy(b):
    """an endless loop in TempleOS: the rest still answers"""
    b.tos('start', '--id', 'b')
    p = b.popen('send', 'b', '-e', 'while(TRUE);')
    time.sleep(0.5)
    has(b.tos('list')[0], 'b ')
    b.to('b', '--shot', 'x.png')
    q = b.popen('send', 'b', '-e', 'Print("later\\n");')
    has(q.stderr.readline().decode(), "keeps TempleOS to itself; <CTRL-ALT-c> ends that: tos send b --type '{CTRL+ALT+c}'")
    b.to('b', '--type', '{CTRL+ALT+c}')
    assert q.communicate(timeout=10)[0] == b'later\n'
    out, _ = p.communicate(timeout=10)
    assert p.returncode == 1, out
    has(out.decode(), 'Except:Break')
    assert b.to('b', '-e', 'Print("free\\n");') == 'free\n'
    # One that catches everything: that key didn't help, so the other one.
    p = b.popen('send', 'b', '-e', 'while (TRUE) try while (TRUE); catch Fs->catch_except=TRUE;')
    time.sleep(0.5)
    for key in 'cx':
        q = b.popen('send', 'b', '-e', 'Print("later\\n");')
        has(q.stderr.readline().decode(), "<CTRL-ALT-%s> ends that: tos send b --type '{CTRL+ALT+%s}'" % (key, key))
        b.to('b', '--type', '{CTRL+ALT+%s}' % key)
    assert q.communicate(timeout=10)[0] == b'later\n'
    p.communicate(timeout=10)
    assert p.returncode == 0, p.returncode           # as after Exit: that key is how one closes a window
    assert b.to('b', '-e', 'Print("free\\n");') == 'free\n'


def test_debugger_left(b):
    """the debugger waits for a key that nobody will type"""
    fault = 'I64 *p=0;Print("a\\n");*p=1;Print("b\\n");'
    t = time.time()
    out, _ = b.tos('-e', fault, '--type', 'x', rc=1)        # it goes on by itself
    has(out, 'Nobody is at the debugger any more')
    has(out, 'Except:Fault')
    assert 9 < time.time() - t < 20, time.time() - t
    b.tos('start', '--id', 'd')
    # Killed, with half a command typed: the next one is told what to do.
    for half in 'x', 'if (1) {{{ENTER}1;{WAIT:60000}':
        p = b.popen('send', 'd', '-e', fault, '--type', half)
        time.sleep(1.5)
        p.kill()
        p.communicate()
        q = b.popen('send', 'd', '-e', 'Print("next\\n");')
        hint = q.stderr.readline().decode()
        has(hint, "is in the debugger, and all others wait; G; ends that: tos send d --type '{CTRL+ALT+c}G;{ENTER}'")
        b.to('d', '--type', '{CTRL+ALT+c}G;{ENTER}')
        assert q.communicate(timeout=10)[0] == b'next\n'
    # One that thinks before it types is still somebody.
    out = b.to('d', '-e', fault, '--wait', '2', '--type', 'G;{ENTER}', rc=1)
    assert 'Nobody' not in out, out
    has(out, 'Except:Fault')
    assert b.to('d', '-e', 'Print("free\\n");') == 'free\n'


JOBS = r"""
I64 num[2];
U0 Meddle(CTask *t) {//On another CPU: of the jobs that come to t, one comes twice, the next one never.
  CJob *c,*d,*seen=NULL;
  I64 what=0;
  while (TRUE) {
    while (LBts(&t->srv_ctrl.flags,JOBCf_LOCKED)) PAUSE
    c=t->srv_ctrl.next_waiting;
    if (c==&t->srv_ctrl.next_waiting)
      seen=NULL;
    else if (c!=seen && c->job_code==JOBT_CALL) {
      if (what)
        QueRem(c);
      else {
        d=MAlloc(sizeof(CJob),adam_task); MemCpy(d,c,sizeof(CJob));
        QueIns(d,t->srv_ctrl.last_waiting);
        seen=c->next;
      }
      num[what]++;
      what=!what;
    }
    LBtr(&t->srv_ctrl.flags,JOBCf_LOCKED);
    if (!(RandU16&63)) Yield;
  }
}
Spawn(&Meddle,Fs,"Meddle",1,Fs);
"""


def test_jobs(b):
    """a program meddles with what a terminal gets its jobs by: each job runs once"""
    b.write('Jobs.HC', JOBS)
    b.tos('start', '--id', 'j', '--cpus', '2')
    b.to('j', b.path('Jobs.HC'))
    for i in range(300):
        t = time.time()
        assert b.to('j', '-e', 'Print("job %%d\\n",%d);' % i) == 'job %d\n' % i
        if time.time() - t > 1.5:      # that was one that never came: another terminal has it
            break
    else:
        raise AssertionError('Meddle() has done nothing')
    assert b.to('j', '-e', 'Print("on\\n");') == 'on\n'


def test_window(b):
    """--show, --hide and --window, on SDL's display without a screen"""
    out, err = b.tos('-e', '"up\\n";', env={'DISPLAY': '', 'WAYLAND_DISPLAY': ''})
    assert out == 'up\n' and 'window' not in err, (out, err)
    b.tos('start', '--id', 'w')
    has(b.tos('send', 'w', '--show', rc=1)[1], 'no window')
    sdl = {'SDL_VIDEODRIVER': 'dummy'}
    b.to('w', '--window', '1,2,900,700', '--view', 'fit', '--show', '--shot', 'fit.png', env=sdl)
    assert shot_size(b, 'fit.png') == (640, 497)
    has(b.tos('list')[0], 'window')
    b.to('w', '--window', '1,2,1900,700', '--shot', 'fit.png')
    assert shot_size(b, 'fit.png') == (1302, 480)
    b.to('w', '--hide')
    assert 'window' not in b.tos('list')[0]
    b.tos('--window', '0,0,640,480', '-e', 'Print("shown\\n");Sleep(200);', env=sdl)


def test_signals(b):
    """SIGINT and SIGTERM end TOS as closing its window does"""
    for sig in (signal.SIGINT, signal.SIGTERM):
        p = b.popen('--headless', '--shot', 'end.png', '-e', 'Print("up\\n");Sleep(60000);')
        assert p.stdout.readline() == b'up\n'
        p.send_signal(sig)
        p.communicate(timeout=10)
        assert p.returncode == -sig, p.returncode
        assert shot_size(b, 'end.png') == (640, 480)
        os.remove(b.path('end.png'))
        assert os.listdir(b.path('run/tos')) == []


# ------------------------------------------------------------ front ends


class Front:
    """A front end: the other end of --emacs-socket, or of an attach."""

    def __init__(self, sock):
        self.sock = sock
        sock.settimeout(10)
        self.file = sock.makefile('rb')

    def frame(self):
        l = self.file.readline()
        assert l[:2] == b'F ', l
        return self.file.read(int(l[2:]))

    def send(self, *lines):
        self.sock.sendall(''.join(l + '\n' for l in lines).encode())

    def until(self, what, secs=5):
        """Take frames until what() is true."""
        end = time.time() + secs
        while not what():
            assert time.time() < end, 'it does not happen'
            self.frame()


def test_front(b):
    """a front end by --emacs-socket: frames, keys, mouse, view"""
    srv = socket.socket(socket.AF_UNIX)
    srv.bind(b.path('front'))
    srv.listen()
    p = b.popen('--emacs-socket', 'front')
    f = Front(srv.accept()[0])
    id = b.only()
    assert png_size(f.frame()) == (640, 480)
    time.sleep(0.7)
    f.send(*['c %d -' % ord(c) for c in 'I64 v=6*7;\n'])
    f.until(lambda: 'v=6*7' in b.to(id, '--screen'))
    f.send('v 0 0 200 100')
    f.until(lambda: png_size(f.frame()) == (200, 100))
    f.send('m 50 60 0')
    f.until(lambda: b.to(id, '-e', 'Print("%d %d\\n",ms.pos.x,ms.pos.y);') == '50 60\n')
    f.send('q')
    p.communicate(timeout=10)
    assert p.returncode == 0


def test_attach(b):
    """front ends by attach: keys held down, and let go when it leaves"""
    b.tos('start', '--id', 'a')
    down = 'Print("%%d",Bt(kbd.down_bitmap,%s));'
    fs = []
    for _ in range(2):
        s = socket.socket(socket.AF_UNIX)
        s.connect(b.path('run/tos/a.sock'))
        fs.append(Front(s))
        fs[-1].send('attach 0 0 0 0 0')
        assert png_size(fs[-1].frame()) == (640, 480)
    has(b.tos('list')[0], 'attached')
    fs[0].send('d left', 'd a')
    fs[1].send('d space')
    time.sleep(0.2)
    code = ''.join('Print("%%d",Bt(kbd.down_bitmap,%s));' % k for k in ('SC_CURSOR_LEFT', "Char2ScanCode('a')", "Char2ScanCode(' ')"))
    assert b.to('a', '-e', code) == '111'
    fs[0].send('u a')
    time.sleep(0.2)
    assert b.to('a', '-e', code) == '101'
    fs[0].file.close()
    fs[0].sock.close()
    time.sleep(0.4)
    assert b.to('a', '-e', code) == '001'
    fs[1].send('u -')
    time.sleep(0.2)
    assert b.to('a', '-e', code) == '000'


def test_held(b):
    """keys of a front end that is not told when they come up (Emacs), and their repeat"""
    b.tos('start', '--id', 'h')
    srv = socket.socket(socket.AF_UNIX)
    srv.bind(b.path('front'))
    srv.listen()
    b.to('h', '--emacs-socket', 'front')                     # that one connects to it
    f = Front(srv.accept()[0])
    assert png_size(f.frame()) == (640, 480)
    b.write('keys.HC', '''
I64 t0=cnts.jiffies,code,a1,a2;
"go\n";
while (cnts.jiffies<t0+1700) {
  code=ScanMsg(&a1,&a2,1<<MSG_KEY_DOWN|1<<MSG_KEY_UP);
  if (code) "%d %d %02X %d\n",cnts.jiffies-t0,code==MSG_KEY_DOWN,a2&0xFF,Bt(&a2,SCf_SHIFT);
  Sleep(1);
}
''')
    p = b.popen('send', 'h', 'keys.HC')
    assert p.stdout.readline() == b'go\n'
    f.send('k 1', 'h left -')                                # tapped
    time.sleep(0.4)
    f.send('h A -', 'h b -')                                 # typed: the second one before the first is up
    time.sleep(0.4)
    f.send('d up')                                           # held: TOS repeats it
    time.sleep(0.5)
    f.send('k 0')                                            # let go
    out = [l.split() for l in p.communicate(timeout=10)[0].decode().splitlines()]
    keys = {}
    for t, down, sc, shift in out:
        keys.setdefault(sc, []).append((int(t), down == '1', shift == '1'))
    left, big_a, small_b, up = (keys[k] for k in ('4B', '1E', '30', '48'))
    assert [k[1] for k in left] == [True, False] and 60 < left[1][0] - left[0][0] < 250, left
    assert big_a[0][1:] == (True, True) and small_b[0][1:] == (True, False), (big_a, small_b)
    assert [k[1] for k in up] == [True] * (len(up) - 1) + [False], up
    assert 5 <= len(up) - 1 <= 11, up                        # at once, after 250 ms, and then 30 a second
    f.send('f 900 700')                                      # a view of that shape
    f.until(lambda: png_size(f.frame()) == (640, 497))
    f.file.close()
    f.sock.close()
    time.sleep(0.2)
    has(b.tos('list')[0], 'none')              # it goes on without


def test_front_background(b):
    """a TOS of tos start goes on when the front end of its --emacs-socket leaves, and reboots without it"""
    srv = socket.socket(socket.AF_UNIX)
    srv.bind(b.path('front'))
    srv.listen()
    srv.settimeout(10)
    b.tos('start', '--id', 'n', '--emacs-socket', 'front')
    f = Front(srv.accept()[0])
    assert png_size(f.frame()) == (640, 480)
    b.to('n', '-e', 'Reboot;', rc=None)
    f = Front(srv.accept()[0])                               # that one, too, connects to it again
    assert png_size(f.frame()) == (640, 480)
    srv.close()
    os.unlink(b.path('front'))
    f.file.close()
    f.sock.close()
    time.sleep(0.3)
    has(b.tos('list')[0], 'none')
    b.to('n', '-e', 'Reboot;', rc=None)
    time.sleep(0.5)
    assert b.to('n', '-e', '"%d\\n",6*7;') == '42\n'


def emacs(b, *args, secs=120):
    """Run Emacs without a display, in the test's folder and with its C:."""
    p = subprocess.run(['emacs', '-Q', '--batch'] + list(args), capture_output=True, text=True, timeout=secs, cwd=b.dir,
                       stdin=subprocess.DEVNULL, env=dict(b.env, TOS_ROOT=b.args[1]))
    assert p.returncode == 0, p.stdout + p.stderr
    return p.stdout + p.stderr


def lisp_tests(b, name):
    if not shutil.which('emacs'):
        return
    out = emacs(b, '-l', os.path.join(ROOT, 'lisp', name + '.el'), '-l', os.path.join(ROOT, 'tests', name + '-tests.el'),
                '-f', 'ert-run-tests-batch-and-exit')
    assert 'skipped' not in out, out


def test_emacs_run(b):
    """lisp/tos-run.el: who gets which key, starting, attaching and rebooting, in Emacs without a display"""
    lisp_tests(b, 'tos-run')


def test_emacs_lint(b):
    """lisp/tos-lint.el: checking files, folders and TempleOS, Flymake, rules and options, in Emacs without a display"""
    lisp_tests(b, 'tos-lint')


def test_emacs_draw(b):
    """lisp/tos-draw.el: drawing, bins, bin pointers, animation, one sprite, all of a file and .GR files, in Emacs without a display"""
    lisp_tests(b, 'tos-draw')


def test_emacs_compile(b):
    """the libraries in lisp/ compile without a warning, have the parts of an Emacs library, and load alone"""
    if not shutil.which('emacs'):
        return
    for name in sorted(os.listdir(os.path.join(ROOT, 'lisp'))):
        if not name.endswith('.el'):
            continue
        os.makedirs(b.path('lisp'), exist_ok=True)
        shutil.copy(os.path.join(ROOT, 'lisp', name), b.path('lisp', name))
        emacs(b, '--eval', '(setq byte-compile-error-on-warn t)', '-f', 'batch-byte-compile', b.path('lisp', name))
        lib = name[:-3]
        out = emacs(b, '--eval', """(progn
            (require 'checkdoc) (require 'lisp-mnt) (require 'loaddefs-gen)
            (checkdoc-file "lisp/%s.el")
            (with-current-buffer (find-file-noselect "lisp/%s.el")
              (dolist (part (list (lm-commentary) (lm-header "version") (lm-header "package-requires")
                                  (lm-header "keywords") (lm-authors) (lm-code-start)))
                (unless part (error "No %%S" part)))
              (goto-char (point-min))
              (unless (search-forward ";;;###autoload" nil t) (error "No autoloads"))
              (unless (search-forward "(provide '%s)" nil t) (error "No provide")))
            (loaddefs-generate "lisp" (expand-file-name "lisp/loaddefs.el"))
            (load (expand-file-name "lisp/loaddefs.el") nil t)
            (unless (and (fboundp '%s) (autoloadp (symbol-function '%s))) (error "It isn't loaded by its command"))
            (load (expand-file-name "lisp/%s.elc") nil t)
            (unless (and (featurep '%s) (get '%s 'custom-group) (get '%s-program 'standard-value)) (error "Parts are missing")))"""
                    % (lib, lib, lib, *[{'tos-run': 'tos-run', 'tos-lint': 'tos-lint-file', 'tos-draw': 'tos-draw-file'}[lib]] * 2, lib, lib, lib, lib))
        said = [l for l in out.splitlines() if l.strip() and 'for loaddefs' not in l and not l.strip().startswith('GEN')]
        assert not said, '\n'.join(said)


# ------------------------------------------------------------


def main():
    global DRIVES
    args, jobs, verbose = sys.argv[1:], 8, False
    while args and args[0].startswith('-'):
        a = args.pop(0)
        if a == '-j':
            jobs = int(args.pop(0))
        elif a == '-v':
            verbose = True
        else:
            sys.exit(__doc__)
    tests = [(n[5:], f) for n, f in globals().items() if n.startswith('test_') and inspect.isfunction(f)]
    if args:
        tests = [t for t in tests if t[0] in args]
    if not tests:
        sys.exit('no such test')

    def run(t):
        b = Box(t[0])
        t0 = time.time()
        try:
            t[1](b)
            why = None
        except Exception as e:
            tb = traceback.extract_tb(e.__traceback__)
            line = [x for x in tb if x.name.startswith('test_')][-1:]
            why = '%s: %s%s' % (type(e).__name__, e, ''.join('\n(line %d: %s)' % (x.lineno, x.line) for x in line))
        secs = time.time() - t0
        b.end()
        return t, secs, why

    failed = 0
    with Drives() as DRIVES, ThreadPoolExecutor(jobs) as ex:
        for (name, f), secs, why in ex.map(run, tests):
            print('%s %-18s %5.1fs  %s' % ('FAIL' if why else 'ok  ', name, secs, f.__doc__))
            if why:
                failed += 1
                print('       ' + why.replace('\n', '\n       '))
    print('%d of %d failed' % (failed, len(tests)) if failed else 'all %d passed' % len(tests))
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    # In a job that a script started with &, Ctrl-C is ignored, and TOS
    # would do so as well, as it does with nohup.
    signal.signal(signal.SIGINT, signal.default_int_handler)
    main()
