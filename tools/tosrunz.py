#!/usr/bin/env python3
"""tosrunz.py - read TempleOS .Z files (TempleOS LZW, Kernel/Compress.HC).

A .Z file starts with CArcCompress {I64 compressed_size, expanded_size;
U8 compression_type} and the LZW bit stream follows.  Files named .Z can
also be plain; read_file() returns the text either way.

Usage as a program: tosrunz.py FILE.Z > FILE   (expand)"""
import struct
import sys

CT_NONE, CT_7_BIT, CT_8_BIT = 1, 2, 3
ARC_BITS_MAX = 12
HDR = 17


def looks_compressed(data):
    if len(data) < HDR:
        return False
    csize, esize, ctype = struct.unpack('<qqB', data[:HDR])
    return ctype in (CT_NONE, CT_7_BIT, CT_8_BIT) and csize == len(data) and 0 <= esize < 1 << 32


def expand(data):
    csize, esize, ctype = struct.unpack('<qqB', data[:HDR])
    if ctype == CT_NONE:
        return data[HDR:HDR + esize]
    min_bits = 7 if ctype == CT_7_BIT else 8
    min_entry = 1 << min_bits
    n = 1 << ARC_BITS_MAX
    basecode = [0] * n
    ch = [0] * n
    nxt = [-1] * n
    head = [-1] * n
    st = dict(free_idx=min_entry, next_bits=min_bits + 1, free_limit=1 << (min_bits + 1),
              cur=-1, next=-1, used=True)

    def entry_get():
        if not st['used']:
            return
        i = st['free_idx']
        st['used'] = False
        st['cur'] = st['next']
        if st['next_bits'] < ARC_BITS_MAX:
            st['next'] = i
            i += 1
            if i == st['free_limit']:
                st['next_bits'] += 1
                st['free_limit'] = 1 << st['next_bits']
        else:
            while True:
                i += 1
                if i == st['free_limit']:
                    i = min_entry
                if head[i] == -1:
                    break
            st['next'] = i
            b = basecode[i]
            if head[b] == i:
                head[b] = nxt[i]
            else:
                e = head[b]
                while e != -1:
                    if nxt[e] == i:
                        nxt[e] = nxt[i]
                        break
                    e = nxt[e]
        st['free_idx'] = i

    entry_get()
    st['used'] = True

    src_size = csize * 8
    pos = HDR * 8
    out = bytearray()

    def bits(p, size):
        i = p >> 3                      # at most 12 bits: they are in three bytes
        return int.from_bytes(data[i:i + 3], 'little') >> (p & 7) & ((1 << size) - 1)

    stk = []
    lastcode = bits(pos, st['next_bits'])
    pos += st['next_bits']
    out.append(lastcode & 0xFF)
    entry_get()
    last_ch = lastcode
    while len(out) < esize and pos + st['next_bits'] <= src_size:
        code_in = bits(pos, st['next_bits'])
        pos += st['next_bits']
        if st['cur'] == code_in:
            stk.append(last_ch & 0xFF)
            code = lastcode
        else:
            code = code_in
        while code >= min_entry:
            stk.append(ch[code])
            code = basecode[code]
        stk.append(code & 0xFF)
        last_ch = code
        st['used'] = True
        e = st['cur']
        basecode[e] = lastcode
        ch[e] = last_ch & 0xFF
        nxt[e] = head[lastcode]
        head[lastcode] = e
        entry_get()
        while stk and len(out) < esize:
            out.append(stk.pop())
        lastcode = code_in
    return bytes(out[:esize])


def read_file(path):
    data = open(path, 'rb').read()
    if path.upper().endswith('.Z') and looks_compressed(data):
        return expand(data)
    return data


if __name__ == '__main__':
    sys.stdout.buffer.write(read_file(sys.argv[1]))
