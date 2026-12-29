#!/usr/bin/env python3
"""hh2c.py - turn TempleOS HolyC headers into byte-exact C declarations.

Usage: hh2c.py OUT.h OUT.json HEADER.HH [HEADER.HH ...]

HolyC lays out class members back to back with no alignment padding
(Compiler/PrsVar.HC, PrsVarLst), and allows `$=expr;` to move the offset.
To reproduce any such layout in C, every member becomes an anonymous
struct `{ char pad[offset]; TYPE member; }` inside one anonymous union,
next to a `char` array of the class size.  Everything is packed, so
sizeof() and every offsetof() match HolyC exactly.

Numeric #defines are evaluated with HolyC operator precedence and
emitted as C macros.  The JSON file records sizes and member offsets so
the compiler's own layout code can be checked against it.
"""
import json, re, sys

# ---------------------------------------------------------------- lexing

def dol_decode(text):
    """Strip DolDoc commands.  `$$` is a literal `$`."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == '$':
            if i + 1 < n and text[i + 1] == '$':
                out.append('$')
                i += 2
                continue
            j = i + 1
            inq = False
            while j < n:
                if text[j] == '\\' and inq:
                    j += 2
                    continue
                if text[j] == '"':
                    inq = not inq
                elif text[j] == '$' and not inq:
                    break
                elif text[j] == '\n' and not inq:
                    break
                j += 1
            i = j + 1
            continue
        out.append(c)
        i += 1
    return ''.join(out)

PUNCT = ['<<=', '>>=', '...', '->', '++', '--', '<<', '>>', '<=', '>=', '==',
         '!=', '&&', '||', '^^', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=',
         '::']

def is_id0(c):
    return c.isalpha() or c == '_' or ord(c) >= 0x80

def is_id(c):
    return c.isalnum() or c == '_' or ord(c) >= 0x80

class Tok:
    __slots__ = ('k', 'v', 'line')
    def __init__(self, k, v, line):
        self.k, self.v, self.line = k, v, line
    def __repr__(self):
        return '%s:%r' % (self.k, self.v)

def lex(text):
    """Return a list of tokens.  Preprocessor lines become ('pp', (name, rest))."""
    toks = []
    i, n, line = 0, len(text), 1
    at_line_start = True
    while i < n:
        c = text[i]
        if c == '\n':
            line += 1
            i += 1
            at_line_start = True
            continue
        if c in ' \t\r\f\v':
            i += 1
            continue
        if text.startswith('//', i):
            while i < n and text[i] != '\n':
                i += 1
            continue
        if text.startswith('/*', i):
            j = text.find('*/', i + 2)
            if j < 0:
                j = n
            line += text.count('\n', i, j)
            i = j + 2
            continue
        if c == '#':
            j = i + 1
            while j < n and text[j] in ' \t':
                j += 1
            k = j
            while k < n and is_id(text[k]):
                k += 1
            name = text[j:k]
            if name == 'exe':
                # skip a balanced {...}
                b = text.find('{', k)
                depth, m = 0, b
                while m < n:
                    if text[m] == '{':
                        depth += 1
                    elif text[m] == '}':
                        depth -= 1
                        if depth == 0:
                            break
                    m += 1
                line += text.count('\n', i, m)
                i = m + 1
                continue
            # rest of line with continuations
            m = k
            rest = []
            while m < n and text[m] != '\n':
                if text[m] == '\\' and m + 1 < n and text[m + 1] == '\n':
                    rest.append(' ')
                    m += 2
                    line += 1
                    continue
                rest.append(text[m])
                m += 1
            toks.append(Tok('pp', (name, ''.join(rest)), line))
            i = m
            continue
        at_line_start = False
        if is_id0(c):
            j = i
            while j < n and is_id(text[j]):
                j += 1
            toks.append(Tok('id', text[i:j], line))
            i = j
            continue
        if c.isdigit():
            j = i
            if text.startswith(('0x', '0X'), i):
                j = i + 2
                while j < n and (text[j] in '0123456789abcdefABCDEF'):
                    j += 1
                toks.append(Tok('num', int(text[i + 2:j], 16), line))
            elif text.startswith(('0b', '0B'), i) and i + 2 < n and text[i + 2] in '01':
                j = i + 2
                while j < n and text[j] in '01':
                    j += 1
                toks.append(Tok('num', int(text[i + 2:j], 2), line))
            else:
                while j < n and text[j].isdigit():
                    j += 1
                isf = False
                if j < n and text[j] == '.' and not text.startswith('...', j):
                    isf = True
                    j += 1
                    while j < n and text[j].isdigit():
                        j += 1
                if j < n and text[j] in 'eE':
                    isf = True
                    j += 1
                    if text[j] in '+-':
                        j += 1
                    while j < n and text[j].isdigit():
                        j += 1
                toks.append(Tok('flt' if isf else 'num',
                                float(text[i:j]) if isf else int(text[i:j]), line))
            i = j
            continue
        if c == '"' or c == "'":
            j = i + 1
            buf = []
            while j < n and text[j] != c:
                if text[j] == '\\' and j + 1 < n:
                    e = text[j + 1]
                    buf.append({'n': '\n', 't': '\t', 'r': '\r', '0': '\0',
                                '"': '"', "'": "'", '\\': '\\'}.get(e, e))
                    j += 2
                    continue
                if text[j] == '\n':
                    line += 1
                buf.append(text[j])
                j += 1
            s = ''.join(buf)
            if c == '"':
                toks.append(Tok('str', s, line))
            else:
                v = 0
                for k, ch in enumerate(s[:8]):
                    v |= (ord(ch) & 0xFF) << (8 * k)
                toks.append(Tok('num', v, line))
            i = j + 1
            continue
        for p in PUNCT:
            if text.startswith(p, i):
                toks.append(Tok('op', p, line))
                i += len(p)
                break
        else:
            toks.append(Tok('op', c, line))
            i += 1
    return toks

# ---------------------------------------------------------------- types

INTRINSIC = {
    'U0': (0, 'void'), 'I0': (0, 'void'), 'U0i': (0, 'void'), 'I0i': (0, 'void'),
    'I8': (1, 'I8'), 'I8i': (1, 'I8'), 'U8': (1, 'U8'), 'U8i': (1, 'U8'),
    'Bool': (1, 'Bool'),
    'I16': (2, 'I16'), 'I16i': (2, 'I16'), 'U16': (2, 'U16'), 'U16i': (2, 'U16'),
    'I32': (4, 'I32'), 'I32i': (4, 'I32'), 'U32': (4, 'U32'), 'U32i': (4, 'U32'),
    'I64': (8, 'I64'), 'I64i': (8, 'I64'), 'U64': (8, 'U64'), 'U64i': (8, 'U64'),
    'F64': (8, 'F64'), 'F64i': (8, 'F64'),
}

C_KEYWORDS = set('''auto break case char const continue default do double else enum
extern float for goto if inline int long register restrict return short signed
sizeof static struct switch typedef union unsigned void volatile while bool
asm typeof'''.split())

class Member:
    def __init__(self, name, cls, stars, dims, offset, size, fun):
        self.name, self.cls, self.stars, self.dims = name, cls, stars, dims
        self.offset, self.size, self.fun = offset, size, fun

class Class:
    def __init__(self, name):
        self.name = name
        self.members = []
        self.size = 0
        self.neg_offset = 0
        self.base = None
        self.defined = False
        self.is_union = False

class Gen:
    def __init__(self):
        self.defines = {}      # name -> token list
        self.values = {}       # name -> int value (evaluated)
        self.classes = {}
        self.order = []
        self.str_defines = {}
        self.assert_ok = self.assert_fail = 0

    # ---- define evaluation
    def define_value(self, name, depth=0):
        if name in self.values:
            return self.values[name]
        if name not in self.defines or depth > 50:
            return None
        toks = self.defines[name]
        try:
            v = Expr(self, toks, depth + 1).parse_all()
        except Exception:
            v = None
        if isinstance(v, int):
            self.values[name] = v
        return v

    def size_of(self, name):
        if name in INTRINSIC:
            return INTRINSIC[name][0]
        c = self.classes.get(name)
        if c is None:
            raise KeyError('unknown type ' + name)
        return c.size

    # ---- parsing
    def run(self, toks):
        self.toks = toks
        self.i = 0
        cond_stack = []
        while self.i < len(toks):
            t = toks[self.i]
            if t.k == 'pp':
                name, rest = t.v
                self.i += 1
                if name == 'define':
                    if cond_stack and not all(cond_stack):
                        continue
                    m = re.match(r'\s*([^\s(]+)(.*)$', rest)
                    if m:
                        dn = m.group(1)
                        body = lex(m.group(2))
                        self.defines[dn] = body
                        self.values.pop(dn, None)
                        if len(body) == 1 and body[0].k == 'str':
                            self.str_defines[dn] = body[0].v
                elif name in ('if', 'ifdef', 'ifndef', 'ifaot', 'ifjit'):
                    if name == 'if':
                        try:
                            v = Expr(self, lex(rest), 0).parse_all()
                        except Exception:
                            v = 0
                        cond_stack.append(bool(v))
                    elif name == 'ifdef':
                        cond_stack.append(rest.strip() in self.defines)
                    elif name == 'ifndef':
                        cond_stack.append(rest.strip() not in self.defines)
                    elif name == 'ifjit':
                        cond_stack.append(True)
                    else:
                        cond_stack.append(False)
                elif name == 'else':
                    cond_stack[-1] = not cond_stack[-1]
                elif name == 'endif':
                    cond_stack.pop()
                continue
            if cond_stack and not all(cond_stack):
                self.i += 1
                continue
            self.top_decl()

    def peek(self, k=0):
        j = self.i + k
        return self.toks[j] if j < len(self.toks) else Tok('eof', None, 0)

    def skip_pp(self, dollar=None):
        while self.peek().k == 'pp':
            name, rest = self.peek().v
            if name == 'assert' and dollar is not None:
                try:
                    v = Expr(self, lex(rest), 0, dollar=dollar).parse_all()
                except Exception as e:
                    v = None
                if v == 0:
                    sys.stderr.write('hh2c: #assert failed: %s (line %d, $=%d)\n'
                                     % (rest.strip(), self.peek().line, dollar))
                    self.assert_fail += 1
                elif v is not None:
                    self.assert_ok += 1
            self.i += 1

    def top_decl(self):
        # look for [public] [type] (class|union) Name
        j = self.i
        words = []
        while self.peek(len(words)).k == 'id' and len(words) < 4:
            words.append(self.peek(len(words)).v)
            if words[-1] in ('class', 'union'):
                break
        if words and words[-1] in ('class', 'union') and self.peek(len(words)).k == 'id':
            kind = words[-1]
            self.i += len(words)
            name = self.peek().v
            self.i += 1
            if self.peek().k == 'op' and self.peek().v == ';':
                self.i += 1   # extern class X;
                self.classes.setdefault(name, Class(name))
                return
            base = None
            if self.peek().k == 'op' and self.peek().v == ':':
                self.i += 1
                base = self.peek().v
                self.i += 1
            if not (self.peek().k == 'op' and self.peek().v == '{'):
                self.skip_stmt()
                return
            self.i += 1
            c = self.classes.get(name) or Class(name)
            if c.defined:   # redefinition: start fresh
                c = Class(name)
            self.classes[name] = c
            c.is_union = (kind == 'union')
            if base:
                bc = self.classes[base]
                c.base = base
                c.members = list(bc.members)
                c.size = bc.size
            self.member_list(c, c.is_union, 0)
            c.defined = True
            if name not in self.order:
                self.order.append(name)
            self.skip_stmt()
            return
        self.skip_stmt()

    def skip_stmt(self):
        depth = 0
        while self.i < len(self.toks):
            t = self.toks[self.i]
            if t.k == 'pp':
                if depth == 0:
                    return
                self.i += 1
                continue
            self.i += 1
            if t.k == 'op':
                if t.v == '{':
                    depth += 1
                elif t.v == '}':
                    depth -= 1
                    if depth == 0:
                        if self.peek().k == 'op' and self.peek().v == ';':
                            self.i += 1
                        return
                elif t.v == ';' and depth == 0:
                    return

    def member_list(self, c, union, union_base):
        """Parse members until the matching '}'."""
        while True:
            self.skip_pp(union_base if union else c.size)
            t = self.peek()
            if t.k == 'op' and t.v == ';':
                self.i += 1
                continue
            if t.k == 'op' and t.v == '}':
                self.i += 1
                return
            if t.k == 'op' and t.v == '$':
                self.i += 1
                assert self.peek().v == '='
                self.i += 1
                cur = union_base if union else c.size
                e = Expr(self, None, 0, dollar=cur)
                v = e.parse_until((';',))
                if -v > c.neg_offset:
                    c.neg_offset = -v
                if union:
                    union_base = v
                else:
                    c.size = v
                continue
            if t.k != 'id':
                raise SyntaxError('line %d: unexpected %r in class %s' % (t.line, t, c.name))
            if t.v in ('reg', 'noreg', 'public'):
                self.i += 1
                continue
            if t.v == 'union':
                self.i += 1
                assert self.peek().v == '{'
                self.i += 1
                self.member_list(c, True, c.size)
                continue
            tname = t.v
            self.i += 1
            first = True
            while True:
                stars = 0
                fun = False
                while self.peek().k == 'op' and self.peek().v == '*':
                    stars += 1
                    self.i += 1
                if self.peek().k == 'op' and self.peek().v == '(':
                    # function pointer: (*name)(args)
                    self.i += 1
                    while self.peek().v == '*':
                        stars += 1
                        self.i += 1
                    mname = self.peek().v
                    self.i += 1
                    assert self.peek().v == ')'
                    self.i += 1
                    self.skip_parens()
                    fun = True
                else:
                    mname = self.peek().v
                    self.i += 1
                dims = []
                while self.peek().k == 'op' and self.peek().v == '[':
                    self.i += 1
                    if self.peek().v == ']':
                        dims.append(0)
                        self.i += 1
                    else:
                        cur = union_base if union else c.size
                        dims.append(Expr(self, None, 0, dollar=cur).parse_until((']',)))
                if fun or stars:
                    esize = 8
                else:
                    esize = self.size_of(tname)
                cnt = 1
                for d in dims:
                    cnt *= d
                size = esize * cnt
                if union:
                    off = union_base
                    if c.size - union_base < size:
                        c.size = size + union_base
                else:
                    off = c.size
                    c.size += size
                c.members.append(Member(mname, tname, stars, dims, off, size, fun))
                # member meta data:  ident expr|string ...
                while self.peek().k == 'id':
                    self.i += 1
                    if self.peek().k == 'str':
                        self.i += 1
                        while self.peek().k == 'str':
                            self.i += 1
                    else:
                        Expr(self, None, 0, dollar=c.size).parse_until((',', ';', '}'), consume=False)
                t = self.peek()
                if t.k == 'op' and t.v == ',':
                    self.i += 1
                    continue
                if t.k == 'op' and t.v == ';':
                    self.i += 1
                    break
                if t.k == 'op' and t.v == '}':
                    break
                raise SyntaxError('line %d: bad member end %r in %s' % (t.line, t, c.name))

    def skip_parens(self):
        assert self.peek().v == '('
        depth = 0
        while True:
            t = self.peek()
            self.i += 1
            if t.k == 'op' and t.v == '(':
                depth += 1
            elif t.k == 'op' and t.v == ')':
                depth -= 1
                if depth == 0:
                    return

# ---------------------------------------------------------------- expressions

BIN = {
    '`': (0x10, 'R'), '<<': (0x10, 'L'), '>>': (0x10, 'L'),
    '*': (0x14, 'L'), '/': (0x14, 'L'), '%': (0x14, 'L'),
    '&': (0x18, 'L'), '^': (0x1C, 'L'), '|': (0x20, 'L'),
    '+': (0x24, 'L'), '-': (0x24, 'L'),
    '<': (0x28, 'L'), '>': (0x28, 'L'), '<=': (0x28, 'L'), '>=': (0x28, 'L'),
    '==': (0x2C, 'L'), '!=': (0x2C, 'L'),
    '&&': (0x30, 'L'), '^^': (0x34, 'L'), '||': (0x38, 'L'),
}

def i64(v):
    v &= (1 << 64) - 1
    return v - (1 << 64) if v >> 63 else v

class Expr:
    """Integer expression evaluator over the generator's token stream
    (toks=None) or over a private token list (define bodies)."""
    def __init__(self, gen, toks, depth, dollar=0):
        self.g = gen
        self.own = toks
        self.j = 0
        self.depth = depth
        self.dollar = dollar

    def peek(self):
        if self.own is not None:
            return self.own[self.j] if self.j < len(self.own) else Tok('eof', None, 0)
        return self.g.peek()

    def next(self):
        t = self.peek()
        if self.own is not None:
            self.j += 1
        else:
            self.g.i += 1
        return t

    def parse_all(self):
        v = self.binary(0x40)
        if self.peek().k != 'eof':
            raise ValueError('trailing')
        return v

    def parse_until(self, stops, consume=True):
        v = self.binary(0x40)
        t = self.peek()
        if not (t.k == 'op' and t.v in stops):
            raise ValueError('expected %s got %r' % (stops, t))
        if consume:
            self.next()
        return v

    def binary(self, maxprec):
        v = self.unary()
        while True:
            t = self.peek()
            if t.k != 'op' or t.v not in BIN:
                return v
            prec, assoc = BIN[t.v]
            if prec >= maxprec:
                return v
            self.next()
            r = self.binary(prec + (1 if assoc == 'R' else 0)) if assoc == 'R' else self.binary(prec)
            v = self.apply(t.v, v, r)

    def apply(self, op, a, b):
        if op == '+': return i64(a + b)
        if op == '-': return i64(a - b)
        if op == '*': return i64(a * b)
        if op == '/': return int(a / b) if b else 0
        if op == '%': return a - b * int(a / b) if b else 0
        if op == '<<': return i64(a << b)
        if op == '>>': return a >> b
        if op == '&': return a & b
        if op == '|': return a | b
        if op == '^': return a ^ b
        if op == '`': return i64(a ** b)
        if op == '<': return int(a < b)
        if op == '>': return int(a > b)
        if op == '<=': return int(a <= b)
        if op == '>=': return int(a >= b)
        if op == '==': return int(a == b)
        if op == '!=': return int(a != b)
        if op == '&&': return int(bool(a) and bool(b))
        if op == '||': return int(bool(a) or bool(b))
        if op == '^^': return int(bool(a) != bool(b))
        raise ValueError(op)

    def unary(self):
        t = self.next()
        if t.k == 'op':
            if t.v == '-':
                return i64(-self.unary())
            if t.v == '+':
                return self.unary()
            if t.v == '~':
                return ~self.unary()
            if t.v == '!':
                return int(not self.unary())
            if t.v == '(':
                v = self.binary(0x40)
                if self.next().v != ')':
                    raise ValueError(')')
                return self.postfix(v)
            if t.v == '$':
                return self.dollar
            raise ValueError('unary %r' % t)
        if t.k == 'num':
            return self.postfix(t.v)
        if t.k == 'flt':
            raise ValueError('float')
        if t.k == 'id':
            if t.v == 'sizeof':
                paren = self.peek().v == '('
                if paren:
                    self.next()
                name = self.next().v
                stars = 0
                while self.peek().v == '*':
                    self.next()
                    stars += 1
                if paren:
                    self.next()
                return 8 if stars else self.g.size_of(name)
            if t.v == 'offset':
                self.next()  # (
                cname = self.next().v
                self.next()  # .
                mname = self.next().v
                self.next()  # )
                c = self.g.classes[cname]
                for m in c.members:
                    if m.name == mname:
                        return m.offset
                raise ValueError('no member')
            v = self.g.define_value(t.v, self.depth)
            if v is None:
                raise ValueError('undef ' + t.v)
            return self.postfix(v)
        raise ValueError('bad %r' % t)

    def postfix(self, v):
        # postfix typecast like 0x...(F64) makes it a float -> reject
        t = self.peek()
        if t.k == 'op' and t.v == '(':
            raise ValueError('cast')
        return v

# ---------------------------------------------------------------- output

def ctype(g, m):
    if m.fun:
        return 'void *'
    if m.cls in INTRINSIC:
        base = INTRINSIC[m.cls][1]
        if base == 'void' and not m.stars:
            return None
    else:
        base = m.cls
    return base + ' ' + '*' * m.stars

def emit(g, out_h, out_json):
    L = []
    L.append('/* Generated by tools/hh2c.py from the TempleOS headers.  Do not edit. */')
    L.append('#ifndef TOSRUN_GEN_H')
    L.append('#define TOSRUN_GEN_H')
    L.append('#include <stdint.h>')
    L.append('typedef int8_t I8; typedef uint8_t U8; typedef int16_t I16; typedef uint16_t U16;')
    L.append('typedef int32_t I32; typedef uint32_t U32; typedef int64_t I64; typedef uint64_t U64;')
    L.append('typedef double F64; typedef int8_t Bool;')
    L.append('')
    skip = {'NULL', 'TRUE', 'FALSE'}
    for name in g.defines:
        if name in skip or not all(ord(ch) < 128 for ch in name):
            continue
        v = g.define_value(name)
        if isinstance(v, int):
            if v < 0:
                L.append('#define %s (%dLL)' % (name, v) if v != -(1 << 63) else
                         '#define %s (-0x7FFFFFFFFFFFFFFFLL-1)' % name)
            else:
                L.append('#define %s 0x%XULL' % (name, v) if v > 0x7FFFFFFF else
                         '#define %s %d' % (name, v))
    L.append('')
    for name in g.order:
        c = g.classes[name]
        if name in INTRINSIC:
            continue
        if name in SCALAR:   # "I64 class CDate": an I64 in C, fields via <name>Parts
            L.append('typedef %s %s; typedef struct %sParts %sParts;' % (SCALAR[name], name, name, name))
            continue
        L.append('typedef struct %s %s;' % (name, name))
    for name, c in g.classes.items():
        if not c.defined and name not in INTRINSIC:
            L.append('typedef struct %s %s; /* never defined */' % (name, name))
            L.append('struct %s;' % name)
    L.append('')
    layout = {}
    for name in g.order:
        if name in INTRINSIC:
            continue
        c = g.classes[name]
        cname = name + 'Parts' if name in SCALAR else name
        L.append('struct __attribute__((packed)) %s { /* size %d */' % (cname, c.size))
        L.append('  union __attribute__((packed)) {')
        used = set()
        mlay = []
        for m in c.members:
            ct = ctype(g, m)
            mname = m.name + '_' if m.name in C_KEYWORDS else m.name
            mlay.append({'name': m.name, 'offset': m.offset, 'size': m.size,
                         'type': m.cls, 'stars': m.stars, 'dims': m.dims})
            if ct is None or mname in used:
                continue
            used.add(mname)
            dims = ''.join('[%d]' % d for d in m.dims)
            if m.dims and any(d == 0 for d in m.dims):
                dims = ''.join('[%d]' % d for d in m.dims)
            pad = 'char _p_%s[%d]; ' % (mname, m.offset) if m.offset else ''
            L.append('    struct __attribute__((packed)) { %s%s%s%s; };'
                     % (pad, ct, '' if ct.endswith('*') else ' ', mname + dims))
        if c.size:
            L.append('    char _sizeof_%s[%d];' % (name, c.size))
        L.append('  };')
        L.append('};')
        L.append('_Static_assert(sizeof(%s)==%d,"%s");' % (cname, c.size, name))
        layout[name] = {'size': c.size, 'base': c.base, 'members': mlay}
    L.append('')
    L.append('#endif')
    with open(out_h, 'w', encoding='latin-1') as f:
        f.write('\n'.join(L) + '\n')
    defs = {k: g.values[k] for k in g.values}
    with open(out_json, 'w') as f:
        json.dump({'classes': layout, 'defines': defs,
                   'str_defines': g.str_defines}, f, indent=0)

SCALAR = {'CDate': 'I64'}

def main():
    out_h, out_json = sys.argv[1], sys.argv[2]
    g = Gen()
    for path in sys.argv[3:]:
        with open(path, 'rb') as f:
            text = f.read().decode('latin-1')
        # binary data after a NUL is DolDoc attachments; headers have none
        text = text.split('\0', 1)[0]
        g.run(lex(dol_decode(text)))
    emit(g, out_h, out_json)
    print('hh2c: %d classes, %d numeric defines, asserts ok=%d failed=%d' %
          (len(g.order), len(g.values), g.assert_ok, g.assert_fail))
    if g.assert_fail:
        sys.exit(1)

if __name__ == '__main__':
    main()
