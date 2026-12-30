#!/usr/bin/env python3
"""tests/lint.py --- tests of tos lint, which looks for errors in HolyC files.

    tests/lint.py [-v] [-n FILES] [-s SEED] [NAME ...]

test_cases checks the files of tests/lint/: one for each rule, and good_*.HC,
in which there is nothing to find.  What tos lint has to say is written there:

    // expect: TL418        in this line
    // expect+1: TL418      in the next one
    // run: --enable TL702  with these options

test_tree compares what it finds in TempleOS's own files with
tests/lint/tree.txt, and test_damaged gives it files (-n, 300) with random
damage.
"""
import os
import random
import re
import struct
import subprocess
import sys
import tempfile
import traceback
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor

from scratch import ROOT, TOS

sys.path.insert(0, os.path.join(ROOT, 'tools'))
from zfile import read_file                 # noqa: E402

CASES = os.path.join(ROOT, 'tests', 'lint')
LITE, FULL = (os.path.join(ROOT, 'disk', d) for d in ('lite', 'full'))
FILES, SEED = 300, 1
FINDING = re.compile(r'(.*?):(\d+):(\d+): (error|warning|note): (.*) \[(TL\d+) ([a-z0-9-]+)\]')


def lint(*args, rc=None, cwd=None, timeout=60, env=None):
    """Its findings: (file, line, column, severity, message, rule).  rc: the status there should be."""
    p = subprocess.run([TOS, 'lint', *map(str, args)], stdin=subprocess.DEVNULL, capture_output=True, timeout=timeout, cwd=cwd,
                       env=dict(os.environ, **(env or {})))
    lint.out, lint.err = (s.decode('utf-8', 'replace') for s in (p.stdout, p.stderr))
    said = 'tos lint %s: status %s\n%s%s' % (' '.join(map(str, args)), p.returncode, lint.out, lint.err)
    assert p.returncode in ((0, 1) if rc is None else (rc,)), said
    if p.returncode == 2:
        return []
    assert not lint.err, said
    lines = lint.out.splitlines()
    found = [FINDING.fullmatch(s) for s in lines[:-1]]
    assert all(found), said
    found = [(m[1], int(m[2]), int(m[3]), m[4], m[5], m[6]) for m in found]
    n = [sum(f[3] == s for f in found) for s in ('error', 'warning', 'note')]
    end = re.fullmatch(r'tos: (\d+) errors?, (\d+) warnings?, (\d+) notes? in (\d+) files?', lines[-1])
    assert end and [int(end[i]) for i in (1, 2, 3)] == n, said
    assert p.returncode == (n[0] > 0), said
    lint.files = int(end[4])
    return found


def compress(data):
    """A .Z file that isn't: CT_NONE."""
    return struct.pack('<qqB', 17 + len(data), len(data), 1) + data


def fails(want, *args, **kw):
    lint(*args, rc=2, **kw)
    assert want in lint.err, 'no %r in %r' % (want, lint.err)


def rules_at(found):
    return [(f[1], f[5]) for f in found]


