"""Random HolyC programs of another kind than gen.py's: functions with
parameters and results of all types, default and variable arguments,
pointers that move, classes in classes, unions, arrays of arrays, goto,
sub-switches, static variables, function pointers, strings."""
import random,re
INTS=['I8','U8','I16','U16','I32','U32','I64','U64']
SIZE={'I8':1,'U8':1,'I16':2,'U16':2,'I32':4,'U32':4,'I64':8,'U64':8,'F64':8}
SMALL=[0,1,2,3,4,5,7,8,9,10,12,16,31,32,64,100,127,128,200,255]
EDGE=[256,1000,32767,32768,65535,65536,0x7FFFFFFF,0x80000000,0xFFFFFFFF,0x100000000,0x123456789ABCDEF,0x7FFFFFFFFFFFFFFF]
class Gen:
  def __init__(s, seed, name='T', reg=None, flt=True, side=False, small=False):
    s.r=random.Random(seed); s.k=name; s.flt=flt
    s.q=random.Random(seed^0x5A5A)     # for cval(), so that the rest of a program does not depend on it
    s.reg=(s.r.random()<.5) if reg is None else reg
    s.out=[]; s.n=0; s.lab=0
    s.gi=[]; s.gf=[]          # global scalars: ints (name,type), floats
    s.arrs=[]                 # arrays of 8 ints: (name,type)
    s.funs=[]                 # (name, ret, [param types], [defaults or None])
    s.cls=[]                  # members of class 0: (name,type,dim)
    s.loc=[]; s.locf=[]; s.ptrs=[]; s.cps=[]
    s.depth=0
  # ---------------------------------------------------------------- constants
  def const(s):
    r=s.r; k=r.random()
    v=r.choice(SMALL) if k<.7 else r.choice(EDGE) if k<.9 else r.getrandbits(r.choice([8,16,31,40,62]))
    if r.random()<.2: return '(-%d)'%v
    if r.random()<.06: return "'%s'"%r.choice(['A','Bc','xyz','0'])
    return str(v)
  def fconst(s): return s.r.choice(['0.0','1.0','0.5','2.0','(-1.5)','3.0','2.5','10.0','(-4.0)','7.5','100.0','640.0'])
  # ---------------------------------------------------------------- lvalues
  def ilv(s):
    """an integer in memory or a register: (text,type)"""
    r=s.r
    c=[]
    if s.loc: c+=[lambda:r.choice(s.loc)]*4
    if s.gi: c+=[lambda:r.choice(s.gi)]*2
    if s.arrs: c+=[lambda:s.elem()]*2
    if s.ptrs: c+=[lambda:s.deref()]*2
    if s.cps: c+=[lambda:s.member()]*2
    big=[v for v in s.loc+s.gi if SIZE[v[1]]==8]
    if big: c+=[lambda:s.union(r.choice(big))]
    return r.choice(c)()
  def union(s,v):
    r=s.r; t=r.choice(['U8','I8','U16','I16','U32','I32'])
    n=8//SIZE[t]
    return ('%s.%s[%s]'%(v[0],t.lower(),r.randrange(n) if r.random()<.6 else '%s&%d'%(s.ix(),n-1)),t)
  def ix(s):
    """something to calculate an index from, without side effects"""
    r=s.r
    v=r.choice([x for x in s.loc+s.gi] or [('3','I64')])[0]
    return v if r.random()<.6 else '(%s%s%s)'%(v,r.choice(['+','-','^','*']),r.choice([str(r.randrange(1,9)),r.choice([x for x in s.loc+s.gi] or [('3','I64')])[0]]))
  def elem(s):
    r=s.r; n,t,d=r.choice(s.arrs)
    if d==2: return ('%s[%s][%s]'%(n,r.choice(['0','1','%s&1'%s.ix()]),r.choice([str(r.randrange(4)),'%s&3'%s.ix()])),t)
    return ('%s[%s]'%(n,r.randrange(8) if r.random()<.5 else '%s&7'%s.ix()),t)
  def deref(s):
    r=s.r; n,t=r.choice(s.ptrs); k=r.random()          # it has 4 more after it
    if k<.3: return ('*%s'%n,t)
    if k<.6: return ('%s[%d]'%(n,r.randrange(4)),t)
    if k<.8: return ('%s[%s&3]'%(n,s.ix()),t)
    return ('*(%s+%d)'%(n,r.randrange(1,4)),t)
  def cbase(s):
    """something of the class: text before the member's name"""
    r=s.r; k=r.random(); q=r.choice(s.cps); g=s.k+'_o'
    if k<.35: return q+'->'
    if k<.5: return '%s[%d].'%(g,r.randrange(3))
    if k<.65: return '%s[%s&1].'%(g,s.ix())
    if k<.8: return '%s->in.'%q
    if k<.9: return '%s->nx->'%q
    return '(&%s[%d])->'%(g,r.randrange(3))
  def member(s,flt=False):
    r=s.r; b=s.cbase()
    if flt: return b+'f'
    m,t,d=r.choice(s.cls)
    if '->in.' in b and m in('e','z'): m,t,d=s.cls[0]
    return (b+m+('[%s]'%(r.randrange(d) if r.random()<.6 else '%s&%d'%(s.ix(),d-1)) if d else ''),t)
  def cval(s):
    """a class or union as a value: its first 8 bytes, or as many as its base type has"""
    q=s.q; o=s.k+'_o'; v=s.loc+s.gi; i=str(q.randrange(3)) if q.random()<.6 or not v else '%s&1'%q.choice(v)[0]
    c=['%s[%s]'%(o,i),'%s[%s].in'%(o,i),'(&%s[1])[%s]'%(o,q.choice(['0','1','-1'])),'%s_u[%s]'%(s.k,i)]
    for p in s.cps: c+=['(*%s)'%p,'%s[0]'%p,'%s->in'%p,'(*%s->nx)'%p]
    return q.choice(c)
  def flv(s):
    r=s.r; c=[lambda:r.choice(s.locf+s.gf)]*4 if s.locf+s.gf else []
    if s.cps: c+=[lambda:s.member(True)]
    c+=[lambda:'%s_fa[%s]'%(s.k,r.choice([str(r.randrange(4)),'%s&3'%s.ix()]))]
    return r.choice(c)()
  # ---------------------------------------------------------------- expressions
  def par(s,e): return e if e.replace('_','').isalnum() or (e[0]=='(' and e[-1]==')' and '(' not in e[1:-1]) else '(%s)'%e
  def iexp(s,d):
    r=s.r
    if d<=0 or r.random()<.15:
      e=s.const() if r.random()<.35 else s.ilv()[0]
      return e if s.q.random()<.9 else s.cval()
    k=r.random()
    if k<.38: return '%s%s%s'%(s.par(s.iexp(d-1)),r.choice(['+','-','*','&','|','^','+','-']),s.par(s.iexp(d-1)))
    if k<.45: return '%s%s%s'%(s.par(s.iexp(d-1)),r.choice(['/','%']),r.choice(['3','7','10','16','(%s&15+1)'%s.par(s.iexp(0))]))
    if k<.53: return '%s%s%s'%(s.par(s.iexp(d-1)),r.choice(['<<','>>']),r.choice([str(r.randrange(1,40)),'(%s&31)'%s.par(s.iexp(0))]))
    if k<.60: return '(%s%s%s)'%(s.par(s.iexp(d-1)),r.choice(['<','>','<=','>=','==','!=']),s.par(s.iexp(d-1)))
    if k<.64:
      a=s.par(s.iexp(d-1)); o=r.choice(['&&','||','^^']); f=s.funs     # the original calculates both sides, with their calls
      if o!='^^': s.funs=[]
      b=s.par(s.iexp(d-1)); s.funs=f
      return '(%s%s%s)'%(a,o,b)
    if k<.69:
      e=s.par(s.iexp(d-1))
      return '%s%s'%(r.choice(['-','~','!']) if not ('.' in e and re.search('[<>=]',e)) else '-',e)
    if k<.74: return '%s(%s)'%(s.par(s.iexp(d-1)+'+0*'+s.ilv()[0]),r.choice(INTS)) if r.random()<.5 else '(%s*3)(%s)'%(s.ilv()[0],r.choice(INTS))
    if k<.84 and s.funs: return s.call(d,True)
    if k<.88: return r.choice(['MinI64(%s,%s)','MaxI64(%s,%s)','MinU64(%s,%s)'])%(s.iexp(d-1),s.iexp(d-1))
    if k<.91 and s.arrs:
      n,t,dd=r.choice(s.arrs)
      if dd==1: return '(&%s[%s&7]-%s)'%(n,s.ix(),n if r.random()<.5 else '&%s[%d]'%(n,r.randrange(8)))
    if k<.94 and s.flt: return r.choice(['ToI64(%s)','(%s>1.0)','(%s<%s)'.replace('%s<%s','%s<0.5'),'(%s==0.0)'])%s.fexp(d-1)
    if k<.96: return r.choice(['sizeof(%s_C)'%s.k,'offset(%s_C.%s)'%(s.k,r.choice(s.cls)[0]),'sizeof(%s_o)'%s.k,'sizeof(I32)'])
    return s.par(s.iexp(d-1))
  def fexp(s,d):
    r=s.r
    if d<=0 or r.random()<.25: return s.flv() if r.random()<.65 else s.fconst()
    k=r.random()
    if k<.45: return '(%s%s%s)'%(s.fexp(d-1),r.choice('+-'),s.fexp(d-1))
    if k<.55: return '(%s*%s)'%(s.fexp(d-1),r.choice(['0.5','2.0','4','(-1.0)']))      # (x87 has more bits)
    if k<.65: return '(%s/%s)'%(s.fexp(d-1),r.choice(['2','4.0','0.5','8']))
    if k<.75: return '(%s%s%s)'%(s.fexp(d-1),r.choice('+-'),'(%s&63)'%s.par(s.iexp(0)))
    if k<.82: return '(-%s)'%s.fexp(d-1)
    if k<.90: return 'ToF64(%s&1023)'%s.par(s.iexp(d-1))
    f=[x for x in s.funs if x[1]=='F64']
    if f: return s.call1(r.choice(f),d)
    return s.fexp(d-1)
  def arg(s,t,d):
    if t=='F64': return s.fexp(d-1) if s.r.random()<.8 else '%s&255'%s.par(s.iexp(d-1))
    return s.iexp(d-1)
  def call1(s,f,d):
    r=s.r; n,ret,ps,df=f
    if ps=='...':
      a=[s.iexp(d-1) for i in range(r.randrange(0,5))]
      return '%s(%s)'%(n,','.join([s.iexp(d-1)]+a))
    a=[s.arg(t,d) for t in ps]
    # left out ones: those with a default
    if any(x is not None for x in df):
      a=[('' if df[i] is not None and r.random()<.4 else x) for i,x in enumerate(a)]
      while a and a[-1]=='': a.pop()
    if not a and r.random()<.5 and all(x is not None for x in df): return n
    return '%s(%s)'%(n,','.join(a))
  def call(s,d,integer):
    c=[f for f in s.funs if (f[1]!='F64')==integer]
    if not c: return s.iexp(d-1)
    f=s.r.choice(c)
    if f[2]!='...' and s.r.random()<.15 and s.fps.get(f[0]):
      a=[s.arg(t,d) for t in f[2]]
      return '(*%s)(%s)'%(s.fps[f[0]],','.join(a))
    return s.call1(f,d)
  # ---------------------------------------------------------------- statements
  def assign(s,ind):
    r=s.r; k=r.random(); L=s.out
    if k<.55:
      v,t=s.ilv(); o=r.choice(['=','=','=','+=','-=','*=','^='])
      e=s.iexp(2)
      if o=='^=': e='(%s&%d)'%(s.par(e),r.choice([1,7,0x55]))
      L.append('%s%s%s%s;'%(ind,v,o,e))
    elif k<.65:
      v,t=s.ilv(); L.append('%s%s%s%s;'%(ind,v,r.choice(['/=','%=']),r.choice(['3','7','10','(%s&7+1)'%s.par(s.iexp(1))])))
    elif k<.72:
      v,t=s.ilv(); L.append('%s%s%s%s;'%(ind,v,r.choice(['<<=','>>=']),r.randrange(0,20)))
    elif k<.82:
      v,t=s.ilv()
      if v[0]=='*': v='(%s)'%v                     # *p++ would move p out of its array
      L.append('%s%s;'%(ind,r.choice(['%s++','++%s','%s--','--%s'])%v))
    elif k<.92 and s.flt: L.append('%s%s%s%s;'%(ind,s.flv(),r.choice(['=','=','+=','-=','*=0.5+0*' if False else '=']),s.fexp(2)))
    elif s.flt:
      v,t=s.ilv(); L.append('%s%s=%s;'%(ind,v,s.fexp(2)))
    else: L.append('%sr=r*31+%s;'%(ind,s.iexp(2)))
  def lab_new(s): s.lab+=1; return 'l%d'%s.lab
  def snip(s,ind):
    """some lines as programs have them"""
    r=s.r; L=s.out; k=r.randrange(12); i='i%d'%s.depth; A=[a for a in s.arrs if a[2]==1]
    n,t,_=r.choice(A); n2,t2,_=r.choice(A)
    w='w%s'%t.lower(); w2='u%s'%t2.lower()
    s.walk|={(w,t),(w2,t2)}
    if k==0:
      L.append('%s%s=%s; for (%s=0;%s<%d;%s++) r=r*%d+*%s++;'%(ind,w,n,i,i,r.randrange(1,9),i,r.choice([3,31]),w))
    elif k==1:
      L.append('%s%s=&%s[8]; while (%s>%s) r=r*3+*--%s;'%(ind,w,n,w,n,w))
    elif k==2:
      L.append('%s%s=%s; %s=%s; %s=%d; while (%s--) *%s++=*%s++;'%(ind,w,n,w2,n2,i,r.randrange(1,9),i,w2,w) if n!=n2 else '%sr++;'%ind)
    elif k==3:
      L.append('%s%s=&%s[%d]; %s; r+=%s[%d]; r+=%s-%s;'%(ind,w,n,r.randrange(2,5),r.choice(['%s++','%s--','++%s','--%s','%s+=2','%s-=1'])%w,w,r.randrange(0,2),w,n))
    elif k==4:
      l=s.lab_new(); L.append('%s%s=0;'%(ind,i)); L.append('%s:'%l); L.append('%sr=r*5+%s;'%(ind,s.iexp(1))); L.append('%sif (++%s<%d) goto %s;'%(ind,i,r.randrange(1,5),l))
    elif k==5:
      L.append('%sst="%s"; while (*st) r=r*7+*st++;'%(ind,r.choice(['Hello','a b','TempleOS'])))
    elif k==6:
      L.append('%sfor (%s=0;%s<6;%s++)'%(ind,i,i,i)); L.append('%s  switch (%s) {'%(ind,i))
      L.append('%s    case 0: r+=1; break;'%ind); L.append('%s    start:'%ind); L.append('%s      r=r*3+1;'%ind)
      L.append('%s      case 1: r+=%s; break;'%(ind,s.iexp(1))); L.append('%s      case %d: r^=5; break;'%(ind,r.choice([2,3])))
      L.append('%s    end:'%ind); L.append('%s      r=r*7+2;'%ind); L.append('%s      break;'%ind)
      if r.random()<.5: L.append('%s    default: r-=%s;'%(ind,s.iexp(1)))
      L.append('%s  }'%ind)
    elif k==7:
      L.append('%sfor (%s=0,x=%d;%s<x;%s++,x--) r=r*3+%s*x;'%(ind,i,r.randrange(3,12),i,i,i))
    elif k==8 and s.cps:
      q=r.choice(s.cps); L.append('%sfor (%s=0;%s<4;%s++) {r=r*5+%s->%s; %s=%s->nx;}'%(ind,i,i,i,q,s.cls[0][0]+('[1]' if s.cls[0][2] else ''),q,q))
    elif k==9:
      L.append('%sr=r*3+%s<=%s<%s;'%(ind,s.r.randrange(4),'(%s&7)'%s.ix(),s.r.randrange(3,9)))
    elif k==10:
      v=r.choice([x for x in s.loc+s.gi if SIZE[x[1]]==8] or [None])
      if v and v[0] not in s.regs: L.append('%sr=r*3+%s(&%s,%s&63);'%(ind,r.choice(['Bts','Btr','Btc','Bt','LBts','LBtr']),v[0],s.ix()))
      else: L.append('%sr=-r;'%ind)
    else:
      L.append('%sR(%d,%s); R(%d,r);'%(ind,2000+len(L),s.iexp(2),3000+len(L)))
  def cond(s):
    while True:
      e=s.cond_()
      if any(c.isalpha() for c in re.sub(r"0x|'[^']*'|sizeof\(\w+\)|offset\([\w.]+\)",'',e)): return e     # (the original's BT of a constant)
  def cond_(s): return s.iexp(2) if s.r.random()<.8 or not s.flt else '%s%s%s'%(s.fexp(1),s.r.choice(['<','>','<=','>=','==','!=']),s.fexp(1))
  def stmt(s,d,ind='  '):
    r=s.r; k=r.random(); L=s.out
    if k<.45 or d<=0: s.assign(ind)
    elif k<.65: s.snip(ind)
    elif k<.78:
      L.append('%sif (%s) {'%(ind,s.cond())); s.block(d-1,ind+'  ')
      if r.random()<.5: L.append('%s} else {'%ind); s.block(d-1,ind+'  ')
      L.append(ind+'}')
    elif k<.93 and s.depth<2:
      i='i%d'%s.depth; s.depth+=1; m=r.random()
      if m<.6: L.append('%sfor (%s=0;%s<%d;%s++) {'%(ind,i,i,r.randrange(1,5),i))
      else: L.append('%s%s=%d; while (%s--) {'%(ind,i,r.randrange(1,5),i))
      s.block(d-1,ind+'  ')
      if r.random()<.3: L.append('%s  if (%s) break;'%(ind,s.iexp(2)))
      L.append(ind+'}'); s.depth-=1
    else: L.append('%sr=r*31+%s;'%(ind,s.iexp(3)))
  def block(s,d,ind):
    for i in range(s.r.randrange(1,4)): s.stmt(d,ind)
  # ---------------------------------------------------------------- functions
  def locals_(s,n):
    r=s.r; L=s.out
    nr=lambda t: '' if s.reg and SIZE[t]==8 else 'noreg '
    for i in range(r.randrange(1,4)):
      t=r.choice(INTS); L.append('  %s %sv%d=%s;'%(t,nr(t),i,s.const().strip('()'))); s.loc.append(('v%d'%i,t))
      if not nr(t): s.regs.add('v%d'%i)
    L.append('  I64 %si0=0,%si1=0,%si2=0,%sr=%d,%sx=0;'%((nr('I64'),)*3+(nr('I64'),r.randrange(9),nr('I64'))))
    L.append('  U8 %s*st;'%nr('I64'))
    if s.flt: L.append('  F64 f0=%s,f1=%s;'%(s.fconst().strip('()'),s.fconst().strip('()'))); s.locf=['f0','f1']
    if r.random()<.5:
      t=r.choice(INTS); L.append('  %s y[8];'%t); s.init.append(('y',t)); s.arrs=s.arrs+[('y',t,1)]
    s.at=len(L)                      # pointers that snippets need come here
    for i in range(r.randrange(1,3)):
      a=r.choice([a for a in s.arrs if a[2]==1]); L.append('  %s %s*p%d=&%s[%d];'%(a[1],nr('I64'),i,a[0],r.randrange(5))); s.ptrs.append(('p%d'%i,a[1]))
    if r.random()<.7: L.append('  %s_C %s*q=&%s_o[%d];'%(s.k,nr('I64'),s.k,r.randrange(3))); s.cps=['q']
    for a,t in s.init: L.append('  for (i0=0;i0<8;i0++) %s[i0]=i0*%d-%d;'%(a,r.choice([3,37,1001,70000]),r.randrange(20)))
  def fun(s,i,last=False):
    r=s.r; L=s.out; name='%s_%s'%(s.k,'F' if last else 'H%d'%i)
    keep=(s.arrs,)
    s.loc=[]; s.locf=[]; s.ptrs=[]; s.cps=[]; s.regs=set(); s.walk=set(); s.init=[]; s.fps={}
    if not last and r.random()<.15:
      L.append('I64 %s(I64 n,...)'%name); L.append('{'); L.append('  I64 i,s=n;'); L.append('  for (i=0;i<argc;i++) s=s*%d+argv[i];'%r.choice([3,7,31])); L.append('  return s+argc;'); L.append('}')
      s.funs.append((name,'I64','...',[])); return
    ret='I64' if last else r.choice(INTS+['F64']*2 if s.flt else INTS)
    ps=[]; df=[]
    for j in range(r.randrange(0,5)):
      t=r.choice(INTS+(['F64']*2 if s.flt else [])); ps.append(t)
      df.append(None if last or r.random()<.75 else (s.fconst() if t=='F64' else str(r.choice(SMALL))).strip('()'))
    # (one without a default can't follow left out ones at the end: fine in HolyC)
    a=[]
    for j,t in enumerate(ps):
      nr='' if s.reg and t in('I64','U64') else 'noreg '
      a.append('%s %sa%d%s'%(t,nr,j,'' if df[j] is None else '='+df[j]))
      if not nr: s.regs.add('a%d'%j)
    L.append('%s %s(%s)'%(ret,name,','.join(a))); L.append('{')
    for j,t in enumerate(ps):
      if t=='F64': s.locf=s.locf+['a%d'%j]
      else: s.loc.append(('a%d'%j,t))
    lf=s.locf; s.locals_(i); s.locf=lf+[f for f in s.locf if f not in lf] if s.flt else []
    if r.random()<.3: L.append('  static %s sv=%d;'%(r.choice(['I64','U8','I32']),r.randrange(50))); L.append('  sv+=3; r+=sv;')
    if last:
      for f in s.fptr:
        h=f.replace('_p','_'); L.append('  %s=&%s;'%(f,h)); s.fps[h]=f
    for j in range(r.randrange(1,3) if not last else r.randrange(5,11)): s.stmt(1 if not last else 2)
    if last:
      for v,t in s.loc: L.append('  R(100,%s);'%v)
      if s.flt:
        for f in s.locf: L.append('  RF(%s);'%f)
      for n,t,d in s.arrs:
        if d==1: L.append('  for (i0=0;i0<8;i0++) R(101,%s[i0]);'%n)
        else: L.append('  for (i0=0;i0<8;i0++) R(102,%s[i0>>2][i0&3]);'%n)
      for v,t in s.gi: L.append('  R(103,%s);'%v)
      L.append('  for (i0=0;i0<3;i0++) {');
      for m,t,d in s.cls: L.append('    R(104,%s_o[i0].%s%s);'%(s.k,m,'[1]' if d else ''))
      if s.flt: L.append('    RF(%s_o[i0].f);'%s.k)
      L.append('  }')
      L.append('  return r;')
    elif ret=='F64': L.append('  return %s;'%s.fexp(1))
    else: L.append('  return %s;'%(s.iexp(1)+'+r'))
    L.append('}')
    s.out[s.at:s.at]=['  %s %s*%s;'%(t,'' if s.reg else 'noreg ',w) for w,t in sorted(s.walk)]
    s.arrs=[a for a in s.arrs if a[0]!='y']
    if not last: s.funs.append((name,ret,ps,df))
  def make(s):
    r=s.r; L=s.out; k=s.k
    for i in range(r.randrange(1,4)): t=r.choice(INTS); L.append('%s %s_g%d=%s;'%(t,k,i,s.const().strip('()'))); s.gi.append(('%s_g%d'%(k,i),t))
    if s.flt: L.append('F64 %s_f0=1.5,%s_f1=-2.0,%s_fa[4]={1.0,-0.5,2.5,100.0};'%(k,k,k)); s.gf=[k+'_f0',k+'_f1']
    for i in range(r.randrange(1,3)): t=r.choice(INTS); L.append('%s %s_a%d[8]={%s};'%(t,k,i,','.join(s.const().strip('()') for j in range(8)))); s.arrs.append(('%s_a%d'%(k,i),t,1))
    if r.random()<.6: t=r.choice(INTS); L.append('%s %s_b[2][4]={{%s},{%s}};'%(t,k,*(','.join(s.const().strip('()') for j in range(4)) for i in range(2)))); s.arrs.append((k+'_b',t,2))
    ms=[]
    for i in range(r.randrange(2,5)): ms.append(('m%d'%i,r.choice(INTS),r.choice([0,0,2,4])))
    L.append('class %s_B {%s F64 f;};'%(k,' '.join('%s %s%s;'%(t,m,'[%d]'%d if d else '') for m,t,d in ms)))
    e=('e',r.choice(INTS),0)
    L.append('class %s_C:%s_B {%s e; %s_B in; %s_C *nx;};'%(k,k,e[1],k,k))
    s.cls=ms+[e]
    L.append('%s_C %s_o[3];'%(k,k))
    L.append('%sunion %s_U {U8 a[%d];}; %s_U %s_u[10];'%(s.q.choice(['']+[t+' ' for t in INTS]),k,s.q.choice([1,2,3,4,6,8,9]),k,k))
    L.append('U0 %s_I()'%k); L.append('{'); L.append('  I64 i,j; U8 *p=%s_u;'%k); L.append('  for (i=0;i<sizeof(%s_u);i++) p[i]=i*37+11;'%k); L.append('  for (i=0;i<3;i++) {'); L.append('    MemSet(&%s_o[i],0,sizeof(%s_C));'%(k,k))
    for m,t,d in ms:
      if d: L.append('    for (j=0;j<%d;j++) {%s_o[i].%s[j]=i*%d-j; %s_o[i].in.%s[j]=j*%d+i;}'%(d,k,m,r.randrange(1,99),k,m,r.randrange(1,99)))
      else: L.append('    %s_o[i].%s=i*%d-2; %s_o[i].in.%s=i+%d;'%(k,m,r.randrange(1,999),k,m,r.randrange(1,99)))
    L.append('    %s_o[i].e=i-1; %s_o[i].f=i*0.5; %s_o[i].in.f=i*1.5; %s_o[i].nx=&%s_o[(i+1)%%3];'%(k,k,k,k,k)); L.append('  }'); L.append('}'); L.append('%s_I;'%k)
    for i in range(r.randrange(1,4)): s.fun(i)
    s.fptr=[]
    for f in s.funs:
      if f[2]!='...' and all(x is None for x in f[3]) and r.random()<.5:
        n=f[0].replace('_','_p'); L.append('%s (*%s)(%s);'%(f[1],n,','.join('%s b%d'%(t,j) for j,t in enumerate(f[2])))); s.fptr.append(n)
    s.fun(9,True)
    f=s.k+'_F'
    # the parameters of the last one are what fun() wrote
    head=[l for l in L if l.startswith('I64 %s('%f)][0]
    n=0 if head.endswith('()') else head.count(',')+1
    L.append('RT("%s");'%k)
    L.append('R(0,%s(%s));'%(f,','.join(str(r.randrange(0,300)) for i in range(n))))
    return '\n'.join(L)+'\n"\\n";\n'
from gen import PRE
