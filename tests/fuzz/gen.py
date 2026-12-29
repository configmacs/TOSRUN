"""Random HolyC programs, for both compilers.  gen(seed, opts) -> source of one test."""
import random,re
VAR=re.compile(r"\b(T\d+_[gsf]|[vapqyif]\d|q->)")
INTS=['I8','U8','I16','U16','I32','U32','I64','U64']
SIZE={'I8':1,'U8':1,'I16':2,'U16':2,'I32':4,'U32':4,'I64':8,'U64':8}
EDGE=[0,1,2,3,5,7,8,10,16,31,32,63,64,100,127,128,200,255,256,1000,32767,32768,65535,65536,0x7FFFFFFF,0x80000000,0xFFFFFFFF,0x100000000,0x123456789ABCDEF,0x7FFFFFFFFFFFFFFF]
class Gen:
  def __init__(s, seed, side=False, small=False, flt=True, reg=False, name='T', calls=True):
    s.r=random.Random(seed); s.side=side; s.small=small; s.flt=flt; s.reg=reg; s.name=name; s.calls=calls
    s.n=0; s.out=[]; s.vars=[]; s.ptrs=[]; s.loop=0; s.lab=0; s.assignable=[]
  def const(s):
    r=s.r
    k=r.random()
    if k<.45: v=r.choice([0,1,2,3,4,5,7,8,9,10,12,16,24,32,64,100,127,128,255])
    elif k<.8: v=r.choice(EDGE)
    else: v=r.getrandbits(r.choice([4,8,16,31,32,33,62]))
    if r.random()<.25: return '(-%d)'%v if r.random()<.5 else '-%d'%v
    if r.random()<.1: return '0x%X'%v
    if r.random()<.03: return "'%s'"%r.choice('ABz')
    return str(v)
  def fconst(s): return s.r.choice(['0.0','1.0','0.5','2.0','(-1.5)','3.0','0.25','10.0','(-4.0)','7.5','100.0'])
  def ivar(s): return s.r.choice(s.vars)
  # an integer lvalue without side effects: (text,type)
  def lval(s):
    r=s.r; k=r.random()
    if k<.6 or not s.ptrs: return s.ivar()
    n,t=r.choice(s.ptrs)
    k=r.random()
    if k<.35: return ('*%s'%n,t)
    if k<.6: return ('%s[%d]'%(n,r.randrange(0,4)),t)
    if k<.8: return ('%s[%s&3]'%(n,s.par(s.expr(1))),t)
    if k<.9: return ('*(%s+%d)'%(n,r.randrange(0,4)),t)
    return ('(%s+%d)[1]'%(n,r.randrange(0,2)),t)
  def par(s,e): return '('+e+')'
  def expr(s,d):
    """an integer valued expression, maybe of class F64 inside"""
    r=s.r
    if d<=0 or r.random()<.12:
      k=r.random()
      if k<.4: return s.const()
      return s.lval()[0]
    k=r.random()
    if k<.40:
      op=r.choice(['+','-','*','&','|','^','+','-'])
      a=s.sub(d-1); b=s.sub(d-1)
      return '%s%s%s'%(a,op,b)
    if k<.48:
      op=r.choice(['/','%'])
      a=s.sub(d-1)
      if r.random()<.6: return '%s%s%s'%(a,op,r.choice(['2','3','4','7','8','10','16','64','255','1000','1','32']))
      return '%s%s(%s&%d+%d)'%(a,op,s.sub(d-1),r.choice([1,3,7,15,255,65535]),r.choice([1,2,3]))
    if k<.56:
      op=r.choice(['<<','>>'])
      a=s.sub(d-1)
      if r.random()<.6: return '%s%s%d'%(a,op,r.randrange(0,63))
      return '%s%s(%s&%d)'%(a,op,s.sub(d-1),r.choice([1,3,7,15,31,63]))
    if k<.70:
      op=r.choice(['<','>','<=','>=','==','!='])
      a=s.sub(d-1); b=s.sub(d-1) if r.random()<.7 else s.pure(d-1)
      if r.random()<.3 and not s.has_side(b):       # (a constant in the middle: the original overwrites its flags)
        return '(%s%s%s%s%s)'%(a,op,b if VAR.search(b) else s.ivar()[0],r.choice(['<','>','<=','>=']),s.pure(d-1))
      return '(%s%s%s)'%(a,op,b)
    if k<.78:
      op=r.choice(['&&','||','^^'])
      return '(%s%s%s)'%(s.sub(d-1),op,s.pure(d-1) if op!='^^' else s.sub(d-1))
    if k<.86:
      op=r.choice(['-','~','!'])
      return '%s(%s)'%(op,s.expr(d-1)) if r.random()<.6 else '%s%s'%(op,s.lval()[0])
    if k<.93:
      t=r.choice(INTS)
      if r.random()<.5:
        e='%s%s%s'%(s.sub(d-1),r.choice(['+','-','*','&','|','^','<<1+']),s.sub(d-1))
        return '(%s)(%s)'%(e,t)
      v,vt=s.ivar()
      if SIZE[t]>SIZE[vt]: t=vt
      return '%s(%s)'%(v,t)
    if s.calls and k<.97:
      f=r.choice(['MinI64','MaxI64','MinU64','MaxU64','AbsI64','SignI64','ToBool','SqrI64','Bsf','Bsr'])
      if f in('MinI64','MaxI64','MinU64','MaxU64'): return '%s(%s,%s)'%(f,s.expr(d-1),s.expr(d-1))
      return '%s(%s)'%(f,s.expr(d-1))
    if s.side: return s.sidex(d)
    return s.par(s.expr(d-1))
  def sub(s,d):
    e=s.expr(d)
    if s.r.random()<.6 and not e.isalnum(): return s.par(e)
    if e.startswith('-'): return s.par(e)
    return e
  def has_side(s,e): return '++' in e or '--' in e or re.search(r'[^=<>!]=[^=]',e) is not None
  def pure(s,d):
    o=s.side; s.side=False
    try: return s.sub(d)
    finally: s.side=o
  def sidex(s,d):
    r=s.r; v,t=r.choice(s.assignable)
    k=r.random()
    if k<.2: return '%s++'%v
    if k<.4: return '(++%s)'%v
    if k<.5: return '%s--'%v
    if k<.6: return '(--%s)'%v
    big=[x for x in s.assignable if SIZE[x[1]]==8]
    if not big: return v
    v,t=r.choice(big)          # (the value of a small one: the original writes 8 bytes)
    if k<.8: return '(%s=%s)'%(v,s.expr(d-1))
    o=r.choice(['+=','-=','*=','&=','|=','^=']); e=s.sub(d-1)
    if o in ('&=','|=','^=') and not VAR.search(e): e=r.choice(['1','2','4','8','16','64','3','127','5'])
    return '(%s%s%s)'%(v,o,e)
  def fexpr(s,d):
    r=s.r
    if d<=0 or r.random()<.2: return r.choice(s.fvars) if r.random()<.6 else s.fconst()
    k=r.random()
    if k<.6: return '(%s%s%s)'%(s.fexpr(d-1),r.choice('+-*'),s.fexpr(d-1) if r.random()<.7 else '(%s&15)'%s.sub(1))
    if k<.7: return '(%s/%s)'%(s.fexpr(d-1),r.choice(['2','4.0','0.5','8']))
    if k<.8: return '(-%s)'%s.fexpr(d-1)
    if k<.9: return 'ToF64(%s&255)'%s.sub(1)
    return s.fexpr(d-1)
  def decl(s):
    r=s.r; k=s.name
    L=s.out
    init=[]
    s.fvars=[]
    for i in range(r.randrange(2,5)):
      t=r.choice(INTS); n='%s_g%d'%(k,i); L.append('%s %s;'%(t,n)); s.vars.append((n,t)); init.append(n)
    if r.random()<.5:
      L.append('class %s_C {%s};'%(k,' '.join('%s m%d;'%(r.choice(INTS),i) for i in range(4))))
      import re
      mt=re.findall(r'(\w+) m(\d);',L[-1])
      L.append('%s_C %s_s;'%(k,k))
      for t,i in mt: s.vars.append(('%s_s.m%s'%(k,i),t)); init.append('%s_s.m%s'%(k,i))
      s.cls=mt
    else: s.cls=None
    if s.flt:
      L.append('F64 %s_f0,%s_f1;'%(k,k)); s.fvars+=['%s_f0'%k,'%s_f1'%k]
    s.nargs=r.randrange(0,4); args=[]
    for i in range(s.nargs):
      t=r.choice(INTS if not s.reg else ['I64','U64']); args.append('%s %sa%d'%(t,('' if s.reg else 'noreg '),i)); s.vars.append(('a%d'%i,t))
    L.append('I64 %s_F(%s)'%(k,','.join(args)))
    L.append('{')
    for i in range(r.randrange(2,6)):
      t=r.choice(INTS)
      nr='noreg ' if not s.reg or SIZE[t]<8 else ''
      L.append('  %s %sv%d=%s;'%(t,nr,i,s.const().strip('()'))); s.vars.append(('v%d'%i,t))
    L.append('  I64 noreg i0,noreg i1,noreg r=0,noreg x;' if not s.reg else '  I64 i0,i1,r=0,x;')
    if s.flt:
      L.append('  F64 f0=1.5,f1=-2.0;'); s.fvars+=['f0','f1']
    for i in range(r.randrange(1,3)):
      t=r.choice(INTS)
      L.append('  %s y%d[4];'%(t,i)); s.ptrs.append(('y%d'%i,t))
      init.append(('y%d'%i,4))
    if s.cls:
      L.append('  %s_C %s*q=&%s_s;'%(k,'' if s.reg else 'noreg ',k))
      for t,i in s.cls: s.vars.append(('q->m%s'%i,t))
    for i in range(1):
      n,t=r.choice([v for v in s.vars if '_g' in v[0]])
      # pointers that move (for *p++)
    s.assignable=[v for v in s.vars]
    for x in init:
      if isinstance(x,tuple):
        for i in range(x[1]): L.append('  %s[%d]=%s;'%(x[0],i,s.const().strip('()')))
      else: L.append('  %s=%s;'%(x,s.const().strip('()')))
    if s.flt:
      L.append('  %s_f0=%s; %s_f1=%s;'%(k,s.fconst(),k,s.fconst()))
    for i,(n,t) in enumerate(list(s.ptrs)):
      if r.random()<.5:
        L.append('  %s %s*p%d=%s;'%(t,'' if s.reg else 'noreg ',i,n)); s.ptrs.append(('p%d'%i,t))
  def pr(s,e):
    s.n+=1
    s.out.append('  x=%s;'%e)
    s.out.append('  R(%d,x);'%s.n)
  def stmt(s,d,ind='  '):
    r=s.r; k=r.random(); L=s.out
    if k<.28:
      v,t=s.lval() if r.random()<.4 else r.choice(s.assignable)
      o=r.choice(['=','=','=','+=','-=','*=','&=','|=','^=']); e=s.expr(3)
      if o in ('&=','|=','^=') and not VAR.search(e): e=r.choice(['1','2','4','8','16','64','3','127','5'])   # (i8^=1<<9: the original changes the next variable)
      L.append('%s%s%s%s;'%(ind,v,o,e))
    elif k<.33:
      v,t=r.choice(s.assignable); L.append('%s%s%s%s;'%(ind,v,r.choice(['<<=','>>=']),str(r.randrange(0,40)) if r.random()<.6 else '(%s&31)'%s.sub(1)))
    elif k<.40:
      v,t=r.choice(s.assignable); L.append('%s%s%s%s;'%(ind,v,r.choice(['/=','%=']),r.choice(['2','3','4','7','8','16','10','255']) if r.random()<.6 else '(%s&15+1)'%s.sub(1)))
    elif k<.46:
      v,t=r.choice(s.assignable); L.append('%s%s;'%(ind,r.choice(['%s++','++%s','%s--','--%s'])%v))
    elif k<.52 and s.flt:
      L.append('%s%s%s%s;'%(ind,r.choice(s.fvars),r.choice(['=','+=','-=','*=']),s.fexpr(2)))
      if r.random()<.5:
        L.append('%sx=%s; R(%d,x);'%(ind,'(%s%s%s)'%(s.fexpr(2),r.choice(['<','>','<=','>=','==','!=']),s.fexpr(1)),1000+len(L)))
    elif k<.60 and s.flt:
      v,t=r.choice(s.assignable); L.append('%s%s%s%s;'%(ind,v,r.choice(['=','+=','-=','*=']),s.fexpr(2)))
    elif k<.72:
      c=s.expr(2) if not s.flt or r.random()<.85 else s.fexpr(2)+r.choice(['<','>','<=','>=','==','!='])+s.fexpr(1)
      L.append('%sif (%s) {'%(ind,c)); s.block(d-1,ind+'  ')
      if r.random()<.5: L.append('%s} else {'%ind); s.block(d-1,ind+'  ')
      L.append(ind+'}')
    elif k<.82 and s.loop<2 and d>0:
      i='i%d'%s.loop; s.loop+=1
      m=r.random()
      if m<.5: L.append('%sfor (%s=0;%s<%d;%s++) {'%(ind,i,i,r.randrange(1,5),i))
      elif m<.75: L.append('%s%s=%d; while (%s-->0) {'%(ind,i,r.randrange(1,5),i))
      else: L.append('%s%s=%d; do {'%(ind,i,r.randrange(1,5)))
      s.block(d-1,ind+'  ')
      if r.random()<.3: L.append('%s  if (%s) break;'%(ind,s.expr(2)))
      L.append('%s}%s'%(ind,' while (--%s);'%i if m>=.75 else ''))
      s.loop-=1
    elif k<.90 and d>0:
      n=r.randrange(2,6); 
      br=r.random()
      L.append('%sswitch (%s&7) {'%(ind,s.sub(2)) if br<.7 else '%sswitch (%s) {'%(ind,s.expr(2)))
      seen=set()
      for j in range(n):
        c=r.randrange(0,9)
        if c in seen: continue
        if r.random()<.2 and c+1 not in seen and c+2 not in seen:
          L.append('%s  case %d...%d:'%(ind,c,c+2)); seen|={c,c+1,c+2}
        else: L.append('%s  case %d:'%(ind,c)); seen.add(c)
        s.block(0,ind+'    ')
        if r.random()<.8: L.append(ind+'    break;')
      if r.random()<.6: L.append('%s  default:'%ind); s.block(0,ind+'    ')
      L.append(ind+'}')
    else:
      L.append('%sr=r*31+%s;'%(ind,s.sub(3)))
  def block(s,d,ind):
    for i in range(s.r.randrange(1,4)): s.stmt(d,ind)
  def make(s):
    r=s.r; s.decl()
    if s.small:
      for i in range(12): s.pr(s.expr(r.randrange(1,4)))
    else:
      for i in range(r.randrange(4,10)): s.stmt(2)
    for v,t in s.vars:
      if not v.startswith('q->'): s.out.append('  R(100,%s);'%v)
    for n,t in s.ptrs:
      if n[0]=='y':
        for i in range(4): s.out.append('  R(101,%s[%d]);'%(n,i))
    for f in s.fvars: s.out.append('  RF(%s);'%f)
    s.out.append('  return r;'); s.out.append('}')
    s.out.append('RT("%s");'%s.name)
    s.out.append('R(0,%s_F(%s));'%(s.name,','.join(s.const() for i in range(s.nargs))))
    return '\n'.join(s.out)+'\n"\\n";\n'
PRE='''U0 RT(U8 *n) {Print("\\n%s:",n);}
U0 R(I64 n,I64 v) {Print(" %d=%X",n,v);}
U0 RF(F64 v) {Print(" f=%X",v(I64));}
'''