class Folder(tempfile.TemporaryDirectory):
    """A folder with files: Folder({'A.HC': text}).  Its names are given to tos lint as they are here."""

    def __init__(self, files=()):
        super().__init__(prefix='tos-lint-')
        for name, text in dict(files).items():
            self.put(name, text)

    def __enter__(self):
        return self

    def put(self, name, text):
        path = os.path.join(self.name, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(text if isinstance(text, bytes) else text.encode('latin-1'))
        return path

    def lint(self, *args, **kw):
        return lint(*args, cwd=self.name, **kw)


def rules():
    """{'TL101': (severity, name, whether it is on)}"""
    lint_rules = subprocess.run([TOS, 'lint', '--list-rules'], capture_output=True, text=True, check=True).stdout
    return {m[1]: (m[2], m[3], '(off by default' not in m[0]) for m in re.finditer(r'(?m)^(TL\d+) +(\w+) +(\S+).*$', lint_rules)}


# ------------------------------------------------------------ the rules

def test_cases():
    """a case for each rule, and good code"""
    groups, want, has = defaultdict(list), defaultdict(set), rules()
    for name in sorted(os.listdir(CASES)):
        if not name.endswith('.HC'):
            continue
        path, opts = os.path.join(CASES, name), ''
        with open(path, encoding='latin-1') as f:
            for i, line in enumerate(f, 1):
                opts = (re.findall(r'// run: (.*)', line) or [opts])[0].strip()
                for more, ids in re.findall(r'// expect([+-]\d+)?: ((?:TL\d+ ?)+)', line):
                    want[path] |= {(i + int(more or 0), t) for t in ids.split()}
        groups[opts].append(path)
        rule = re.fullmatch(r'(TL\d+)\.HC', name)
        assert rule or name.startswith('good_'), name
        if rule:
            assert rule[1] in {t for _, t in want[path]}, name + ' does not expect its rule'
            with open(path, encoding='latin-1') as f:
                assert f.readline().strip() == '// tos lint: %s %s' % (rule[1], has[rule[1]][1]), name
    missing = [r for r in has if not os.path.exists(os.path.join(CASES, r + '.HC'))]
    assert not missing, 'no case for ' + ' '.join(missing)
    bad = []
    for opts, files in groups.items():
        got, said = defaultdict(set), defaultdict(list)
        for f in lint(*opts.split(), *files):
            got[f[0]].add((f[1], f[5]))
            said[f[0]].append('    %d:%d: %s: %s [%s]' % f[1:])
        assert lint.files == len(files), (lint.files, files)
        for f in files:
            if got[f] != want[f]:
                bad.append('%s: missing %s, too many %s\n%s' % (os.path.basename(f), sorted(want[f] - got[f]), sorted(got[f] - want[f]),
                                                                '\n'.join(said[f])))
    assert not bad, '\n'.join(bad)


def test_tree():
    """what it finds in TempleOS's own files (--all)"""
    with open(os.path.join(CASES, 'tree.txt')) as f:
        want = [s for s in f.read().splitlines() if not s.startswith('#')]
    got = ['%s:%d:%d %s' % (os.path.relpath(f[0], ROOT), f[1], f[2], f[5]) for f in lint('--all', rc=1)]
    assert lint.files > 500, lint.files
    assert got == want, 'new: %s\nmissing: %s' % (sorted(set(got) - set(want)), sorted(set(want) - set(got)))


def test_boot_files():
    """--debug-index: findings in what a TempleOS compiles at its start, too"""
    with Folder({'A.HC': '"hello\\n";\n'}) as d:
        assert not d.lint('A.HC')
        assert lint.files == 1
        found = d.lint('--debug-index', 'A.HC')
        assert lint.files > 100 and {(os.path.basename(f[0]), f[5]) for f in found} == {('KernelA.HH.Z', 'TL203')}, lint.out


# ------------------------------------------------------------ the command

ERROR, WARNING, NOTE = 'I64 a=b;\n', 'U0 F()\n{\n  I64 a;\n}\n', '#if Now&1\n#endif\n'


def test_status():
    """exit status, summary, and what can't be read"""
    with Folder({'E.HC': ERROR, 'W.HC': WARNING, 'N.HC': NOTE, 'G.HC': 'I64 a=1;\n'}) as d:
        assert d.lint('E.HC', rc=1) == [('E.HC', 1, 7, 'error', "'b' is not defined", 'TL418')]
        assert lint.out.endswith('tos: 1 error, 0 warnings, 0 notes in 1 file\n')
        assert d.lint('W.HC', rc=0) == [('W.HC', 3, 7, 'warning', "'a' is never used", 'TL317')]
        assert rules_at(d.lint('N.HC', rc=0)) == [(1, 'TL207')]
        assert d.lint('G.HC', rc=0) == []
        assert [f[0] for f in d.lint('E.HC', 'N.HC', 'G.HC', 'W.HC', 'E.HC', rc=1)] == ['E.HC', 'N.HC', 'W.HC'] and lint.files == 4
        d.lint('E.HC', 'X.HC', rc=2)
        assert "tos: can't read X.HC" in lint.err and 'TL418' in lint.out, (lint.out, lint.err)
        fails('PATH is missing', cwd=d.name)
        fails("can't read X", 'X', cwd=d.name)
        full = os.path.join(d.name, 'W.HC')
        assert d.lint(full)[0][0] == full


def test_options():
    """--werror, --quiet, --enable, --disable"""
    with Folder({'W.HC': WARNING, 'N.HC': NOTE, 'E.HC': ERROR, 'P.HC': 'U0 F()\n{\n  I64 i=1;\n  I64 j=(i*2)+1;\n  "%d\\n",j;\n}\n'}) as d:
        assert d.lint('--werror', 'W.HC', 'N.HC', rc=1) == [('W.HC', 3, 7, 'error', "'a' is never used", 'TL317'), d.lint('N.HC')[0]]
        assert rules_at(d.lint('--quiet', 'W.HC', 'N.HC')) == [(3, 'TL317')]
        for rule in ('TL418', 'tl418', '418', 'undefined-identifier'):
            assert not d.lint('--disable', rule, 'E.HC', rc=0)
            assert not d.lint('--disable=' + rule, 'E.HC', rc=0)
        assert not d.lint('--disable', 'TL418', '--disable', 'TL317', 'E.HC', 'W.HC')
        assert not d.lint('P.HC')
        assert rules_at(d.lint('--enable', 'TL314', 'P.HC')) == [(4, 'TL314')]
        assert rules_at(d.lint('--enable', 'TL314', '--enable', 'unneeded-paren', 'P.HC')) == [(4, 'TL314'), (4, 'TL427')]
        assert rules_at(d.lint('--enable', 'TL314', '--enable', 'TL427', '--disable', 'TL314', 'P.HC')) == [(4, 'TL427')]
        fails('there is no such rule', '--enable', 'TL999', 'E.HC', cwd=d.name)
        fails('there is no such rule', '--disable', 'nonsense', 'E.HC', cwd=d.name)
        fails('needs a value', 'E.HC', '--disable', cwd=d.name)
    # A source can turn a rule on, too.
    with Folder({'A.HC': '#exe {Option(OPTf_WARN_PAREN,ON);}\nI64 a=(2*3)+1;\n#exe {Option(OPTf_WARN_PAREN,OFF);}\nI64 b=(2*3)+1;\n'
                         '#exe {Option(OPTf_WARN_UNUSED_VAR,OFF);}\n' + WARNING}) as d:
        assert rules_at(d.lint('A.HC')) == [(2, 'TL427')]


def test_rules():
    """--list-rules and --explain"""
    has = rules()
    assert len(has) > 90 and has['TL418'] == ('error', 'undefined-identifier', True) and not has['TL702'][2], len(has)
    for line in subprocess.run([TOS, 'lint', '--list-rules'], capture_output=True, text=True).stdout.splitlines():
        assert re.fullmatch(r'TL\d{3}  (error|warning|note) +[a-z0-9-]+ +\S.*', line), line
    for rule, (severity, name, on) in has.items():
        for word in (rule, name):
            p = subprocess.run([TOS, 'lint', '--explain', word], capture_output=True, text=True)
            head, _, text = p.stdout.partition('\n\n')
            assert p.returncode == 0 and not p.stderr and head == '%s (%s) %s' % (rule, severity, name), p
            assert len(text) > 10 and all(len(s) <= 78 for s in text.split('\n')), text
            assert ('--enable' in text) == (not on), text
    fails('there is no such rule', '--explain', 'TL100')


# ------------------------------------------------------------ files and folders

def test_folders():
    """folders, the kinds of files in them, and .Z files"""
    with Folder({'A.HC': ERROR, 'B.HH': ERROR, 'C.TXT': ERROR, '.hidden.HC': ERROR, 'S/D.HC': ERROR, 'S/T/E.HC.Z': compress(ERROR.encode()),
                 'S/T/F.PRJ': 'I64 a=b;\n', 'G.hc': ERROR, 'S/H.DD': ERROR}) as d:
        assert [f[0] for f in d.lint('.')] == ['./A.HC', './B.HH', './G.hc', './S/D.HC', './S/T/E.HC.Z', './S/T/F.PRJ']
        assert [f[0] for f in d.lint('S', 'A.HC')] == ['S/D.HC', 'S/T/E.HC.Z', 'S/T/F.PRJ', 'A.HC']
        assert [f[0] for f in d.lint('S/')] == ['S/D.HC', 'S/T/E.HC.Z', 'S/T/F.PRJ']
        assert d.lint('S/T/E.HC.Z')[0][:3] == ('S/T/E.HC.Z', 1, 7)
        assert d.lint('C.TXT')[0][0] == 'C.TXT', 'a file that is named is checked, whatever its name'
        d.put('empty/x.txt', '')
        fails('there are no HolyC files in empty', 'empty', cwd=d.name)


def test_names():
    """files whose names TempleOS can't have, and columns behind letters of more than one byte"""
    names = ['with blanks.HC', 'a' * 60 + '.HC', 'ä.HC', '-x.HC', "it's.HC", 'a:b.HC', 'a%s.HC', 'noext', 'folder with blanks/x y.HC', 'very' * 12 + '/deep.HC']
    with Folder({n: '#include "N"\nI64 a=n+b;\n' for n in names}) as d:
        d.put('N.HC', 'I64 n=1;\n')
        d.put('folder with blanks/N.HC', 'I64 n=2;\n')
        d.put('very' * 12 + '/N.HC', 'I64 n=3;\n')
        for n in names:
            assert d.lint('--', n) == [(n, 2, 9, 'error', "'b' is not defined", 'TL418')], n
        assert sorted(f[0] for f in d.lint('.')) == sorted('./' + n for n in names if n != 'noext')
        d.put('U.HC', '"ä$$ö",b;\n'.encode())
        assert [(f[2], f[5]) for f in d.lint('U.HC')] == [(len('"ä$$ö",'.encode()) + 1, 'TL418')]


def test_text():
    """line ends, tabs, DolDoc commands, sprites and a file without a last line end"""
    with Folder() as d:
        d.put('A.HC', b'//$TR,"tree"$ and $FG,4$red$FG$\r\n\tI64 a=1; $WW,0$ b;\r\nI64 c=$IS,"<1>",BI=1$+\xff1;\x00' +
              b'\x01\0\0\0' + b'\0' * 4 + b'\x01\0\0\0' + b'\x01\0\0\0' + b'\0')
        assert [(f[1], f[2], f[5]) for f in d.lint('A.HC')] == [(2, len('\tI64 a=1; $WW,0$ ') + 1, 'TL418'), (3, len('I64 c=$IS,"<1>",BI=1$+') + 1, 'TL418')]
        d.put('B.HC', b'#define\r\nI64 x=1;\r\n')
        assert (1, 'TL203') in rules_at(d.lint('B.HC'))
        d.put('C.HC', '')
        assert d.lint('C.HC') == []


def test_includes():
    """a file is checked as the part of a program that it is"""
    with Folder({'Run.HC': 'Cd(__DIR__);;\n#include "Load"\nMain;\n',
                 'Load.HC': '#define SIZE 8\n#include "Lib/Types"\n#include "Part"\n#include "Last"\n',
                 'Lib/Types.HH': 'class CThing {I64 a[SIZE];};\n', 'Part.HC': 'CThing thing;\nU0 Main()\n{\n  thing.b=missing;\n}\n',
                 'Last.HC': 'extern U0 Later();\nMain;\nLater;\n', 'Alone.HC': 'CThing thing;\n'}) as d:
        d.put('Load.HC', '#define SIZE 8\n#include "Lib/Types.HH"\n#include "Part"\n#include "Last"\n')
        assert rules_at(d.lint('Part.HC')) == [(4, 'TL418'), (4, 'TL503')] or rules_at(d.lint('Part.HC')) == [(4, 'TL503'), (4, 'TL418')]
        assert lint.files == 1
        assert not d.lint('Lib/Types.HH') and not d.lint('Last.HC')
        assert rules_at(d.lint('Alone.HC')) == [(1, 'TL301')]
        assert {f[0] for f in d.lint('.')} == {'./Part.HC', './Alone.HC'} and lint.files == 6
        # Of the files that it #includes only the errors are told: a program ends there.
        assert {(f[0], f[3]) for f in d.lint('Run.HC', rc=1)} == {('Part.HC', 'error')} and lint.files == 1
        assert not d.lint('Last.HC'), 'Part.HC is beside it, and not in it'
        d.put('Part.HC', 'CThing thing;\nU0 Main()\n{\n  I64 unused;\n  goto gone;\n}\n')
        assert rules_at(d.lint('Run.HC')) == [(5, 'TL406')], 'an error of the end of a function, and no warning'
        # The files that were asked for come first, and one after the other.
        d.put('Top.HC', '\n\n\nI64 a=no_a;\n#include "Two"\n#include "One"\nI64 b=no_b;\n')
        for name in 'One.HC', 'Two.HC':
            d.put(name, 'I64 c=no_c;\n\n\nI64 d=no_d;\n\n\n\nI64 e=no_e;\n'.replace('no_', name[0]))
        three = [1, 4, 8]
        assert [f[:2] for f in d.lint('Top.HC')] == [('Top.HC', 4), ('Top.HC', 7)] + [(n, l) for n in ('Two.HC', 'One.HC') for l in three]
        assert [f[:2] for f in d.lint('One.HC', 'Top.HC')] == (
            [('One.HC', l) for l in three] + [('Top.HC', 4), ('Top.HC', 7)] + [('Two.HC', l) for l in three])
        for name in 'Top.HC', 'One.HC', 'Two.HC':
            os.remove(os.path.join(d.name, name))
        d.put('Gone.HC', '#include "Nothing"\n#include "~/Nothing"\n#include "Gone"\n#include "::/Kernel/KernelA.HH"\n')
        assert rules_at(d.lint('Gone.HC')) == [(1, 'TL204'), (2, 'TL205'), (3, 'TL211')]
        d.put('Drive.HC', '#include "Q:/X"\n#exe {Cd("Q:/");}\nasm {\n\tBINFILE "Q:/X";\n\tBINFILE "X";\n}\nI64 a=b;\n')
        assert rules_at(d.lint('Drive.HC')) == [(1, 'TL204'), (2, 'TL499'), (4, 'TL499'), (5, 'TL204'), (7, 'TL418')]


def test_copy():
    """.tos-lint~NAME, an editor's copy with changes, stands for NAME"""
    with Folder({'Run.HC': '#include "Part"\nI64 b=part+1;\n', 'Part.HC': 'I64 part=1;\n', '.tos-lint~Part.HC': 'I64 part=gone;\nI64 a=__LINE__;\n'}) as d:
        assert d.lint('.tos-lint~Part.HC') == [('.tos-lint~Part.HC', 1, 10, 'error', "'gone' is not defined", 'TL418')]
        assert not d.lint('Part.HC'), 'the copy counts only where it is asked for'
        d.put('.tos-lint~Part.HC', 'I64 other=1;\n')
        assert [(f[0], f[1], f[5]) for f in d.lint('.tos-lint~Part.HC', 'Run.HC')] == [('Run.HC', 2, 'TL418')]
        assert [f[0] for f in d.lint('.')] == [], 'a folder is checked without copies'
        d.put('.tos-lint~New.HC', ERROR)
        assert rules_at(d.lint('.tos-lint~New.HC')) == [(1, 'TL418')], 'NAME itself need not be there yet'
        # The copy is in another folder, with a link to the file.  #includes work in both directions.
        with Folder({'.tos-lint~Part.HC': 'I64 part=gone;\n', '.tos-lint~Run.HC': '#include "Part"\nI64 b=part+1;\nI64 c=what;\n'}) as far:
            os.remove(d.name + '/.tos-lint~Part.HC')
            for name in ('Part.HC', 'Run.HC', 'Later.HC'):
                os.symlink(os.path.join(d.name, name), os.path.join(far.name, name))
            assert rules_at(d.lint(far.name + '/.tos-lint~Part.HC')) == [(1, 'TL418')]
            assert rules_at(d.lint(far.name + '/.tos-lint~Run.HC')) == [(3, 'TL418')]
            far.put('.tos-lint~Part.HC', 'I64 other=1;\n')
            assert [(f[0], f[1], f[5]) for f in d.lint(far.name + '/.tos-lint~Part.HC', 'Run.HC')] == [('Run.HC', 2, 'TL418')]
            far.put('.tos-lint~Later.HC', '#include "Part"\nI64 b=part;\nI64 c=what;\n')
            assert rules_at(d.lint(far.name + '/.tos-lint~Later.HC')) == [(3, 'TL418')], 'that is there only once it is saved'
            far.put('.tos-lint~Later.HC', '#include "Later2"\nI64 c=what;\n')
            assert rules_at(d.lint(far.name + '/.tos-lint~Later.HC')) == [(1, 'TL204'), (2, 'TL418')]
        # In a compressed file, and in a TempleOS.
        big = b'I64 big=1;\n' * 40
        os.makedirs(d.name + '/T/Kernel')
        os.makedirs(d.name + '/T/Home')
        d.put('T/Kernel/KernelA.HH', '')
        d.put('T/StartOS.HC', 'I64i union I64 {U8i u8[8];};\nI64 in_the_tree=1;\n')
        with open(d.name + '/T/Home/Big.HC.Z', 'wb') as f:
            f.write(compress(big))
        d.put('T/Home/Main.HC', '#include "Big"\nI64 m=big+in_the_tree;\n')
        with Folder({'.tos-lint~Big.HC': 'I64 large=in_the_tree;\nI64 x=what;\n'}) as far:
            os.symlink(d.name + '/T/Home/Big.HC.Z', far.name + '/Big.HC')
            assert rules_at(d.lint(far.name + '/.tos-lint~Big.HC')) == [(2, 'TL418')]
            assert [(f[0], f[1], f[5]) for f in d.lint(far.name + '/.tos-lint~Big.HC', 'T/Home/Main.HC') if f[0] == 'T/Home/Main.HC'] == [
                ('T/Home/Main.HC', 2, 'TL418')]


def test_trees():
    """--tree, a file in a TempleOS, --no-tree and --aot"""
    user = 'U0 F(CDoc *doc)\n{\n  DocPrint(doc,"%d",OnlyHere(1));\n}\n'
    with Folder({'A.HC': user}) as d:
        assert rules_at(d.lint('A.HC')) == [(3, 'TL418')]
        t = os.path.join(d.name, 'T')
        subprocess.run([TOS, 'install', '--light', '--no-patch', t], check=True, capture_output=True, env=dict(os.environ, TOS_ROOT=d.name + '/none'))
        load = os.path.join(t, 'Adam', 'MakeAdam.HC')
        if not os.path.exists(load):
            load += '.Z'
        text = read_file(load).split(b'\0')[0]
        with open(load, 'wb') as f:
            text += b'\nI64 OnlyHere(I64 i)\n{\n  return i;\n}\n'
            f.write(compress(text) if load.endswith('.Z') else text)
        assert not d.lint('--tree', t, 'A.HC')
        assert not d.lint('--tree=T', 'A.HC')
        d.put('T/Home/B.HC', user)
        assert not d.lint('T/Home/B.HC'), 'the tree above PATH counts'
        assert rules_at(d.lint('--tree', LITE, 'T/Home/B.HC')) == [(3, 'TL418')]
        fails('is no TempleOS', '--tree', d.name, 'A.HC', cwd=d.name)
        fails("don't go together", '--tree', t, '--no-tree', 'A.HC', cwd=d.name)
        fails('--no-tree', '--all', '--no-tree', cwd=d.name)
        # A file alone: HolyC itself is known, and other names are notes.
        assert rules_at(d.lint('--no-tree', 'A.HC', rc=0)) == [(1, 'TL424'), (3, 'TL424'), (3, 'TL424')]
        d.put('N.HC', 'I64 a=1,b=I64_MAX,c;\nU8 *s="x";\nBool d=TRUE;\nF64 e=pi;\n"%d %s\\n",a;\nU0 F()\n{\n  I64 i=b.u8[0]\n}\n')
        assert rules_at(d.lint('--no-tree', 'N.HC', rc=1)) == [(5, 'TL701'), (8, 'TL317')]
        d.put('C.HC', '#ifaot\nI64i a=x;\n#else\nI64 a=y;\n#endif\n#ifjit\nI64 b=z;\n#endif\n')
        assert rules_at(d.lint('C.HC')) == [(4, 'TL418'), (7, 'TL418')]
        assert rules_at(d.lint('--aot', 'C.HC')) == [(2, 'TL418')]
        d.put('D.PRJ', '#ifaot\nI64i a=x;\n#endif\n')
        assert rules_at(d.lint('D.PRJ')) == [(2, 'TL418')], 'a .PRJ file is always compiled ahead of time'


# ------------------------------------------------------------ what a program would have to run for

MADE = '''#exe {
  I64 i;
  StreamPrint("#define THREE %d\\n",1+2);
  StreamPrint("I64 made=0x%X;U0 Made(U8 *s=\\"%s\\") {\\"%%s\\\\n\\",s;}\\n",Now,"x");
};
I64 a[THREE],b=made,c=not_made;
Made;
#exe {StreamPrint("I64 d=nothing;");}
#exe {
  if (Now&1)
    StreamPrint("I64 maybe=1;");
}
I64 e=maybe,f=not_made_either;
U0 Names()
{
  DefinePrint("LINES","%d",25);
  DefinePrint("TITLE","\\"%s\\"","text");
}
I64 g=LINES;
Names;
I64 h[LINES];
"" TITLE "\\n";
U0 Any()
{
  StreamPrint("%s",MStrPrint("I64 x%d;",1));
}
I64 i=x1;
#exe {Any;}
I64 j=x2;
'''


def test_made():
    """names that a program makes as it runs: #exe {StreamPrint()}, DefinePrint()"""
    with Folder({'A.HC': MADE}) as d:
        got = d.lint('A.HC')
        assert rules_at(got) == [(6, 'TL418'), (8, 'TL418'), (11, 'TL210'), (13, 'TL424'), (13, 'TL418'), (19, 'TL418'), (27, 'TL418'), (28, 'TL210'),
                                 (29, 'TL424')], '\n'.join(map(str, got))
        assert got[1][4] == "'nothing' is not defined (in the text that #exe makes)", got[1]


ASM = '''asm {
_FAR_LABEL::
	RET
	ALIGN	8,OC_NOP
	DU8	200 DUP(0);
AGAIN::	JMP	I32 _FAR_LABEL
	JMP	NOWHERE
}
asm {
	JMP	I32 AGAIN
	CALL	_FAR_LABEL
	DU8	1000000000000 DUP(0);
}
_extern _FAR_LABEL U0 Far();
_extern _NO_LABEL U0 No();
Far;
U0 F()
{
  goto done;
asm {
@@05:	JMP	@@05
	JMP	@@06
	JMP	done
}
done:
}
'''


# Between the first two labels both branches are read, so nothing can be said about jumps there.
JUMPS = '''I64 on=GetTSC;
asm {
_JUMP1::
	JZ	@@05
#if on
	DU8	100 DUP(0);
#else
	DU8	100 DUP(1);
#endif
@@05:	JZ	_JUMP1
	JMP	I8 _JUMP1
	JCXZ	_JUMP1
	JMP	I32 @@10
@@10:	RET
}
asm {
_JUMP2::
	JZ	@@05
	DU8	200 DUP(0);
@@05:	JMP	I8 _JUMP2
	JMP	I32 _JUMP3
_JUMP3::
	RET
}
'''


def test_asm():
    """labels in and between asm blocks"""
    with Folder({'A.HC': ASM}) as d:
        got = d.lint('A.HC')
        assert rules_at(got) == [(7, 'TL418'), (12, 'TL305'), (15, 'TL418'), (22, 'TL406')], '\n'.join(map(str, got))
        # One in a function is a global one, too.
        d.put('In.HC', 'I64 F(I64 x)\n{\n  return x;\nasm {\n_G::\tRET1\t8\n}\n}\n_extern _G I64 G(I64 x);\n_extern _H I64 H(I64 x);\nG(F(1))+H(1);\n')
        assert rules_at(d.lint('In.HC')) == [(9, 'TL418')]
        d.put('Jumps.HC', JUMPS)
        got = d.lint('Jumps.HC')
        assert rules_at(got) == [(5, 'TL207'), (18, 'TL902'), (20, 'TL902'), (21, 'TL903')], '\n'.join(map(str, got))


# All of this can be right, if other files have the names that aren't known here.
ALONE = r'''Cd(__DIR__);;
#include "Sub/B"
CList a={{1,2},{3,"x"}},*b=MAlloc(sizeof(CList));
I64 F(CList reg *l,I64 msg)
{
  CList reg *e=l,noreg *last=NULL;
  CPair reg R12 *p=e->first,noreg pair;
  if (e->next(CList *)->num==MAX_NUM && !StrCmp(l->name(CList *)->name,DIR_NAME FILE_NAME ".TXT")) {
    Print(FMT_A FMT_B,last,Sin(1.0));
    Del(DIR_NAME FILE_NAME);
  }
  switch (msg) {
    case MSG_A: return StrLen("abc");
    case MSG_B:
    case: break;
    case MSG_C...7: break;
    case:
    case 9: e++;
  }
  return InB(5)+e->num(CPair).x+p->x+pair.y;
}
asm {
_ALONE::
	PUSH_ALL_REGS
	MOVZX	RAX,U8 SF_FIRST[RBP]
	MOV	RCX,U64 CList.num[RAX]
	MOV	U64 CList.last[RAX],RCX
	MOV	RBX,U64 [&list.first]
	TEST	U32 CList.flags[RSI],
		1<<LISTf_A|1<<LISTf_B
	#assert CList.num==CPair.x
	CALL	&FarAway
	CMP	RAX,MAX_NUM
	JE	@@05
	ADD	SF_FIRST[RBP],5
@@05:	POP_ALL_REGS
	RET
NUM_TABLE:	DU64	MAX_NUM,ToI64(1.5),sizeof(CList);
	DU8	MAX_NUM DUP(0);
}
F(b,_ALONE)+A_IN_B;
'''

# And this can't.
ALONE_WRONG = r'''I64 F(I64 msg)
{
  I64 n=5;
  switch (msg) {
    case 4:
    case MSG_A:
    case 4: return MSG_A;
  }
  return msg(CList *)->num+;
}
asm {
	MOV	RAX,CList.num
	MOV	RAX,[RBX
	MOV	RCX,RDX,5	MOV	CList.num,1
}
Option(OPTf_WARN_UNUSED_VAR,OFF);
U0 G()
{
  I64 n=5;
}
F(1); G;
#include "Nothing"
'''


def test_alone():
    """--no-tree: what may be in other files is no error"""
    with Folder({'A.HC': ALONE, 'Sub/B.HC': '#define A_IN_B 1\n', 'W.HC': ALONE_WRONG}) as d:
        got = d.lint('--no-tree', 'A.HC')
        assert got and {f[5] for f in got} == {'TL424'}, '\n'.join(map(str, got))
        got = d.lint('--no-tree', '--quiet', 'W.HC')
        assert rules_at(got) == [(7, 'TL413'), (9, 'TL501'), (14, 'TL501'), (14, 'TL902'), (22, 'TL204')], '\n'.join(map(str, got))


def test_own_programs():
    """there are no errors in the programs that TOS runs: tests/ and demo/"""
    programs = [os.path.join(ROOT, 'demo', f) for f in sorted(os.listdir(os.path.join(ROOT, 'demo'))) if f.endswith('.HC')]
    for f in sorted(os.listdir(os.path.join(ROOT, 'tests'))):
        name = os.path.join(ROOT, 'tests', f)
        if f.endswith('.HC') and not re.search(r'^//expect.*ERROR', open(name, encoding='cp437').read(), re.M):
            programs.append(name)
    assert len(programs) > 100
    with Folder({}) as d:
        errors = [f for f in d.lint(*programs, rc=None) if f[3] == 'error']
        assert not errors, '\n'.join(map(str, errors))
        # What TOS adds to Adam is known, too, but not where nothing of Adam is.
        d.put('View.HC', 'I64 x,y,w,h;\nViewGet(&x,&y,&w,&h);\nViewSet(x,y,w,h);\n')
        assert not d.lint('View.HC')
        assert {f[3] for f in d.lint('--no-tree', 'View.HC')} == {'note'}


# ------------------------------------------------------------ damage

def damage(text, r, others):
    words = [b'{', b'}', b'(', b')', b';', b',', b'"', b"'", b'#if ', b'#endif\n', b'#else\n', b'#exe {', b'#define X ', b'#include "', b'/*', b'*/', b'//',
             b'class ', b'extern ', b'_extern ', b'asm {', b'I64 ', b'U0 ', b'F64 ', b'U8 *', b'[', b']', b'...', b'switch (', b'case ', b'start:', b'goto ',
             b'return ', b'try ', b'catch ', b'sizeof(', b'offset(', b'$', b'\\', b'\n', b'\0', b'0x', b'1e', b'9' * 30, b'&', b'*', b'->', b'.', b'::', b'=',
             b'++', b'!', b'reg ', b'static ', b'DU8 ', b'ALIGN 16,0', b'StreamPrint("', b'\xff', b'\x05', b'\x1f', b'for (', b'if (', b'else ']
    b = bytearray(text)
    if len(b) > 9000:
        at = r.randrange(len(b) - 8000)
        b = b[at:at + 8000]
    for _ in range(r.choice((1, 1, 2, 3, 8, 30))):
        i = r.randrange(len(b) + 1)
        j = i + r.choice((1, 2, 5, 20, 100, 1000))
        kind = r.randrange(8)
        if kind == 0:
            del b[i:j]
        elif kind == 1:
            b[i:i] = b[i:j]
        elif kind == 2:
            b[i:i + 1] = bytes([r.randrange(256)])
        elif kind == 3:
            b[i:i] = r.choice(words)
        elif kind == 4:
            b[i:j] = r.choice(words)
        elif kind == 5:
            del b[i:]
        elif kind == 6:
            b[i:i] = r.choice(words) * r.choice((2, 10, 200))
        else:
            o = r.choice(others)
            at = r.randrange(len(o) + 1)
            b[i:i] = o[at:at + r.choice((10, 100, 1000))]
    return bytes(b)


def test_damaged():
    """files with random damage: no crash, and no end missed (-n, -s)"""
    r = random.Random(SEED)
    texts = []
    for top in (LITE, FULL, CASES):
        for d, _, names in sorted(os.walk(top)):
            texts += [read_file(os.path.join(d, n)) for n in sorted(names) if re.search(r'\.(HC|HH|PRJ)(\.Z)?$', n) and (top != LITE or r.random() < .5)]
    with Folder() as d:
        todo = []
        for i in range(FILES):
            name = '%d/%04d.HC' % (i // 100, i)
            d.put(name, damage(r.choice(texts), r, texts))
            todo.append(name)

        def one(k, *opts):
            try:
                return d.lint(*opts, k, timeout=60) and None
            except (AssertionError, subprocess.TimeoutExpired) as e:
                return e
        folders = sorted({n.split('/')[0] for n in todo})
        with ThreadPoolExecutor(4) as ex:
            why = list(ex.map(one, folders))
        for k, w in zip(folders, why):
            if w:
                for n in todo:
                    if n.startswith(k + '/') and one(n):
                        with open(os.path.join(d.name, n), 'rb') as f:
                            raise AssertionError('%s\nthe file: %r' % (one(n), f.read()))
                raise w


def main():
    global FILES, SEED
    tests = {k[5:]: v for k, v in globals().items() if k.startswith('test_')}
    args, verbose, bad = sys.argv[1:], False, 0
    names = []
    while args:
        a = args.pop(0)
        if a == '-v':
            verbose = True
        elif a == '-n':
            FILES = int(args.pop(0))
        elif a == '-s':
            SEED = int(args.pop(0))
        elif a in tests:
            names.append(a)
        else:
            raise SystemExit(__doc__)
    names = names or list(tests)

    def run(name):
        try:
            tests[name]()
        except Exception:
            return traceback.format_exc()
    with ThreadPoolExecutor(6) as ex:
        for name, why in zip(names, ex.map(run, names)):
            bad += why is not None
            print('%s %-12s %s' % ('ok  ' if why is None else 'BAD ', name, tests[name].__doc__))
            if why:
                print(why if verbose else '\n'.join(why.strip().split('\n')[-14:]))
    print('all %d passed' % len(names) if not bad else '%d of %d failed' % (bad, len(names)))
    return bad != 0


if __name__ == '__main__':
    sys.exit(main())
