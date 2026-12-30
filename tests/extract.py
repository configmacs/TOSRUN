#!/usr/bin/env python3
"""tests/extract.py --- tests of tos extract, which gets sprites, pictures and
other data out of TempleOS's files.

    tests/extract.py [-v] [-n SPRITES] [-s SEED] [NAME ...]

Pictures are compared as text (--format txt): a hexadecimal digit for each
pixel, and a dot where it is transparent.  test_as_templeos draws all sprites
in disk/, and random ones (-n, 400), with TempleOS's Sprite3() in a TOS, too.
"""
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import traceback
import zlib
from concurrent.futures import ThreadPoolExecutor

from scratch import Drives, ROOT, TOS

sys.path.insert(0, os.path.join(ROOT, 'tools'))
from zfile import read_file            # noqa: E402

DISK = [os.path.join(ROOT, 'disk', d) for d in ('lite', 'full')]
SPRITES, SEED = 400, 1


def extract(*args, input=b'', rc=0):
    """Its stdout, as bytes.  rc None: any status, but it must not crash."""
    p = subprocess.run([TOS, 'extract', *map(str, args)], input=input, capture_output=True, timeout=60)
    extract.err = p.stderr.decode('utf-8', 'replace')
    assert p.returncode in ((0, 1, 2) if rc is None else (rc,)), 'tos extract %s: status %s, not %s\n%s' % (args, p.returncode, rc, extract.err)
    return p.stdout


def fails(want, *args, rc=2, input=b''):
    extract(*args, rc=rc, input=input)
    assert want in extract.err, 'no %r in %r' % (want, extract.err)


def text(sprite, *opts, rc=0):
    return extract('sprite', '--format', 'txt', *opts, '-', input=sprite, rc=rc).decode()


def same(got, want):
    got, want = got.strip('\n'), want.strip('\n')
    assert got == want, 'this:\n%s\nis not:\n%s' % (got, want)


def lisp(line):
    """A property list, as far as it is written here: {name: word}."""
    return dict(re.findall(r':([a-z0-9-]+) ("[^"]*"|\(.*\)|[^ ()]+)', line))


# ------------------------------------------------------------ sprites

(END, COLOR, DITHER, THICK, SYMMETRY, TRANSFORM_ON, TRANSFORM_OFF, SHIFT, PT, POLYPT, LINE, POLYLINE, RECT, ROTATED_RECT, CIRCLE,
 ELLIPSE, POLYGON, BSPLINE2, BSPLINE2_CLOSED, BSPLINE3, BSPLINE3_CLOSED, FLOOD_FILL, FLOOD_FILL_NOT, BITMAP, MESH, SHIFTABLE_MESH,
 ARROW, TEXT, TEXT_BOX, TEXT_DIAMOND) = range(30)


def ints(*n):
    return struct.pack('<%di' % len(n), *n)


def elem(kind, *n, more=b''):
    return bytes([kind]) + ints(*n) + more


def color(c):
    return bytes([COLOR, c])


SQUARE = elem(LINE, 0, 0, 7, 3)
LINE_4 = color(4) + SQUARE + b'\0'
MESH_1 = elem(MESH, 3, 1, 0, 0, 0, 8, 0, 0, 0, 8, 0, 4, 0, 1, 2) + b'\0'


def document(*bins, text=b'Hello $SP,"<1>",BI=1$\n'):
    """A document with these bins, numbered from 1."""
    return text + b'\0' + b''.join(struct.pack('<4I', i + 1, 0, len(b), 1) + b for i, b in enumerate(bins))


def packed(data):
    """The same as a .Z file, which need not be made smaller."""
    return struct.pack('<qqB', len(data) + 17, len(data), 1) + data


class Folder:
    def __enter__(self):
        self.dir = tempfile.mkdtemp(prefix='tos-extract-')
        return self

    def __exit__(self, *exc):
        shutil.rmtree(self.dir, ignore_errors=True)

    def path(self, *names):
        return os.path.join(self.dir, *names)

    def put(self, name, data):
        with open(self.path(name), 'wb') as f:
            f.write(data)
        return self.path(name)


# ------------------------------------------------------------ tests


