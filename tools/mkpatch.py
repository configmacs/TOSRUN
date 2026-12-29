#!/usr/bin/env python3
"""mkpatch.py - put a changed TempleOS file into a patch folder.

    mkpatch.py NAME DRIVE FILE ...

DRIVE is a folder with TempleOS as it came (tosrun --install DIR --no-patch).
For each FILE (Demo/Graphics/FontEd.HC), the first call copies the file,
expanded, to patches/NAME/FILE, to edit there, and adds its "original:"
line to patches/NAME/patch.txt, which tells TOSRUN that the drive's file is
the one the patch was made for.  Later calls show what the patch changes."""
import difflib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tosrunz import read_file   # noqa: E402


def fnv(b):
    h = 0xCBF29CE484222325
    for c in b:
        h = ((h ^ c) * 0x100000001B3) & (2**64 - 1)
    return h


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    name, drive, files = sys.argv[1], sys.argv[2], sys.argv[3:]
    top = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'patches', name)
    for f in files:
        src = os.path.join(drive, f)
        old = read_file(src + '.Z' if os.path.exists(src + '.Z') else src)
        new = os.path.join(top, f)
        if os.path.exists(new):
            with open(new, 'rb') as fd:
                b = fd.read()
            sys.stdout.writelines(difflib.unified_diff(
                old.decode('latin-1').splitlines(True), b.decode('latin-1').splitlines(True), f, f, n=1))
            continue
        os.makedirs(os.path.dirname(new), exist_ok=True)
        with open(new, 'wb') as fd:
            fd.write(old)
        txt = os.path.join(top, 'patch.txt')
        head = '' if os.path.exists(txt) else 'TITLE\n\nWHY\n\n'
        with open(txt, 'a') as fd:
            fd.write('%soriginal: %s %016x\n' % (head, f, fnv(old)))
        print('edit', os.path.relpath(new), 'and', os.path.relpath(txt))


if __name__ == '__main__':
    main()
