"""Random HolyC programs that are all about F64s in variables: arguments, local
variables, assignments in expressions, op=, ++, comparisons and chains of
them, calls in between, classes, arrays, and variables whose address is used.

Every value is a small number of halves, eighths ... : there is nothing to be
rounded, so that the x87 with its 80 bits and SSE2 must agree in every bit.

Not in here, as TempleOS gets them wrong: the values of x++ and x--, integers
and constants in a chain, r*3+(x<y<z<w), r=x=y with an integer r, x=y+=i with an
integer i, and what && and || change on the right where a value is wanted (it
always calculates both sides)."""
import random

CONST = ['0.0', '1.0', '2.0', '0.5', '1.5', '(-1.0)', '(-0.5)', '3.0', '(-2.5)', '4.0', '7.5']


class Gen:
    def __init__(s, seed, name='T'):
        s.r = random.Random(seed)
        s.k = name
        s.out = []
        s.funs = []                 # (name, number of F64 arguments)
        s.pure = False              # nothing may be changed now

    def f(s, deep=0):
        """an F64: at most three operations deep, so that 53 bits are enough"""
        r = s.r
        k = r.random()
        if deep > 2 or k < .3:
            return r.choice(s.fs)
        if k < .4:
            return r.choice(CONST)
        if k < .45:
            return r.choice(['i', 'n', '(i&7)', '3', '(n+1)', s.k + '_f[%d]' % r.randrange(4), s.k + '_o.f', s.k + '_o.g', 'a[i&3]', '(-i)'])
        if k < .5:
            return '(-%s)' % r.choice(s.fs)
        if k < .55:
            return '%s(%s)' % (r.choice(['Abs', 'Sqr', 'ToF64', 'ToI64']), s.f(deep + 1))
        if s.pure and k < .66:
            return r.choice(s.fs)
        if k < .6 and deep < 2:
            return s.assign()
        if k < .63:
            v = r.choice(s.lv)
            return r.choice(['(++%s)', '(--%s)']) % v
        if k < .66 and s.funs and deep < 2:
            return s.call()
        return '(%s%s%s)' % (s.f(deep + 1), r.choice(['+', '-', '*', '+', '-']), s.f(deep + 1))

    def assign(s):
        r = s.r
        w = r.choice(s.fs)
        if r.random() < .6:
            w = '%s%s%s' % (w, r.choice('+-*'), s.f(2))
        return '(%s%s%s)' % (r.choice(s.lv), r.choice(['=', '=', '+=', '-=']), w)

    def call(s):
        n, c = s.r.choice(s.funs)
        return '%s(%s)' % (n, ','.join(s.r.choice(s.fs + CONST[:4] + ['i']) for _ in range(c)))

    def cond(s, deep=0):
        r = s.r
        k = r.random()
        if k < .15:
            return '%s%s' % (r.choice(['!', '!!'] if s.pure else ['', '!', '!!']), r.choice(s.fs))
        if k < .3 and deep < 2:
            o, pure = r.choice(['&&', '||', '^^']), s.pure
            s.pure |= o == '^^'                             # its sides are values
            a, b = s.cond(deep + 1), s.cond(deep + 1)
            s.pure = pure
            return '(%s)%s(%s)' % (a, o, b)
        if k < .45:
            o = r.choice([['<', '<='], ['>', '>=']])
            c = [r.choice(s.fs) for _ in range(3 if s.pure else r.randrange(3, 5))]
            if r.random() < .3 and not s.pure:
                c[r.randrange(len(c))] = s.assign()
            return ''.join(x + (r.choice(o) if j < len(c) - 1 else '') for j, x in enumerate(c))
        return '%s%s%s' % (s.f(1), r.choice(['<', '>', '<=', '>=', '==', '!=']), s.f(1))

    def norm(s, v):
        return '%s=(ToI64(%s*2.0)&31)*0.5-%s;' % (v, v, s.r.choice(['4.0', '7.5', '2.0']))

    def stmt(s, ind, deep):
        r, L = s.r, s.out
        k = r.random()
        v = r.choice(s.lv)
        if k < .4 or deep > 3:
            L.append('%s%s%s%s;' % (ind, v, r.choice(['=', '=', '=', '+=', '-=', '*=']), s.f()))
            if r.random() < .3:
                s.pure = True
                L.append('%sr=r*3+(%s);' % (ind, s.cond()))
                s.pure = False
            if r.random() < .3:
                L.append('%s%s_f[%d]=%s;' % (ind, s.k, 7, v))
            for x in s.lv:                              # others may have been changed in the expression
                L.append(ind + s.norm(x))
        elif k < .48:
            L.append('%sr=r*5+ToI64(%s*8.0);' % (ind, r.choice(s.fs)))
        elif k < .53:
            L.append('%s%s%s;' % (ind, v, r.choice(['++', '--'])))
            L.append(ind + s.norm(v))
        elif k < .58:
            t = r.choice([s.k + '_f[%d]' % r.randrange(4), s.k + '_o.f', s.k + '_o.g', 'a[%d]' % r.randrange(4)])
            L.append('%s%s=%s;' % (ind, t, r.choice(s.fs)))
        elif k < .62:
            L.append('%s%s/=%s;' % (ind, v, r.choice(['2.0', '1.0', '(-2.0)'])))
            L.append(ind + s.norm(v))
        elif k < .65:
            L.append('%s%s%%=%s;' % (ind, v, r.choice(['4.0', '2.5', '1.0'])))
            L.append(ind + s.norm(v))
        elif k < .68 and s.ref:
            L.append('%s*p=*p+1.0; p[1]=*p-0.5;' % ind)
            for x in s.lv:
                L.append(ind + s.norm(x))
        elif k < .71:
            L.append('%sr=r*3+%s;' % (ind, r.choice(['%s(I64)' % v, 'ToI64(%s)' % v, 'ToBool(%s)' % v])))
        elif k < .73:
            L.append('%sif (r&3==1) return r+ToI64(%s);' % (ind, v))
        elif k < .87:
            L.append('%sif (%s) {' % (ind, s.cond()))
            s.block(ind + '  ', deep + 1)
            if r.random() < .5:
                L.append(ind + '} else {')
                s.block(ind + '  ', deep + 1)
            L.append(ind + '}')
        elif k < .95:
            L.append('%sfor (i=0;i<%d;i++) {' % (ind, r.randrange(1, 5)) if 'for' not in ind else ind + '{')
            L.append(ind + '  if (++n>40) break;')
            s.block(ind + '  ', deep + 1)
            L.append(ind + '}')
        else:
            L.append('%swhile (%s) {' % (ind, s.cond()))
            L.append(ind + '  if (++n>40) break;')
            s.block(ind + '  ', deep + 1)
            L.append(ind + '}')

    def block(s, ind, deep):
        for _ in range(s.r.randrange(1, 4)):
            s.stmt(ind, deep)

    def fun(s, i, deep):
        r, L = s.r, s.out
        name = '%s_%d' % (s.k, i)
        c = r.randrange(0, 4)
        loc = ['x', 'y', 'z', 'w', 'v', 'u', 't', 's', 'q', 'o'][:r.randrange(1, 11 if r.random() < .2 else 5)]
        args = ['b%d' % j for j in range(c)]
        s.fs = loc + args
        s.lv = [v for v in s.fs if v in loc or r.random() < .5]
        s.ref = r.random() < .25 and len(loc) > 1
        L += ['F64 %s(%s)' % (name, ','.join('F64 ' + a for a in args)), '{', '  F64 %s;' % ','.join(loc + ['a[4]']),
              '  I64 i=1,n=0,r=0;']
        for v in loc + ['a[%d]' % j for j in range(4)]:
            L.append('  %s=%s;' % (v, r.choice(CONST + args + (loc[:loc.index(v)] if v in loc else loc))))
        if s.ref:
            L.append('  F64 *p=&%s;' % loc[1])          # p[1] is the one before it
        s.block('  ', deep)
        s.block('  ', deep)
        L.append('  R(%d,r);' % i)
        for v in s.fs:
            L.append('  RF(%s);' % v)
        L += ['  return %s;' % r.choice(s.fs), '}']
        s.funs.append((name, c))

    def make(s):
        r, L, k = s.r, s.out, s.k
        L.append('F64 %s_f[8]={1.0,0.5,2.0,(-1.5),0.0,0.0,0.0,0.0};' % k)
        L.append('class %s_C {F64 f; I64 i; F64 g;};' % k)
        L.append('%s_C %s_o; %s_o.f=1.5; %s_o.g=(-3.0); %s_o.i=0;' % (k, k, k, k, k))
        L.append('RT("%s");' % k)
        for i in range(r.randrange(1, 4)):
            s.fun(i, 1)
        for n, c in s.funs:
            for _ in range(2):
                L.append('RF(%s(%s));' % (n, ','.join(r.choice(CONST) for _ in range(c))))
        L.append('RF(%s_o.f); RF(%s_o.g); {I64 i; for (i=0;i<8;i++) RF(%s_f[i]);}' % (k, k, k))
        return '\n'.join(L) + '\n"\\n";\n'


from gen import PRE  # noqa: E402,F401