def test_elements():
    """some sprites, as TempleOS draws them"""
    same(text(LINE_4), '444.....\n...44...\n.....444\n.......4')
    same(text(color(1) + elem(CIRCLE, 0, 0, 3) + b'\0'), '11111..\n1....1.\n1....1.\n1....11\n1....1.\n.1.11..\n..1....')
    same(text(color(1) + elem(TEXT, 0, 0, more=b'Hi\0') + b'\0'), '''
.11..11....11...
.11..11.........
.11..11...111...
.111111....11...
.11..11....11...
.11..11....11...
.11..11...1111..
................''')
    same(text(color(0) + elem(RECT, 0, 0, 6, 5) + color(2) + elem(FLOOD_FILL, 2, 2) + b'\0'), '\n'.join(['2222222'] * 6))
    same(text(elem(BITMAP, 1, 1, 2, 2, more=bytes([4, 255, 0, 0, 0, 0, 0, 0, 255, 1, 0, 0, 0, 0, 0, 0])) + b'\0'), '4.\n.1')
    assert text(b'\0', rc=1) == ''
    assert 'nothing to draw' in extract.err


def test_options():
    """what is around a sprite: scale, background, cells, label, margin"""
    same(text(LINE_4, '--scale', 2), '''
444444..........
444444..........
......4444......
......4444......
..........444444
..........444444
..............44
..............44''')
    for bg in ('15', 'WHITE', 'white'):
        same(text(LINE_4, '--bg', bg), '444FFFFF\nFFF44FFF\nFFFFF444\nFFFFFFF4')
    same(text(LINE_4, '--bg', 'transparent'), text(LINE_4))
    same(text(SQUARE + b'\0', '--color=BROWN'), '666.....\n...66...\n.....666\n.......6')
    same(text(LINE_4, '--grid'), '444.....\n...44...\n.....444\n.......4' + '\n........' * 4)
    same(text(elem(SHIFT, -1, 9) + LINE_4, '--grid'), '\n'.join(['.' * 16] * 9 + [
        '.......444......', '..........44....', '............444.', '..............4.'] + ['.' * 16] * 3))
    same(text(LINE_4, '--margin', 1), '..........\n.444......\n....44....\n......444.\n........4.\n..........')
    label = '''
.........AA.....
.........AA.....
..AAAA...AAAAA..
.....AA..AA..AA.
..AAAAA..AA..AA.
.AA..AA..AA..AA.
..AAAAA..AAAAA..
................'''
    same(text(b'\0', '--label', 'ab'), label)
    same(text(b'\0', '--label', 'ab', '--label-color', 'RED'), label.replace('A', '4'))
    for more, x0 in ((), '-16'), (('--label-from-start',), '0'):
        head = lisp(text(b'\0', '--header', '--label', 'ab', *more).split('\n')[0])
        assert head['x0'] == x0 and head['y0'] == '0', head
    long = color(1) + elem(LINE, -100, 0, 100, 0) + b'\0'
    same(text(long, '--max-size', 8), '1' * 9)
    assert text(elem(PT, 5000, 0) + b'\0', rc=1) == ''


def test_header():
    """--header: Lisp data about the picture"""
    out = text(LINE_4, '--header', '--scale', 3).split('\n')
    assert out[0] == ('(:type txt :width 24 :height 12 :scale 3 :bytes 301 :x0 0 :y0 0 :frames 1 :delay 0 :mesh nil :aborted nil '
                      ':elements 2 :complete t :vertices 0 :triangles 0 :types (("color" . 1) ("line" . 1)))'), out[0]
    assert len('\n'.join(out[1:])) == 301
    head = lisp(text(LINE_4[:-1], '--header').split('\n')[0])
    assert head['complete'] == 'nil', head
    with Folder() as d:                # with -o, only the line goes to stdout
        out = extract('sprite', '--header', '-o', d.path('a.png'), '-', input=LINE_4)
        assert out.count(b'\n') == 1 and lisp(out.decode())['type'] == 'png', out
        assert int(lisp(out.decode())['bytes']) == os.path.getsize(d.path('a.png'))


