#!/usr/bin/env python3
"""missing.py - which kernel/compiler symbols are still unexported.

Lists the functions and variables that the TempleOS headers declare
extern/_extern/import (KernelB.HH, KernelC.HH, CompilerB.HH, read from the
native .Z files) and that source/kernel/exports.c does not export.

Usage: missing.py [ROOT]   (ROOT, a TempleOS drive, defaults to disk/lite)"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tosrunz import read_file   # noqa: E402

here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'disk', 'lite')


def hh(path):
    for p in (path + '.Z', path):
        full = os.path.join(root, p)
        if os.path.exists(full):
            return read_file(full).split(b'\0')[0].decode('latin-1')
    sys.exit('missing ' + path)


decl = {}
for f in ('Kernel/KernelB.HH', 'Kernel/KernelC.HH', 'Compiler/CompilerB.HH'):
    text = re.sub(r'//[^\n]*', '', hh(f))
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    # help strings may hold ';' ("Char/Conversion;Time/Date"): drop them first
    text = re.sub(r'#help_(?:index|file)\s+"[^"]*"', '', text)
    for st in text.split(';'):
        st = ' '.join(st.split())
        m = re.match(r'(?:#help_index "[^"]*" )?(?:public )?'
                     r'(?:(?:argpop|noargpop|interrupt|haserrcode|lastclass) )*'
                     r'(_extern|extern|import)\b(.*)', st)
        if not m:
            continue
        kind, rest = m.groups()
        if rest.lstrip().startswith('class') or rest.lstrip().startswith('union'):
            continue
        if kind == '_extern':
            label = rest.split()[0]
            decl[label] = (f, 'label')
            continue
        fm = re.match(r'.*?([A-Za-z_][A-Za-z0-9_]*)\s*\(', rest)
        if fm and not re.match(r'.*\(\s*\*', rest.split('(')[0] + '('):
            # function, unless it is a function pointer variable "(*name)("
            if re.search(r'\(\s*\*\s*' + fm.group(1), rest):
                decl[fm.group(1)] = (f, 'var')
            else:
                decl[fm.group(1)] = (f, 'fun')
            continue
        vm = re.match(r'.*?([A-Za-z_][A-Za-z0-9_]*)\s*(\[[^\]]*\])*\s*$', rest)
        if vm:
            decl[vm.group(1)] = (f, 'var')

exported = set()
src = open(os.path.join(here, 'source/kernel/exports.c')).read()
exported.update(re.findall(r'\b[FV]\("([^"]+)"', src))

miss = sorted(n for n in decl if n not in exported)
for kind in ('fun', 'var', 'label'):
    names = [n for n in miss if decl[n][1] == kind]
    print('%s missing (%d): %s' % (kind, len(names), ' '.join(names)))
print('declared %d, exported %d, missing %d' % (len(decl), len(decl) - len(miss), len(miss)))
