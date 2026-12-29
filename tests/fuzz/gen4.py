"""Random HolyC programs that are all about where they go: branches, loops,
goto, break, return, switch with start: and end:, conditions that are known,
statements that nothing gets to, exceptions.  Each statement leaves a mark in
r, so another way through a function gives another result.  n counts, and
ends what would go on for ever."""
import random

KNOWN = ['FALSE', 'TRUE', '0', '1', '!TRUE', '!FALSE', '0.0', '1.5', '7', '2-2', '!0.0', '(FALSE)', "'a'", 'FALSE&&TRUE', 'TRUE||FALSE',
         'FALSE(I8)', '3>2', '3<2', '!!5', 'NULL']


class Gen:
    def __init__(s, seed, name='T'):
        s.r = random.Random(seed)
        s.k = name
        s.out = []
        s.nl = 0
        s.funs = []

    def mark(s):
        r = s.r
        t = r.choice(['r=r*3+%d;', 'r+=%d;', 'r^=%d;', 'r=(r<<1)+%d;', 'x+=%d;', 'y=x+%d;', 'g[%d]++;', 'r+=g[%d];'])
        return t % (r.choice([3, 5, 6, 7]) if '^' in t else r.randrange(8))     # (TempleOS's x^=4 cuts x to 32 bits)

    def val(s):
        return s.r.choice(['x', 'y', 'n', 'r', 'a', 'x&3', 'n&7', 'r&15', 'y+x', 'g[1]', 'g[x&7]', '5', '2'])

    def cond(s, deep=0):
        r = s.r
        k = r.random()
        if k < .3:
            return r.choice(KNOWN)
        if k < .5 and deep < 3:
            return '(%s)%s(%s)' % (s.cond(deep + 1), r.choice(['&&', '||']), s.cond(deep + 1))
        if k < .58 and deep < 3:
            return '!(%s)' % s.cond(deep + 1)
        if k < .7:
            return '%s&%d' % (r.choice(['x', 'y', 'n', 'r', 'a']), r.choice([1, 2, 4, 3, 8]))
        if k < .76:
            return '0<=%s<%d' % (r.choice(['x', 'y', 'r&15']), r.randrange(9))
        if k < .8:
            return 'f%s%d.5' % (r.choice(['<', '>', '<=', '>=']), r.randrange(4))
        return '%s%s%s' % (s.val(), r.choice(['==', '!=', '<', '>', '<=', '>=']), s.val())

    def fuel(s):
        """What ends a loop that a goto, or its condition, would keep going.
        (A goto must not leave a try: only return does that properly.)"""
        return 'if (++n>60) return r;' if s.trying else s.r.choice(['if (++n>60) return r;', 'if (n++>50) goto out;'])

    def leave(s, loop):
        r = s.r
        c = ['return r+%d;' % r.randrange(9)]
        if not s.trying:
            c.append('goto %s;' % r.choice(s.labels))
        if loop:
            c += ['break;'] * 3
        return r.choice(c)

    def block(s, ind, deep, loop, count=None):
        for _ in range(count or s.r.randrange(0, 4)):
            s.stmt(ind, deep, loop)

    def body(s, ind, deep, loop, fuel=False):
        """{...}, or one statement"""
        L = s.out
        if not fuel and s.r.random() < .3:
            L.append(ind + '  ' + s.r.choice([s.mark(), ';', s.leave(loop), s.mark()]))
            return
        L[-1] += ' {'
        if fuel:
            L.append(ind + '  ' + s.fuel())
        s.block(ind + '  ', deep + 1, loop)
        L.append(ind + '}')

    def place(s, ind):
        """a label, that a goto may go to"""
        if s.todo and s.r.random() < .4:
            s.out.append('%s%s: %s' % (ind, s.todo.pop(), s.fuel()))

    def stmt(s, ind, deep, loop):
        r, L = s.r, s.out
        k = r.random()
        s.place(ind)
        if deep > 4 or k < .3:
            L.append(ind + s.mark())
        elif k < .5:
            L.append('%sif (%s)' % (ind, s.cond()))
            s.body(ind, deep, loop)
            if r.random() < .5:
                L.append(ind + 'else')
                s.body(ind, deep, loop)
        elif k < .6:
            L.append('%swhile (%s)' % (ind, s.cond()))
            s.body(ind, deep, True, True)
        elif k < .67:
            L.append(ind + 'do')
            s.body(ind, deep, True, True)
            L[-1] += ' while (%s);' % s.cond()
        elif k < .75:
            v = r.choice(['x', 'y'])
            L.append('%sfor (%s=%d;%s;%s)' % (ind, v, r.randrange(4), r.choice([s.cond(), '%s<%d' % (v, r.randrange(6))]),
                                              r.choice([v + '++', '%s+=2,r++' % v, v + '--', '++%s,n++' % v])))
            s.body(ind, deep, True, True)
        elif k < .85:
            s.switch(ind, deep)
        elif k < .88 and s.trying:
            L.append(ind + 'try')
            s.body(ind, deep, False)
            L.append(ind + 'catch')
            L[-1] += ' {'
            L.append(ind + '  TCaught; ' + s.mark())
            L.append(ind + '}')
        elif k < .9 and s.trying:
            L.append("%sif (%s) throw('x%d');" % (ind, s.cond(), r.randrange(9)))
        elif k < .95:
            L.append(ind + s.leave(loop))
            if r.random() < .5:
                L.append(ind + s.mark())
        else:
            L.append('%sr=r*5+%s;' % (ind, r.choice(s.funs + ['x']) if not s.funs else '%s(x&3,y&1)' % r.choice(s.funs)))

    def switch(s, ind, deep):
        r, L = s.r, s.out
        bound = r.random() < .8
        L.append('%sswitch %s {' % (ind, r.choice(['(%s)', '(%s&7)', '(%s+1)']) % s.val() if bound else '[%s&7]' % r.choice(['x', 'y', 'n', 'r'])))
        vals = list(range(8))
        if bound:
            vals = r.sample(range(-3, 12), r.randrange(1, 9))
        r.shuffle(vals)
        dft = r.randrange(len(vals) * 2)
        sub = 0
        if r.random() < .2:
            L.append('%s  %s' % (ind, s.mark()))
        for i, v in enumerate(vals):
            if i == dft:
                L.append('%s  default:' % ind)
                s.case(ind, deep)
            if not sub and r.random() < .15:
                L.append('%s  start:' % ind)
                if r.random() < .8:
                    L.append('%s    %s' % (ind, s.mark()))
                sub = 1
            L.append('%s  case %d:' % (ind, v))
            s.case(ind, deep)
            if sub and r.random() < .4:
                L.append('%s  end:' % ind)
                if r.random() < .8:
                    L.append('%s    %s' % (ind, s.mark()))
                if r.random() < .5:
                    L.append(ind + '    break;')
                sub = 0
        if sub:
            L.append('%s  end:' % ind)
        L.append(ind + '}')

    def case(s, ind, deep):
        s.block(ind + '    ', deep + 1, True, s.r.randrange(3) or None)
        if s.r.random() < .7:
            s.out.append(ind + '    break;')

    def fun(s, i):
        r, L = s.r, s.out
        s.trying = r.random() < .2                  # (variables in registers are not put back for a catch in TempleOS)
        reg = 'noreg ' if s.trying else r.choice(['', '', 'reg '])
        name = '%s_%d' % (s.k, i)
        s.labels = ['l%d' % j for j in range(r.randrange(3))] + ['out']
        s.todo = s.labels[:-1]
        L += ['I64 %s(I64 %sa,I64 %sb)' % (name, reg, reg), '{', '  I64 %sr=a+1,%sx=b,%sy=2,%sn=0;' % (reg, reg, reg, reg), '  F64 noreg f=a+0.5;']
        s.block('  ', 0, False, r.randrange(2, 8))
        for l in s.todo:
            L.append('  %s: %s' % (l, s.mark()))
        L += ['  if (n<0) goto %s;' % l for l in s.labels]       # so that there is no warning that one isn't used
        L += ['out:', '  return r+x+y;', '}']
        s.funs.append(name)

    def make(s):
        r, L = s.r, s.out
        L.append('I64 %s_g[8]={0,0,0,0,0,0,0,0};' % s.k)
        for i in range(r.randrange(1, 4)):
            s.fun(i)
        L.append('RT("%s");' % s.k)
        for f in s.funs:
            for a in range(4):
                L.append('R(%d,%s(%d,%d));' % (a, f, a, r.randrange(-1, 5)))
        L.append('{I64 r=1,x=2,y=3,n=0,a=1,f=0; %s if (%s) %s else %s R(9,r+x+y);}' % (
            r.choice(['', 'while (%s) {if (n++>5) break; %s}' % (s.cond(), s.mark())]), s.cond(), s.mark(), s.mark()))
        L.append('{I64 i; for (i=0;i<8;i++) R(i,%s_g[i]);}' % s.k)
        return '\n'.join(L).replace('g[', s.k + '_g[').replace(s.k + '_' + s.k + '_g[', s.k + '_g[') + '\n"\\n";\n'


from gen import PRE  # noqa: E402,F401