def png_text(data):
    """A PNG with a palette as --format txt has it."""
    assert data[:8] == b'\x89PNG\r\n\x1a\n', data[:20]
    at, chunks = 8, {}
    while at < len(data):
        n, kind = struct.unpack('>I4s', data[at:at + 8])
        chunks[kind] = chunks.get(kind, b'') + data[at + 8:at + 8 + n]
        assert zlib.crc32(data[at + 4:at + 8 + n]) == struct.unpack('>I', data[at + 8 + n:at + 12 + n])[0]
        at += 12 + n
    w, h, bits, kind = struct.unpack('>IIBB', chunks[b'IHDR'][:10])
    assert kind == 3
    none = chunks.get(b'tRNS', b'').find(b'\0')
    raw, size, res = zlib.decompress(chunks[b'IDAT']), (w * bits + 7) // 8, []
    last = bytes(size)
    for y in range(h):
        line = bytearray(raw[y * (size + 1):(y + 1) * (size + 1)])
        kind = line.pop(0)
        for x in range(len(line)) if kind else ():
            a, b, c = line[x - 1] if x else 0, last[x], last[x - 1] if x else 0
            p = a + b - c
            line[x] = line[x] + (a, b, (a + b) // 2, min((abs(p - v), i, v) for i, v in enumerate((a, b, c)))[2])[kind - 1] & 255
        last = line
        px = line if bits == 8 else [v for x in line for v in (x >> 4, x & 15)][:w]
        res.append(''.join('.' if v == none else '%X' % v for v in px))
    return '\n'.join(res) + '\n\n', chunks[b'PLTE']


def gif_text(data):
    """The frames of a GIF as --format txt has them, and the time of each."""
    assert data[:6] == b'GIF89a', data[:20]
    w, h, flags = struct.unpack('<HHB', data[6:11])
    at, none, res, delays = 13 + 3 * (2 << (flags & 7)), None, '', []

    def blocks(at):
        body = b''
        while data[at]:
            body += data[at + 1:at + 1 + data[at]]
            at += 1 + data[at]
        return body, at + 1
    while data[at] != 0x3B:
        if data[at] == 0x21:
            body, end = blocks(at + 2)
            if data[at + 1] == 0xF9:
                none = body[3] if body[0] & 1 else None
                delays.append(struct.unpack('<H', body[1:3])[0])
            at = end
            continue
        assert data[at] == 0x2C and struct.unpack('<4H', data[at + 1:at + 9]) == (0, 0, w, h)
        clear = 1 << data[at + 10]
        body, at = blocks(at + 11)
        bits, pos, px = int.from_bytes(body, 'little'), 0, bytearray()
        size, codes, last = clear.bit_length(), None, b''
        while True:
            code = bits >> pos & (1 << size) - 1
            pos += size
            if pos > 20000:            # so that the number stays small
                bits, pos = bits >> pos, 0
            if code == clear:
                size, last = clear.bit_length(), b''
                codes = [bytes([i]) for i in range(clear)] + [b'', b'']
                continue
            if code == clear + 1:
                break
            s = codes[code] if code < len(codes) else last + last[:1]
            if last and len(codes) < 4096:
                codes.append(last + s[:1])
            if len(codes) == 1 << size and size < 12:
                size += 1
            px += s
            last = s
        assert len(px) == w * h, (len(px), w, h)
        for y in range(h):
            res += ''.join('.' if v == none else '%X' % v for v in px[y * w:(y + 1) * w]) + '\n'
        res += '\n'
    return res, delays


def test_formats():
    """PNG and GIF have the pixels of --format txt"""
    rnd = random.Random(5)
    noise = elem(BITMAP, 0, 0, 200, 99, more=bytes(rnd.choice([255, *range(16)]) for _ in range(200 * 99))) + b'\0'
    for sprite, opts in ((LINE_4, []), (LINE_4, ['--bg', 7]), (noise, []), (noise, ['--bg', 3, '--scale', 2])):
        want = text(sprite, *opts)
        got, palette = png_text(extract('sprite', *opts, '-', input=sprite))
        assert got == want
        assert palette[:9] == b'\0\0\0\0\0\xAA\0\xAA\0', palette
        got, delays = gif_text(extract('sprite', '--format', 'gif', *opts, '-', input=sprite))
        assert got == want and delays == [0], delays
    for frames in (1, 2, 7):
        opts = ['--frames', frames, '--scale', 3]
        got, delays = gif_text(extract('sprite', '--format', 'gif', *opts, '-', input=MESH_1))
        assert got == text(MESH_1, *opts) and len(delays) == frames
    for opts in ([], ['--frames', 1], ['--time', 2]):                       # a PNG is of one moment
        got, _ = png_text(extract('sprite', '--format', 'png', *opts, '-', input=MESH_1))
        assert got == text(MESH_1, '--frames', 1, *opts)
    fails('a PNG has one frame', 'sprite', '--format', 'png', '--frames', 5, '-', input=MESH_1)


def test_mesh():
    """a mesh spins: 72 frames, or as many as there may be"""
    with Folder() as d:
        head = lisp(extract('sprite', '--header', '-o', d.path('a'), '-', input=MESH_1).decode())
        assert (head['type'], head['frames'], head['delay'], head['mesh']) == ('gif', '72', '9', 't'), head
        assert (head['vertices'], head['triangles']) == ('3', '1'), head
        with open(d.path('a'), 'rb') as f:
            assert gif_text(f.read())[1] == [9] * 72
    head = lisp(text(MESH_1, '--header', '--frames', 1).split('\n')[0])
    assert (head['frames'], head['delay']) == ('1', '0'), head
    head = lisp(extract('sprite', '--header', '--frames', 1, '-', input=MESH_1).split(b'\n')[0].decode())
    assert head['type'] == 'png', head
    head = lisp(text(MESH_1, '--header', '--frames', 10, '--delay', 3).split('\n')[0])
    assert (head['frames'], head['delay']) == ('10', '3'), head
    flat = text(MESH_1, '--frames', 1, '--time', 0)
    assert flat == text(MESH_1, '--frames', 1, '--rates', '0,0,0'), flat
    assert flat != text(MESH_1, '--frames', 1), flat
    assert flat == text(MESH_1, '--rates', '0,0,0').split('\n\n')[0] + '\n\n'
    shades = [text(elem(MESH, 3, 1, 0, 0, 0, 90, 0, 0, 0, 90, 0, 4, 0, 1, 2) + b'\0', '--frames', 1, '--time', 0.2, '--dither', k)
              for k in ('ordered', 'random', 'none')]
    counts = [s.count('4') / (s.count('4') + s.count('0') + s.count('C')) for s in shades]
    assert len(set(shades)) == 3 and abs(counts[0] - counts[1]) < 0.05 and counts[2] in (0, 1), counts
    big = elem(MESH, 3, 1, -900, 0, 0, 900, 0, 0, 0, 900, 0, 4, 0, 1, 2) + b'\0'
    head = lisp(extract('sprite', '--header', '--format', 'gif', '-', input=big).split(b'\n')[0].decode())
    assert 72 % int(head['frames']) == 0 and int(head['width']) * int(head['height']) * int(head['frames']) <= 1 << 24, head
    assert abs(int(head['frames']) * int(head['delay']) - 628) < 10, head


def test_documents():
    """the bins of a document: list, sprite, raw, all, expand; of a .Z file, too"""
    two = b'\1\2\3'
    doc = document(LINE_4, two, color(2) + elem(PT, 3, 3) + b'\0')
    with Folder() as d:
        plain, z = d.put('A.DD', doc), d.put('B.DD.Z', packed(doc))
        for name in (plain, z):
            out = extract('list', name).decode()
            assert out.startswith('((:num 1 :flags 0 :size 20 :use-count 1 :offset 39 :truncated nil :sprite-bytes 20 :elements 2 '
                                  ':complete t :vertices 0 :triangles 0 :types (("color" . 1) ("line" . 1)))\n (:num 2 '), out
            assert out.count('(:num ') == 3 and out.endswith('))\n'), out
            for args in ([name], [name, 1]):
                same(extract('sprite', '--format', 'txt', *args).decode(), text(LINE_4))
            same(extract('sprite', '--format', 'txt', name, 3).decode(), '2')
            assert extract('raw', name, 2) == two
            assert extract('expand', name) == doc
            fails('no bin 4', 'sprite', name, 4)
            fails('no number', 'raw', name, 'x')
            fails('nothing to draw in bin 2', 'sprite', name, 2, rc=1)
        out = extract('all', z, d.path('out')).decode().split()
        assert out == [d.path('out', 'B.DD.Z-%d.png' % n) for n in (1, 3)], out
        with open(out[0], 'rb') as f:
            assert f.read() == extract('sprite', '-', input=LINE_4)
        out = extract('all', '--header', '--format', 'txt', plain, d.path('out')).decode()
        assert out.startswith(d.path('out', 'A.DD-1.txt') + ' (:type txt :width 8 '), out
        cut = d.put('Cut.DD', doc[:45])
        assert extract('raw', cut, 1, rc=2) == doc[39:45] and 'cut off' in extract.err
        assert ':truncated t' in extract('list', cut).decode()
        none = d.put('None.HC', b'"Hello";\n')
        assert extract('list', none) == b'()\n'
        fails('no bins', 'sprite', none)
        fails('no bins', 'all', none, d.path('out'))
        assert extract('expand', none) == b'"Hello";\n'
        fails('No such file', 'expand', d.path('Nix'))
        fails('Is a directory', 'list', d.dir)
        fails("can't write", 'sprite', '-o', d.path('nix', 'a.png'), plain)
        for data in (doc, packed(doc)):
            assert extract('list', '-', input=data) == extract('list', plain)
            assert extract('expand', '-', input=data) == doc
        assert extract('raw', '-', 2, input=doc) == two
        assert extract('sprite', '-', 1, input=doc) == extract('sprite', plain)


def test_gr():
    """.GR pictures: a head, maybe a palette, and the pixels, maybe compressed"""
    head = struct.pack('<q6i', 0, 0, 0, 3, 8, 2, 0)
    px = bytes([1, 2, 3, 0, 0, 0, 0, 0, 4, 5, 255, 0, 0, 0, 0, 0])
    pal = b''.join(struct.pack('<4H', 0x1100 * i, 0x100 * i, 0xFF00, 0) for i in range(16))
    with Folder() as d:
        name = d.put('A.GR', head + px)
        same(extract('gr', '--format', 'txt', name).decode(), '123\n45.')
        same(extract('gr', '--format', 'txt', '--bg', 15, name).decode(), '123\n45F')
        out = extract('gr', '--header', '--format', 'txt', '--scale', 2, name).decode()
        same(out, '(:type txt :width 6 :height 4 :scale 2 :bytes 29 :picture-width 3 :picture-height 2)\n112233\n112233\n4455..\n4455..')
        z = d.put('B.GR', struct.pack('<q6i', 0, 0, 0, 3, 8, 2, 3) + pal + packed(px))
        got, colors = png_text(extract('gr', z))
        same(got, '123\n45.')
        assert colors[:9] == b'\xFF\0\0\xFF\1\x11\xFF\2\x22', colors
        assert extract('gr', d.put('C.GR.Z', packed(head + px))) == extract('gr', name) == extract('gr', '-', input=head + px)
        assert extract('gr', '-', input=packed(head + px)) == extract('gr', name)
        fails('no .GR picture', 'gr', d.put('D.GR', b'x' * 50))
        fails('no .GR picture', 'gr', d.put('E.GR', b''))
        fails('damaged', 'gr', d.put('F.GR', struct.pack('<q6i', 0, 0, 0, 3, 8, 2, 1) + b'x' * 50))
        fails('65536 x 65536 pixels', 'gr', d.put('L.GR', struct.pack('<q6i', 0, 0, 0, 65536, 65536, 65536, 0)))
        same(extract('gr', '--format', 'txt', d.put('G.GR', (head + px)[:-6])).decode(), '123\n45.')
        same(extract('gr', '--format', 'txt', d.put('H.GR', (head + px)[:-9])).decode(), '123\n...')
    stadium = os.path.join(ROOT, 'disk/full/Demo/Games/Stadium/StadiumBG.GR.Z')
    head = lisp(extract('gr', '--header', stadium).split(b'\n')[0].decode())
    assert (head['width'], head['height']) == ('641', '473'), head


def answers(out):
    """What tos extract wrote for a series of requests: (line, bytes) each."""
    res = []
    while out:
        line, out = out.split(b'\n', 1)
        n = int(lisp(line.decode()).get('bytes', 0))
        assert len(out) >= n, line
        res.append((line.decode(), out[:n]))
        out = out[n:]
    return res


def test_batch():
    """many pictures with one run; a request that fails doesn't end it"""
    n = len(LINE_4)
    gr = struct.pack('<q6i', 0, 0, 0, 1, 1, 1, 0) + b'\7'
    requests = [('sprite --format txt', LINE_4), ('sprite --format txt --bg%20ignored', LINE_4), ('sprite --format txt --label=a%20b', b'\0'),
                ('nonsense', b''), ('sprite', b'\0'), ('gr --format txt --scale 2', gr), ('sprite -o /nix', LINE_4), ('sprite --many', LINE_4),
                ('sprite --scale 99', LINE_4), ('gr', b'x'), ('', b''), ('sprite --format txt --label %41%5a%zz', b'\0'), ('sprite', LINE_4)]
    out = answers(extract('batch', input=b''.join(b'%d %s\n%s' % (len(d), w.encode(), d) for w, d in requests)))
    assert len(out) == len(requests), out
    for i, (line, _) in enumerate(out):
        assert line.startswith('(:index %d :' % i), line
    errors = {1: 'no option --bg ignored', 3: 'for sprite or gr', 4: 'nothing to draw', 6: 'takes no -o', 7: 'takes no --many',
              8: 'from 1 to 64', 9: 'no .GR picture', 10: 'for sprite or gr'}
    for i, (line, data) in enumerate(out):
        assert (' :error "' in line) == (i in errors), line
        assert errors.get(i, '') in line, line
    same(out[0][1].decode(), text(LINE_4))
    assert lisp(out[0][0])['bytes'] == str(len(text(LINE_4)))
    assert lisp(out[2][0])['width'] == '24' and lisp(out[11][0])['width'] == '40', out
    same(out[5][1].decode(), '77\n77')
    assert out[12][1] == extract('sprite', '-', input=LINE_4)
    assert extract('batch') == b''
    fails('less data', 'batch', input=b'50 sprite\nabc')
    fails('size', 'batch', input=b'sprite\n')
    # the answer to a request is there before the next one is read
    p = subprocess.Popen([TOS, 'extract', 'batch'], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    for i in range(3):
        p.stdin.write(b'%d sprite --format txt\n%s' % (n, LINE_4))
        p.stdin.flush()
        line = p.stdout.readline().decode()
        assert line.startswith('(:index %d :type txt' % i), line
        p.stdout.read(int(lisp(line)['bytes']))
    p.stdin.close()
    assert p.wait() == 0
    p.stdout.close()


def test_many():
    """expand --many: files whose names come on stdin"""
    doc = document(LINE_4)
    with Folder() as d:
        names = [d.put('A.DD.Z', packed(doc)), d.path('Nix "1"'), d.put('B C.DD', doc), d.put('Empty', b'')]
        out = extract('expand', '--many', input='\n'.join(names).encode())
        assert out == (b'(:index 0 :bytes %d)\n%s(:index 1 :error "can\'t read %s: No such file or directory")\n(:index 2 :bytes %d)\n%s'
                       b'(:index 3 :bytes 0)\n' % (len(doc), doc, names[1].replace('"', '\\"').encode(), len(doc), doc)), out
    assert extract('expand', '--many') == b''


def test_wrong():
    """wrong command lines: status 2, and what is wrong"""
    for want, args in (('WHAT is missing', []), ('no tos extract foo', ['foo']), ('argument is missing; usage: tos extract list FILE', ['list']),
                       ('one argument too many; usage: tos extract gr FILE', ['gr', 'a', 'b']), ('usage: tos extract all FILE DIR', ['all', 'a']),
                       ('--scale is for a picture', ['list', '--scale', '2', 'a']), ('--many belongs to tos extract expand', ['gr', '--many', 'a']),
                       ('tos extract expand --many', ['expand', '--many', 'a']), ('not to -o', ['all', 'a', 'b', '-o', 'c']),
                       ('-o is for a picture', ['raw', 'a', '1', '-o', 'c']), ('usage: tos extract batch', ['batch', 'a']),
                       ('--rates 1,2: it takes Z,Y,X', ['sprite', '--rates', '1,2', 'a']), ('it takes Z,Y,X', ['sprite', '--rates', '1,2,nan', 'a']),
                       ('--time nan', ['sprite', '--time', 'nan', 'a']), ('YELLOW WHITE TRANSPARENT\n', ['sprite', '--bg', 'PINK', 'a']),
                       ('takes one of ordered random none', ['gr', '--dither', 'x', 'a']),
                       ('takes one of BLACK', ['gr', '--color', 'transparent', 'a']), ('from 0 to 15', ['gr', '--bg', '16', 'a']),
                       ('--view belongs to tos run', ['gr', '--view', 'fit', 'a'])):
        fails(want, *args)


def test_damaged():
    """damaged sprites and endless ones: what is whole is drawn, and it ends"""
    same(text(LINE_4[:-1] + bytes([99]) + elem(LINE, 5)), text(LINE_4))
    head = lisp(text(LINE_4[:-1] + elem(BITMAP, 0, 0, 1 << 30, 1 << 30), '--header').split('\n')[0])
    assert (head['elements'], head['complete']) == ('2', 'nil'), head
    slow = b''.join(elem(THICK, 60) + elem(CIRCLE, 0, 0, 900) for _ in range(40)) + b'\0'
    head = lisp(extract('sprite', '--header', '--max-work', 2, '-', input=slow).split(b'\n')[0].decode())
    assert head['aborted'] == 't', head
    for kind in range(1, 30):          # with the largest numbers there are
        for v in (0x7FFFFFFF, -0x80000000, 0x100000):
            extract('sprite', '--max-work', 1, '-', input=elem(THICK, v) + elem(kind, *[v] * 7) + b'\0', rc=None)
    rnd = random.Random(7)
    junk = [bytes(rnd.choice([rnd.randrange(30), rnd.randrange(256), 0, 0, 0]) for _ in range(rnd.randrange(300))) for _ in range(300)]
    out = answers(extract('batch', input=b''.join(b'%d sprite --max-work 1\n%s' % (len(j), j) for j in junk)))
    assert len(out) == len(junk)
    fails('--scale and --max-size', 'sprite', '--scale', 64, '-', input=elem(LINE, -900, -900, 900, 900) + b'\0')


# ------------------------------------------------------------ against Sprite3()


def random_sprite(rnd):
    """Elements of all kinds, near the origin; and whether it has a mesh."""
    at = lambda n=50: rnd.randint(-n, n)
    out, mesh, texts = b'', rnd.random() < 0.3, [b'A', b'Hi there', b'two\nlines', b'a\ttab', b'  x  ', b'\xDA\xC4\xBF', b'a$SY,5$b$SX,-3$c']
    kinds = [k for k in range(1, 30) if k not in (MESH, SHIFTABLE_MESH, COLOR)] + ([MESH, SHIFTABLE_MESH] * 4 if mesh else [])
    if mesh:
        kinds.remove(BITMAP)           # that one is slow, and rare among meshes
    for _ in range(rnd.randint(1, 5)):
        k = rnd.choice(kinds)
        angle = struct.pack('<d', rnd.choice([0, rnd.uniform(-7, 7)]))
        n = rnd.randint(3, 8)
        out += color(rnd.randrange(16))
        if k in (TRANSFORM_ON, TRANSFORM_OFF):
            out += bytes([k])
        elif k == DITHER:
            out += bytes([k, rnd.randrange(16), rnd.randrange(16)]) + elem(RECT, at(), at(), at(), at())
        elif k == THICK:
            out += elem(k, rnd.choice([0, 1, 2, 3, 4, 7, 12, 30, 63, 64, 70]))
        elif k == POLYPT:
            out += elem(k, n * 4, at(), at(), more=bytes(rnd.randrange(256) for _ in range((n * 12 + 7) // 8)))
        elif k == POLYLINE:
            out += elem(k, n, *[at() for _ in range(2 * n)])
        elif k == CIRCLE:
            out += elem(k, at(), at(), rnd.randint(-1, 60))
        elif k == ELLIPSE:
            out += elem(k, at(), at(), rnd.randint(0, 60), rnd.randint(0, 60), more=angle)
        elif k == POLYGON:             # 11 and 15 corners: TOS rounds as F64s do, and TempleOS otherwise
            out += elem(k, at(), at(), rnd.randint(0, 60), rnd.randint(0, 60), more=angle + ints(rnd.choice([1, 2, 3, 4, 5, 6, 8, 12])))
        elif k == ROTATED_RECT:
            out += elem(k, at(), at(), at(), at(), more=angle)
        elif k in (BSPLINE2, BSPLINE2_CLOSED, BSPLINE3, BSPLINE3_CLOSED):
            out += elem(k, n, *[v for _ in range(n) for v in (at(), at(), 0)])
        elif k == BITMAP:
            w, h = rnd.randint(1, 20), rnd.randint(1, 9)
            out += elem(k, at(), at(), w, h, more=bytes(rnd.choice([255, 1, 2, 3]) for _ in range((w + 7 & -8) * h)))
        elif k in (MESH, SHIFTABLE_MESH):
            t = rnd.randint(1, 4)
            tris = [v for _ in range(t) for v in (rnd.randrange(8) | rnd.choice([0, 0x1000, 0x2000]), *[rnd.randrange(n) for _ in range(3)])]
            out += elem(k, *([at(), at(), at()] if k == SHIFTABLE_MESH else []), n, t, *[at() for _ in range(3 * n)], *tris)
        elif k in (TEXT, TEXT_BOX, TEXT_DIAMOND):
            out += elem(k, at(), at(), more=rnd.choice(texts) + b'\0')
        elif k in (PT, SHIFT, FLOOD_FILL, FLOOD_FILL_NOT):
            if k in (FLOOD_FILL, FLOOD_FILL_NOT):      # there must be something around it
                x, y = at(), at()
                out += elem(THICK, 1) + color(1) + elem(RECT, x - 9, y - 9, x + 9, y + 9) + elem(COLOR)[:1] + bytes([rnd.randrange(16)])
                out += elem(k, x, y)
            else:
                out += elem(k, at(), at())
        else:                          # two points
            out += elem(k, at(), at(), at(), at())
    return out + b'\0', mesh and any(e in out for e in (bytes([MESH]), bytes([SHIFTABLE_MESH])))


def disk_sprites():
    """(name, bytes, is it a mesh) of each sprite in disk/."""
    res = []

    def of(name):
        out = extract('list', name).decode()
        data = read_file(name)
        for bin_ in out.split('\n '):
            p = lisp(bin_)
            if p.get('complete') == 't' and p['elements'] != '0' and p['sprite-bytes'] == p['size']:
                at = int(p['offset'])
                yield ('%s %s' % (os.path.relpath(name, ROOT), p['num']), data[at:at + int(p['size'])], 'mesh' in p['types'])
    names = [os.path.join(top, f) for d in DISK for top, _, files in os.walk(d) for f in files if '.HC' in f or '.DD' in f]
    with ThreadPoolExecutor(8) as ex:
        for l in ex.map(lambda n: list(of(n)), sorted(names)):
            res += l
    return res


def test_as_templeos():
    """sprites have the pixels that Sprite3() gives them, and the size of SpriteExtents()"""
    rnd = random.Random(SEED)
    sprites = disk_sprites()
    assert len(sprites) > 300, len(sprites)
    for i in range(SPRITES):
        s, _ = random_sprite(rnd)
        info = lisp(extract('list', '-', input=document(s)).decode())
        assert info['complete'] == 't' and info['sprite-bytes'] == str(len(s)), info
        sprites.append(('random %d' % i, s, 'mesh' in info['types']))
    times = [rnd.uniform(0, 6) for _ in sprites]

    def draw(opts):
        return answers(extract('batch', input=b''.join(b'%d sprite --format txt --frames 1 --time %.17g --max-size 16384 %s\n%s' % (len(s), t, opts, s)
                                                       for (_, s, _), t in zip(sprites, times))))
    sizes, mine = draw(b''), draw(b'--grid --margin 128')
    with Folder() as d, Drives() as drives:
        d.put('sprites.bin', b''.join(struct.pack('<qqd', len(s), mesh, t) + s for (_, s, mesh), t in zip(sprites, times)))
        shutil.copy(os.path.join(ROOT, 'tests/extract/Sprites.HC'), d.dir)
        p = subprocess.run([TOS, *drives.args(), '--headless', '--quit', '100', '--mount', '.', 'Sprites.HC'], cwd=d.dir, capture_output=True,
                           env={k: v for k, v in os.environ.items() if k != 'TOS_ROOT'})
        assert p.returncode == 0, p.stdout.decode() + p.stderr.decode()
        with open(d.path('pixels.bin'), 'rb') as f:
            data = f.read()
    digits = bytes(b'0123456789ABCDEF'[i & 15] for i in range(255)) + b'.'
    covered = bytes.maketrans(b'0123456789ABCDEF', b'#' * 16)
    at, bad = 0, []
    for (name, s, mesh), (line, _), (_, px) in zip(sprites, sizes, mine):
        x0, x1, y0, y1 = struct.unpack('<4q', data[at:at + 32])
        at += 32
        size = [int(lisp(line).get(k, 0)) for k in ('x0', 'y0', 'width', 'height')]
        # Beside a mesh, a line can end a pixel earlier than it was measured: Sprites.HC measures without a depth buffer.
        if max(abs(a - b) for a, b in zip(size, [x0, y0, x1 - x0 + 1, y1 - y0 + 1])) > mesh:
            bad.append((name, '(x0, y0, width, height) is %s, not %s' % (size, [x0, y0, x1 - x0 + 1, y1 - y0 + 1]), s, line))
        if x1 < x0:
            continue
        x0, y0 = min(x0, 0) & ~7, min(y0, 0) & ~7
        w, h = (max(x1, 7) | 7) + 1 - x0, (max(y1, 7) | 7) + 1 - y0
        want = data[at:at + w * h].translate(digits)
        at += w * h
        px = b''.join(l[128:128 + w] for l in px.split(b'\n')[128:128 + h])
        if mesh:                       # its shades are random in TempleOS
            px, want = px.translate(covered), want.translate(covered)
        if px != want:
            diff = [(i % w + x0, i // w + y0, chr(a), chr(b)) for i, (a, b) in enumerate(zip(px, want)) if a != b]
            bad.append((name, '%d pixels differ: %s' % (len(diff), diff[:6]), s, line))
    assert at == len(data), (at, len(data))
    test_as_templeos.bad = bad
    assert not bad, '%d of %d sprites differ\n' % (len(bad), len(sprites)) + '\n'.join(
        '%s: %s\n    %s\n    %s' % (n, w, l, s[:200].hex()) for n, w, s, l in bad[:12])


def main():
    global SPRITES, SEED
    tests = {k[5:]: v for k, v in globals().items() if k.startswith('test_')}
    args, verbose, bad = sys.argv[1:], False, 0
    names = []
    while args:
        a = args.pop(0)
        if a == '-v':
            verbose = True
        elif a == '-n':
            SPRITES = int(args.pop(0))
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
            print('%s %-14s %s' % ('ok  ' if why is None else 'BAD ', name, tests[name].__doc__))
            if why:
                print(why if verbose else '\n'.join(why.strip().split('\n')[-14:]))
    print('all %d passed' % len(names) if not bad else '%d of %d failed' % (bad, len(names)))
    return bad != 0


if __name__ == '__main__':
    sys.exit(main())
